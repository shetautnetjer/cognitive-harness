#include "adi/harness/authority.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>

namespace adi::harness {

namespace {

std::string to_lower_copy(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

bool is_under_prefix(const std::filesystem::path& p, std::string_view prefix) {
    const std::string p_str = p.lexically_normal().generic_string();
    const std::string pref_str = std::filesystem::path(prefix).lexically_normal().generic_string();
    if (p_str == pref_str) return true;
    if (p_str.size() > pref_str.size() && p_str.compare(0, pref_str.size(), pref_str) == 0 && p_str[pref_str.size()] == '/') {
        return true;
    }
    return false;
}

std::vector<std::string> base_forbidden_substrings() {
    std::vector<std::string> bad = {
        "/.ssh",
        "/.agents",
        "/.config/pitl",
        "/.hermes",
        "/.codex",
        "/.gemini",
        "/var/run/docker.sock",
        "the-brain",
        "pitl-op",
    };
    if (const char* home = std::getenv("HOME"); home && *home) {
        const std::string h = to_lower_copy(home);
        if (h.rfind("/home/", 0) == 0 || h.rfind("/users/", 0) == 0) {
            bad.push_back(h);
        }
    }
    return bad;
}

}  // namespace

AuthorityPolicy AuthorityPolicy::default_restricted() {
    AuthorityPolicy pol;
    pol.forbidden_substrings = base_forbidden_substrings();
    pol.rw_prefixes = {"/tmp"};
    pol.ro_prefixes = {};
    return pol;
}

AuthorityPolicy AuthorityPolicy::adi_guest_default() {
    AuthorityPolicy pol;
    pol.forbidden_substrings = base_forbidden_substrings();
    pol.rw_prefixes = {"/var/lib/adi", "/tmp"};
    pol.ro_prefixes = {"/etc/adi", "/proc", "/sys", "/etc/machine-id"};
    return pol;
}

const char* to_string(SideEffectClass cls) noexcept {
    switch (cls) {
        case SideEffectClass::READ_ONLY: return "read_only";
        case SideEffectClass::GUEST_COMPUTE: return "guest_compute";
        case SideEffectClass::GUEST_STATE: return "guest_state";
        case SideEffectClass::GUEST_SWE: return "guest_swe";
        case SideEffectClass::BACKEND_COGNITIVE: return "backend_cognitive";
        case SideEffectClass::HOST_MUTATION: return "host_mutation";
        case SideEffectClass::NETWORK_EGRESS: return "network_egress";
        case SideEffectClass::INPUT_ACTUATION: return "input_actuation";
        case SideEffectClass::DISPLAY_CAPTURE_HOST: return "display_capture_host";
    }
    return "host_mutation";
}

std::optional<SideEffectClass> parse_side_effect_class(std::string_view s) noexcept {
    if (s == "read_only") return SideEffectClass::READ_ONLY;
    if (s == "guest_compute") return SideEffectClass::GUEST_COMPUTE;
    if (s == "guest_state") return SideEffectClass::GUEST_STATE;
    if (s == "guest_swe") return SideEffectClass::GUEST_SWE;
    if (s == "backend_cognitive") return SideEffectClass::BACKEND_COGNITIVE;
    if (s == "host_mutation") return SideEffectClass::HOST_MUTATION;
    if (s == "network_egress") return SideEffectClass::NETWORK_EGRESS;
    if (s == "input_actuation") return SideEffectClass::INPUT_ACTUATION;
    if (s == "display_capture_host") return SideEffectClass::DISPLAY_CAPTURE_HOST;
    return std::nullopt;
}

JsonValue PolicyDecision::to_json() const {
    JsonObject obj;
    obj["allowed"] = JsonValue(allowed);
    obj["reason"] = JsonValue(reason);
    obj["action"] = JsonValue(action);
    obj["side_effect"] = JsonValue(side_effect);
    obj["budget_outcome"] = JsonValue(budget_outcome);
    obj["evidence_kind"] = JsonValue(evidence_kind);
    obj["target_path"] = target_path.empty() ? JsonValue(nullptr) : JsonValue(target_path);
    return JsonValue(std::move(obj));
}

PolicyDecision AuthorityGate::evaluate(
    std::string_view action,
    SideEffectClass side_effect,
    std::optional<std::string_view> target_path,
    BudgetOutcome budget_outcome,
    EvidenceKind evidence_kind,
    bool requires_verified_effect,
    bool has_human_or_policy_grant,
    const AuthorityPolicy* policy) {
    PolicyDecision out;
    out.action = std::string(action);
    out.side_effect = to_string(side_effect);
    out.budget_outcome = to_string(budget_outcome);
    out.evidence_kind = to_string(evidence_kind);
    if (target_path) out.target_path = std::string(*target_path);

    // 1. Core adi_cog fail-closed authorization check (UNKNOWN != ALLOW, PREDICTION != authority)
    AuthorityRequest core_req;
    core_req.action_id = out.action;
    core_req.budget_outcome = budget_outcome;
    core_req.evidence_kind = evidence_kind;
    core_req.requires_verified_effect = requires_verified_effect;
    core_req.has_human_or_policy_grant = has_human_or_policy_grant;

    const AuthorityDecision core_dec = CognitiveOperators::authorize(core_req);
    if (!core_dec.allowed) {
        out.allowed = false;
        out.reason = core_dec.reason_code;
        return out;
    }

    // 2. Host mutation, network egress, input actuation, and host display capture are unconditionally forbidden
    if (side_effect == SideEffectClass::HOST_MUTATION ||
        side_effect == SideEffectClass::NETWORK_EGRESS ||
        side_effect == SideEffectClass::INPUT_ACTUATION ||
        side_effect == SideEffectClass::DISPLAY_CAPTURE_HOST) {
        out.allowed = false;
        out.reason = std::string("forbidden_side_effect:") + out.side_effect;
        return out;
    }

    // 3. Path-level isolation check
    if (target_path && !target_path->empty()) {
        const AuthorityPolicy eff_pol = policy ? *policy : AuthorityPolicy::adi_guest_default();
        const std::string low = to_lower_copy(*target_path);
        for (const auto& bad : eff_pol.forbidden_substrings) {
            if (!bad.empty() && low.find(bad) != std::string::npos) {
                out.allowed = false;
                out.reason = std::string("forbidden_host_or_secret_path:") + bad;
                return out;
            }
        }
        if (low.find("..") != std::string::npos) {
            out.allowed = false;
            out.reason = "path_traversal_denied";
            return out;
        }

        const std::filesystem::path resolved = std::filesystem::path(*target_path).lexically_normal();
        bool in_guest_rw = false;
        for (const auto& pref : eff_pol.rw_prefixes) {
            if (is_under_prefix(resolved, pref)) {
                in_guest_rw = true;
                break;
            }
        }
        bool in_sys_ro = false;
        for (const auto& pref : eff_pol.ro_prefixes) {
            if (is_under_prefix(resolved, pref)) {
                in_sys_ro = true;
                break;
            }
        }

        if (side_effect == SideEffectClass::READ_ONLY) {
            if (!in_guest_rw && !in_sys_ro) {
                out.allowed = false;
                out.reason = "path_outside_guest_read_scope";
                return out;
            }
        } else {
            if (!in_guest_rw) {
                out.allowed = false;
                out.reason = "path_outside_guest_write_scope";
                return out;
            }
        }
    }

    out.allowed = true;
    out.reason = "allowed_guest_scope";
    return out;
}

}  // namespace adi::harness
