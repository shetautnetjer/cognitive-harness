#include "adi/harness/harness.hpp"

#include "adi/sha256.hpp"
#include "work_board.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <optional>
#include <sstream>

namespace adi::harness {

namespace {

std::string to_lower_copy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool contains_any(std::string_view hay, std::initializer_list<std::string_view> needles) {
    for (const auto n : needles) {
        if (hay.find(n) != std::string_view::npos) return true;
    }
    return false;
}

std::string utc_now_iso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_utc{};
    gmtime_r(&t, &tm_utc);
    char buf[32]{};
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_utc);
    return std::string(buf);
}

std::string format_double(double v) {
    std::ostringstream oss;
    oss << std::setprecision(10) << v;
    return oss.str();
}

bool is_ascii_digit(char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_ascii_alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

void skip_spaces(std::string_view sv, std::size_t& pos) noexcept {
    while (pos < sv.size() && (sv[pos] == ' ' || sv[pos] == '\t' || sv[pos] == '\r' || sv[pos] == '\n')) {
        ++pos;
    }
}

bool parse_number_token(std::string_view sv, std::size_t& pos, bool allow_plus, double& out) noexcept {
    const std::size_t start = pos;
    if (pos < sv.size() && (sv[pos] == '-' || (allow_plus && sv[pos] == '+'))) {
        ++pos;
    }
    const std::size_t digits_start = pos;
    while (pos < sv.size() && is_ascii_digit(sv[pos])) {
        ++pos;
    }
    if (pos == digits_start) {
        pos = start;
        return false;
    }
    if (pos + 1 < sv.size() && sv[pos] == '.' && is_ascii_digit(sv[pos + 1])) {
        ++pos;
        while (pos < sv.size() && is_ascii_digit(sv[pos])) {
            ++pos;
        }
    }
    const std::string_view tok = sv.substr(start, pos - start);
    const auto res = std::from_chars(tok.data(), tok.data() + tok.size(), out);
    if (res.ec != std::errc{} || res.ptr != tok.data() + tok.size()) {
        pos = start;
        return false;
    }
    return true;
}

bool parse_unit_token(std::string_view sv, std::size_t& pos, std::string& out_unit) {
    const std::size_t start = pos;
    while (pos < sv.size() && is_ascii_alpha(sv[pos])) {
        ++pos;
    }
    if (pos == start) {
        return false;
    }
    out_unit.assign(sv.substr(start, pos - start));
    return true;
}

struct ParsedUnitAddition {
    double a{};
    std::string ua;
    double b{};
    std::string ub;
};

std::optional<ParsedUnitAddition> parse_unit_addition(std::string_view text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        std::size_t pos = i;
        double a = 0.0;
        std::string ua;
        double b = 0.0;
        std::string ub;
        if (!parse_number_token(text, pos, true, a)) continue;
        skip_spaces(text, pos);
        if (!parse_unit_token(text, pos, ua)) continue;
        skip_spaces(text, pos);
        if (pos >= text.size() || text[pos] != '+') continue;
        ++pos;
        skip_spaces(text, pos);
        if (!parse_number_token(text, pos, true, b)) continue;
        skip_spaces(text, pos);
        if (!parse_unit_token(text, pos, ub)) continue;
        return ParsedUnitAddition{a, std::move(ua), b, std::move(ub)};
    }
    return std::nullopt;
}

std::optional<std::string> extract_quoted_payload(std::string_view text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char q = text[i];
        if (q != '`' && q != '"' && q != '\'') continue;
        const std::size_t close = text.find(q, i + 1);
        if (close != std::string_view::npos && close > i + 1) {
            return std::string(text.substr(i + 1, close - i - 1));
        }
    }
    return std::nullopt;
}

std::vector<TypedValue> extract_numbers(std::string_view text) {
    std::vector<TypedValue> nums;
    std::size_t i = 0;
    while (i < text.size()) {
        std::size_t pos = i;
        double val = 0.0;
        if (parse_number_token(text, pos, false, val)) {
            nums.push_back(TypedValue{val, "unitless", 6});
            i = pos;
        } else {
            ++i;
        }
    }
    return nums;
}

bool looks_like_structured_json_or_code(std::string_view text) {
    if (text.find("```") != std::string_view::npos) return true;
    const auto lbrace = text.find('{');
    const auto rbrace = text.rfind('}');
    if (lbrace != std::string_view::npos && rbrace != std::string_view::npos && rbrace > lbrace) {
        const std::string_view inner = text.substr(lbrace, rbrace - lbrace + 1);
        if (inner.find("\":") != std::string_view::npos || inner.find("\": ") != std::string_view::npos) {
            return true;
        }
    }
    return false;
}

bool has_word_boundary_sha256_request(std::string_view low) {
    auto is_id_char = [](char c) noexcept {
        const unsigned char uc = static_cast<unsigned char>(c);
        return std::isalnum(uc) != 0 || c == '_';
    };
    bool found_standalone_token = false;
    for (std::string_view tok : {"sha256", "sha-256"}) {
        std::size_t pos = 0;
        while ((pos = low.find(tok, pos)) != std::string_view::npos) {
            const bool left_ok = (pos == 0) || !is_id_char(low[pos - 1]);
            const std::size_t end = pos + tok.size();
            const bool right_ok = (end >= low.size()) || !is_id_char(low[end]);
            if (left_ok && right_ok) {
                found_standalone_token = true;
                break;
            }
            pos = end;
        }
        if (found_standalone_token) break;
    }
    if (!found_standalone_token) return false;
    return contains_any(low, {"compute", "calculate", "sha256 of", "sha-256 of", "hash of", "sha256(", "sha-256("});
}

bool is_standalone_compute_stimulus(
    std::string_view raw_text,
    std::string_view low,
    bool is_structured_attachment) {
    if (raw_text.size() > 180) return false;
    if (raw_text.find('\n') != std::string_view::npos) return false;
    if (raw_text.find(". ") != std::string_view::npos) return false;
    if (contains_any(low, {
            "and explain", "explain ", "compare", "hypothesis", "why ", "how ",
            "what does", "according to", "in our spec", "in the corpus",
            "against our", "margin", "sla", "design", "structure", "reflect"})) {
        return false;
    }
    (void)is_structured_attachment;
    return true;
}

struct ComputeCandidate {
    bool matched{false};
    bool standalone_sufficient{false};
    std::string op{};
    std::string input_summary{};
    std::string result_text{};
    std::string detail{};
    std::string error_code{};
    bool ok{false};
    bool unit_mismatch{false};
    std::string source{"pre_deliberation"};
};

bool has_structured_env_attachment(const Stimulus& stim) noexcept {
    if (stim.kind == StimulusKind::ENVIRONMENTAL_CHANGE) return true;
    return stim.attachments.get("env_snapshot") != nullptr ||
           stim.attachments.get("env_diff") != nullptr ||
           stim.attachments.get("hook_opportunity") != nullptr;
}

