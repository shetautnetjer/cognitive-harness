#pragma once

#include "adi/harness/stimulus.hpp"
#include "adi/json.hpp"
#include "adi/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace adi::harness {

struct KnowledgeDocument {
    std::string doc_id{};
    std::string rel_path{};
    std::string title{};
    std::string status{"current"};  // "current" | "superseded"
    std::string superseded_by{};
    std::string source_kind{"synthetic_authorized_fixture"};
    std::string content{};
    std::string sha256{};
    std::vector<std::string> tags{};
};

struct ContextItem {
    std::string doc_id{};
    std::string rel_path{};
    std::string title{};
    std::string status{};
    std::string source_kind{};
    std::string sha256{};
    double score{0.0};
    std::string excerpt{};

    [[nodiscard]] JsonValue to_json() const;
};

struct ContextProjection {
    std::vector<ContextItem> selected_items{};
    std::uint64_t total_candidates{0};
    std::uint64_t excluded_distractor_count{0};
    std::uint64_t excluded_superseded_count{0};
    std::uint64_t total_chars{0};
    std::string projection_sha256{};

    [[nodiscard]] JsonValue to_json() const;
};

struct RelevanceProbe {
    std::size_t max_distinct_hits{0};
    double best_score{0.0};
};

struct SupersededConflict {
    std::string superseded_doc{};
    std::string current_doc{};
    std::vector<std::string> matched_obsolete_tokens{};
};

struct CatalogEntry {
    std::string rel_path{};
    std::string title{};
    std::string status{};
    std::string superseded_by{};

    [[nodiscard]] JsonValue to_json() const;
};

class KnowledgeIndex {
public:
    bool load_directory(const std::string& dir_path, std::string* err = nullptr);
    void add_document(KnowledgeDocument doc);

    [[nodiscard]] std::size_t size() const noexcept { return docs_.size(); }
    [[nodiscard]] bool provenance_verified() const noexcept { return provenance_verified_; }
    [[nodiscard]] const std::vector<KnowledgeDocument>& documents() const noexcept { return docs_; }

    // Corpus-agnostic probe to decide whether retrieval is warranted for a stimulus.
    [[nodiscard]] RelevanceProbe probe_relevance(const std::string& query) const;

    // Corpus-agnostic check for assertions matching obsolete tokens in superseded documents.
    [[nodiscard]] std::optional<SupersededConflict> detect_superseded_premise(const std::string& query) const;

    // Selective retrieval with BM25/term scoring, distractor thresholding, and supersession filtering.
    [[nodiscard]] ContextProjection select(
        const std::string& query,
        std::size_t max_docs,
        std::size_t max_chars,
        bool include_superseded = false) const;

    // Read-only catalog of corpus documents (titles/status only, never bodies).
    [[nodiscard]] std::vector<CatalogEntry> catalog() const;

private:
    std::vector<KnowledgeDocument> docs_{};
    bool provenance_verified_{false};
};

enum class EpistemicIntent : std::uint8_t {
    DIRECT_CONVERSATION = 0,
    REFLECTION_UNGROUNDED = 1,
    REFLECTION_GROUNDED = 2,
    CREATIVE_UNGROUNDED = 3,
    CREATIVE_GROUNDED = 4,
    TECHNICAL_CONCEPTUAL = 5,
    FACTUAL_POLICY_LOOKUP = 6,
    CONTRADICTION_CHECK = 7,
    EXACT_COMPUTE = 8,
    UNDERSPECIFIED_ACTION = 9,
};

[[nodiscard]] const char* to_string(EpistemicIntent intent) noexcept;

struct InfoNeedPrediction {
    EpistemicIntent epistemic_intent{EpistemicIntent::DIRECT_CONVERSATION};
    bool needs_retrieval{false};
    bool needs_premise_check{false};
    bool explicit_grounding_cue{false};
    bool superseded_premise_conflict{false};
    std::vector<std::string> predicted_sources{};
    std::vector<std::string> entity_anchor_hits{};
    Uncertainty uncertainty{};
    std::optional<double> confidence{std::nullopt};
    std::string probability_source{"uncalibrated_heuristic"};
    std::string rationale{};

    [[nodiscard]] JsonValue to_json() const;
};

class InfoNeedPredictor {
public:
    // Corpus-agnostic System 0 predictor distinguishing topical mention from concrete information need.
    [[nodiscard]] static InfoNeedPrediction predict(
        const Stimulus& stim,
        StimulusKind classified_kind,
        const KnowledgeIndex& index);
};

}  // namespace adi::harness
