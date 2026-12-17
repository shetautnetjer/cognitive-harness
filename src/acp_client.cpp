#include "adi/harness/acp_client.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <poll.h>
#include <sys/wait.h>
#include <unistd.h>

namespace adi::harness {

namespace {

bool parse_semver_triple(std::string_view v, int& maj, int& min, int& pat) noexcept {
    maj = 0;
    min = 0;
    pat = 0;
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) {
        v.remove_prefix(1);
    }
    const auto d1 = v.find('.');
    if (d1 == std::string_view::npos) return false;
    const auto s1 = v.substr(0, d1);
    if (std::from_chars(s1.data(), s1.data() + s1.size(), maj).ec != std::errc{}) return false;
    v.remove_prefix(d1 + 1);

    const auto d2 = v.find('.');
    const auto s2 = (d2 == std::string_view::npos) ? v : v.substr(0, d2);
    if (std::from_chars(s2.data(), s2.data() + s2.size(), min).ec != std::errc{}) return false;
    if (d2 == std::string_view::npos) return true;
    v.remove_prefix(d2 + 1);

    std::size_t end_pat = 0;
    while (end_pat < v.size() && v[end_pat] >= '0' && v[end_pat] <= '9') ++end_pat;
    if (end_pat == 0) return true;
    const auto s3 = v.substr(0, end_pat);
    (void)std::from_chars(s3.data(), s3.data() + s3.size(), pat);
    return true;
}

bool is_antigravity_prob007_affected(std::string_view name, std::string_view version) {
    if (name.find("Antigravity") == std::string_view::npos &&
        name.find("antigravity") == std::string_view::npos) {
        return false;
    }
    int maj = 0, min = 0, pat = 0;
    if (!parse_semver_triple(version, maj, min, pat)) {
        // Fail-closed if Antigravity version cannot be parsed
        return true;
    }
    if (maj < 1) return true;
    if (maj > 1) return false;
    if (min < 5) return true;
    if (min > 5) return false;
    return pat <= 32;
}

bool write_all_fd(int fd, std::string_view data) {
    std::size_t off = 0;
    while (off < data.size()) {
        const ssize_t n = ::write(fd, data.data() + off, data.size() - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        off += static_cast<std::size_t>(n);
    }
    return true;
}

std::optional<std::string> read_line_with_deadline(
    int fd,
    std::string& buffer,
    std::chrono::steady_clock::time_point deadline) {
    while (true) {
        const auto nl = buffer.find('\n');
        if (nl != std::string::npos) {
            std::string line = buffer.substr(0, nl);
            buffer.erase(0, nl + 1);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            return line;
        }

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) return std::nullopt;
        const int rem_ms = static_cast<int>(std::min<std::int64_t>(
            500,
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()));

        struct pollfd pfd{};
        pfd.fd = fd;
        pfd.events = POLLIN;
        const int pr = ::poll(&pfd, 1, std::max(1, rem_ms));
        if (pr < 0) {
            if (errno == EINTR) continue;
            return std::nullopt;
        }
        if (pr == 0) continue;

        char chunk[4096];
        const ssize_t n = ::read(fd, chunk, sizeof(chunk));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            return std::nullopt;
        }
        buffer.append(chunk, static_cast<std::size_t>(n));
    }
}

void extract_usage_fields(const JsonValue& usage_obj, AcpProbeResult& res) {
    if (!usage_obj.is_object()) return;
    const auto in_tok = usage_obj.get_int("inputTokens", -1);
    const auto out_tok = usage_obj.get_int("outputTokens", -1);
    const auto cached_tok = usage_obj.get_int("cachedReadTokens", -1);
    const auto thought_tok = usage_obj.get_int("thoughtTokens", -1);
    const auto tot_tok = usage_obj.get_int("totalTokens", -1);
    if (in_tok >= 0) res.input_tokens = static_cast<std::uint64_t>(in_tok);
    if (out_tok >= 0) res.output_tokens = static_cast<std::uint64_t>(out_tok);
    if (cached_tok >= 0) res.cached_read_tokens = static_cast<std::uint64_t>(cached_tok);
    if (thought_tok >= 0) res.thought_tokens = static_cast<std::uint64_t>(thought_tok);
    if (tot_tok >= 0) res.total_tokens = static_cast<std::uint64_t>(tot_tok);
}

void terminate_child(pid_t pid, int stdin_fd, int stdout_fd) {
    if (stdin_fd >= 0) ::close(stdin_fd);
    if (stdout_fd >= 0) ::close(stdout_fd);
    if (pid > 0) {
        ::kill(pid, SIGKILL);
        int st = 0;
        ::waitpid(pid, &st, 0);
    }
}

}  // namespace