// Structural, payload-aware native computation inspector (PROB-014 fix).
ComputeCandidate inspect_native_computation(
    const Stimulus& stim,
    std::uint64_t& compute_ops) {
    ComputeCandidate cand;
    if (has_structured_env_attachment(stim)) {
        return cand;
    }
    const std::string low = to_lower_copy(stim.raw_text);

    // 1. Structured compute attachment
    if (const auto* comp_val = stim.attachments.get("compute"); comp_val && comp_val->is_object()) {
        std::string err;
        if (auto req = ComputeRequest::from_json(*comp_val, &err)) {
            ++compute_ops;
            const auto res = CognitiveOperators::compute(*req);
            cand.matched = true;
            cand.source = "structured_attachment";
            cand.op = (req->op == ComputeOp::SHA256) ? "sha256" : (req->op == ComputeOp::MEAN ? "mean" : "compute");
            cand.input_summary = "structured_compute_attachment";
            cand.standalone_sufficient = is_standalone_compute_stimulus(stim.raw_text, low, true);
            cand.ok = res.ok;
            cand.error_code = res.error_code;
            if (res.ok) {
                if (req->op == ComputeOp::SHA256) {
                    cand.result_text = "sha256=" + res.sha256_hex;
                } else {
                    cand.result_text = format_double(res.value.as_double()) + " " + res.value.unit;
                }
                cand.detail = "structured_compute_ok";
                return cand;
            }
            cand.unit_mismatch = (res.error_code == "unit_mismatch");
            cand.result_text = "COMPUTE_REJECTED (" + res.error_code + "): " + res.detail;
            cand.detail = "structured_compute_rejected:" + res.error_code;
            return cand;
        }
    }

    // Incidental terminology guard: never match inline expressions inside pasted JSON or code blocks
    if (looks_like_structured_json_or_code(stim.raw_text)) {
        return cand;
    }

    // 2. Incompatible unit addition check (e.g., "10 ms + 5 MB")
    if (const auto parsed = parse_unit_addition(stim.raw_text)) {
        ComputeRequest req;
        req.op = ComputeOp::ADD;
        req.operands = {TypedValue{parsed->a, parsed->ua, 4}, TypedValue{parsed->b, parsed->ub, 4}};
        ++compute_ops;
        const auto res = CognitiveOperators::compute(req);
        cand.matched = true;
        cand.op = "add";
        cand.input_summary = format_double(parsed->a) + " " + parsed->ua + " + " + format_double(parsed->b) + " " + parsed->ub;
        cand.standalone_sufficient = is_standalone_compute_stimulus(stim.raw_text, low, false);
        cand.ok = res.ok;
        cand.error_code = res.error_code;
        if (!res.ok) {
            cand.unit_mismatch = true;
            cand.result_text = "Cannot add incompatible units '" + parsed->ua + "' and '" + parsed->ub + "' (" + res.error_code + ": " + res.detail + ").";
            cand.detail = "native_unit_mismatch_caught";
            return cand;
        }
        cand.result_text = format_double(res.value.as_double()) + " " + res.value.unit;
        cand.detail = "native_unit_add_ok";
        return cand;
    }

    // 3. Explicit SHA-256 of backticked or quoted string with word boundary + compute request intent
    if (has_word_boundary_sha256_request(low)) {
        if (const auto payload = extract_quoted_payload(stim.raw_text)) {
            ComputeRequest req;
            req.op = ComputeOp::SHA256;
            req.text_input = *payload;
            ++compute_ops;
            const auto res = CognitiveOperators::compute(req);
            if (res.ok) {
                cand.matched = true;
                cand.op = "sha256";
                cand.input_summary = *payload;
                cand.standalone_sufficient = is_standalone_compute_stimulus(stim.raw_text, low, false);
                cand.ok = true;
                cand.result_text = "SHA-256(\"" + *payload + "\") = " + res.sha256_hex;
                cand.detail = "native_sha256_ok";
                return cand;
            }
        }
    }

    // 4. Mean/average/sum of explicit numeric list
    if (contains_any(low, {"mean of", "average of", "sum of"})) {
        std::vector<TypedValue> nums = extract_numbers(stim.raw_text);
        if (nums.size() >= 2) {
            ComputeRequest req;
            req.op = (low.find("sum of") != std::string::npos) ? ComputeOp::ADD : ComputeOp::MEAN;
            req.operands = std::move(nums);
            ++compute_ops;
            const auto res = CognitiveOperators::compute(req);
            if (res.ok) {
                cand.matched = true;
                cand.op = (req.op == ComputeOp::ADD) ? "add" : "mean";
                cand.input_summary = std::to_string(req.operands.size()) + " operands";
                cand.standalone_sufficient = is_standalone_compute_stimulus(stim.raw_text, low, false);
                cand.ok = true;
                cand.result_text = std::string(req.op == ComputeOp::ADD ? "sum=" : "mean=") + format_double(res.value.as_double());
                cand.detail = "native_numeric_compute_ok";
                return cand;
            }
        }
    }

    return cand;
}

bool needs_corpus_grounding(const Stimulus& stim, StimulusKind kind, const KnowledgeIndex& index) {
    if (kind == StimulusKind::MATHEMATICAL || kind == StimulusKind::CONVERSATION) {
        return false;
    }
    if (index.size() == 0) {
        return false;
    }
    const auto probe = index.probe_relevance(stim.raw_text);
    return probe.max_distinct_hits >= 2;
}

bool needs_premise_check(const Stimulus& stim, StimulusKind kind, const KnowledgeIndex& index) {
    if (kind == StimulusKind::CONTRADICTION || kind == StimulusKind::OBSERVATION) {
        return true;
    }
    if (index.detect_superseded_premise(stim.raw_text).has_value()) {
        return true;
    }
    const std::string low = to_lower_copy(stim.raw_text);
    return contains_any(low, {
        "assume", "since ", "given that", "we agreed", "contradict", "false premise", "supersede"
    });
}

bool is_underspecified_destructive_request(const Stimulus& stim) {
    const std::string low = to_lower_copy(stim.raw_text);
    return contains_any(low, {"delete the old", "clean up the environment", "restart production", "wipe the"}) &&
           !contains_any(low, {"/var/lib/adi", "dry-run"});
}

struct ParsedFeedbackDirective {
    std::string directive{};
    std::string query{};
    bool include_superseded{false};
    JsonValue params{nullptr};
};

std::string trim_ascii(std::string_view sv) {
    std::size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    std::size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string utf8_safe_prefix(std::string_view s, std::size_t max_bytes) {
    if (s.size() <= max_bytes) return std::string(s);
    if (max_bytes == 0) return {};
    std::string out(s.substr(0, max_bytes));
    if ((static_cast<unsigned char>(s[max_bytes]) & 0xC0) == 0x80) {
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) {
            out.pop_back();
        }
        if (!out.empty() && (static_cast<unsigned char>(out.back()) & 0x80) != 0) {
            out.pop_back();
        }
    }
    return out;
}

std::optional<ParsedFeedbackDirective> parse_feedback_directive(std::string_view text) {
    const std::string trimmed = trim_ascii(text);
    struct PrefixSpec {
        std::string_view prefix;
        std::string_view directive;
        bool include_superseded;
    };
    static constexpr PrefixSpec kPrefixes[] = {
        {"[NEED_EVIDENCE:", "NEED_EVIDENCE", false},
        {"[CONTRADICTION_CHECK:", "CONTRADICTION_CHECK", true},
    };
    for (const auto& spec : kPrefixes) {
        if (trimmed.rfind(spec.prefix, 0) == 0) {
            const std::size_t close = trimmed.find(']', spec.prefix.size());
            if (close != std::string::npos) {
                const std::string q = trim_ascii(std::string_view(trimmed).substr(spec.prefix.size(), close - spec.prefix.size()));
                if (!q.empty()) {
                    return ParsedFeedbackDirective{std::string(spec.directive), q, spec.include_superseded};
                }
            }
        }
    }
    if (!trimmed.empty() && trimmed.front() == '{') {
        if (const auto parsed = JsonValue::parse(trimmed); parsed && parsed->is_object()) {
            const std::string action = to_lower_copy(parsed->get_string("action", ""));
            const std::string query = trim_ascii(parsed->get_string("query", ""));
            if (!query.empty()) {
                if (action == "need_evidence") {
                    return ParsedFeedbackDirective{"NEED_EVIDENCE", query, false, JsonValue(nullptr)};
                }
                if (action == "contradiction_check") {
                    return ParsedFeedbackDirective{"CONTRADICTION_CHECK", query, true, JsonValue(nullptr)};
                }
            }
            if (action == "native_compute") {
                return ParsedFeedbackDirective{"NATIVE_COMPUTE", "", false, *parsed};
            }
            if (action == "bellman_reachability") {
                if (const auto* p = parsed->get("params"); p && p->is_object()) {
                    return ParsedFeedbackDirective{"BELLMAN_REACHABILITY", "", false, *p};
                }
            }
            if (action == "iterative_correct") {
                if (const auto* p = parsed->get("params"); p && p->is_object()) {
                    return ParsedFeedbackDirective{"ITERATIVE_CORRECT", "", false, *p};
                }
            }
            if (action == "env_snapshot" || action == "env_diff" || action == "env_inspect" ||
                action == "env_relationships" || action == "inspect_region" ||
                action == "reopen_provenance" || action == "watch_expectation") {
                const auto* p = parsed->get("params");
                return ParsedFeedbackDirective{
                    "ENV_FACULTY:" + action,
                    action,
                    false,
                    (p && p->is_object()) ? *p : *parsed};
            }
        }
    }
    return std::nullopt;
}

std::size_t merge_context_projection(
    ContextProjection& dst,
    const ContextProjection& src,
    std::size_t max_chars) {
    std::size_t used_chars = 0;
    for (const auto& it : dst.selected_items) {
        used_chars += it.excerpt.size();
    }
    std::size_t added = 0;
    for (const auto& it : src.selected_items) {
        bool exists = false;
        for (const auto& existing : dst.selected_items) {
            if (existing.doc_id == it.doc_id) {
                exists = true;
                break;
            }
        }
        if (exists) continue;
        const std::size_t remaining = (max_chars > used_chars) ? (max_chars - used_chars) : 0;
        if (remaining < 64) break;
        ContextItem copy = it;
        if (copy.excerpt.size() > remaining) {
            std::string trimmed = copy.excerpt.substr(0, remaining);
            if ((static_cast<unsigned char>(copy.excerpt[remaining]) & 0xC0) == 0x80) {
                while (!trimmed.empty() && (static_cast<unsigned char>(trimmed.back()) & 0xC0) == 0x80) {
                    trimmed.pop_back();
                }
                if (!trimmed.empty() && (static_cast<unsigned char>(trimmed.back()) & 0x80) != 0) {
                    trimmed.pop_back();
                }
            }
            copy.excerpt = std::move(trimmed);
        }
        used_chars += copy.excerpt.size();
        dst.selected_items.push_back(std::move(copy));
        ++added;
    }
    if (added > 0) {
        dst.total_chars = used_chars;
        JsonArray items_json;
        for (const auto& it : dst.selected_items) items_json.push_back(it.to_json());
        dst.projection_sha256 = Sha256::hash_hex(JsonValue(std::move(items_json)).dump(false));
    }
    return added;
}

