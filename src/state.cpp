#include "adi/harness/state.hpp"

#include "adi/sha256.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace adi::harness {

namespace {

std::string utc_now_iso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
    gmtime_r(&t, &tm_utc);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
    return std::string(buf);
}

}  // namespace

JsonValue InterruptedRecord::to_json() const {
    JsonObject obj;
    obj["request_id"] = JsonValue(request_id);
    obj["status"] = JsonValue(status);
    obj["error"] = JsonValue(error);
    obj["auto_replay"] = JsonValue(auto_replay);
    obj["timestamp_utc"] = JsonValue(timestamp_utc);
    return JsonValue(std::move(obj));
}

std::optional<InterruptedRecord> InterruptedRecord::from_json(const JsonValue& val) {
    if (!val.is_object()) return std::nullopt;
    InterruptedRecord r;
    r.request_id = val.get_string("request_id", "");
    r.status = val.get_string("status", "");
    r.error = val.get_string("error", "");
    r.auto_replay = val.get_bool("auto_replay", false);
    r.timestamp_utc = val.get_string("timestamp_utc", "");
    return r;
}

JsonValue TurnSummary::to_json() const {
    JsonObject obj;
    obj["stimulus_id"] = JsonValue(stimulus_id);
    obj["outcome_kind"] = JsonValue(outcome_kind);
    obj["prompt_sha256"] = JsonValue(prompt_sha256);
    obj["timestamp_utc"] = JsonValue(timestamp_utc);
    return JsonValue(std::move(obj));
}

std::optional<TurnSummary> TurnSummary::from_json(const JsonValue& val) {
    if (!val.is_object()) return std::nullopt;
    TurnSummary t;
    t.stimulus_id = val.get_string("stimulus_id", "");
    t.outcome_kind = val.get_string("outcome_kind", "");
    t.prompt_sha256 = val.get_string("prompt_sha256", "");
    t.timestamp_utc = val.get_string("timestamp_utc", "");
    return t;
}

JsonValue Continuation::to_json() const {
    JsonObject obj;
    obj["thread_id"] = JsonValue(thread_id);
    obj["run_generation"] = JsonValue(run_generation.value);
    obj["attempt_generation"] = JsonValue(attempt_generation.value);
    obj["epoch"] = JsonValue(epoch.value);
    obj["conservative_recovery"] = JsonValue(conservative_recovery);
    obj["auto_replay"] = JsonValue(auto_replay);

    JsonArray intr;
    for (const auto& item : interrupted_requests) {
        intr.push_back(item.to_json());
    }
    obj["interrupted_requests"] = JsonValue(std::move(intr));

    JsonArray turns;
    for (const auto& item : completed_turns) {
        turns.push_back(item.to_json());
    }
    obj["completed_turns"] = JsonValue(std::move(turns));
    return JsonValue(std::move(obj));
}

std::optional<Continuation> Continuation::from_json(const JsonValue& val) {
    if (!val.is_object()) return std::nullopt;
    Continuation c;
    c.thread_id = val.get_string("thread_id", "");
    c.run_generation.value = static_cast<std::uint64_t>(std::max<std::int64_t>(1, val.get_int("run_generation", 1)));
    c.attempt_generation.value = static_cast<std::uint64_t>(std::max<std::int64_t>(1, val.get_int("attempt_generation", 1)));
    c.epoch.value = static_cast<std::uint64_t>(std::max<std::int64_t>(1, val.get_int("epoch", 1)));
    c.conservative_recovery = val.get_bool("conservative_recovery", true);
    c.auto_replay = val.get_bool("auto_replay", false);
    if (const auto* intr = val.get("interrupted_requests"); intr && intr->as_array()) {
        for (const auto& el : *intr->as_array()) {
            if (auto r = InterruptedRecord::from_json(el)) c.interrupted_requests.push_back(std::move(*r));
        }
    }
    if (const auto* turns = val.get("completed_turns"); turns && turns->as_array()) {
        for (const auto& el : *turns->as_array()) {
            if (auto t = TurnSummary::from_json(el)) c.completed_turns.push_back(std::move(*t));
        }
    }
    return c;
}

JsonValue IntellectualQuestion::to_json() const {
    JsonObject obj;
    obj["question_id"] = JsonValue(question_id);
    obj["question"] = JsonValue(question);
    obj["hypothesis"] = JsonValue(hypothesis);
    obj["null_hypothesis"] = JsonValue(null_hypothesis);
    JsonArray refs;
    for (const auto& r : evidence_refs) refs.push_back(JsonValue(r));
    obj["evidence_refs"] = JsonValue(std::move(refs));
    obj["status"] = JsonValue(status);
    obj["expected_info_gain"] = expected_info_gain.has_value() ? JsonValue(*expected_info_gain) : JsonValue(nullptr);
    obj["probability_source"] = JsonValue(probability_source);
    obj["resolution_summary"] = JsonValue(resolution_summary);
    JsonArray res_refs;
    for (const auto& r : resolution_evidence_refs) res_refs.push_back(JsonValue(r));
    obj["resolution_evidence_refs"] = JsonValue(std::move(res_refs));
    obj["resolved_utc"] = JsonValue(resolved_utc);
    obj["resolved_by_stimulus_id"] = JsonValue(resolved_by_stimulus_id);
    obj["created_provider"] = JsonValue(created_provider);
    obj["resolved_provider"] = JsonValue(resolved_provider);
    return JsonValue(std::move(obj));
}

