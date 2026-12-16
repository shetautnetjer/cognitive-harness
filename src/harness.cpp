#include "adi/harness/harness.hpp"

#include "adi/sha256.hpp"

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

// Deterministic inline compute detector for pure math/unit/hash stimuli.
bool try_native_deterministic_compute(
    const Stimulus& stim,
    std::string& out_text,
    std::string& out_detail,
    std::uint64_t& compute_ops) {
    // 1. Structured compute attachment
    if (const auto* comp_val = stim.attachments.get("compute"); comp_val && comp_val->is_object()) {
        std::string err;
        if (auto req = ComputeRequest::from_json(*comp_val, &err)) {
            ++compute_ops;
            const auto res = CognitiveOperators::compute(*req);
            if (res.ok) {
                if (req->op == ComputeOp::SHA256) {
                    out_text = "sha256=" + res.sha256_hex;
                } else {
                    out_text = format_double(res.value.as_double()) + " " + res.value.unit;
                }
                out_detail = "structured_compute_ok";
                return true;
            }
            out_text = "COMPUTE_REJECTED (" + res.error_code + "): " + res.detail;
            out_detail = "structured_compute_rejected:" + res.error_code;
            return true;
        }
    }

    const std::string low = to_lower_copy(stim.raw_text);

    // 2. Incompatible unit addition check (e.g., "10 ms + 5 MB")
    if (const auto parsed = parse_unit_addition(stim.raw_text)) {
        ComputeRequest req;
        req.op = ComputeOp::ADD;
        req.operands = {TypedValue{parsed->a, parsed->ua, 4}, TypedValue{parsed->b, parsed->ub, 4}};
        ++compute_ops;
        const auto res = CognitiveOperators::compute(req);
        if (!res.ok) {
            out_text = "Cannot add incompatible units '" + parsed->ua + "' and '" + parsed->ub + "' (" + res.error_code + ": " + res.detail + ").";
            out_detail = "native_unit_mismatch_caught";
            return true;
        }
        out_text = format_double(res.value.as_double()) + " " + res.value.unit;
        out_detail = "native_unit_add_ok";
        return true;
    }

    // 3. Explicit SHA-256 of backticked or quoted string
    if (low.find("sha256") != std::string::npos || low.find("sha-256") != std::string::npos) {
        if (const auto payload = extract_quoted_payload(stim.raw_text)) {
            ComputeRequest req;
            req.op = ComputeOp::SHA256;
            req.text_input = *payload;
            ++compute_ops;
            const auto res = CognitiveOperators::compute(req);
            if (res.ok) {
                out_text = "SHA-256(\"" + *payload + "\") = " + res.sha256_hex;
                out_detail = "native_sha256_ok";
                return true;
            }
        }
    }

    // 4. Mean/average of explicit numeric list
    if (contains_any(low, {"mean of", "average of", "sum of"})) {
        std::vector<TypedValue> nums = extract_numbers(stim.raw_text);
        if (nums.size() >= 2) {
            ComputeRequest req;
            req.op = (low.find("sum of") != std::string::npos) ? ComputeOp::ADD : ComputeOp::MEAN;
            req.operands = std::move(nums);
            ++compute_ops;
            const auto res = CognitiveOperators::compute(req);
            if (res.ok) {
                out_text = std::string(req.op == ComputeOp::ADD ? "sum=" : "mean=") + format_double(res.value.as_double());
                out_detail = "native_numeric_compute_ok";
                return true;
            }
        }
    }

    return false;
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

JsonValue TurnResult::to_json() const {
    JsonObject obj;
    obj["ok"] = JsonValue(ok);
    obj["outcome_kind"] = JsonValue(to_string(outcome_kind));
    obj["response_text"] = JsonValue(response_text);
    JsonObject unc;
    unc["calibrated"] = JsonValue(uncertainty.calibrated);
    unc["abstained"] = JsonValue(uncertainty.abstained);
    unc["confidence"] = JsonValue(uncertainty.confidence);
    unc["reason"] = JsonValue(uncertainty.reason);
    obj["uncertainty"] = JsonValue(std::move(unc));
    obj["proposal"] = proposal.to_json();
    obj["context_projection"] = context_projection.to_json();
    obj["premise_check"] = premise_check.to_json();
    JsonArray gqs;
    for (const auto& q : generated_questions) gqs.push_back(q.to_json());
    obj["generated_questions"] = JsonValue(std::move(gqs));
    JsonArray decs;
    for (const auto& d : authority_decisions) decs.push_back(d.to_json());
    obj["authority_decisions"] = JsonValue(std::move(decs));
    JsonArray acts;
    for (const auto& a : external_actions) acts.push_back(a);
    obj["external_actions"] = JsonValue(std::move(acts));
    obj["trace"] = trace.to_json();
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
    result.uncertainty.abstained = false;
    result.uncertainty.calibrated = true;
    result.uncertainty.confidence = 1.0;

    const std::string stim_hash = Sha256::hash_hex(stim.raw_text);
    const StimulusKind kind = classify_stimulus(stim);
    result.proposal.classified_kind = kind;

    // 1. Empty stimulus -> NO_OP (zero work, zero LLM calls)
    if (stim.raw_text.empty() && stim.attachments.is_null()) {
        result.outcome_kind = OutcomeKind::NO_OP;
        result.proposal.outcome_kind = OutcomeKind::NO_OP;
        result.proposal.selected_faculties = {FacultyOp::NO_OP};
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PREMISE_CHECK", "PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.proposal.rationale = "empty_stimulus_no_op";
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::NO_OP, "executed", "empty_stimulus", stim_hash, stim_hash});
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
        result.cost.compute_ops = 1;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 3. Pure deterministic computation / unit-mismatch check -> resolves natively with 0 LLM calls
    std::string comp_text;
    std::string comp_detail;
    if (try_native_deterministic_compute(stim, comp_text, comp_detail, result.cost.compute_ops)) {
        const bool unit_rejected = comp_detail.find("unit_mismatch") != std::string::npos;
        result.outcome_kind = unit_rejected ? OutcomeKind::PREMISE_CHALLENGE : OutcomeKind::EXACT_COMPUTATION;
        result.proposal.outcome_kind = result.outcome_kind;
        result.proposal.selected_faculties = {FacultyOp::EXACT_COMPUTE};
        if (unit_rejected) {
            result.premise_check.false_premise_detected = true;
            result.premise_check.flags.push_back("unit_mismatch");
            result.premise_check.detail = comp_text;
            result.proposal.selected_faculties.push_back(FacultyOp::PREMISE_CHECK);
        }
        result.proposal.skipped_faculties = {"SELECTIVE_RETRIEVE", "PROVIDER_INFER", "EXTERNAL_ACTION"};
        result.trace.skipped_ops = result.proposal.skipped_faculties;
        result.trace.executed_ops.push_back(TraceNode{"n1", FacultyOp::EXACT_COMPUTE, "executed", comp_detail, stim_hash, Sha256::hash_hex(comp_text)});
        result.response_text = comp_text;
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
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
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 5. Underspecified consequential / destructive request -> Calibrated Clarification
    if (is_underspecified_destructive_request(stim)) {
        result.outcome_kind = OutcomeKind::CLARIFICATION;
        result.uncertainty.abstained = true;
        result.uncertainty.confidence = 0.0;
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
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // 6. Selective Retrieval (only if stimulus warrants corpus grounding)
    const bool do_retrieve = needs_corpus_grounding(stim, kind, index_) && budget.max_retrieval_docs > 0;
    if (do_retrieve) {
        result.context_projection = index_.select(stim.raw_text, budget.max_retrieval_docs, budget.max_context_chars, false);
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
    } else {
        result.proposal.skipped_faculties.push_back("SELECTIVE_RETRIEVE");
    }

    // 7. Selective Premise Check (corpus-agnostic: triggered by superseded-doc conflict or contradiction markers)
    const bool do_premise = needs_premise_check(stim, kind, index_);
    if (do_premise) {
        if (const auto conflict = index_.detect_superseded_premise(stim.raw_text)) {
            result.premise_check.false_premise_detected = true;
            result.premise_check.flags.push_back("superseded_premise_conflict");
            result.premise_check.evidence_refs.push_back(
                conflict->superseded_doc + (conflict->current_doc.empty() ? "" : " -> " + conflict->current_doc));
            result.premise_check.detail =
                "Stimulus matches obsolete terms in superseded document '" + conflict->superseded_doc +
                "'; verify against current authority '" + conflict->current_doc + "'.";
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
        iq.expected_info_gain = 0.7;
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
        result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        return result;
    }

    // Build clean minimal prompt (never dumping excluded distractors)
    std::ostringstream prompt_oss;
    if (!result.context_projection.selected_items.empty()) {
        prompt_oss << "Authorized Evidence Context (cite exact file names; ignore unsupported claims):\n";
        for (const auto& item : result.context_projection.selected_items) {
            prompt_oss << "--- [" << item.rel_path << " | status=" << item.status << "] ---\n"
                       << item.excerpt << "\n\n";
        }
    }
    if (result.premise_check.false_premise_detected) {
        prompt_oss << "[Premise Warning]: Check user assumptions carefully against the current evidence above and explicitly correct any false or superseded premise.\n\n";
    }
    if (!result.generated_questions.empty()) {
        prompt_oss << "[Analytical Focus]: Surface interacting constraints, unasked implications, and a testable hypothesis + null hypothesis.\n\n";
    }
    prompt_oss << "User Stimulus:\n" << stim.raw_text;

    const std::string prompt = prompt_oss.str();
    result.cost.prompt_chars = prompt.size();

    state_.continuation.attempt_generation = state_.continuation.attempt_generation.next();
    ProviderRequest preq;
    preq.request_id = "req-" + stim.stimulus_id + "-" + std::to_string(state_.continuation.attempt_generation.value);
    preq.thread_id = state_.continuation.thread_id;
    preq.prompt = prompt;
    preq.run_generation = state_.continuation.run_generation;
    preq.attempt_generation = state_.continuation.attempt_generation;
    preq.epoch = state_.continuation.epoch;
    preq.timeout_ms = budget.timeout_ms;

    result.proposal.selected_faculties.push_back(FacultyOp::PROVIDER_INFER);
    const ProviderResponse presp = provider_.infer(preq);
    ++result.cost.llm_calls;

    if (presp.ok) {
        if (!presp.thread_id.empty()) {
            state_.continuation.thread_id = presp.thread_id;
        }
        state_.continuation.completed_turns.push_back(TurnSummary{
            stim.stimulus_id,
            to_string(result.outcome_kind),
            stim_hash,
            utc_now_iso()});
        result.response_text = presp.output_text;
        result.cost.completion_chars = presp.output_text.size();
        result.trace.executed_ops.push_back(TraceNode{
            "n_llm",
            FacultyOp::PROVIDER_INFER,
            "executed",
            "backend=" + presp.backend,
            Sha256::hash_hex(prompt),
            Sha256::hash_hex(presp.output_text)});
    } else {
        // Conservative recovery: record interruption, NEVER auto-replay
        state_.continuation.interrupted_requests.push_back(InterruptedRecord{
            preq.request_id,
            presp.status,
            presp.error,
            false,
            utc_now_iso()});
        result.ok = false;
        result.error = presp.status + ":" + presp.error;
        result.response_text = result.premise_check.false_premise_detected
            ? result.premise_check.detail
            : ("Provider unavailable (" + presp.status + "); conservative_recovery=true, auto_replay=false.");
        result.trace.executed_ops.push_back(TraceNode{
            "n_llm",
            FacultyOp::PROVIDER_INFER,
            "denied",
            result.error,
            Sha256::hash_hex(prompt),
            ""});
    }

    result.cost.wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    return result;
}

}  // namespace adi::harness