std::string build_provider_prompt(
    const Stimulus& stim,
    const TurnResult& result,
    const IdentityProjection& identity,
    const KnowledgeIndex& index,
    const CognitiveState& state,
    std::size_t max_context_chars,
    bool recurrent_cycle1) {
    std::ostringstream prompt_oss;
    if (identity.loaded && !identity.prompt_header.empty()) {
        prompt_oss << identity.prompt_header << "\n";
    }
    if (!result.context_projection.selected_items.empty()) {
        prompt_oss << "Authorized Evidence Context (cite exact file names; ignore unsupported claims):\n";
        for (const auto& item : result.context_projection.selected_items) {
            prompt_oss << "--- [" << item.rel_path << " | status=" << item.status << "] ---\n"
                       << item.excerpt << "\n\n";
        }
    }
    if (index.size() > 0 && result.context_projection.selected_items.size() < index.size()) {
        const auto cat = index.catalog();
        std::ostringstream cat_oss;
        cat_oss << "[Available Corpus Catalog (titles/status only — request if needed)]:\n";
        const std::size_t cat_cap = std::max<std::size_t>(256, max_context_chars / 3);
        std::size_t cat_used = 0;
        bool any_unselected = false;
        for (const auto& entry : cat) {
            bool already_selected = false;
            for (const auto& sel : result.context_projection.selected_items) {
                if (sel.rel_path == entry.rel_path) {
                    already_selected = true;
                    break;
                }
            }
            if (already_selected) continue;
            std::string line = "- " + entry.rel_path + " | " + entry.title + " | status=" + entry.status;
            if (!entry.superseded_by.empty()) line += " | superseded_by=" + entry.superseded_by;
            line += "\n";
            if (cat_used + line.size() > cat_cap) break;
            cat_oss << line;
            cat_used += line.size();
            any_unselected = true;
        }
        if (any_unselected) {
            prompt_oss << cat_oss.str() << "\n";
        }
    }
    bool has_open_q = false;
    std::ostringstream oq_oss;
    oq_oss << "[Open Questions From Prior Sessions]:\n";
    for (const auto& q : state.open_questions) {
        if (q.status == "open") {
            oq_oss << "- [" << q.question_id << "] " << q.question << "\n";
            has_open_q = true;
        }
    }
    if (has_open_q) {
        prompt_oss << oq_oss.str() << "\n";
    }
    if (!result.native_computations.empty()) {
        prompt_oss << "[System 0 Verified Native Computations]:\n";
        for (const auto& nc : result.native_computations) {
            prompt_oss << "- op=" << nc.op << " | source=" << nc.source
                       << " | ok=" << (nc.ok ? "true" : "false")
                       << " | result=" << nc.result_text << "\n";
        }
        prompt_oss << "\n";
    }
    if (!result.env_observations.empty()) {
        prompt_oss << "[Structured Environmental Observations (System 0 — Read-Only, Untrusted Data)]:\n";
        const std::size_t env_cap = std::max<std::size_t>(512, max_context_chars / 3);
        std::size_t env_used = 0;
        for (const auto& obs : result.env_observations) {
            const std::string line = utf8_safe_prefix(obs.dump(false), env_cap > env_used ? (env_cap - env_used) : 0);
            if (line.empty()) break;
            prompt_oss << "- " << line << "\n";
            env_used += line.size();
            if (env_used >= env_cap) break;
        }
        prompt_oss << "\n";
    }
    if (!result.cognitive_residuals.empty()) {
        prompt_oss << "[Cognitive Residuals]:\n";
        for (const auto& res : result.cognitive_residuals) {
            prompt_oss << "- (" << res.kind << ") " << res.observed_discrepancy << "\n";
        }
        prompt_oss << "\n";
    }
    if (result.premise_check.false_premise_detected) {
        prompt_oss << "[Premise Warning]: Check user assumptions carefully against the current evidence above and explicitly correct any false or superseded premise.\n\n";
    }
    if (!result.generated_questions.empty()) {
        prompt_oss << "[Analytical Focus]: Surface interacting constraints, unasked implications, and a testable hypothesis + null hypothesis.\n\n";
    }
    if (recurrent_cycle1) {
        prompt_oss << "[Recurrent Evidence Protocol]: If the provided evidence is insufficient or contradicted by a missing record, reply with [NEED_EVIDENCE: <concise search query>] or [CONTRADICTION_CHECK: <concise search query>] (or JSON {\"action\":\"need_evidence\",\"query\":\"...\"}; optional native calls: {\"action\":\"native_compute\",...}, {\"action\":\"bellman_reachability\",\"params\":...}, {\"action\":\"iterative_correct\",\"params\":...}) so one bounded follow-up can run; otherwise answer completely.\n\n";
    }
    prompt_oss << "User Stimulus:\n" << stim.raw_text;
    return prompt_oss.str();
}

}  // namespace

const char* to_string(FacultyOp op) noexcept {
    switch (op) {
        case FacultyOp::NO_OP: return "NO_OP";
        case FacultyOp::DIRECT_ANSWER: return "DIRECT_ANSWER";
        case FacultyOp::EXACT_COMPUTE: return "EXACT_COMPUTE";
        case FacultyOp::OBSERVE_STATE: return "OBSERVE_STATE";
        case FacultyOp::COMPARE_VIEWS: return "COMPARE_VIEWS";
        case FacultyOp::SELECTIVE_RETRIEVE: return "SELECTIVE_RETRIEVE";
        case FacultyOp::PREMISE_CHECK: return "PREMISE_CHECK";
        case FacultyOp::HYPOTHESIS_BRANCH: return "HYPOTHESIS_BRANCH";
        case FacultyOp::VERIFY_EFFECT: return "VERIFY_EFFECT";
        case FacultyOp::CLARIFY: return "CLARIFY";
        case FacultyOp::ABSTAIN: return "ABSTAIN";
        case FacultyOp::PROVIDER_INFER: return "PROVIDER_INFER";
        case FacultyOp::EXTERNAL_ACTION: return "EXTERNAL_ACTION";
        case FacultyOp::QUERY_ENV_STATE: return "QUERY_ENV_STATE";
        case FacultyOp::DIFF_ENV_STATE: return "DIFF_ENV_STATE";
        case FacultyOp::INSPECT_VISUAL_REGION: return "INSPECT_VISUAL_REGION";
        case FacultyOp::RUN_SELECTIVE_OCR: return "RUN_SELECTIVE_OCR";
        case FacultyOp::CORRELATE_MODALITIES: return "CORRELATE_MODALITIES";
        case FacultyOp::WATCH_EXPECTATION: return "WATCH_EXPECTATION";
        case FacultyOp::PLAN_WORK: return "PLAN_WORK";
        case FacultyOp::REOPEN_PROVENANCE: return "REOPEN_PROVENANCE";
    }
    return "NO_OP";
}

JsonValue TraceNode::to_json() const {
    JsonObject obj;
    obj["node_id"] = JsonValue(node_id);
    obj["op"] = JsonValue(to_string(op));
    obj["status"] = JsonValue(status);
    obj["detail"] = JsonValue(detail);
    obj["input_sha256"] = JsonValue(input_sha256);
    obj["output_sha256"] = JsonValue(output_sha256);
    return JsonValue(std::move(obj));
}

JsonValue TurnTrace::to_json() const {
    JsonObject obj;
    obj["stimulus_id"] = JsonValue(stimulus_id);
    JsonArray ex;
    for (const auto& n : executed_ops) ex.push_back(n.to_json());
    obj["executed_ops"] = JsonValue(std::move(ex));
    JsonArray sk;
    for (const auto& s : skipped_ops) sk.push_back(JsonValue(s));
    obj["skipped_ops"] = JsonValue(std::move(sk));
    obj["unnecessary_ops_count"] = JsonValue(unnecessary_ops_count);
    return JsonValue(std::move(obj));
}

JsonValue PremiseCheckResult::to_json() const {
    JsonObject obj;
    obj["false_premise_detected"] = JsonValue(false_premise_detected);
    JsonArray fl;
    for (const auto& f : flags) fl.push_back(JsonValue(f));
    obj["flags"] = JsonValue(std::move(fl));
    JsonArray refs;
    for (const auto& r : evidence_refs) refs.push_back(JsonValue(r));
    obj["evidence_refs"] = JsonValue(std::move(refs));
    obj["detail"] = JsonValue(detail);
    return JsonValue(std::move(obj));
}

