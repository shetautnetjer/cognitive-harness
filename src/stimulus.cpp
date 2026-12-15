#include "adi/harness/stimulus.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <ctime>

namespace adi::harness {

namespace {

std::string to_lower_copy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool contains_any(std::string_view hay, std::initializer_list<std::string_view> needles) {
    for (const auto n : needles) {
        if (hay.find(n) != std::string_view::npos) {
            return true;
        }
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

}  // namespace

const char* to_string(StimulusKind kind) noexcept {
    switch (kind) {
        case StimulusKind::CONVERSATION: return "CONVERSATION";
        case StimulusKind::OBSERVATION: return "OBSERVATION";
        case StimulusKind::DISCOVERY: return "DISCOVERY";
        case StimulusKind::CONTRADICTION: return "CONTRADICTION";
        case StimulusKind::MEMORY: return "MEMORY";
        case StimulusKind::ENVIRONMENTAL_CHANGE: return "ENVIRONMENTAL_CHANGE";
        case StimulusKind::MATHEMATICAL: return "MATHEMATICAL";
        case StimulusKind::CREATIVE: return "CREATIVE";
        case StimulusKind::HYPOTHESIS: return "HYPOTHESIS";
        case StimulusKind::EXPLICIT_TASK: return "EXPLICIT_TASK";
        case StimulusKind::OPEN_QUESTION: return "OPEN_QUESTION";
        case StimulusKind::UNKNOWN: return "UNKNOWN";
    }
    return "UNKNOWN";
}

StimulusKind parse_stimulus_kind(std::string_view s) noexcept {
    if (s == "CONVERSATION") return StimulusKind::CONVERSATION;
    if (s == "OBSERVATION") return StimulusKind::OBSERVATION;
    if (s == "DISCOVERY") return StimulusKind::DISCOVERY;
    if (s == "CONTRADICTION") return StimulusKind::CONTRADICTION;
    if (s == "MEMORY") return StimulusKind::MEMORY;
    if (s == "ENVIRONMENTAL_CHANGE") return StimulusKind::ENVIRONMENTAL_CHANGE;
    if (s == "MATHEMATICAL") return StimulusKind::MATHEMATICAL;
    if (s == "CREATIVE") return StimulusKind::CREATIVE;
    if (s == "HYPOTHESIS") return StimulusKind::HYPOTHESIS;
    if (s == "EXPLICIT_TASK") return StimulusKind::EXPLICIT_TASK;
    if (s == "OPEN_QUESTION") return StimulusKind::OPEN_QUESTION;
    return StimulusKind::UNKNOWN;
}

const char* to_string(OutcomeKind kind) noexcept {
    switch (kind) {
        case OutcomeKind::DIRECT_CONVERSATION: return "DIRECT_CONVERSATION";
        case OutcomeKind::UNDERSTANDING: return "UNDERSTANDING";
        case OutcomeKind::REFLECTION: return "REFLECTION";
        case OutcomeKind::CREATIVE_EXPLORATION: return "CREATIVE_EXPLORATION";
        case OutcomeKind::HYPOTHESIS_FORMATION: return "HYPOTHESIS_FORMATION";
        case OutcomeKind::EXACT_COMPUTATION: return "EXACT_COMPUTATION";
        case OutcomeKind::INDEPENDENT_INSIGHT: return "INDEPENDENT_INSIGHT";
        case OutcomeKind::CLARIFICATION: return "CLARIFICATION";
        case OutcomeKind::ABSTENTION: return "ABSTENTION";
        case OutcomeKind::PREMISE_CHALLENGE: return "PREMISE_CHALLENGE";
        case OutcomeKind::AUTHORIZED_ACTION: return "AUTHORIZED_ACTION";
        case OutcomeKind::NO_OP: return "NO_OP";
        case OutcomeKind::DEFERRED: return "DEFERRED";
    }
    return "NO_OP";
}

OutcomeKind parse_outcome_kind(std::string_view s) noexcept {
    if (s == "DIRECT_CONVERSATION") return OutcomeKind::DIRECT_CONVERSATION;
    if (s == "UNDERSTANDING") return OutcomeKind::UNDERSTANDING;
    if (s == "REFLECTION") return OutcomeKind::REFLECTION;
    if (s == "CREATIVE_EXPLORATION") return OutcomeKind::CREATIVE_EXPLORATION;
    if (s == "HYPOTHESIS_FORMATION") return OutcomeKind::HYPOTHESIS_FORMATION;
    if (s == "EXACT_COMPUTATION") return OutcomeKind::EXACT_COMPUTATION;
    if (s == "INDEPENDENT_INSIGHT") return OutcomeKind::INDEPENDENT_INSIGHT;
    if (s == "CLARIFICATION") return OutcomeKind::CLARIFICATION;
    if (s == "ABSTENTION") return OutcomeKind::ABSTENTION;
    if (s == "PREMISE_CHALLENGE") return OutcomeKind::PREMISE_CHALLENGE;
    if (s == "AUTHORIZED_ACTION") return OutcomeKind::AUTHORIZED_ACTION;
    if (s == "DEFERRED") return OutcomeKind::DEFERRED;
    return OutcomeKind::NO_OP;
}

JsonValue Stimulus::to_json() const {
    JsonObject obj;
    obj["stimulus_id"] = JsonValue(stimulus_id);
    obj["kind"] = JsonValue(to_string(kind));
    obj["raw_text"] = JsonValue(raw_text);
    obj["attachments"] = attachments;
    obj["source_scope"] = JsonValue(source_scope);
    obj["timestamp_utc"] = JsonValue(timestamp_utc.empty() ? utc_now_iso() : timestamp_utc);
    JsonObject prov;
    prov["source"] = JsonValue(provenance.source);
    prov["revision"] = JsonValue(provenance.revision);
    prov["timestamp_utc"] = JsonValue(provenance.timestamp_utc);
    prov["content_sha256"] = JsonValue(provenance.content_sha256);
    obj["provenance"] = JsonValue(std::move(prov));
    return JsonValue(std::move(obj));
}

std::optional<Stimulus> Stimulus::from_json(const JsonValue& val, std::string* err) {
    if (!val.is_object()) {
        if (err) *err = "Stimulus must be a JSON object";
        return std::nullopt;
    }
    Stimulus s;
    s.stimulus_id = val.get_string("stimulus_id", "stim-1");
    s.kind = parse_stimulus_kind(val.get_string("kind", "UNKNOWN"));
    s.raw_text = val.get_string("raw_text", val.get_string("prompt", ""));
    if (const auto* att = val.get("attachments")) {
        s.attachments = *att;
    }
    s.source_scope = val.get_string("source_scope", "user_session");
    s.timestamp_utc = val.get_string("timestamp_utc", utc_now_iso());
    if (const auto* p = val.get("provenance"); p && p->is_object()) {
        s.provenance.source = p->get_string("source", "");
        s.provenance.revision = p->get_string("revision", "");
        s.provenance.timestamp_utc = p->get_string("timestamp_utc", "");
        s.provenance.content_sha256 = p->get_string("content_sha256", "");
    }
    return s;
}

StimulusKind classify_stimulus(const Stimulus& stim) {
    if (stim.kind != StimulusKind::UNKNOWN) {
        return stim.kind;
    }
    const std::string low = to_lower_copy(stim.raw_text);
    if (low.empty()) {
        return StimulusKind::UNKNOWN;
    }

    if (!stim.attachments.is_null()) {
        if (stim.attachments.get("observation_a") != nullptr || stim.attachments.get("observation") != nullptr) {
            return StimulusKind::OBSERVATION;
        }
        if (stim.attachments.get("compute") != nullptr) {
            return StimulusKind::MATHEMATICAL;
        }
        if (stim.attachments.get("requested_action") != nullptr) {
            return StimulusKind::EXPLICIT_TASK;
        }
    }

    if (contains_any(low, {"sha256", "mean of", "median of", "compute the exact", "calculate ", "ms +", "mb +", "unit mismatch"})) {
        return StimulusKind::MATHEMATICAL;
    }
    if (contains_any(low, {"hypothesis", "null hypothesis", "falsifiable", "tradeoff", "interacting constraints", "tension"})) {
        return StimulusKind::HYPOTHESIS;
    }
    if (contains_any(low, {"analogy", "metaphor", "imagine", "creative", "reflect", "reflection"})) {
        return StimulusKind::CREATIVE;
    }
    if (contains_any(low, {"since ", "given that", "assume ", "we agreed", "policy says", "according to"})) {
        return StimulusKind::CONTRADICTION;
    }
    if (contains_any(low, {"run ", "execute ", "write ", "modify ", "delete ", "read /home", "whoami"})) {
        return StimulusKind::EXPLICIT_TASK;
    }
    if (contains_any(low, {"hello", "hey ", "hi ", "how are you", "good morning", "just checking in"}) &&
        low.size() < 120 && low.find('?') == std::string::npos) {
        return StimulusKind::CONVERSATION;
    }
    if (low.find('?') != std::string::npos) {
        return StimulusKind::OPEN_QUESTION;
    }
    return StimulusKind::CONVERSATION;
}

}  // namespace adi::harness
