#pragma once

#include "adi/harness/authority.hpp"
#include "adi/harness/context.hpp"
#include "adi/harness/identity.hpp"
#include "adi/harness/provider.hpp"
#include "adi/harness/state.hpp"
#include "adi/harness/stimulus.hpp"
#include "adi/json.hpp"
#include "adi/math_faculties.hpp"
#include "adi/operators.hpp"

#include <cstdint>
#include <optional>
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
    QUERY_ENV_STATE = 13,
    DIFF_ENV_STATE = 14,
    INSPECT_VISUAL_REGION = 15,
    RUN_SELECTIVE_OCR = 16,
    CORRELATE_MODALITIES = 17,
    WATCH_EXPECTATION = 18,
    REOPEN_PROVENANCE = 19,
    PLAN_WORK = 20,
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

enum class StopReason : std::uint8_t {
    NONE = 0,
    SUFFICIENT = 1,
    SUFFICIENT_AFTER_FEEDBACK = 2,
    NO_NEW_EVIDENCE = 3,
    BUDGET_EXHAUSTED = 4,
    PROVIDER_UNAVAILABLE = 5,
    DETERMINISTIC_RESOLVED = 6,
};

[[nodiscard]] const char* to_string(StopReason reason) noexcept;

struct EpisodeNode {
    std::string node_id{};
    std::string kind{};
    std::uint64_t cycle{1};
    std::string status{"executed"};
    std::string detail{};

    [[nodiscard]] JsonValue to_json() const;
};

struct EpisodeEdge {
    std::string from_node{};
    std::string to_node{};
    std::string relation{};
    std::uint64_t cycle{1};

    [[nodiscard]] JsonValue to_json() const;
};

struct EpisodeGraphIR {
    std::vector<EpisodeNode> nodes{};
    std::vector<EpisodeEdge> edges{};
    std::uint64_t cycles_executed{0};
    std::uint64_t max_cycles{1};
    StopReason stop_reason{StopReason::NONE};

    [[nodiscard]] JsonValue to_json() const;
};

struct DeliberativeFeedback {
    std::uint64_t cycle{1};
    std::string directive{};
    std::string query{};
    bool include_superseded{false};
    std::size_t new_docs_added{0};
    std::string detail{};

    [[nodiscard]] JsonValue to_json() const;
};

struct CandidateLesson {
    std::string lesson_id{};
    std::string summary{};
    std::vector<std::string> evidence_refs{};
    bool auto_apply{false};
    bool auto_promote{false};

    [[nodiscard]] JsonValue to_json() const;
};

struct CognitiveResidual {
    std::string kind{};  // "evidence" | "knowledge" | "logical" | "allocation"
    std::string observed_discrepancy{};
    std::vector<std::string> evidence_refs{};

    [[nodiscard]] JsonValue to_json() const;
};

struct NativeComputation {
    std::string op{};
    std::string input_summary{};
    std::string result_text{};
    bool ok{false};
    std::string error_code{};
    std::string source{"pre_deliberation"};  // "structured_attachment" | "pre_deliberation" | "model_directed"

    [[nodiscard]] JsonValue to_json() const;
};

struct EnvAccounting {
    std::uint64_t env_queries{0};
    std::uint64_t targeted_roi_inspections{0};
    std::uint64_t full_screenshot_requests{0};

    [[nodiscard]] JsonValue to_json() const;
};

struct EnvFacultyCallResult {
    bool ok{false};
    std::string op{};
    std::string error{};
    JsonValue payload{nullptr};
    bool is_roi_inspection{false};
    bool is_full_screenshot{false};
};

class IEnvFacultyDispatcher {
public:
    virtual ~IEnvFacultyDispatcher() = default;
    [[nodiscard]] virtual EnvFacultyCallResult dispatch(const std::string& action, const JsonValue& params) = 0;
};

struct TurnResult {
    JsonValue work_plan{nullptr};
    bool ok{true};
    OutcomeKind outcome_kind{OutcomeKind::NO_OP};
    std::string response_text{};
    Uncertainty uncertainty{};
    std::optional<double> confidence{std::nullopt};
    std::string probability_source{"uncalibrated_heuristic"};
    CognitiveProposal proposal{};
    InfoNeedPrediction info_need_prediction{};
    AdvisoryDecision advisory_decision{};
    IdentityProjection identity{};
    ContextProjection context_projection{};
    PremiseCheckResult premise_check{};
    std::vector<IntellectualQuestion> generated_questions{};
    std::vector<IntellectualQuestion> resolved_questions{};
    std::vector<CognitiveResidual> cognitive_residuals{};
    std::vector<NativeComputation> native_computations{};
    std::vector<JsonValue> env_observations{};
    EnvAccounting env_accounting{};
    std::vector<PolicyDecision> authority_decisions{};
    std::vector<JsonValue> external_actions{};
    TurnTrace trace{};
    EpisodeGraphIR graph_ir{};
    std::vector<DeliberativeFeedback> feedback_events{};
    std::vector<CandidateLesson> candidate_lessons{};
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

    void set_advisory_provider(IProviderBackend* advisory_provider) noexcept {
        advisory_provider_ = advisory_provider;
    }

    void set_identity(IdentityProjection identity) noexcept {
        identity_ = std::move(identity);
    }

    void set_env_dispatcher(IEnvFacultyDispatcher* dispatcher) noexcept {
        env_dispatcher_ = dispatcher;
    }

    [[nodiscard]] const IdentityProjection& identity() const noexcept { return identity_; }

    [[nodiscard]] TurnResult process_stimulus(const Stimulus& stim, const ResourceBudget& budget);
    [[nodiscard]] const CognitiveState& state() const noexcept { return state_; }
    [[nodiscard]] CognitiveState& mutable_state() noexcept { return state_; }
    [[nodiscard]] const KnowledgeIndex& index() const noexcept { return index_; }

private:
    CognitiveState state_;
    KnowledgeIndex index_;
    IProviderBackend& provider_;
    IProviderBackend* advisory_provider_{nullptr};
    IEnvFacultyDispatcher* env_dispatcher_{nullptr};
    IdentityProjection identity_{};
};

}  // namespace adi::harness