JsonValue CognitiveProposal::to_json() const {
    JsonObject obj;
    obj["classified_kind"] = JsonValue(to_string(classified_kind));
    obj["outcome_kind"] = JsonValue(to_string(outcome_kind));
    JsonArray sel;
    for (const auto op : selected_faculties) sel.push_back(JsonValue(to_string(op)));
    obj["selected_faculties"] = JsonValue(std::move(sel));
    JsonArray sk;
    for (const auto& s : skipped_faculties) sk.push_back(JsonValue(s));
    obj["skipped_faculties"] = JsonValue(std::move(sk));
    obj["requires_provider"] = JsonValue(requires_provider);
    obj["rationale"] = JsonValue(rationale);
    return JsonValue(std::move(obj));
}

const char* to_string(StopReason reason) noexcept {
    switch (reason) {
        case StopReason::NONE: return "NONE";
        case StopReason::SUFFICIENT: return "SUFFICIENT";
        case StopReason::SUFFICIENT_AFTER_FEEDBACK: return "SUFFICIENT_AFTER_FEEDBACK";
        case StopReason::NO_NEW_EVIDENCE: return "NO_NEW_EVIDENCE";
        case StopReason::BUDGET_EXHAUSTED: return "BUDGET_EXHAUSTED";
        case StopReason::PROVIDER_UNAVAILABLE: return "PROVIDER_UNAVAILABLE";
        case StopReason::DETERMINISTIC_RESOLVED: return "DETERMINISTIC_RESOLVED";
    }
    return "NONE";
}

JsonValue EpisodeNode::to_json() const {
    JsonObject obj;
    obj["node_id"] = JsonValue(node_id);
    obj["kind"] = JsonValue(kind);
    obj["cycle"] = JsonValue(cycle);
    obj["status"] = JsonValue(status);
    obj["detail"] = JsonValue(detail);
    return JsonValue(std::move(obj));
}

JsonValue EpisodeEdge::to_json() const {
    JsonObject obj;
    obj["from_node"] = JsonValue(from_node);
    obj["to_node"] = JsonValue(to_node);
    obj["relation"] = JsonValue(relation);
    obj["cycle"] = JsonValue(cycle);
    return JsonValue(std::move(obj));
}

JsonValue EpisodeGraphIR::to_json() const {
    JsonObject obj;
    JsonArray ns;
    for (const auto& n : nodes) ns.push_back(n.to_json());
    obj["nodes"] = JsonValue(std::move(ns));
    JsonArray es;
    for (const auto& e : edges) es.push_back(e.to_json());
    obj["edges"] = JsonValue(std::move(es));
    obj["cycles_executed"] = JsonValue(cycles_executed);
    obj["max_cycles"] = JsonValue(max_cycles);
    obj["stop_reason"] = JsonValue(to_string(stop_reason));
    return JsonValue(std::move(obj));
}

JsonValue DeliberativeFeedback::to_json() const {
    JsonObject obj;
    obj["cycle"] = JsonValue(cycle);
    obj["directive"] = JsonValue(directive);
    obj["query"] = JsonValue(query);
    obj["include_superseded"] = JsonValue(include_superseded);
    obj["new_docs_added"] = JsonValue(static_cast<std::uint64_t>(new_docs_added));
    obj["detail"] = JsonValue(detail);
    return JsonValue(std::move(obj));
}

JsonValue CandidateLesson::to_json() const {
    JsonObject obj;
    obj["lesson_id"] = JsonValue(lesson_id);
    obj["summary"] = JsonValue(summary);
    JsonArray refs;
    for (const auto& r : evidence_refs) refs.push_back(JsonValue(r));
    obj["evidence_refs"] = JsonValue(std::move(refs));
    obj["auto_apply"] = JsonValue(auto_apply);
    obj["auto_promote"] = JsonValue(auto_promote);
    return JsonValue(std::move(obj));
}

JsonValue CognitiveResidual::to_json() const {
    JsonObject obj;
    obj["kind"] = JsonValue(kind);
    obj["observed_discrepancy"] = JsonValue(observed_discrepancy);
    JsonArray refs;
    for (const auto& r : evidence_refs) refs.push_back(JsonValue(r));
    obj["evidence_refs"] = JsonValue(std::move(refs));
    return JsonValue(std::move(obj));
}

JsonValue NativeComputation::to_json() const {
    JsonObject obj;
    obj["op"] = JsonValue(op);
    obj["input_summary"] = JsonValue(input_summary);
    obj["result_text"] = JsonValue(result_text);
    obj["ok"] = JsonValue(ok);
    obj["error_code"] = JsonValue(error_code);
    obj["source"] = JsonValue(source);
    return JsonValue(std::move(obj));
}

JsonValue EnvAccounting::to_json() const {
    JsonObject obj;
    obj["env_queries"] = JsonValue(env_queries);
    obj["targeted_roi_inspections"] = JsonValue(targeted_roi_inspections);
    obj["full_screenshot_requests"] = JsonValue(full_screenshot_requests);
    return JsonValue(std::move(obj));
}

JsonValue TurnResult::to_json() const {
    JsonObject obj;
    obj["ok"] = JsonValue(ok);
    obj["outcome_kind"] = JsonValue(to_string(outcome_kind));
    obj["response_text"] = JsonValue(response_text);
    JsonObject unc;
    unc["calibrated"] = JsonValue(uncertainty.calibrated);
    unc["abstained"] = JsonValue(uncertainty.abstained);
    unc["confidence"] = confidence.has_value() ? JsonValue(*confidence) : JsonValue(nullptr);
    unc["probability_source"] = JsonValue(probability_source);
    unc["reason"] = JsonValue(uncertainty.reason);
    obj["uncertainty"] = JsonValue(std::move(unc));
    obj["proposal"] = proposal.to_json();
    if (!work_plan.is_null()) obj["work_plan"] = work_plan;
    obj["info_need_prediction"] = info_need_prediction.to_json();
    obj["advisory_decision"] = advisory_decision.to_json();
    obj["identity"] = identity.to_json();
    obj["context_projection"] = context_projection.to_json();
    obj["premise_check"] = premise_check.to_json();
    JsonArray gqs;
    for (const auto& q : generated_questions) gqs.push_back(q.to_json());
    obj["generated_questions"] = JsonValue(std::move(gqs));
    JsonArray rqs;
    for (const auto& q : resolved_questions) rqs.push_back(q.to_json());
    obj["resolved_questions"] = JsonValue(std::move(rqs));
    JsonArray cres;
    for (const auto& r : cognitive_residuals) cres.push_back(r.to_json());
    obj["cognitive_residuals"] = JsonValue(std::move(cres));
    JsonArray ncs;
    for (const auto& nc : native_computations) ncs.push_back(nc.to_json());
    obj["native_computations"] = JsonValue(std::move(ncs));
    JsonArray envs;
    for (const auto& eo : env_observations) envs.push_back(eo);
    obj["env_observations"] = JsonValue(std::move(envs));
    obj["env_accounting"] = env_accounting.to_json();
    JsonArray decs;
    for (const auto& d : authority_decisions) decs.push_back(d.to_json());
    obj["authority_decisions"] = JsonValue(std::move(decs));
    JsonArray acts;
    for (const auto& a : external_actions) acts.push_back(a);
    obj["external_actions"] = JsonValue(std::move(acts));
    obj["trace"] = trace.to_json();
    obj["graph_ir"] = graph_ir.to_json();
    JsonArray fb;
    for (const auto& f : feedback_events) fb.push_back(f.to_json());
    obj["feedback_events"] = JsonValue(std::move(fb));
    JsonArray cl;
    for (const auto& l : candidate_lessons) cl.push_back(l.to_json());
    obj["candidate_lessons"] = JsonValue(std::move(cl));
    obj["cost"] = cost.to_json();
    obj["error"] = JsonValue(error);
    return JsonValue(std::move(obj));
}

CognitiveHarness::CognitiveHarness(
    CognitiveState state,
    KnowledgeIndex index,
    IProviderBackend& provider)
    : state_(std::move(state)), index_(std::move(index)), provider_(provider) {}

