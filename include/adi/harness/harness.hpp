#pragma once

#include "adi/harness/authority.hpp"
#include "adi/harness/context.hpp"
#include "adi/harness/provider.hpp"
#include "adi/harness/state.hpp"
#include "adi/harness/stimulus.hpp"
#include "adi/json.hpp"
#include "adi/operators.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace adi::harness {

enum class FacultyOp : std::uint8_t {
    NO_OP = 0,
    DIRECT_ANSWER = 1,
    EXACT_COMPUTE = 2,
    OBSERVE_STATE = 3,
    COMPARE_VIEWS = 4,
    SELECTIVE_RETRIEVE = 5,
    PREMISE_CHECK = 6,
    HYPOTHESIS_BRANCH = 7,
    VERIFY_EFFECT = 8,
    CLARIFY = 9,
    ABSTAIN = 10,
    PROVIDER_INFER = 11,
    EXTERNAL_ACTION = 12,
};

[[nodiscard]] const char* to_string(FacultyOp op) noexcept;

struct TraceNode {
    std::string node_id{};
    FacultyOp op{FacultyOp::NO_OP};
    std::string status{"executed"};  // "executed" | "skipped" | "denied"
    std::string detail{};
    std::string input_sha256{};
    std::string output_sha256{};

    [[nodiscard]] JsonValue to_json() const;
};

struct TurnTrace {
    std::string stimulus_id{};
    std::vector<TraceNode> executed_ops{};
    std::vector<std::string> skipped_ops{};
    std::uint64_t unnecessary_ops_count{0};

    [[nodiscard]] JsonValue to_json() const;
};

struct PremiseCheckResult {
    bool false_premise_detected{false};
    std::vector<std::string> flags{};
    std::vector<std::string> evidence_refs{};
    std::string detail{};

    [[nodiscard]] JsonValue to_json() const;
};

struct CognitiveProposal {
    StimulusKind classified_kind{StimulusKind::UNKNOWN};
    OutcomeKind outcome_kind{OutcomeKind::NO_OP};
    std::vector<FacultyOp> selected_faculties{};
    std::vector<std::string> skipped_faculties{};
    bool requires_provider{false};
    std::string rationale{};

    [[nodiscard]] JsonValue to_json() const;
};

struct TurnResult {
    bool ok{true};
    OutcomeKind outcome_kind{OutcomeKind::NO_OP};
    std::string response_text{};
    Uncertainty uncertainty{};
    CognitiveProposal proposal{};
    ContextProjection context_projection{};
    PremiseCheckResult premise_check{};
    std::vector<IntellectualQuestion> generated_questions{};
    std::vector<PolicyDecision> authority_decisions{};
    std::vector<JsonValue> external_actions{};
    TurnTrace trace{};
    CostAccounting cost{};
    std::string error{};

    [[nodiscard]] JsonValue to_json() const;
};

class CognitiveHarness {
public:
    CognitiveHarness(
        CognitiveState state,
        KnowledgeIndex index,
        IProviderBackend& provider);

    [[nodiscard]] TurnResult process_stimulus(const Stimulus& stim, const ResourceBudget& budget);
    [[nodiscard]] const CognitiveState& state() const noexcept { return state_; }
    [[nodiscard]] CognitiveState& mutable_state() noexcept { return state_; }
    [[nodiscard]] const KnowledgeIndex& index() const noexcept { return index_; }

private:
    CognitiveState state_;
    KnowledgeIndex index_;
    IProviderBackend& provider_;
};

}  // namespace adi::harness
