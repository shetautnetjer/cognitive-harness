#pragma once

#include "adi/json.hpp"
#include "adi/types.hpp"

#include <cstdint>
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

private:
    std::vector<KnowledgeDocument> docs_{};
    bool provenance_verified_{false};
};

}  // namespace adi::harness
