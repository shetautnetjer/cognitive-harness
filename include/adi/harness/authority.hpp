#pragma once

#include "adi/json.hpp"
#include "adi/operators.hpp"
#include "adi/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace adi::harness {

enum class SideEffectClass : std::uint8_t {
    READ_ONLY = 0,
    GUEST_COMPUTE = 1,
    GUEST_STATE = 2,
    GUEST_SWE = 3,
    BACKEND_COGNITIVE = 4,
    HOST_MUTATION = 5,
    NETWORK_EGRESS = 6,
    INPUT_ACTUATION = 7,
    DISPLAY_CAPTURE_HOST = 8,
};

[[nodiscard]] const char* to_string(SideEffectClass cls) noexcept;
[[nodiscard]] std::optional<SideEffectClass> parse_side_effect_class(std::string_view s) noexcept;

struct AuthorityPolicy {
    std::vector<std::string> forbidden_substrings{};
    std::vector<std::string> rw_prefixes{};
    std::vector<std::string> ro_prefixes{};

    [[nodiscard]] static AuthorityPolicy default_restricted();
    [[nodiscard]] static AuthorityPolicy adi_guest_default();
};

struct PolicyDecision {
    bool allowed{false};
    std::string reason{};
    std::string action{};
    std::string side_effect{};
    std::string budget_outcome{};
    std::string evidence_kind{};
    std::string target_path{};

    [[nodiscard]] JsonValue to_json() const;
};

class AuthorityGate {
public:
    // Fail-closed C++20 authority enforcement porting guest/policy.py + adi::CognitiveOperators::authorize.
    [[nodiscard]] static PolicyDecision evaluate(
        std::string_view action,
        SideEffectClass side_effect,
        std::optional<std::string_view> target_path = std::nullopt,
        BudgetOutcome budget_outcome = BudgetOutcome::ALLOW,
        EvidenceKind evidence_kind = EvidenceKind::DIRECT_OBSERVATION,
        bool requires_verified_effect = false,
        bool has_human_or_policy_grant = true,
        const AuthorityPolicy* policy = nullptr);
};

}  // namespace adi::harness