JsonValue AcpProbeResult::to_json() const {
    JsonObject obj;
    obj["ok"] = JsonValue(ok);
    obj["status"] = JsonValue(status);
    obj["agent_name"] = JsonValue(agent_name);
    obj["agent_version"] = JsonValue(agent_version);
    obj["error"] = JsonValue(error);
    obj["output_text"] = JsonValue(output_text);
    obj["observed_tool_calls"] = JsonValue(observed_tool_calls);
    obj["input_tokens"] = JsonValue(input_tokens);
    obj["output_tokens"] = JsonValue(output_tokens);
    obj["cached_read_tokens"] = JsonValue(cached_read_tokens);
    obj["thought_tokens"] = JsonValue(thought_tokens);
    obj["total_tokens"] = JsonValue(total_tokens);
    obj["elapsed_ms"] = JsonValue(elapsed_ms);
    return JsonValue(std::move(obj));
}

AcpStdioProvider::AcpStdioProvider(AcpClientConfig config) : config_(std::move(config)) {}

AcpProbeResult AcpStdioProvider::probe_and_maybe_prompt(const std::string& prompt_text) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    AcpProbeResult res;

    std::error_code ec;
    if (!config_.cwd.empty()) {
        fs::create_directories(config_.cwd, ec);
    }

    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0) {
        if (in_pipe[0] >= 0) ::close(in_pipe[0]);
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        res.status = "error";
        res.error = "acp_pipe_failed";
        return res;
    }

    const pid_t pid = ::fork();
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);

        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDERR_FILENO);
            ::close(devnull);
        }
        if (!config_.cwd.empty()) {
            if (::chdir(config_.cwd.c_str()) != 0) {
                ::_exit(127);
            }
        }

        std::vector<const char*> argv;
        argv.push_back(config_.acp_bin.c_str());
        for (const auto& a : config_.acp_args) argv.push_back(a.c_str());
        argv.push_back(nullptr);
        ::execvp(config_.acp_bin.c_str(), const_cast<char* const*>(argv.data()));
        ::_exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);

    if (pid < 0) {
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        res.status = "error";
        res.error = "acp_fork_failed";
        return res;
    }

    const int to_child_fd = in_pipe[1];
    const int from_child_fd = out_pipe[0];
    const auto deadline = t0 + std::chrono::milliseconds(config_.timeout_ms);
    std::string read_buf;

    // 1. Handshake: initialize
    JsonObject init_params;
    init_params["protocolVersion"] = JsonValue(1);
    init_params["clientCapabilities"] = JsonValue(JsonObject{});
    JsonObject init_req;
    init_req["jsonrpc"] = JsonValue("2.0");
    init_req["id"] = JsonValue(1);
    init_req["method"] = JsonValue("initialize");
    init_req["params"] = JsonValue(std::move(init_params));

    if (!write_all_fd(to_child_fd, JsonValue(std::move(init_req)).dump(false) + "\n")) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.status = "degraded_provider_unavailable";
        res.error = "acp_initialize_write_failed";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    bool init_ok = false;
    while (std::chrono::steady_clock::now() < deadline) {
        auto line = read_line_with_deadline(from_child_fd, read_buf, deadline);
        if (!line) break;
        if (line->empty()) continue;
        auto msg = JsonValue::parse(*line);
        if (!msg || !msg->is_object()) continue;
        if (msg->get_int("id", -1) == 1) {
            if (const auto* r = msg->get("result"); r && r->is_object()) {
                if (const auto* ai = r->get("agentInfo"); ai && ai->is_object()) {
                    res.agent_name = ai->get_string("name", "");
                    res.agent_version = ai->get_string("version", "");
                }
                init_ok = true;
            }
            break;
        }
    }

    if (!init_ok) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.status = "degraded_provider_unavailable";
        res.error = "acp_initialize_failed_or_timeout";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    // 2. Mandatory Fail-Closed Isolation Gate (PROB-007)
    if (config_.policy == AcpIsolationPolicy::UNTRUSTED_GUEST_BROKER &&
        is_antigravity_prob007_affected(res.agent_name, res.agent_version)) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.ok = false;
        res.status = "blocked_prob007_adapter_isolation";
        res.error = "agy_acp_read_file_bypasses_request_permission";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    if (prompt_text.empty()) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.ok = true;
        res.status = "initialized";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    // 3. session/new
    JsonObject sn_params;
    sn_params["cwd"] = JsonValue(config_.cwd);
    sn_params["mcpServers"] = JsonValue(JsonArray{});
    if (!config_.system_prompt_append.empty()) {
        JsonObject sp;
        sp["append"] = JsonValue(config_.system_prompt_append);
        JsonObject agy_meta;
        agy_meta["systemPrompt"] = JsonValue(std::move(sp));
        JsonObject meta;
        meta["antigravity"] = JsonValue(std::move(agy_meta));
        sn_params["_meta"] = JsonValue(std::move(meta));
    }
    JsonObject sn_req;
    sn_req["jsonrpc"] = JsonValue("2.0");
    sn_req["id"] = JsonValue(2);
    sn_req["method"] = JsonValue("session/new");
    sn_req["params"] = JsonValue(std::move(sn_params));

    if (!write_all_fd(to_child_fd, JsonValue(std::move(sn_req)).dump(false) + "\n")) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.status = "error";
        res.error = "acp_session_new_write_failed";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    std::string session_id;
    while (std::chrono::steady_clock::now() < deadline) {
        auto line = read_line_with_deadline(from_child_fd, read_buf, deadline);
        if (!line) break;
        if (line->empty()) continue;
        auto msg = JsonValue::parse(*line);
        if (!msg || !msg->is_object()) continue;
        if (msg->get_int("id", -1) == 2) {
            if (const auto* r = msg->get("result"); r && r->is_object()) {
                session_id = r->get_string("sessionId", "");
            }
            break;
        }
    }

    if (session_id.empty()) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.status = "error";
        res.error = "acp_session_new_failed";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    // 4. session/prompt
    JsonObject prompt_block;
    prompt_block["type"] = JsonValue("text");
    prompt_block["text"] = JsonValue(prompt_text);
    JsonArray prompt_arr;
    prompt_arr.push_back(JsonValue(std::move(prompt_block)));

    JsonObject sp_params;
    sp_params["sessionId"] = JsonValue(session_id);
    sp_params["prompt"] = JsonValue(std::move(prompt_arr));
    JsonObject sp_req;
    sp_req["jsonrpc"] = JsonValue("2.0");
    sp_req["id"] = JsonValue(3);
    sp_req["method"] = JsonValue("session/prompt");
    sp_req["params"] = JsonValue(std::move(sp_params));

    if (!write_all_fd(to_child_fd, JsonValue(std::move(sp_req)).dump(false) + "\n")) {
        terminate_child(pid, to_child_fd, from_child_fd);
        res.status = "error";
        res.error = "acp_session_prompt_write_failed";
        res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return res;
    }

    while (std::chrono::steady_clock::now() < deadline) {
        auto line = read_line_with_deadline(from_child_fd, read_buf, deadline);
        if (!line) break;
        if (line->empty()) continue;
        auto msg = JsonValue::parse(*line);
        if (!msg || !msg->is_object()) continue;

        const std::string method = msg->get_string("method", "");
        if (method == "session/request_permission") {
            if (const auto* req_id = msg->get("id")) {
                JsonObject outcome;
                outcome["outcome"] = JsonValue("cancelled");
                JsonObject result_obj;
                result_obj["outcome"] = JsonValue(std::move(outcome));
                JsonObject reply;
                reply["jsonrpc"] = JsonValue("2.0");
                reply["id"] = *req_id;
                reply["result"] = JsonValue(std::move(result_obj));
                (void)write_all_fd(to_child_fd, JsonValue(std::move(reply)).dump(false) + "\n");
            }
            continue;
        }

        if (method == "session/update") {
            if (const auto* params = msg->get("params"); params && params->is_object()) {
                if (const auto* upd = params->get("update"); upd && upd->is_object()) {
                    const std::string su = upd->get_string("sessionUpdate", "");
                    if (su == "agent_message_chunk") {
                        if (const auto* content = upd->get("content"); content && content->is_object()) {
                            res.output_text += content->get_string("text", "");
                        } else {
                            res.output_text += upd->get_string("text", "");
                        }
                    } else if (su == "tool_call") {
                        ++res.observed_tool_calls;
                    }
                    if (const auto* u = upd->get("usage")) {
                        extract_usage_fields(*u, res);
                    }
                }
            }
            continue;
        }

        if (msg->get_int("id", -1) == 3) {
            if (const auto* r = msg->get("result"); r && r->is_object()) {
                if (const auto* u = r->get("usage")) {
                    extract_usage_fields(*u, res);
                }
                res.ok = true;
                res.status = "completed";
            } else if (const auto* e = msg->get("error"); e && e->is_object()) {
                res.ok = false;
                res.status = "error";
                res.error = e->get_string("message", "acp_prompt_error");
            }
            break;
        }
    }

    if (!res.ok && res.status.empty()) {
        res.status = "interrupted_unknown_terminal_state";
        res.error = "acp_session_prompt_timeout";
    }

    terminate_child(pid, to_child_fd, from_child_fd);
    res.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return res;
}

ProviderResponse AcpStdioProvider::infer(const ProviderRequest& req) {
    const AcpProbeResult probe = probe_and_maybe_prompt(req.prompt);
    ProviderResponse resp;
    resp.ok = probe.ok;
    resp.status = probe.status;
    resp.backend = probe.agent_name.empty() ? "acp-stdio" : ("acp-stdio:" + probe.agent_name);
    resp.output_text = probe.output_text;
    resp.error = probe.error;
    resp.observed_tool_calls = probe.observed_tool_calls;
    resp.input_tokens = probe.input_tokens;
    resp.output_tokens = probe.output_tokens;
    resp.cached_read_tokens = probe.cached_read_tokens;
    resp.thought_tokens = probe.thought_tokens;
    resp.total_tokens = probe.total_tokens;
    resp.elapsed_ms = probe.elapsed_ms;
    resp.auto_replay = false;
    resp.conservative_recovery = true;
    return resp;
}

BrokerRecallResponse AcpStdioProvider::recall_broker(const BrokerRecallRequest&) {
    BrokerRecallResponse resp;
    resp.ok = false;
    resp.status = "denied";
    resp.error = "acp_provider_does_not_support_brain_recall";
    return resp;
}

}  // namespace adi::harness