std::optional<IntellectualQuestion> IntellectualQuestion::from_json(const JsonValue& val) {
    if (!val.is_object()) return std::nullopt;
    IntellectualQuestion q;
    q.question_id = val.get_string("question_id", "");
    q.question = val.get_string("question", "");
    q.hypothesis = val.get_string("hypothesis", "");
    q.null_hypothesis = val.get_string("null_hypothesis", "");
    if (const auto* refs = val.get("evidence_refs"); refs && refs->as_array()) {
        for (const auto& el : *refs->as_array()) {
            if (const auto* s = el.as_string()) q.evidence_refs.push_back(*s);
        }
    }
    q.status = val.get_string("status", "open");
    if (const auto* eig = val.get("expected_info_gain"); eig && eig->is_number()) {
        q.expected_info_gain = eig->as_double();
    } else {
        q.expected_info_gain = std::nullopt;
    }
    q.probability_source = val.get_string("probability_source", "uncalibrated_heuristic");
    q.resolution_summary = val.get_string("resolution_summary", "");
    if (const auto* rrefs = val.get("resolution_evidence_refs"); rrefs && rrefs->as_array()) {
        for (const auto& el : *rrefs->as_array()) {
            if (const auto* s = el.as_string()) q.resolution_evidence_refs.push_back(*s);
        }
    }
    q.resolved_utc = val.get_string("resolved_utc", "");
    q.resolved_by_stimulus_id = val.get_string("resolved_by_stimulus_id", "");
    q.created_provider = val.get_string("created_provider", "");
    q.resolved_provider = val.get_string("resolved_provider", "");
    return q;
}

std::vector<std::string> DecisionQuestion::lint_warnings() const {
    std::vector<std::string> warnings;
    if (instructions.empty()) {
        warnings.push_back("missing_instructions");
    }
    if (kind == "choice") {
        bool has_none = false;
        for (const auto& opt : options) {
            if (opt == "none_of_these") {
                has_none = true;
                break;
            }
        }
        if (!has_none) {
            warnings.push_back("choice_missing_none_of_these");
        }
    }
    return warnings;
}

JsonValue DecisionQuestion::to_json() const {
    JsonObject obj;
    obj["question_id"] = JsonValue(question_id);
    obj["kind"] = JsonValue(kind);
    obj["prompt"] = JsonValue(prompt);
    JsonArray opts;
    for (const auto& o : options) opts.push_back(JsonValue(o));
    obj["options"] = JsonValue(std::move(opts));
    obj["instructions"] = JsonValue(instructions);
    return JsonValue(std::move(obj));
}

JsonValue DecisionAnswer::to_json() const {
    JsonObject obj;
    obj["question_id"] = JsonValue(question_id);
    obj["status"] = JsonValue(status);
    obj["selected_option"] = JsonValue(selected_option);
    obj["probability"] = JsonValue(probability);
    obj["probability_source"] = JsonValue(probability_source);
    return JsonValue(std::move(obj));
}

const char* to_string(AllocMode mode) noexcept {
    switch (mode) {
        case AllocMode::LEXICAL: return "lexical";
        case AllocMode::INTENT: return "intent";
        case AllocMode::ADVISORY: return "advisory";
        case AllocMode::RECURRENT: return "recurrent";
    }
    return "intent";
}

AllocMode parse_alloc_mode(std::string_view s) noexcept {
    if (s == "lexical") return AllocMode::LEXICAL;
    if (s == "advisory") return AllocMode::ADVISORY;
    if (s == "recurrent") return AllocMode::RECURRENT;
    return AllocMode::INTENT;
}

JsonValue ResourceBudget::to_json() const {
    JsonObject obj;
    obj["max_llm_calls"] = JsonValue(max_llm_calls);
    obj["max_retrieval_docs"] = JsonValue(max_retrieval_docs);
    obj["max_context_chars"] = JsonValue(max_context_chars);
    obj["timeout_ms"] = JsonValue(timeout_ms);
    obj["alloc_mode"] = JsonValue(to_string(alloc_mode));
    obj["max_cycles"] = JsonValue(max_cycles);
    obj["initial_max_docs"] = JsonValue(initial_max_docs);
    return JsonValue(std::move(obj));
}

