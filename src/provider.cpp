#include "adi/harness/provider.hpp"

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace adi::harness {

namespace {

std::string read_text(const std::filesystem::path& p) {
    std::ifstream ifs(p);
    if (!ifs) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

bool write_text(const std::filesystem::path& p, const std::string& content) {
    std::ofstream ofs(p);
    if (!ofs) return false;
    ofs << content;
    ofs.flush();
    return ofs.good();
}

}  // namespace

JsonValue ProviderResponse::to_json() const {
    JsonObject obj;
    obj["ok"] = JsonValue(ok);
    obj["status"] = JsonValue(status);
    obj["backend"] = JsonValue(backend);
    obj["thread_id"] = JsonValue(thread_id);
    obj["turn_id"] = JsonValue(turn_id);
    obj["output_text"] = JsonValue(output_text);
    obj["error"] = JsonValue(error);
    obj["auto_replay"] = JsonValue(auto_replay);
    obj["conservative_recovery"] = JsonValue(conservative_recovery);
    obj["denied_approvals_count"] = JsonValue(denied_approvals_count);
    obj["observed_tool_calls"] = JsonValue(observed_tool_calls);
    obj["input_tokens"] = JsonValue(input_tokens);
    obj["output_tokens"] = JsonValue(output_tokens);
    obj["cached_read_tokens"] = JsonValue(cached_read_tokens);
    obj["thought_tokens"] = JsonValue(thought_tokens);
    obj["total_tokens"] = JsonValue(total_tokens);
    obj["elapsed_ms"] = JsonValue(elapsed_ms);
    return JsonValue(std::move(obj));
}

ProviderResponse NullProvider::infer(const ProviderRequest&) {
    ProviderResponse resp;
    resp.ok = false;
    resp.status = "provider_not_configured";
    resp.error = "offline_null_provider";
    resp.auto_replay = false;
    resp.conservative_recovery = true;
    return resp;
}

BrokerRecallResponse NullProvider::recall_broker(const BrokerRecallRequest&) {
    BrokerRecallResponse resp;
    resp.ok = false;
    resp.status = "provider_not_configured";
    resp.error = "offline_null_provider";
    return resp;
}

GuestIpcProvider::GuestIpcProvider(std::string ipc_root) : ipc_root_(std::move(ipc_root)) {}

ProviderResponse GuestIpcProvider::infer(const ProviderRequest& req) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    ProviderResponse resp;
    resp.auto_replay = false;
    resp.conservative_recovery = true;

    const fs::path req_dir = fs::path(ipc_root_) / "requests";
    const fs::path resp_dir = fs::path(ipc_root_) / "responses";
    std::error_code ec;
    fs::create_directories(req_dir, ec);
    fs::create_directories(resp_dir, ec);

    JsonObject req_obj;
    req_obj["format_version"] = JsonValue("1.0");
    req_obj["kind"] = JsonValue("cognitive_turn");
    req_obj["request_id"] = JsonValue(req.request_id);
    req_obj["run_generation"] = JsonValue(req.run_generation.value);
    req_obj["attempt_generation"] = JsonValue(req.attempt_generation.value);
    req_obj["epoch"] = JsonValue(req.epoch.value);
    if (!req.thread_id.empty()) {
        req_obj["thread_id"] = JsonValue(req.thread_id);
    }
    req_obj["prompt"] = JsonValue(req.prompt);
    req_obj["timeout_sec"] = JsonValue(static_cast<double>(req.timeout_ms) / 1000.0);
    req_obj["conservative_recovery"] = JsonValue(true);

    const fs::path req_file = req_dir / (req.request_id + ".json");
    const fs::path resp_file = resp_dir / (req.request_id + ".json");
    if (!write_text(req_file, JsonValue(std::move(req_obj)).dump(true) + "\n")) {
        resp.status = "error";
        resp.error = "ipc_request_write_failed";
        return resp;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(req.timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        if (fs::exists(resp_file, ec)) {
            auto parsed = JsonValue::parse(read_text(resp_file));
            if (parsed && parsed->is_object()) {
                resp.status = parsed->get_string("status", "error");
                resp.backend = parsed->get_string("backend", "");
                resp.thread_id = parsed->get_string("thread_id", "");
                resp.turn_id = parsed->get_string("turn_id", "");
                resp.output_text = parsed->get_string("output_text", "");
                resp.error = parsed->get_string("error", "");
                resp.ok = (resp.status == "completed");
                resp.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                return resp;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    resp.status = "interrupted_unknown_terminal_state";
    resp.error = "ipc_response_timeout";
    resp.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return resp;
}

BrokerRecallResponse GuestIpcProvider::recall_broker(const BrokerRecallRequest& req) {
    namespace fs = std::filesystem;
    BrokerRecallResponse resp;
    const fs::path req_dir = fs::path(ipc_root_) / "requests";
    const fs::path resp_dir = fs::path(ipc_root_) / "responses";
    std::error_code ec;
    fs::create_directories(req_dir, ec);
    fs::create_directories(resp_dir, ec);

    const std::string req_id = "recall-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    JsonObject req_obj;
    req_obj["format_version"] = JsonValue("1.0");
    req_obj["kind"] = JsonValue("brain_recall");
    req_obj["request_id"] = JsonValue(req_id);
    req_obj["query"] = JsonValue(req.query);
    if (!req.type.empty()) req_obj["type"] = JsonValue(req.type);
    req_obj["top"] = JsonValue(req.top);

    const fs::path req_file = req_dir / (req_id + ".json");
    const fs::path resp_file = resp_dir / (req_id + ".json");
    if (!write_text(req_file, JsonValue(std::move(req_obj)).dump(true) + "\n")) {
        resp.error = "ipc_recall_write_failed";
        return resp;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        if (fs::exists(resp_file, ec)) {
            auto parsed = JsonValue::parse(read_text(resp_file));
            if (parsed && parsed->is_object()) {
                resp.status = parsed->get_string("status", "denied");
                resp.ok = (resp.status == "completed" || resp.status == "ok");
                resp.error = parsed->get_string("error", "");
                if (const auto* hits = parsed->get("hits"); hits && hits->as_array()) {
                    resp.hits = *hits->as_array();
                }
                return resp;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }
    resp.error = "ipc_recall_timeout";
    return resp;
}

BrokerCommandProvider::BrokerCommandProvider(std::string broker_script)
    : broker_script_(std::move(broker_script)) {}

ProviderResponse BrokerCommandProvider::infer(const ProviderRequest& req) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    ProviderResponse resp;
    resp.auto_replay = false;
    resp.conservative_recovery = true;
    if (broker_script_.empty()) {
        resp.status = "provider_not_configured";
        resp.error = "broker_script_not_configured";
        return resp;
    }

    std::error_code ec;
    const fs::path tmp_dir = fs::temp_directory_path(ec) / ("adi_harness_req_" + std::to_string(::getpid()));
    fs::create_directories(tmp_dir, ec);
    const fs::path req_path = tmp_dir / "req.json";
    const fs::path resp_path = tmp_dir / "resp.json";

    JsonObject req_obj;
    req_obj["format_version"] = JsonValue("1.0");
    req_obj["request_id"] = JsonValue(req.request_id);
    req_obj["run_generation"] = JsonValue(req.run_generation.value);
    req_obj["attempt_generation"] = JsonValue(req.attempt_generation.value);
    req_obj["epoch"] = JsonValue(req.epoch.value);
    if (!req.thread_id.empty()) {
        req_obj["thread_id"] = JsonValue(req.thread_id);
    }
    req_obj["prompt"] = JsonValue(req.prompt);
    req_obj["timeout_sec"] = JsonValue(static_cast<double>(req.timeout_ms) / 1000.0);

    if (!write_text(req_path, JsonValue(std::move(req_obj)).dump(false))) {
        fs::remove_all(tmp_dir, ec);
        resp.status = "error";
        resp.error = "temp_req_write_failed";
        return resp;
    }

    const pid_t pid = ::fork();
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::close(devnull);
        }
        const char* argv[] = {
            "python3",
            broker_script_.c_str(),
            "process-request",
            req_path.c_str(),
            resp_path.c_str(),
            nullptr,
        };
        ::execvp("python3", const_cast<char* const*>(argv));
        ::_exit(127);
    }

    int status_code = 0;
    bool timed_out = false;
    if (pid > 0) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(req.timeout_ms + 5000);
        while (true) {
            const pid_t w = ::waitpid(pid, &status_code, WNOHANG);
            if (w == pid || w < 0) break;
            if (std::chrono::steady_clock::now() >= deadline) {
                ::kill(pid, SIGKILL);
                ::waitpid(pid, &status_code, 0);
                timed_out = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    if (timed_out) {
        fs::remove_all(tmp_dir, ec);
        resp.status = "interrupted_unknown_terminal_state";
        resp.error = "broker_subprocess_timeout";
        resp.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return resp;
    }

    if (fs::exists(resp_path, ec)) {
        auto parsed = JsonValue::parse(read_text(resp_path));
        if (parsed && parsed->is_object()) {
            resp.status = parsed->get_string("status", "error");
            resp.backend = parsed->get_string("backend", "codex-app-server");
            resp.thread_id = parsed->get_string("thread_id", "");
            resp.turn_id = parsed->get_string("turn_id", "");
            resp.output_text = parsed->get_string("output_text", "");
            resp.error = parsed->get_string("error", "");
            if (const auto* da = parsed->get("denied_approvals"); da && da->as_array()) {
                resp.denied_approvals_count = da->as_array()->size();
            }
            if (const auto* usage = parsed->get("usage"); usage && usage->is_object()) {
                const auto in_tok = usage->get_int("input_tokens", -1);
                const auto out_tok = usage->get_int("output_tokens", -1);
                const auto tot_tok = usage->get_int("total_tokens", -1);
                if (in_tok >= 0) resp.input_tokens = static_cast<std::uint64_t>(in_tok);
                if (out_tok >= 0) resp.output_tokens = static_cast<std::uint64_t>(out_tok);
                if (tot_tok >= 0) resp.total_tokens = static_cast<std::uint64_t>(tot_tok);
            }
            resp.ok = (resp.status == "completed");
        } else {
            resp.status = "error";
            resp.error = "invalid_broker_response_json";
        }
    } else {
        resp.status = "error";
        resp.error = "broker_process_no_response";
    }

    fs::remove_all(tmp_dir, ec);
    resp.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return resp;
}

BrokerRecallResponse BrokerCommandProvider::recall_broker(const BrokerRecallRequest& req) {
    namespace fs = std::filesystem;
    BrokerRecallResponse resp;
    if (broker_script_.empty()) {
        resp.status = "denied";
        resp.error = "broker_script_not_configured";
        return resp;
    }
    std::error_code ec;
    const fs::path tmp_dir = fs::temp_directory_path(ec) / ("adi_harness_recall_" + std::to_string(::getpid()));
    fs::create_directories(tmp_dir, ec);
    const fs::path out_path = tmp_dir / "recall.json";

    const pid_t pid = ::fork();
    if (pid == 0) {
        std::string top_str = std::to_string(req.top);
        std::vector<const char*> argv = {
            "python3",
            broker_script_.c_str(),
            "brain-recall",
            "--query",
            req.query.c_str(),
            "--top",
            top_str.c_str(),
            "--out",
            out_path.c_str(),
        };
        if (!req.type.empty()) {
            argv.push_back("--type");
            argv.push_back(req.type.c_str());
        }
        argv.push_back(nullptr);
        ::execvp("python3", const_cast<char* const*>(argv.data()));
        ::_exit(127);
    }

    int status_code = 0;
    bool timed_out = false;
    if (pid > 0) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(20000);
        while (true) {
            const pid_t w = ::waitpid(pid, &status_code, WNOHANG);
            if (w == pid || w < 0) break;
            if (std::chrono::steady_clock::now() >= deadline) {
                ::kill(pid, SIGKILL);
                ::waitpid(pid, &status_code, 0);
                timed_out = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }

    if (timed_out) {
        fs::remove_all(tmp_dir, ec);
        resp.status = "error";
        resp.error = "broker_recall_timeout";
        return resp;
    }

    if (fs::exists(out_path, ec)) {
        auto parsed = JsonValue::parse(read_text(out_path));
        if (parsed && parsed->is_object()) {
            resp.status = parsed->get_string("status", "denied");
            resp.ok = (resp.status == "completed" || resp.status == "ok");
            resp.error = parsed->get_string("error", "");
            if (const auto* hits = parsed->get("hits"); hits && hits->as_array()) {
                resp.hits = *hits->as_array();
            }
        }
    }
    fs::remove_all(tmp_dir, ec);
    return resp;
}

JsonValue AdvisoryDecision::to_json() const {
    JsonObject obj;
    obj["answer"] = answer.to_json();
    JsonArray lw;
    for (const auto& w : lint_warnings) lw.push_back(JsonValue(w));
    obj["lint_warnings"] = JsonValue(std::move(lw));
    obj["error"] = JsonValue(error);
    obj["elapsed_ms"] = JsonValue(elapsed_ms);
    obj["authority_override_attempted"] = JsonValue(authority_override_attempted);
    return JsonValue(std::move(obj));
}

AdvisoryDecision BrokerCommandProvider::advise(const DecisionQuestion& req) {
    namespace fs = std::filesystem;
    const auto t0 = std::chrono::steady_clock::now();
    AdvisoryDecision dec;
    dec.answer.question_id = req.question_id;
    dec.answer.status = "not_run";
    dec.lint_warnings = req.lint_warnings();

    if (!dec.lint_warnings.empty()) {
        dec.error = "decision_question_lint_failed";
        dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return dec;
    }
    if (broker_script_.empty()) {
        dec.answer.status = "not_run";
        dec.error = "broker_script_not_configured";
        dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return dec;
    }

    std::error_code ec;
    const fs::path tmp_dir = fs::temp_directory_path(ec) / ("adi_harness_advise_" + std::to_string(::getpid()));
    fs::create_directories(tmp_dir, ec);
    const fs::path req_path = tmp_dir / "advise_req.json";
    const fs::path resp_path = tmp_dir / "advise_resp.json";

    if (!write_text(req_path, req.to_json().dump(false))) {
        fs::remove_all(tmp_dir, ec);
        dec.error = "temp_advise_req_write_failed";
        dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return dec;
    }

    const pid_t pid = ::fork();
    if (pid == 0) {
        const int devnull = ::open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            ::dup2(devnull, STDOUT_FILENO);
            ::close(devnull);
        }
        const char* argv[] = {
            "python3",
            broker_script_.c_str(),
            "advisory-decide",
            req_path.c_str(),
            resp_path.c_str(),
            nullptr,
        };
        ::execvp("python3", const_cast<char* const*>(argv));
        ::_exit(127);
    }

    int status_code = 0;
    bool timed_out = false;
    if (pid > 0) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(10000);
        while (true) {
            const pid_t w = ::waitpid(pid, &status_code, WNOHANG);
            if (w == pid || w < 0) break;
            if (std::chrono::steady_clock::now() >= deadline) {
                ::kill(pid, SIGKILL);
                ::waitpid(pid, &status_code, 0);
                timed_out = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    } else {
        fs::remove_all(tmp_dir, ec);
        dec.error = "fork_failed";
        dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return dec;
    }

    if (timed_out) {
        fs::remove_all(tmp_dir, ec);
        dec.answer.status = "not_run";
        dec.error = "advisory_broker_timeout";
        dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return dec;
    }

    if (fs::exists(resp_path, ec)) {
        auto parsed = JsonValue::parse(read_text(resp_path));
        if (parsed && parsed->is_object()) {
            const std::string st = parsed->get_string("status", "not_run");
            if (st == "answered") {
                const std::string opt = parsed->get_string("selected_option", "");
                bool valid_opt = (req.kind != "choice");
                for (const auto& allowed_opt : req.options) {
                    if (allowed_opt == opt) {
                        valid_opt = true;
                        break;
                    }
                }
                if (valid_opt) {
                    dec.answer.status = "answered";
                    dec.answer.selected_option = opt;
                    dec.answer.probability = parsed->get_double("probability", 0.0);
                    dec.answer.probability_source = parsed->get_string("probability_source", "model");
                } else {
                    dec.answer.status = "not_run";
                    dec.error = "advisory_invalid_option";
                }
            } else {
                dec.answer.status = "not_run";
                dec.error = parsed->get_string("error", "advisory_not_answered");
            }
        } else {
            dec.answer.status = "not_run";
            dec.error = "invalid_advisory_response_json";
        }
    } else {
        dec.answer.status = "not_run";
        dec.error = "advisory_broker_unavailable";
    }

    fs::remove_all(tmp_dir, ec);
    dec.elapsed_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return dec;
}

}  // namespace adi::harness
