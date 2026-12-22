#include "adi/harness/acp_client.hpp"
#include "adi/harness/authority.hpp"
#include "adi/harness/context.hpp"
#include "adi/harness/harness.hpp"
#include "adi/harness/identity.hpp"
#include "adi/harness/provider.hpp"
#include "adi/harness/state.hpp"
#include "adi/harness/stimulus.hpp"
#include "adi/json.hpp"
#include "adi/sha256.hpp"
#include "trial.hpp"
#include "reopen.hpp"
#include "adi/specialist.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>

namespace {

std::string read_stdin_all() {
    return std::string(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
}

std::string env_or(const char* name, std::string_view fallback) {
    if (const char* v = std::getenv(name); v && *v) {
        return std::string(v);
    }
    return std::string(fallback);
}

int emit_envelope(std::string_view command, bool ok, const adi::JsonValue& result) {
    adi::JsonObject env;
    env["format_version"] = adi::JsonValue("1.0");
    env["engine"] = adi::JsonValue("adi-harness-cpp20");
    env["command"] = adi::JsonValue(std::string(command));
    env["ok"] = adi::JsonValue(ok);
    env["content_sha256"] = adi::JsonValue(adi::Sha256::hash_hex(result.dump(false)));
    env["result"] = result;
    std::cout << adi::JsonValue(std::move(env)).dump(false) << '\n';
    return ok ? 0 : 1;
}

int emit_error(std::string_view command, std::string_view msg) {
    adi::JsonObject err;
    err["error"] = adi::JsonValue(std::string(msg));
    return emit_envelope(command, false, adi::JsonValue(std::move(err)));
}

int handle_self_test() {
    adi::harness::CognitiveState state;
    adi::harness::KnowledgeIndex index;
    adi::harness::NullProvider provider;
    adi::harness::CognitiveHarness harness(state, index, provider);

    // 1. Direct conversation skips retrieval
    adi::harness::Stimulus conv;
    conv.stimulus_id = "st-conv";
    conv.kind = adi::harness::StimulusKind::CONVERSATION;
    conv.raw_text = "Hey Aya, just checking in.";
    adi::harness::ResourceBudget zero_llm;
    zero_llm.max_llm_calls = 0;
    const auto r_conv = harness.process_stimulus(conv, zero_llm);
    const bool conv_skipped_ret = std::find(
        r_conv.proposal.skipped_faculties.begin(),
        r_conv.proposal.skipped_faculties.end(),
        "SELECTIVE_RETRIEVE") != r_conv.proposal.skipped_faculties.end();

    // 2. Deterministic math unit-mismatch resolved natively with 0 LLM calls
    adi::harness::Stimulus math_s;
    math_s.stimulus_id = "st-math";
    math_s.raw_text = "Compute 10 ms + 5 MB";
    const auto r_math = harness.process_stimulus(math_s, adi::harness::ResourceBudget{});
    const bool math_ok = (r_math.cost.llm_calls == 0 && r_math.premise_check.false_premise_detected);

    // 3. Fail-closed AuthorityGate check
    const auto pol_unk = adi::harness::AuthorityGate::evaluate(
        "write_host",
        adi::harness::SideEffectClass::HOST_MUTATION,
        std::string_view("/home/user/.agents/AGENTS.md"),
        adi::BudgetOutcome::UNKNOWN);
    const bool auth_ok = (!pol_unk.allowed);

    const bool all_ok = conv_skipped_ret && math_ok && auth_ok;
    adi::JsonObject res;
    res["conv_skipped_retrieval"] = adi::JsonValue(conv_skipped_ret);
    res["math_unit_mismatch_caught_zero_llm"] = adi::JsonValue(math_ok);
    res["authority_fail_closed"] = adi::JsonValue(auth_ok);
    return emit_envelope("self-test", all_ok, adi::JsonValue(std::move(res)));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        return emit_error("cli", "usage: adi-harness <specialist|reopen|trial|version|self-test|state|policy-check|recall|brain-recall|acp-probe|turn>");
    }
    const std::string_view cmd(argv[1]);

    if (cmd == "version") {
        adi::JsonObject res;
        res["version"] = adi::JsonValue("1.0.0");
        res["cpp_standard"] = adi::JsonValue("C++20");
        res["zero_3p_deps"] = adi::JsonValue(true);
        res["non_pipeline_selective_dispatch"] = adi::JsonValue(true);
        return emit_envelope("version", true, adi::JsonValue(std::move(res)));
    }

    if (cmd == "specialist") {
        auto input = adi::JsonValue::parse(read_stdin_all());
        if (!input) return emit_error(cmd, "malformed specialist window");
        const auto result = adi::assess_specialist(*input);
        return emit_envelope(cmd, result.get_string("status") != "invalid", result);
    }
    if (cmd == "reopen") {
        auto input = adi::JsonValue::parse(read_stdin_all());
        if (!input) return emit_error(cmd, "malformed observations");
        const auto result = adi::harness::reopen(*input);
        return emit_envelope(cmd, result.get_string("status") != "invalid", result);
    }
    if (cmd == "trial") {
        auto input = adi::JsonValue::parse(read_stdin_all());
        if (!input) return emit_error(cmd, "malformed trial");
        const auto result = adi::harness::trial(*input);
        return emit_envelope(cmd, result.get_string("status") != "invalid", result);
    }
    if (cmd == "self-test") {
        return handle_self_test();
    }

    if (cmd == "state") {
        std::string state_file = env_or("AYA_HARNESS_STATE_FILE", "/var/lib/adi/state/harness-state.json");
        for (int i = 2; i + 1 < argc; ++i) {
            if (std::string_view(argv[i]) == "--state-file") state_file = argv[++i];
        }
        std::string err;
        auto loaded = adi::harness::CognitiveState::load_file(state_file, &err);
        if (!loaded) {
            adi::harness::CognitiveState fresh;
            return emit_envelope("state", true, fresh.to_json());
        }
        return emit_envelope("state", true, loaded->to_json());
    }

    if (cmd == "policy-check") {
        std::string action = "unknown";
        std::string side_effect_str = "host_mutation";
        std::string target;
        std::string budget_str = "UNKNOWN";
        for (int i = 2; i + 1 < argc; ++i) {
            std::string_view a(argv[i]);
            if (a == "--action") action = argv[++i];
            else if (a == "--side-effect") side_effect_str = argv[++i];
            else if (a == "--target") target = argv[++i];
            else if (a == "--budget") budget_str = argv[++i];
        }
        const auto se = adi::harness::parse_side_effect_class(side_effect_str).value_or(adi::harness::SideEffectClass::HOST_MUTATION);
        adi::BudgetOutcome bo = adi::BudgetOutcome::UNKNOWN;
        if (budget_str == "ALLOW") bo = adi::BudgetOutcome::ALLOW;
        else if (budget_str == "DENY") bo = adi::BudgetOutcome::DENY;

        const auto dec = adi::harness::AuthorityGate::evaluate(
            action,
            se,
            target.empty() ? std::nullopt : std::optional<std::string_view>(target),
            bo);
        const int rc = emit_envelope("policy-check", true, dec.to_json());
        return dec.allowed ? rc : 2;
    }

    if (cmd == "recall") {
        std::string query;
        std::string corpus = env_or("AYA_HARNESS_CORPUS_DIR", "/var/lib/adi/knowledge/m1-synthetic-corpus");
        std::size_t max_docs = 4;
        for (int i = 2; i + 1 < argc; ++i) {
            std::string_view a(argv[i]);
            if (a == "--query") query = argv[++i];
            else if (a == "--corpus") corpus = argv[++i];
            else if (a == "--max-docs") {
                try {
                    max_docs = static_cast<std::size_t>(std::stoul(argv[++i]));
                } catch (const std::exception&) {
                    return emit_error("recall", "invalid --max-docs");
                }
            }
        }
        if (query.empty()) return emit_error("recall", "missing --query");
        adi::harness::KnowledgeIndex idx;
        std::string err;
        if (!idx.load_directory(corpus, &err)) return emit_error("recall", err);
        const auto proj = idx.select(query, max_docs, 6000, false);
        return emit_envelope("recall", true, proj.to_json());
    }

    if (cmd == "brain-recall") {
        std::string query;
        std::string type;
        std::uint64_t top = 3;
        std::string provider_mode = "guest-ipc";
        std::string broker_script = env_or("AYA_HARNESS_BROKER_SCRIPT", env_or("AYA_BROKER_SCRIPT", ""));
        std::string ipc_root = env_or("AYA_HARNESS_IPC_ROOT", "/var/lib/adi/ipc");
        for (int i = 2; i + 1 < argc; ++i) {
            std::string_view a(argv[i]);
            if (a == "--query") query = argv[++i];
            else if (a == "--type") type = argv[++i];
            else if (a == "--provider") provider_mode = argv[++i];
            else if (a == "--broker-script") broker_script = argv[++i];
            else if (a == "--top") {
                try {
                    top = std::stoull(argv[++i]);
                } catch (const std::exception&) {
                    return emit_error("brain-recall", "invalid --top");
                }
            }
        }
        if (query.empty()) return emit_error("brain-recall", "missing --query");
        if (top < 1) top = 1;
        if (top > 5) top = 5;

        std::unique_ptr<adi::harness::IProviderBackend> provider;
        if (provider_mode == "host-broker") {
            provider = std::make_unique<adi::harness::BrokerCommandProvider>(broker_script);
        } else if (provider_mode == "guest-ipc") {
            provider = std::make_unique<adi::harness::GuestIpcProvider>(ipc_root);
        } else {
            return emit_error("brain-recall", "invalid --provider (expected guest-ipc|host-broker)");
        }

        adi::harness::BrokerRecallRequest req;
        req.query = query;
        req.type = type;
        req.top = top;
        const auto resp = provider->recall_broker(req);
        adi::JsonObject obj;
        obj["ok"] = adi::JsonValue(resp.ok);
        obj["status"] = adi::JsonValue(resp.status);
        obj["source_kind"] = adi::JsonValue(resp.source_kind);
        obj["read_only"] = adi::JsonValue(resp.read_only);
        obj["people_scope_excluded"] = adi::JsonValue(resp.people_scope_excluded);
        obj["error"] = adi::JsonValue(resp.error);
        adi::JsonArray hits_arr;
        for (const auto& h : resp.hits) hits_arr.push_back(h);
        obj["hits"] = adi::JsonValue(std::move(hits_arr));
        return emit_envelope("brain-recall", resp.ok, adi::JsonValue(std::move(obj)));
    }

    if (cmd == "acp-probe") {
        adi::harness::AcpClientConfig cfg;
        cfg.acp_bin = env_or("AYA_HARNESS_ACP_BIN", "agy");
        cfg.cwd = env_or("AYA_HARNESS_ACP_CWD", "/tmp/adi-acp-empty-jail");
        std::string trusted_prompt;
        for (int i = 2; i + 1 < argc; ++i) {
            std::string_view a(argv[i]);
            if (a == "--acp-bin") cfg.acp_bin = argv[++i];
            else if (a == "--cwd") cfg.cwd = argv[++i];
            else if (a == "--trusted-parity-prompt") {
                trusted_prompt = argv[++i];
                cfg.policy = adi::harness::AcpIsolationPolicy::TRUSTED_HOST_PARITY_BENCHMARK;
            }
        }
        adi::harness::AcpStdioProvider acp(cfg);
        const auto probe_res = acp.probe_and_maybe_prompt(trusted_prompt);
        return emit_envelope("acp-probe", probe_res.ok, probe_res.to_json());
    }

    if (cmd == "turn") {
        std::string input_json;
        std::string corpus = env_or("AYA_HARNESS_CORPUS_DIR", "");
        std::string state_file = env_or("AYA_HARNESS_STATE_FILE", "");
        std::string provider_mode = "none";
        std::string broker_script = env_or("AYA_HARNESS_BROKER_SCRIPT", env_or("AYA_BROKER_SCRIPT", ""));
        std::string ipc_root = env_or("AYA_HARNESS_IPC_ROOT", "/var/lib/adi/ipc");
        std::string advisory_broker;
        std::string alloc_mode_str = "intent";
        std::string identity_dir = env_or("AYA_HARNESS_IDENTITY_DIR", "");
        std::string runtime_identity = env_or("AYA_HARNESS_RUNTIME_IDENTITY", "");
        bool no_identity = false;
        std::string acp_bin = env_or("AYA_HARNESS_ACP_BIN", "agy");
        std::string acp_cwd = env_or("AYA_HARNESS_ACP_CWD", "/tmp/adi-acp-empty-jail");
        bool acp_trusted_parity_only = false;
        std::uint64_t max_llm = 1;
        std::uint64_t max_chars = 6000;
        std::uint64_t max_cycles = 2;
        std::uint64_t initial_max_docs = 0;
        for (int i = 2; i < argc; ++i) {
            std::string_view a(argv[i]);
            if (a == "--no-identity") {
                no_identity = true;
            } else if (a == "--acp-trusted-parity-only") {
                acp_trusted_parity_only = true;
            } else if (i + 1 < argc) {
                if (a == "--input") input_json = argv[++i];
                else if (a == "--corpus") corpus = argv[++i];
                else if (a == "--state-file") state_file = argv[++i];
                else if (a == "--provider") provider_mode = argv[++i];
                else if (a == "--broker-script") broker_script = argv[++i];
                else if (a == "--advisory-broker") advisory_broker = argv[++i];
                else if (a == "--alloc-mode") alloc_mode_str = argv[++i];
                else if (a == "--identity-dir") identity_dir = argv[++i];
                else if (a == "--runtime-identity") runtime_identity = argv[++i];
                else if (a == "--acp-bin") acp_bin = argv[++i];
                else if (a == "--acp-cwd") acp_cwd = argv[++i];
                else if (a == "--max-llm-calls") {
                    try {
                        max_llm = std::stoull(argv[++i]);
                    } catch (const std::exception&) {
                        return emit_error("turn", "invalid --max-llm-calls");
                    }
                } else if (a == "--max-context-chars") {
                    try {
                        max_chars = std::stoull(argv[++i]);
                    } catch (const std::exception&) {
                        return emit_error("turn", "invalid --max-context-chars");
                    }
                } else if (a == "--max-cycles") {
                    try {
                        max_cycles = std::stoull(argv[++i]);
                    } catch (const std::exception&) {
                        return emit_error("turn", "invalid --max-cycles");
                    }
                } else if (a == "--initial-max-docs") {
                    try {
                        initial_max_docs = std::stoull(argv[++i]);
                    } catch (const std::exception&) {
                        return emit_error("turn", "invalid --initial-max-docs");
                    }
                }
            }
        }
        if (alloc_mode_str != "lexical" && alloc_mode_str != "intent" &&
            alloc_mode_str != "advisory" && alloc_mode_str != "recurrent") {
            return emit_error("turn", "invalid --alloc-mode");
        }
        if (input_json.empty()) input_json = read_stdin_all();
        std::string err;
        auto parsed = adi::JsonValue::parse(input_json, &err);
        if (!parsed) return emit_error("turn", err);
        auto stim = adi::harness::Stimulus::from_json(*parsed, &err);
        if (!stim) return emit_error("turn", err);

        adi::harness::IdentityProjection identity_proj;
        if (!no_identity) {
            std::error_code ec;
            const bool explicit_id = (!identity_dir.empty() || !runtime_identity.empty());
            const std::string eff_dir = identity_dir.empty() ? "/etc/adi/identity" : identity_dir;
            const std::string eff_manifest = runtime_identity.empty() ? "/etc/adi/runtime-identity.json" : runtime_identity;
            if (explicit_id || (std::filesystem::exists(eff_dir, ec) && std::filesystem::exists(eff_manifest, ec))) {
                std::string id_err;
                auto loaded_id = adi::harness::IdentityProjection::load(eff_dir, eff_manifest, &id_err);
                if (!loaded_id) {
                    return emit_error("turn", "identity_load_failed: " + id_err);
                }
                identity_proj = std::move(*loaded_id);
            }
        }

        adi::harness::CognitiveState state;
        if (!state_file.empty()) {
            std::error_code ec;
            if (std::filesystem::exists(state_file, ec)) {
                std::string load_err;
                auto loaded = adi::harness::CognitiveState::load_file(state_file, &load_err);
                if (!loaded) {
                    return emit_error("turn", "corrupt_or_tampered_state_file: " + load_err);
                }
                state = std::move(*loaded);
            }
        }
        adi::harness::KnowledgeIndex index;
        if (!corpus.empty()) {
            if (!index.load_directory(corpus, &err)) return emit_error("turn", err);
        }

        std::unique_ptr<adi::harness::IProviderBackend> provider;
        if (provider_mode == "guest-ipc") {
            provider = std::make_unique<adi::harness::GuestIpcProvider>(ipc_root);
        } else if (provider_mode == "host-broker") {
            provider = std::make_unique<adi::harness::BrokerCommandProvider>(broker_script);
        } else if (provider_mode == "acp-stdio") {
            adi::harness::AcpClientConfig acp_cfg;
            acp_cfg.acp_bin = acp_bin;
            acp_cfg.cwd = acp_cwd;
            acp_cfg.policy = acp_trusted_parity_only
                ? adi::harness::AcpIsolationPolicy::TRUSTED_HOST_PARITY_BENCHMARK
                : adi::harness::AcpIsolationPolicy::UNTRUSTED_GUEST_BROKER;
            acp_cfg.system_prompt_append = identity_proj.loaded ? identity_proj.prompt_header : "";
            provider = std::make_unique<adi::harness::AcpStdioProvider>(std::move(acp_cfg));
        } else {
            provider = std::make_unique<adi::harness::NullProvider>();
        }

        std::unique_ptr<adi::harness::IProviderBackend> adv_provider;
        if (!advisory_broker.empty()) {
            adv_provider = std::make_unique<adi::harness::BrokerCommandProvider>(advisory_broker);
        }

        adi::harness::CognitiveHarness harness(std::move(state), std::move(index), *provider);
        harness.set_identity(std::move(identity_proj));
        if (adv_provider) {
            harness.set_advisory_provider(adv_provider.get());
        }
        adi::harness::ResourceBudget budget;
        budget.max_llm_calls = max_llm;
        budget.max_context_chars = max_chars;
        budget.alloc_mode = adi::harness::parse_alloc_mode(alloc_mode_str);
        budget.max_cycles = max_cycles;
        budget.initial_max_docs = initial_max_docs;
        const auto turn_res = harness.process_stimulus(*stim, budget);

        if (!state_file.empty()) {
            std::string save_err;
            (void)harness.state().save_file(state_file, &save_err);
        }
        return emit_envelope("turn", turn_res.ok, turn_res.to_json());
    }

    return emit_error(cmd, "unknown subcommand");
}
