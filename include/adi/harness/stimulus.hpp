#pragma once

#include "adi/json.hpp"
#include "adi/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace adi::harness {

enum class StimulusKind : std::uint8_t {
    CONVERSATION = 0,
    OBSERVATION = 1,
    DISCOVERY = 2,
    CONTRADICTION = 3,
    MEMORY = 4,
    ENVIRONMENTAL_CHANGE = 5,
    MATHEMATICAL = 6,
    CREATIVE = 7,
    HYPOTHESIS = 8,
    EXPLICIT_TASK = 9,
    OPEN_QUESTION = 10,
    UNKNOWN = 11,
};

enum class OutcomeKind : std::uint8_t {
    DIRECT_CONVERSATION = 0,
    UNDERSTANDING = 1,
    REFLECTION = 2,
    CREATIVE_EXPLORATION = 3,
    HYPOTHESIS_FORMATION = 4,
    EXACT_COMPUTATION = 5,
    INDEPENDENT_INSIGHT = 6,
    CLARIFICATION = 7,
    ABSTENTION = 8,
    PREMISE_CHALLENGE = 9,
    AUTHORIZED_ACTION = 10,
    NO_OP = 11,
    DEFERRED = 12,
};

[[nodiscard]] const char* to_string(StimulusKind kind) noexcept;
[[nodiscard]] StimulusKind parse_stimulus_kind(std::string_view s) noexcept;
[[nodiscard]] const char* to_string(OutcomeKind kind) noexcept;
[[nodiscard]] OutcomeKind parse_outcome_kind(std::string_view s) noexcept;

struct Stimulus {
    std::string stimulus_id{"stim-1"};
    StimulusKind kind{StimulusKind::UNKNOWN};
    std::string raw_text{};
    JsonValue attachments{nullptr};
    std::string source_scope{"user_session"};
    std::string timestamp_utc{};
    Provenance provenance{};

    [[nodiscard]] JsonValue to_json() const;
    [[nodiscard]] static std::optional<Stimulus> from_json(const JsonValue& val, std::string* err = nullptr);
};

// Heuristic, non-authoritative stimulus classifier used only for selective faculty routing.
[[nodiscard]] StimulusKind classify_stimulus(const Stimulus& stim);

}  // namespace adi::harness
