#pragma once

#include "adi/json.hpp"
#include "adi/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace adi::harness {

struct InterruptedRecord {
    std::string request_id{};
    std::string status{};
    std::string error{};
    bool auto_replay{false};
    std::string timestamp_utc{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<InterruptedRecord> from_json(const JsonValue& val);
};

struct TurnSummary {
    std::string stimulus_id{};
    std::string outcome_kind{};
    std::string prompt_sha256{};
    std::string timestamp_utc{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<TurnSummary> from_json(const JsonValue& val);
};

struct Continuation {
    std::string thread_id{};
    RunGeneration run_generation{1};
    AttemptGeneration attempt_generation{1};
    Epoch epoch{1};
    bool conservative_recovery{true};
    bool auto_replay{false};
    std::vector<InterruptedRecord> interrupted_requests{};
    std::vector<TurnSummary> completed_turns{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<Continuation> from_json(const JsonValue& val);
};

struct IntellectualQuestion {
    std::string question_id{};
    std::string question{};
    std::string hypothesis{};
    std::string null_hypothesis{};
    std::vector<std::string> evidence_refs{};
    std::string status{"open"};  // "open" | "investigating" | "resolved" | "deferred"
    std::optional<double> expected_info_gain{std::nullopt};
    std::string probability_source{"uncalibrated_heuristic"};
    std::string resolution_summary{};
    std::vector<std::string> resolution_evidence_refs{};
    std::string resolved_utc{};
    std::string resolved_by_stimulus_id{};
    std::string created_provider{};
    std::string resolved_provider{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<IntellectualQuestion> from_json(const JsonValue& val);
};

// Reuses aya-decisions typed contract: choice questions require "none_of_these",
// and probability_source distinguishes deterministic, model, and stated confidences.
struct DecisionQuestion {
    std::string question_id{};
    std::string kind{"choice"};  // "choice" | "yes_no" | "score"
    std::string prompt{};
    std::vector<std::string> options{};
    std::string instructions{};

    [[nodiscard]] std::vector<std::string> lint_warnings() const;
    [[nodiscard]] JsonValue to_json() const;
};

struct DecisionAnswer {
    std::string question_id{};
    std::string status{"not_run"};  // "answered" | "not_run" | "refused" | "error"
    std::string selected_option{};
    double probability{0.0};
    std::string probability_source{"deterministic"};  // "deterministic" | "model" | "stated"

    [[nodiscard]] bool is_answered() const noexcept { return status == "answered"; }
    [[nodiscard]] JsonValue to_json() const;
};

enum class AllocMode : std::uint8_t {
    LEXICAL = 0,
    INTENT = 1,
    ADVISORY = 2,
    RECURRENT = 3,
};

[[nodiscard]] const char* to_string(AllocMode mode) noexcept;
[[nodiscard]] AllocMode parse_alloc_mode(std::string_view s) noexcept;

struct ResourceBudget {
    std::uint64_t max_llm_calls{1};
    std::uint64_t max_retrieval_docs{4};
    std::uint64_t max_context_chars{6000};
    std::uint64_t timeout_ms{60000};
    AllocMode alloc_mode{AllocMode::INTENT};
    std::uint64_t max_cycles{2};
    std::uint64_t initial_max_docs{0};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static ResourceBudget from_json(const JsonValue& val);
};

struct CostAccounting {
    std::uint64_t llm_calls{0};
    std::uint64_t retrieval_calls{0};
    std::uint64_t compute_ops{0};
    double wall_ms{0.0};
    std::uint64_t prompt_chars{0};
    std::uint64_t completion_chars{0};
    std::uint64_t input_tokens{0};
    std::uint64_t output_tokens{0};
    std::uint64_t cached_read_tokens{0};
    std::uint64_t thought_tokens{0};
    std::uint64_t total_tokens{0};
    std::uint64_t observed_tool_calls{0};

    [[nodiscard]] JsonValue to_json() const;
};

struct CognitiveState {
    std::string format_version{"1.0"};
    std::string runtime_id{"adi-genesis-internal-aya"};
    Continuation continuation{};
    std::vector<IntellectualQuestion> open_questions{};
    std::string updated_utc{};
    std::string content_sha256{};

    [[nodiscard]] JsonValue to_json_body() const;
    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<CognitiveState> from_json(const JsonValue& val, std::string* err = nullptr);

    [[nodiscard]] static std::optional<CognitiveState> load_file(const std::string& path, std::string* err = nullptr);
    [[nodiscard]] bool save_file(const std::string& path, std::string* err = nullptr) const;
};

}  // namespace adi::harness