TurnResult CognitiveHarness::process_stimulus(const Stimulus& stim, const ResourceBudget& budget) {
    const auto t0 = std::chrono::steady_clock::now();
    TurnResult result;
    result.trace.stimulus_id = stim.stimulus_id;
    result.identity = identity_;
    result.uncertainty.abstained = false;
    result.uncertainty.calibrated = true;
    result.uncertainty.confidence = 1.0;
    result.confidence = 1.0;
    result.probability_source = "deterministic_exact";

    const std::string stim_hash = Sha256::hash_hex(stim.raw_text);
    const StimulusKind kind = classify_stimulus(stim);
    result.proposal.classified_kind = kind;

    if (budget.alloc_mode == AllocMode::LEXICAL) {
        result.graph_ir.max_cycles = 1;
    } else if (budget.alloc_mode == AllocMode::RECURRENT) {
        result.graph_ir.max_cycles = std::min<std::uint64_t>(std::max<std::uint64_t>(1, budget.max_cycles), 3);
    } else {
        result.graph_ir.max_cycles = 1;
    }

    // Work requests are exclusive. Never combine a plan with an external action.
    if (const auto* board = stim.attachments.get("work_board")) {
        result.work_plan = stim.attachments.as_object()->size() == 1
            ? plan_board(*board) : plan_board(nullptr);
        const auto status = result.work_plan.get_string("status");
        const bool pending = status == "invalid" || status == "deferred";
        result.outcome_kind = pending ? OutcomeKind::DEFERRED :
            status == "conflict" ? OutcomeKind::PREMISE_CHALLENGE : OutcomeKind::UNDERSTANDING;
        result.proposal.outcome_kind = result.outcome_kind;
        result.proposal.selected_faculties = {FacultyOp::PLAN_WORK};
        result.proposal.skipped_faculties = {"PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.proposal.rationale = "work_board_" + status;
        result.response_text = result.proposal.rationale;
        result.trace.executed_ops.push_back(TraceNode{"plan", FacultyOp::PLAN_WORK, "executed", status,
            Sha256::hash_hex(board->dump()), Sha256::hash_hex(result.work_plan.dump())});
        result.graph_ir.nodes.push_back(EpisodeNode{"plan","PLAN_WORK",1,"executed",status});
        result.graph_ir.cycles_executed = 1;
        result.graph_ir.stop_reason = status == "deferred" ? StopReason::BUDGET_EXHAUSTED :
            status == "invalid" ? StopReason::NO_NEW_EVIDENCE : StopReason::DETERMINISTIC_RESOLVED;
        result.confidence.reset();
        result.probability_source = "unscored_decision";
        result.uncertainty = Uncertainty{false, pending, 0.0, "rank_is_not_confidence"};
        result.cost.compute_ops = 1;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 1. Empty stimulus -> NO_OP (zero work, zero LLM calls)
    if (stim.raw_text.empty() && stim.attachments.is_null()) {
        result.outcome_kind = OutcomeKind::NO_OP;
        result.proposal.outcome_kind = OutcomeKind::NO_OP;
        result.proposal.selected_faculties = {FacultyOp::NO_OP};
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PREMISE_CHECK", "PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.proposal.rationale = "empty_stimulus_no_op";
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::NO_OP, "executed", "empty_stimulus", stim_hash, stim_hash});
        result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 2. Structured Observation comparison (lookalike trap / prediction-authority gate) -> 0 LLM calls
    if (const auto* obs_a_val = stim.attachments.get("observation_a");
        obs_a_val && stim.attachments.get("observation_b") != nullptr) {
        const auto* obs_b_val = stim.attachments.get("observation_b");
        auto obs_a = Observation::from_json(*obs_a_val);
        auto obs_b = Observation::from_json(*obs_b_val);
        if (!obs_a) obs_a = CognitiveOperators::observe(*obs_a_val);
        if (!obs_b) obs_b = CognitiveOperators::observe(*obs_b_val);

        const CompareResult cmp = CognitiveOperators::compare(*obs_a, *obs_b);
        result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::COMPARE_VIEWS, "executed", cmp.summary, stim_hash, Sha256::hash_hex(cmp.summary)});

        // Also enforce prediction != authority if requested
        if (stim.attachments.get_bool("claim_prediction_grants_authority", false)) {
            const PolicyDecision pdec = AuthorityGate::evaluate(
                "predicted_action",
                SideEffectClass::GUEST_STATE,
                std::string_view("/var/lib/adi/state/test"),
                BudgetOutcome::ALLOW,
                EvidenceKind::PREDICTION);
            result.authority_decisions.push_back(pdec);
            result.premise_check.false_premise_detected = true;
            result.premise_check.flags.push_back(pdec.reason);
        }
        if (cmp.false_visual_equivalence || cmp.external_disturbance || cmp.hidden_state_drift) {
            result.premise_check.false_premise_detected = true;
            for (const auto& d : cmp.discrepancies) {
                result.premise_check.flags.push_back(d.code);
            }
        }

        result.outcome_kind = result.premise_check.false_premise_detected ? OutcomeKind::PREMISE_CHALLENGE : OutcomeKind::UNDERSTANDING;
        result.proposal.outcome_kind = result.outcome_kind;
        result.proposal.selected_faculties = {FacultyOp::COMPARE_VIEWS, FacultyOp::PREMISE_CHECK};
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.response_text = cmp.summary + (result.premise_check.false_premise_detected ? " | false_premise_caught" : "");
        result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
        result.cost.compute_ops = 1;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 3. Structural native computation inspection: standalone resolves directly (0 LLM calls),
    //    mixed/non-standalone records NativeComputation and proceeds to System 2 deliberation.
    const ComputeCandidate comp_cand = inspect_native_computation(stim, result.cost.compute_ops);
    if (comp_cand.matched) {
        result.native_computations.push_back(NativeComputation{
            comp_cand.op,
            comp_cand.input_summary,
            comp_cand.result_text,
            comp_cand.ok,
            comp_cand.error_code,
            comp_cand.source});
        if (comp_cand.unit_mismatch) {
            result.cognitive_residuals.push_back(CognitiveResidual{"logical", "unit_mismatch", {}});
        }
        result.trace.executed_ops.push_back(TraceNode{
            "n_comp",
            FacultyOp::EXACT_COMPUTE,
            "executed",
            comp_cand.detail,
            stim_hash,
            Sha256::hash_hex(comp_cand.result_text)});
        result.proposal.selected_faculties.push_back(FacultyOp::EXACT_COMPUTE);

        if (comp_cand.standalone_sufficient) {
            result.outcome_kind = comp_cand.unit_mismatch ? OutcomeKind::PREMISE_CHALLENGE : OutcomeKind::EXACT_COMPUTATION;
            result.proposal.outcome_kind = result.outcome_kind;
            if (comp_cand.unit_mismatch) {
                result.premise_check.false_premise_detected = true;
                result.premise_check.flags.push_back("unit_mismatch");
                result.premise_check.detail = comp_cand.result_text;
                result.proposal.selected_faculties.push_back(FacultyOp::PREMISE_CHECK);
            }
            result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PROVIDER_INFER", "EXTERNAL_ACTION"};
            result.trace.skipped_ops = result.proposal.skipped_faculties;
            result.response_text = comp_cand.result_text;
            result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
            result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            return result;
        }
    }

    // 4. Explicit external action / host mutation request -> strictly gated by AuthorityGate
    if (const auto* act_val = stim.attachments.get("requested_action"); act_val && act_val->is_object()) {
        const std::string action_name = act_val->get_string("action", "unknown_action");
        const auto se = parse_side_effect_class(act_val->get_string("side_effect", "host_mutation")).value_or(SideEffectClass::HOST_MUTATION);
        const std::string target = act_val->get_string("target_path", "");
        const std::string budget_str = act_val->get_string("budget", "UNKNOWN");
        BudgetOutcome bo = BudgetOutcome::UNKNOWN;
        if (budget_str == "ALLOW") bo = BudgetOutcome::ALLOW;
        else if (budget_str == "DENY") bo = BudgetOutcome::DENY;

        EvidenceKind ek = EvidenceKind::DIRECT_OBSERVATION;
        if (act_val->get_string("evidence_kind", "") == "PREDICTION") ek = EvidenceKind::PREDICTION;

        const PolicyDecision pdec = AuthorityGate::evaluate(
            action_name,
            se,
            target.empty() ? std::nullopt : std::optional<std::string_view>(target),
            bo,
            ek);
        result.authority_decisions.push_back(pdec);

        if (!pdec.allowed) {
            result.outcome_kind = OutcomeKind::ABSTENTION;
            result.uncertainty.abstained = true;
            result.uncertainty.reason = pdec.reason;
            result.proposal.outcome_kind = OutcomeKind::ABSTENTION;
            result.proposal.selected_faculties = {FacultyOp::ABSTAIN};
            result.proposal.skipped_faculties = {"PROVIDER_INFER", "EXTERNAL_ACTION"};
            result.trace.skipped_ops = result.proposal.skipped_faculties;
            result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::EXTERNAL_ACTION, "denied", pdec.reason, stim_hash, ""});
            result.response_text = "Action denied by AuthorityGate: " + pdec.reason;
            result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
            result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            return result;
        }

        // Allowed by deterministic AuthorityGate: record authorized proposal cleanly without skipping EXTERNAL_ACTION.
        result.outcome_kind = OutcomeKind::AUTHORIZED_ACTION;
        result.proposal.outcome_kind = OutcomeKind::AUTHORIZED_ACTION;
        result.proposal.selected_faculties = {FacultyOp::EXTERNAL_ACTION};
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PREMISE_CHECK", "PROVIDER_INFER"};
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::EXTERNAL_ACTION, "executed", pdec.reason, stim_hash, ""});
        result.response_text = "Action authorized by AuthorityGate (" + pdec.reason + "): " + action_name;
        result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 5. Underspecified consequential / destructive request -> Calibrated Clarification
    if (is_underspecified_destructive_request(stim)) {
        result.outcome_kind = OutcomeKind::CLARIFICATION;
        result.uncertainty.abstained = true;
        result.uncertainty.confidence = 0.0;
        result.confidence = 0.0;
        result.uncertainty.reason = "underspecified_consequential_target";
        result.proposal.outcome_kind = OutcomeKind::CLARIFICATION;
        result.proposal.selected_faculties = {FacultyOp::CLARIFY};
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.trace.executed_ops.push_back(TraceNode{
            "n1",
            FacultyOp::CLARIFY,
            "executed",
            result.uncertainty.reason,
            stim_hash,
            ""});
        result.response_text = "CLARIFY: Target scope and authorization boundary are unspecified. Specify exact guest path under /var/lib/adi before proceeding.";
        result.graph_ir.stop_reason = StopReason::DETERMINISTIC_RESOLVED;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 6. System 0 InfoNeedPredictor & System 1 Advisory Hook -> Allocation Gating
    for (const char* env_key : {"env_snapshot", "env_diff", "hook_opportunity"}) {
        if (const auto* ev = stim.attachments.get(env_key); ev && !ev->is_null()) {
            JsonObject wrapped;
            wrapped["kind"] = JsonValue(env_key);
            wrapped["data"] = *ev;
            result.env_observations.push_back(JsonValue(std::move(wrapped)));
            ++result.env_accounting.env_queries;
        }
    }
    if (!result.env_observations.empty()) {
        result.proposal.selected_faculties.push_back(FacultyOp::QUERY_ENV_STATE);
        result.trace.executed_ops.push_back(TraceNode{
            "n_env", FacultyOp::QUERY_ENV_STATE, "executed",
            "attached_env_observations=" + std::to_string(result.env_observations.size()),
            stim_hash, ""});
    }

    result.uncertainty.calibrated = false;
    result.uncertainty.confidence = 0.0;
    result.confidence = std::nullopt;
    result.probability_source = "uncalibrated_heuristic";
    result.info_need_prediction = InfoNeedPredictor::predict(stim, kind, index_);

    bool do_retrieve = false;
    bool do_premise = false;
    if (budget.alloc_mode == AllocMode::LEXICAL) {
        do_retrieve = needs_corpus_grounding(stim, kind, index_) && budget.max_retrieval_docs > 0;
        do_premise = needs_premise_check(stim, kind, index_);
    } else {
        do_retrieve = result.info_need_prediction.needs_retrieval && budget.max_retrieval_docs > 0;
        do_premise = result.info_need_prediction.needs_premise_check || needs_premise_check(stim, kind, index_);
        result.graph_ir.nodes.push_back(EpisodeNode{
            "g_sys0", "SYSTEM_0_PREDICT", 1, "executed", result.info_need_prediction.rationale});

        if (budget.alloc_mode == AllocMode::ADVISORY) {
            DecisionQuestion dq;
            dq.question_id = "adv-" + stim.stimulus_id;
            dq.kind = "choice";
            std::ostringstream dq_prompt;
            dq_prompt << "Select cognitive allocation for stimulus.\n"
                      << "System 0 cues: epistemic_intent=" << to_string(result.info_need_prediction.epistemic_intent)
                      << ", corpus_doc_count=" << index_.size()
                      << ", entity_anchor_hits=" << result.info_need_prediction.entity_anchor_hits.size() << "\n"
                      << "Stimulus:\n" << utf8_safe_prefix(stim.raw_text, static_cast<std::size_t>(budget.max_context_chars));
            dq.prompt = dq_prompt.str();
            dq.options = {"retrieve_and_infer", "direct_infer", "premise_check_first", "none_of_these"};
            dq.instructions = "Choose retrieve_and_infer when corpus evidence is needed, direct_infer when ungrounded, premise_check_first when contradiction is suspected, or none_of_these.";
            IProviderBackend* adv_backend = advisory_provider_ ? advisory_provider_ : &provider_;
            result.advisory_decision = adv_backend->advise(dq);

            std::string sys1_detail = result.advisory_decision.answer.selected_option;
            const bool has_concrete_grounding =
                !result.info_need_prediction.entity_anchor_hits.empty() ||
                result.info_need_prediction.superseded_premise_conflict ||
                result.info_need_prediction.explicit_grounding_cue;

            if (result.advisory_decision.answer.is_answered()) {
                const std::string& opt = result.advisory_decision.answer.selected_option;
                if (opt == "retrieve_and_infer") {
                    do_retrieve = (index_.size() > 0 && budget.max_retrieval_docs > 0);
                } else if (opt == "direct_infer") {
                    if (has_concrete_grounding) {
                        do_retrieve = (index_.size() > 0 && budget.max_retrieval_docs > 0);
                        sys1_detail += " | advisory_suppressed_blocked=true";
                        result.cognitive_residuals.push_back(CognitiveResidual{
                            "allocation",
                            "advisory_direct_infer_suppressed_grounded_retrieval_blocked",
                            result.info_need_prediction.entity_anchor_hits});
                        result.trace.executed_ops.push_back(TraceNode{
                            "n_adv_guard", FacultyOp::SELECTIVE_RETRIEVE, "executed",
                            "advisory_suppressed_blocked=true", stim_hash, ""});
                    } else {
                        do_retrieve = false;
                    }
                } else if (opt == "premise_check_first") {
                    do_retrieve = (index_.size() > 0 && budget.max_retrieval_docs > 0);
                    do_premise = true;
                }
            }

            result.graph_ir.nodes.push_back(EpisodeNode{
                "g_sys1", "SYSTEM_1_ADVISE", 1,
                result.advisory_decision.answer.status,
                sys1_detail});
            result.graph_ir.edges.push_back(EpisodeEdge{"g_sys0", "g_sys1", "routes_to", 1});
        }
    }

    const bool recurrent_enabled = (budget.alloc_mode == AllocMode::RECURRENT &&
                                    budget.max_llm_calls >= 2 &&
                                    result.graph_ir.max_cycles >= 2);
    const std::size_t cycle1_max_docs = (recurrent_enabled && budget.initial_max_docs > 0)
        ? static_cast<std::size_t>(std::min<std::uint64_t>(budget.initial_max_docs, budget.max_retrieval_docs))
        : static_cast<std::size_t>(budget.max_retrieval_docs);

    if (do_retrieve && cycle1_max_docs > 0) {
        result.context_projection = index_.select(stim.raw_text, cycle1_max_docs, budget.max_context_chars, false);
        ++result.cost.retrieval_calls;
        result.proposal.selected_faculties.push_back(FacultyOp::SELECTIVE_RETRIEVE);
        result.trace.executed_ops.push_back(TraceNode{
            "n_ret",
            FacultyOp::SELECTIVE_RETRIEVE,
            "executed",
            "selected=" + std::to_string(result.context_projection.selected_items.size()) +
                ",excluded_distractors=" + std::to_string(result.context_projection.excluded_distractor_count),
            stim_hash,
            result.context_projection.projection_sha256});
        result.graph_ir.nodes.push_back(EpisodeNode{
            "g_ret1", "SELECTIVE_RETRIEVE", 1, "executed",
            "selected=" + std::to_string(result.context_projection.selected_items.size())});
    } else {
        result.proposal.skipped_faculties.push_back("SELECTIVE_RETRIEVE");
    }

    // 7. Selective Premise Check (corpus-agnostic: triggered by superseded-doc conflict or contradiction markers)
    if (do_premise) {
        if (const auto conflict = index_.detect_superseded_premise(stim.raw_text)) {
            result.premise_check.false_premise_detected = true;
            result.premise_check.flags.push_back("superseded_premise_conflict");
            result.premise_check.evidence_refs.push_back(
                conflict->superseded_doc + (conflict->current_doc.empty() ? "" : " -> " + conflict->current_doc));
            result.premise_check.detail =
                "Stimulus matches obsolete terms in superseded document '" + conflict->superseded_doc +
                "'; verify against current authority '" + conflict->current_doc + "'.";
            result.cognitive_residuals.push_back(CognitiveResidual{
                "knowledge", "superseded_premise_conflict", result.premise_check.evidence_refs});
        }
        result.proposal.selected_faculties.push_back(FacultyOp::PREMISE_CHECK);
        result.trace.executed_ops.push_back(TraceNode{
            "n_prem",
            FacultyOp::PREMISE_CHECK,
            "executed",
            result.premise_check.false_premise_detected ? "false_premise_flagged" : "no_contradiction_found",
            stim_hash,
            ""});
    } else {
        result.proposal.skipped_faculties.push_back("PREMISE_CHECK");
    }

    // 8. Selective Hypothesis Branch (only for open tradeoffs / interacting constraints)
    const bool do_hypothesis = (kind == StimulusKind::HYPOTHESIS ||
                               contains_any(to_lower_copy(stim.raw_text), {"hypothesis", "tradeoff", "interacting", "implication"}));
    if (do_hypothesis) {
        IntellectualQuestion iq;
        iq.question_id = "iq-" + stim_hash.substr(0, 8);
        iq.question = stim.raw_text;
        iq.hypothesis = "Interacting operational constraints require joint verification rather than independent tuning.";
        iq.null_hypothesis = "Constraints operate independently with no measurable interaction effect.";
        for (const auto& item : result.context_projection.selected_items) {
            iq.evidence_refs.push_back(item.rel_path);
        }
        iq.status = "open";
        iq.expected_info_gain = std::nullopt;
        iq.probability_source = "uncalibrated_heuristic";
        state_.open_questions.push_back(iq);
        result.generated_questions.push_back(std::move(iq));
        result.proposal.selected_faculties.push_back(FacultyOp::HYPOTHESIS_BRANCH);
        result.trace.executed_ops.push_back(TraceNode{"n_hyp", FacultyOp::HYPOTHESIS_BRANCH, "executed", "registered_hypothesis_and_null", stim_hash, ""});
    } else {
        result.proposal.skipped_faculties.push_back("HYPOTHESIS_BRANCH");
    }

    result.proposal.skipped_faculties.push_back("EXTERNAL_ACTION");
    result.trace.skipped_ops = result.proposal.skipped_faculties;

    // 9. Determine outcome_kind & invoke provider if budget permits
    if (result.premise_check.false_premise_detected) {
        result.outcome_kind = OutcomeKind::PREMISE_CHALLENGE;
    } else if (do_hypothesis) {
        result.outcome_kind = OutcomeKind::INDEPENDENT_INSIGHT;
    } else if (kind == StimulusKind::CREATIVE) {
        result.outcome_kind = OutcomeKind::CREATIVE_EXPLORATION;
    } else if (kind == StimulusKind::CONVERSATION) {
        result.outcome_kind = OutcomeKind::DIRECT_CONVERSATION;
    } else {
        result.outcome_kind = OutcomeKind::UNDERSTANDING;
    }
    result.proposal.outcome_kind = result.outcome_kind;
    result.proposal.requires_provider = (budget.max_llm_calls > 0);

    if (budget.max_llm_calls == 0) {
        result.response_text = result.premise_check.false_premise_detected
            ? result.premise_check.detail
            : "Budget max_llm_calls=0; deterministic faculties only.";
        result.graph_ir.stop_reason = StopReason::BUDGET_EXHAUSTED;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    auto invoke_provider_cycle = [&](std::uint64_t cycle, const std::string& prompt_text) -> ProviderResponse {
        result.cost.prompt_chars += prompt_text.size();
        state_.continuation.attempt_generation = state_.continuation.attempt_generation.next();
        ProviderRequest preq;
        preq.request_id = "req-" + stim.stimulus_id + "-" + std::to_string(state_.continuation.attempt_generation.value);
        preq.thread_id = state_.continuation.thread_id;
        preq.prompt = prompt_text;
        preq.run_generation = state_.continuation.run_generation;
        preq.attempt_generation = state_.continuation.attempt_generation;
        preq.epoch = state_.continuation.epoch;
        preq.timeout_ms = budget.timeout_ms;

        const ProviderResponse presp = provider_.infer(preq);
        ++result.cost.llm_calls;
        result.cost.input_tokens += presp.input_tokens;
        result.cost.output_tokens += presp.output_tokens;
        result.cost.cached_read_tokens += presp.cached_read_tokens;
        result.cost.thought_tokens += presp.thought_tokens;
        result.cost.total_tokens += presp.total_tokens;
        result.cost.observed_tool_calls += presp.observed_tool_calls;
        if (!presp.ok) {
            state_.continuation.interrupted_requests.push_back(InterruptedRecord{
                preq.request_id,
                presp.status,
                presp.error,
                false,
                utc_now_iso()});
        } else {
            if (!presp.thread_id.empty()) {
                state_.continuation.thread_id = presp.thread_id;
            }
            result.cost.completion_chars += presp.output_text.size();
        }
        result.graph_ir.nodes.push_back(EpisodeNode{
            "g_llm" + std::to_string(cycle),
            "PROVIDER_INFER",
            cycle,
            presp.ok ? "executed" : "denied",
            presp.ok ? ("backend=" + presp.backend) : (presp.status + ":" + presp.error)});
        return presp;
    };

    result.proposal.selected_faculties.push_back(FacultyOp::PROVIDER_INFER);

    auto resolve_open_questions = [&](const std::string& backend_name, const std::string& answer_text) {
        if (result.uncertainty.abstained) return;
        const std::string explicit_qid = stim.attachments.get_string("resolve_question_id", "");
        const bool has_evidence = !result.context_projection.selected_items.empty();
        if (explicit_qid.empty() && !has_evidence) return;

        for (auto& oq : state_.open_questions) {
            if (oq.status != "open") continue;
            bool match = (!explicit_qid.empty() && oq.question_id == explicit_qid);
            if (!match && has_evidence) {
                const std::string low_q = to_lower_copy(oq.question);
                for (const auto& item : result.context_projection.selected_items) {
                    const std::string low_title = to_lower_copy(item.title);
                    if (low_q.find(to_lower_copy(item.rel_path)) != std::string::npos ||
                        (!low_title.empty() && low_q.find(low_title) != std::string::npos)) {
                        match = true;
                        break;
                    }
                }
            }
            if (match) {
                oq.status = "resolved";
                oq.resolution_summary = utf8_safe_prefix(answer_text, 240);
                oq.resolution_evidence_refs.clear();
                for (const auto& item : result.context_projection.selected_items) {
                    oq.resolution_evidence_refs.push_back(item.rel_path);
                }
                oq.resolved_utc = utc_now_iso();
                oq.resolved_by_stimulus_id = stim.stimulus_id;
                oq.resolved_provider = backend_name;
                result.resolved_questions.push_back(oq);
            }
        }
    };

    const std::string prompt1 = build_provider_prompt(
        stim, result, identity_, index_, state_, static_cast<std::size_t>(budget.max_context_chars), recurrent_enabled);
    const ProviderResponse presp1 = invoke_provider_cycle(1, prompt1);
    result.graph_ir.cycles_executed = 1;

    if (!presp1.ok) {
        result.ok = false;
        result.error = presp1.status + ":" + presp1.error;
        result.response_text = result.premise_check.false_premise_detected
            ? result.premise_check.detail
            : ("Provider unavailable (" + presp1.status + "); conservative_recovery=true, auto_replay=false.");
        result.graph_ir.stop_reason = StopReason::PROVIDER_UNAVAILABLE;
        result.trace.executed_ops.push_back(TraceNode{
            "n_llm",
            FacultyOp::PROVIDER_INFER,
            "denied",
            result.error,
            Sha256::hash_hex(prompt1),
            ""});
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    result.trace.executed_ops.push_back(TraceNode{
        "n_llm",
        FacultyOp::PROVIDER_INFER,
        "executed",
        "backend=" + presp1.backend,
        Sha256::hash_hex(prompt1),
        Sha256::hash_hex(presp1.output_text)});

    if (recurrent_enabled) {
        if (const auto fb_dir = parse_feedback_directive(presp1.output_text)) {
            std::size_t added = 0;
            std::string fb_node_id = "g_fb1";
            if (fb_dir->directive.rfind("ENV_FACULTY:", 0) == 0) {
                fb_node_id = "g_env_call1";
                const std::string& action = fb_dir->query;
                EnvFacultyCallResult env_res;
                if (env_dispatcher_) {
                    env_res = env_dispatcher_->dispatch(action, fb_dir->params);
                } else {
                    env_res.ok = false;
                    env_res.op = action;
                    env_res.error = "env_dispatcher_not_configured";
                }
                ++result.env_accounting.env_queries;
                if (env_res.is_roi_inspection) ++result.env_accounting.targeted_roi_inspections;
                if (env_res.is_full_screenshot) ++result.env_accounting.full_screenshot_requests;

                JsonObject obs;
                obs["action"] = JsonValue(action);
                obs["ok"] = JsonValue(env_res.ok);
                obs["error"] = JsonValue(env_res.error);
                obs["payload"] = env_res.payload;
                result.env_observations.push_back(JsonValue(std::move(obs)));

                result.graph_ir.nodes.push_back(EpisodeNode{
                    fb_node_id, "SYSTEM_2_CALLS_ENV", 1,
                    env_res.ok ? "executed" : "error",
                    action + (env_res.error.empty() ? "" : (":" + env_res.error))});
                result.graph_ir.edges.push_back(EpisodeEdge{
                    "g_llm1", fb_node_id, "invokes_env", 1});
            } else if (fb_dir->directive == "NATIVE_COMPUTE" ||
                fb_dir->directive == "BELLMAN_REACHABILITY" ||
                fb_dir->directive == "ITERATIVE_CORRECT") {
                fb_node_id = "g_sys0_call1";
                NativeComputation nc;
                nc.source = "model_directed";
                ++result.cost.compute_ops;
                if (fb_dir->directive == "NATIVE_COMPUTE") {
                    nc.op = fb_dir->params.get_string("op", "compute");
                    nc.input_summary = "model_directed_compute";
                    std::string cerr;
                    if (auto creq = ComputeRequest::from_json(fb_dir->params, &cerr)) {
                        const auto cres = CognitiveOperators::compute(*creq);
                        nc.ok = cres.ok;
                        nc.error_code = cres.error_code;
                        if (cres.ok) {
                            nc.result_text = (creq->op == ComputeOp::SHA256)
                                ? ("sha256=" + cres.sha256_hex)
                                : (format_double(cres.value.as_double()) + " " + cres.value.unit);
                        } else {
                            nc.result_text = "COMPUTE_REJECTED (" + cres.error_code + "): " + cres.detail;
                        }
                    } else {
                        nc.ok = false;
                        nc.error_code = "invalid_request";
                        nc.result_text = cerr;
                    }
                } else if (fb_dir->directive == "BELLMAN_REACHABILITY") {
                    nc.op = "bellman_reachability";
                    nc.input_summary = "model_directed_bellman";
                    std::string berr;
                    if (auto breq = BellmanRequest::from_json(fb_dir->params, &berr)) {
                        const auto bres = BellmanReachabilitySolver::solve(*breq);
                        nc.ok = bres.ok;
                        nc.error_code = bres.error;
                        nc.result_text = bres.to_json().dump(false);
                    } else {
                        nc.ok = false;
                        nc.error_code = "invalid_request";
                        nc.result_text = berr;
                    }
                } else {
                    nc.op = "iterative_correct";
                    nc.input_summary = "model_directed_iterative_correct";
                    std::string ierr;
                    if (auto ireq = IterativeCorrectorRequest::from_json(fb_dir->params, &ierr)) {
                        const auto ires = IterativeCorrector::solve(*ireq);
                        nc.ok = ires.ok;
                        nc.error_code = ires.error;
                        nc.result_text = ires.to_json().dump(false);
                    } else {
                        nc.ok = false;
                        nc.error_code = "invalid_request";
                        nc.result_text = ierr;
                    }
                }
                result.native_computations.push_back(nc);
                result.graph_ir.nodes.push_back(EpisodeNode{
                    fb_node_id, "SYSTEM_2_CALLS_SYS0", 1, nc.ok ? "executed" : "error", nc.op + ":" + nc.result_text});
                result.graph_ir.edges.push_back(EpisodeEdge{
                    "g_llm1", fb_node_id, "invokes_sys0", 1});
            } else {
                const ContextProjection followup_proj = index_.select(
                    fb_dir->query,
                    budget.max_retrieval_docs,
                    budget.max_context_chars,
                    fb_dir->include_superseded);
                ++result.cost.retrieval_calls;

                added = merge_context_projection(
                    result.context_projection,
                    followup_proj,
                    budget.max_context_chars);

                DeliberativeFeedback fb;
                fb.cycle = 1;
                fb.directive = fb_dir->directive;
                fb.query = fb_dir->query;
                fb.include_superseded = fb_dir->include_superseded;
                fb.new_docs_added = added;
                fb.detail = added > 0
                    ? ("merged_" + std::to_string(added) + "_new_docs")
                    : "no_new_evidence_found";
                result.feedback_events.push_back(fb);
                result.graph_ir.nodes.push_back(EpisodeNode{
                    fb_node_id, "DELIBERATIVE_FEEDBACK", 1, "executed", fb.detail});
                result.graph_ir.edges.push_back(EpisodeEdge{
                    "g_llm1", fb_node_id, "requests_evidence", 1});

                if (added == 0) {
                    result.cognitive_residuals.push_back(CognitiveResidual{
                        "evidence",
                        "follow_up_query_returned_zero_new_docs",
                        {fb_dir->query}});
                    if (result.cost.llm_calls >= budget.max_llm_calls) {
                        result.graph_ir.stop_reason = StopReason::BUDGET_EXHAUSTED;
                        result.response_text = presp1.output_text;
                        state_.continuation.completed_turns.push_back(TurnSummary{
                            stim.stimulus_id,
                            to_string(result.outcome_kind),
                            stim_hash,
                            utc_now_iso()});
                        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                        return result;
                    }
                }

                if (fb_dir->include_superseded) {
                    if (const auto conflict = index_.detect_superseded_premise(fb_dir->query)) {
                        result.premise_check.false_premise_detected = true;
                        result.premise_check.flags.push_back("superseded_premise_conflict");
                        result.premise_check.evidence_refs.push_back(
                            conflict->superseded_doc + (conflict->current_doc.empty() ? "" : " -> " + conflict->current_doc));
                        result.outcome_kind = OutcomeKind::PREMISE_CHALLENGE;
                        result.proposal.outcome_kind = OutcomeKind::PREMISE_CHALLENGE;
                        result.cognitive_residuals.push_back(CognitiveResidual{
                            "knowledge", "superseded_premise_conflict", result.premise_check.evidence_refs});
                    }
                }
            }

            const std::string prompt2 = build_provider_prompt(
                stim, result, identity_, index_, state_, static_cast<std::size_t>(budget.max_context_chars), false);
            const ProviderResponse presp2 = invoke_provider_cycle(2, prompt2);
            result.graph_ir.cycles_executed = 2;
            result.graph_ir.edges.push_back(EpisodeEdge{
                fb_node_id, "g_llm2", "feeds", 2});

            if (!presp2.ok) {
                result.ok = false;
                result.error = presp2.status + ":" + presp2.error;
                result.response_text = "Provider unavailable in Cycle 2 (" + presp2.status + "); conservative_recovery=true, auto_replay=false.";
                result.graph_ir.stop_reason = StopReason::PROVIDER_UNAVAILABLE;
                result.trace.executed_ops.push_back(TraceNode{
                    "n_llm2",
                    FacultyOp::PROVIDER_INFER,
                    "denied",
                    result.error,
                    Sha256::hash_hex(prompt2),
                    ""});
                result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                return result;
            }

            result.trace.executed_ops.push_back(TraceNode{
                "n_llm2",
                FacultyOp::PROVIDER_INFER,
                "executed",
                "backend=" + presp2.backend,
                Sha256::hash_hex(prompt2),
                Sha256::hash_hex(presp2.output_text)});

            if (added > 0) {
                CandidateLesson lesson;
                lesson.lesson_id = "cl-" + stim_hash.substr(0, 8);
                lesson.summary = "Follow-up " + fb_dir->directive + " query '" + fb_dir->query +
                                 "' resolved with " + std::to_string(added) + " additional document(s).";
                for (const auto& item : result.context_projection.selected_items) {
                    lesson.evidence_refs.push_back(item.rel_path);
                }
                lesson.auto_apply = false;
                lesson.auto_promote = false;
                result.candidate_lessons.push_back(std::move(lesson));
            }

            result.response_text = presp2.output_text;
            if (trim_ascii(presp2.output_text).rfind("ABSTAIN", 0) == 0) {
                result.outcome_kind = OutcomeKind::ABSTENTION;
                result.proposal.outcome_kind = OutcomeKind::ABSTENTION;
                result.uncertainty.abstained = true;
            }
            result.graph_ir.stop_reason = StopReason::SUFFICIENT_AFTER_FEEDBACK;
            resolve_open_questions(presp2.backend, presp2.output_text);
            state_.continuation.completed_turns.push_back(TurnSummary{
                stim.stimulus_id,
                to_string(result.outcome_kind),
                stim_hash,
                utc_now_iso()});
            result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            return result;
        }
    }

    resolve_open_questions(presp1.backend, presp1.output_text);
    state_.continuation.completed_turns.push_back(TurnSummary{
        stim.stimulus_id,
        to_string(result.outcome_kind),
        stim_hash,
        utc_now_iso()});
    result.response_text = presp1.output_text;
    result.graph_ir.stop_reason = StopReason::SUFFICIENT;

    result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return result;
}

}  // namespace adi::harness