ResourceBudget ResourceBudget::from_json(const JsonValue& val) {
    ResourceBudget b;
    if (!val.is_object()) return b;
    b.max_llm_calls = static_cast<std::uint64_t>(std::max<std::int64_t>(0, val.get_int("max_llm_calls", 1)));
    b.max_retrieval_docs = static_cast<std::uint64_t>(std::max<std::int64_t>(0, val.get_int("max_retrieval_docs", 4)));
    b.max_context_chars = static_cast<std::uint64_t>(std::max<std::int64_t>(0, val.get_int("max_context_chars", 6000)));
    b.timeout_ms = static_cast<std::uint64_t>(std::max<std::int64_t>(1000, val.get_int("timeout_ms", 60000)));
    b.alloc_mode = parse_alloc_mode(val.get_string("alloc_mode", "intent"));
    b.max_cycles = static_cast<std::uint64_t>(std::max<std::int64_t>(1, val.get_int("max_cycles", 2)));
    b.initial_max_docs = static_cast<std::uint64_t>(std::max<std::int64_t>(0, val.get_int("initial_max_docs", 0)));
    return b;
}

JsonValue CostAccounting::to_json() const {
    JsonObject obj;
    obj["llm_calls"] = JsonValue(llm_calls);
    obj["retrieval_calls"] = JsonValue(retrieval_calls);
    obj["compute_ops"] = JsonValue(compute_ops);
    obj["wall_ms"] = JsonValue(wall_ms);
    obj["prompt_chars"] = JsonValue(prompt_chars);
    obj["completion_chars"] = JsonValue(completion_chars);
    obj["input_tokens"] = JsonValue(input_tokens);
    obj["output_tokens"] = JsonValue(output_tokens);
    obj["cached_read_tokens"] = JsonValue(cached_read_tokens);
    obj["thought_tokens"] = JsonValue(thought_tokens);
    obj["total_tokens"] = JsonValue(total_tokens);
    obj["observed_tool_calls"] = JsonValue(observed_tool_calls);
    return JsonValue(std::move(obj));
}

JsonValue CognitiveState::to_json_body() const {
    JsonObject obj;
    obj["format_version"] = JsonValue(format_version);
    obj["runtime_id"] = JsonValue(runtime_id);
    obj["continuation"] = continuation.to_json();
    JsonArray qs;
    for (const auto& q : open_questions) qs.push_back(q.to_json());
    obj["open_questions"] = JsonValue(std::move(qs));
    obj["updated_utc"] = JsonValue(updated_utc.empty() ? utc_now_iso() : updated_utc);
    return JsonValue(std::move(obj));
}

JsonValue CognitiveState::to_json() const {
    const JsonValue body = to_json_body();
    const std::string digest = Sha256::hash_hex(body.dump(false));
    JsonObject obj = *body.as_object();
    obj["content_sha256"] = JsonValue(digest);
    return JsonValue(std::move(obj));
}

std::optional<CognitiveState> CognitiveState::from_json(const JsonValue& val, std::string* err) {
    if (!val.is_object()) {
        if (err) *err = "CognitiveState must be a JSON object";
        return std::nullopt;
    }
    CognitiveState st;
    st.format_version = val.get_string("format_version", "1.0");
    st.runtime_id = val.get_string("runtime_id", "adi-genesis-internal-aya");
    if (const auto* cont = val.get("continuation")) {
        if (auto parsed_cont = Continuation::from_json(*cont)) {
            st.continuation = std::move(*parsed_cont);
        }
    }
    if (const auto* qs = val.get("open_questions"); qs && qs->as_array()) {
        for (const auto& el : *qs->as_array()) {
            if (auto q = IntellectualQuestion::from_json(el)) st.open_questions.push_back(std::move(*q));
        }
    }
    st.updated_utc = val.get_string("updated_utc", "");
    st.content_sha256 = val.get_string("content_sha256", "");

    if (!st.content_sha256.empty()) {
        const std::string recomputed = Sha256::hash_hex(st.to_json_body().dump(false));
        if (recomputed != st.content_sha256) {
            if (err) *err = "CognitiveState content_sha256 mismatch";
            return std::nullopt;
        }
    }
    return st;
}

std::optional<CognitiveState> CognitiveState::load_file(const std::string& path, std::string* err) {
    std::ifstream ifs(path);
    if (!ifs) {
        if (err) *err = "cannot open state file";
        return std::nullopt;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    auto parsed = JsonValue::parse(oss.str(), err);
    if (!parsed) return std::nullopt;
    return CognitiveState::from_json(*parsed, err);
}

bool CognitiveState::save_file(const std::string& path, std::string* err) const {
    std::error_code ec;
    const std::filesystem::path p(path);
    if (p.has_parent_path()) {
        std::filesystem::create_directories(p.parent_path(), ec);
        if (ec) {
            if (err) *err = "create_directories failed: " + ec.message();
            return false;
        }
    }
    const std::filesystem::path tmp = p.string() + ".tmp";
    {
        std::ofstream ofs(tmp);
        if (!ofs) {
            if (err) *err = "cannot write temp state file";
            return false;
        }
        ofs << to_json().dump(true) << '\n';
        ofs.flush();
        if (!ofs.good()) {
            if (err) *err = "flush failed writing state file";
            return false;
        }
    }
    std::filesystem::rename(tmp, p, ec);
    if (ec) {
        if (err) *err = "rename failed: " + ec.message();
        return false;
    }
    return true;
}

}  // namespace adi::harness
