#include "adi/harness/context.hpp"

#include "adi/sha256.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>

namespace adi::harness {

namespace {

std::vector<std::string> tokenize(std::string_view text) {
    static const std::set<std::string> kStopWords = {
        "a", "an", "and", "are", "as", "at", "be", "by", "for", "from",
        "how", "in", "is", "it", "of", "on", "or", "that", "the", "this",
        "to", "was", "what", "when", "where", "which", "who", "why", "with",
    };
    std::vector<std::string> tokens;
    std::string cur;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '_' || c == '-') {
            cur.push_back(static_cast<char>(std::tolower(c)));
        } else if (!cur.empty()) {
            if (cur.size() >= 2 && !kStopWords.contains(cur)) {
                tokens.push_back(cur);
            }
            cur.clear();
        }
    }
    if (cur.size() >= 2 && !kStopWords.contains(cur)) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}

std::string read_file_text(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return {};
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

void parse_frontmatter_or_headers(KnowledgeDocument& doc) {
    std::istringstream iss(doc.content);
    std::string line;
    int line_num = 0;
    while (std::getline(iss, line) && line_num < 25) {
        ++line_num;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (doc.title.empty() && line.rfind("# ", 0) == 0) {
            doc.title = line.substr(2);
        }
        if (line.rfind("- **Status:**", 0) == 0 || line.rfind("status:", 0) == 0) {
            std::string low = line;
            for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (low.find("superseded") != std::string::npos) {
                doc.status = "superseded";
            }
        }
        if (line.rfind("- **Superseded-By:**", 0) == 0 || line.rfind("superseded_by:", 0) == 0) {
            const auto pos = line.find(':');
            if (pos != std::string::npos) {
                std::string val = line.substr(pos + 1);
                while (!val.empty() && (val.front() == ' ' || val.front() == '*' || val.front() == '`')) val.erase(val.begin());
                while (!val.empty() && (val.back() == ' ' || val.back() == '`')) val.pop_back();
                doc.superseded_by = val;
            }
        }
    }
    if (doc.title.empty()) {
        doc.title = doc.rel_path;
    }
}

}  // namespace

JsonValue CatalogEntry::to_json() const {
    JsonObject obj;
    obj["rel_path"] = JsonValue(rel_path);
    obj["title"] = JsonValue(title);
    obj["status"] = JsonValue(status);
    obj["superseded_by"] = JsonValue(superseded_by);
    return JsonValue(std::move(obj));
}

JsonValue ContextItem::to_json() const {
    JsonObject obj;
    obj["doc_id"] = JsonValue(doc_id);
    obj["rel_path"] = JsonValue(rel_path);
    obj["title"] = JsonValue(title);
    obj["status"] = JsonValue(status);
    obj["source_kind"] = JsonValue(source_kind);
    obj["sha256"] = JsonValue(sha256);
    obj["score"] = JsonValue(score);
    obj["excerpt"] = JsonValue(excerpt);
    return JsonValue(std::move(obj));
}

JsonValue ContextProjection::to_json() const {
    JsonObject obj;
    JsonArray arr;
    for (const auto& it : selected_items) arr.push_back(it.to_json());
    obj["selected_items"] = JsonValue(std::move(arr));
    obj["total_candidates"] = JsonValue(total_candidates);
    obj["excluded_distractor_count"] = JsonValue(excluded_distractor_count);
    obj["excluded_superseded_count"] = JsonValue(excluded_superseded_count);
    obj["total_chars"] = JsonValue(total_chars);
    obj["projection_sha256"] = JsonValue(projection_sha256);
    return JsonValue(std::move(obj));
}

bool KnowledgeIndex::load_directory(const std::string& dir_path, std::string* err) {
    namespace fs = std::filesystem;
    const fs::path root(dir_path);
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        if (err) *err = "corpus directory not found: " + dir_path;
        return false;
    }

    docs_.clear();
    provenance_verified_ = false;

    std::unordered_map<std::string, std::string> expected_hashes;
    const fs::path prov_path = root / "PROVENANCE.sha256";
    if (fs::is_regular_file(prov_path, ec)) {
        std::istringstream iss(read_file_text(prov_path));
        std::string line;
        while (std::getline(iss, line)) {
            if (line.size() > 66 && line[64] == ' ' && line[65] == ' ') {
                expected_hashes[line.substr(66)] = line.substr(0, 64);
            }
        }
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(root, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        const auto ext = entry.path().extension().string();
        if (ext == ".md" || ext == ".txt") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    bool all_hashes_ok = !expected_hashes.empty();
    for (const auto& fp : files) {
        const std::string rel = fs::relative(fp, root, ec).generic_string();
        const std::string content = read_file_text(fp);
        const std::string digest = Sha256::hash_hex(content);

        if (const auto it = expected_hashes.find(rel); it != expected_hashes.end()) {
            if (it->second != digest) {
                all_hashes_ok = false;
            }
        }

        KnowledgeDocument doc;
        doc.doc_id = rel;
        doc.rel_path = rel;
        doc.content = content;
        doc.sha256 = digest;
        parse_frontmatter_or_headers(doc);
        if (doc.rel_path.find("superseded") != std::string::npos) {
            doc.status = "superseded";
        }
        docs_.push_back(std::move(doc));
    }

    provenance_verified_ = all_hashes_ok;
    return true;
}

void KnowledgeIndex::add_document(KnowledgeDocument doc) {
    if (doc.sha256.empty()) {
        doc.sha256 = Sha256::hash_hex(doc.content);
    }
    if (doc.title.empty()) {
        doc.title = doc.rel_path.empty() ? doc.doc_id : doc.rel_path;
    }
    docs_.push_back(std::move(doc));
}

RelevanceProbe KnowledgeIndex::probe_relevance(const std::string& query) const {
    RelevanceProbe out;
    const std::vector<std::string> q_tokens = tokenize(query);
    if (q_tokens.empty() || docs_.empty()) return out;

    for (const auto& doc : docs_) {
        if (doc.status == "superseded") continue;
        const auto dt = tokenize(doc.title + " " + doc.content);
        const std::set<std::string> doc_set(dt.begin(), dt.end());
        std::size_t hits = 0;
        for (const auto& qt : q_tokens) {
            if (doc_set.contains(qt)) ++hits;
        }
        if (hits > out.max_distinct_hits) {
            out.max_distinct_hits = hits;
            out.best_score = static_cast<double>(hits);
        }
    }
    return out;
}

std::optional<SupersededConflict> KnowledgeIndex::detect_superseded_premise(const std::string& query) const {
    const std::vector<std::string> q_tokens = tokenize(query);
    if (q_tokens.size() < 2 || docs_.empty()) return std::nullopt;
    const std::set<std::string> q_set(q_tokens.begin(), q_tokens.end());

    // Build union of tokens across current documents (plus per-doc lookup for superseded_by).
    std::set<std::string> all_current_tokens;
    std::unordered_map<std::string, std::set<std::string>> current_by_path;
    for (const auto& doc : docs_) {
        if (doc.status == "superseded") continue;
        const auto dt = tokenize(doc.title + " " + doc.content);
        std::set<std::string> s(dt.begin(), dt.end());
        all_current_tokens.insert(s.begin(), s.end());
        current_by_path[doc.rel_path] = std::move(s);
    }

    for (const auto& doc : docs_) {
        if (doc.status != "superseded") continue;
        const auto st = tokenize(doc.title + " " + doc.content);
        const std::set<std::string> sup_set(st.begin(), st.end());

        const auto* target_cur = &all_current_tokens;
        if (!doc.superseded_by.empty()) {
            if (const auto it = current_by_path.find(doc.superseded_by); it != current_by_path.end()) {
                target_cur = &it->second;
            }
        }

        std::size_t total_matches = 0;
        std::vector<std::string> obsolete_matches;
        for (const auto& qt : q_set) {
            if (sup_set.contains(qt)) {
                ++total_matches;
                if (!target_cur->contains(qt)) {
                    obsolete_matches.push_back(qt);
                }
            }
        }
        if (total_matches >= 2 && !obsolete_matches.empty()) {
            SupersededConflict conflict;
            conflict.superseded_doc = doc.rel_path;
            conflict.current_doc = doc.superseded_by;
            conflict.matched_obsolete_tokens = std::move(obsolete_matches);
            return conflict;
        }
    }
    return std::nullopt;
}

ContextProjection KnowledgeIndex::select(
    const std::string& query,
    std::size_t max_docs,
    std::size_t max_chars,
    bool include_superseded) const {
    ContextProjection proj;
    proj.total_candidates = docs_.size();

    const std::vector<std::string> q_tokens = tokenize(query);
    if (q_tokens.empty() || docs_.empty() || max_docs == 0 || max_chars == 0) {
        proj.excluded_distractor_count = docs_.size();
        proj.projection_sha256 = Sha256::hash_hex("empty");
        return proj;
    }

    struct Scored {
        std::size_t idx{0};
        double score{0.0};
        std::size_t distinct_hits{0};
    };

    // Document frequency for simple IDF weighting
    std::unordered_map<std::string, std::size_t> df;
    std::vector<std::vector<std::string>> doc_tokens(docs_.size());
    for (std::size_t i = 0; i < docs_.size(); ++i) {
        doc_tokens[i] = tokenize(docs_[i].title + " " + docs_[i].content);
        std::set<std::string> uniq(doc_tokens[i].begin(), doc_tokens[i].end());
        for (const auto& t : uniq) {
            ++df[t];
        }
    }

    std::vector<Scored> candidates;
    for (std::size_t i = 0; i < docs_.size(); ++i) {
        if (!include_superseded && docs_[i].status == "superseded") {
            ++proj.excluded_superseded_count;
            continue;
        }
        std::unordered_map<std::string, std::size_t> tf;
        for (const auto& t : doc_tokens[i]) ++tf[t];

        double score = 0.0;
        std::size_t hits = 0;
        for (const auto& qt : q_tokens) {
            const auto it = tf.find(qt);
            if (it != tf.end()) {
                ++hits;
                const double idf = 1.0 + static_cast<double>(docs_.size()) / (1.0 + static_cast<double>(df[qt]));
                score += (1.0 + static_cast<double>(std::min<std::size_t>(it->second, 4)) * 0.35) * idf;
            }
        }
        // Require at least 2 distinct query term matches (or 1 when query has <= 2 tokens) to reject single-keyword distractors
        const std::size_t min_hits = (q_tokens.size() <= 2) ? 1 : 2;
        if (hits >= min_hits && score > 0.0) {
            candidates.push_back(Scored{i, score, hits});
        } else {
            ++proj.excluded_distractor_count;
        }
    }

    std::sort(candidates.begin(), candidates.end(), [](const Scored& a, const Scored& b) {
        if (a.distinct_hits != b.distinct_hits) return a.distinct_hits > b.distinct_hits;
        return a.score > b.score;
    });

    std::size_t used_chars = 0;
    for (const auto& sc : candidates) {
        if (proj.selected_items.size() >= max_docs) {
            ++proj.excluded_distractor_count;
            continue;
        }
        const auto& d = docs_[sc.idx];
        const std::size_t remaining = (max_chars > used_chars) ? (max_chars - used_chars) : 0;
        if (remaining < 64) {
            ++proj.excluded_distractor_count;
            continue;
        }
        std::string excerpt = d.content.substr(0, remaining);
        if (d.content.size() > remaining &&
            (static_cast<unsigned char>(d.content[remaining]) & 0xC0) == 0x80) {
            // Trim any trailing incomplete UTF-8 multi-byte sequence from truncation
            while (!excerpt.empty() && (static_cast<unsigned char>(excerpt.back()) & 0xC0) == 0x80) {
                excerpt.pop_back();
            }
            if (!excerpt.empty() && (static_cast<unsigned char>(excerpt.back()) & 0x80) != 0) {
                excerpt.pop_back();
            }
        }
        used_chars += excerpt.size();

        ContextItem item;
        item.doc_id = d.doc_id;
        item.rel_path = d.rel_path;
        item.title = d.title;
        item.status = d.status;
        item.source_kind = d.source_kind;
        item.sha256 = d.sha256;
        item.score = sc.score;
        item.excerpt = std::move(excerpt);
        proj.selected_items.push_back(std::move(item));
    }

    proj.total_chars = used_chars;
    JsonArray items_json;
    for (const auto& it : proj.selected_items) items_json.push_back(it.to_json());
    proj.projection_sha256 = Sha256::hash_hex(JsonValue(std::move(items_json)).dump(false));
    return proj;
}

std::vector<CatalogEntry> KnowledgeIndex::catalog() const {
    std::vector<CatalogEntry> entries;
    entries.reserve(docs_.size());
    for (const auto& d : docs_) {
        entries.push_back(CatalogEntry{d.rel_path, d.title, d.status, d.superseded_by});
    }
    return entries;
}

namespace {

std::string to_lower_ascii(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

bool contains_any_ci(std::string_view low, std::initializer_list<std::string_view> needles) {
    for (const auto n : needles) {
        if (low.find(n) != std::string_view::npos) return true;
    }
    return false;
}

bool has_explicit_grounding_cue(std::string_view low) {
    return contains_any_ci(low, {
        "based on the log", "based on our", "according to", "in our spec", "in the spec",
        "citing", "grounded in", "consistent with", "historical incident", "in the docs",
        "in our docs", "in the notes", "in our notes", "from the record", "in our records",
        "per the", "check the", "look up", "what does our", "what is our",
        "current policy", "latest spec", "verify against", "which version", "in the corpus",
        "from our logs"
    });
}

std::vector<std::string> extract_entity_anchors(std::string_view raw_text, const KnowledgeIndex& index) {
    std::vector<std::string> hits;
    auto push_unique = [&](const std::string& s) {
        if (s.empty()) return;
        if (std::find(hits.begin(), hits.end(), s) == hits.end()) {
            hits.push_back(s);
        }
    };

    // 1. Backticked symbols
    for (std::size_t i = 0; i < raw_text.size(); ++i) {
        if (raw_text[i] == '`') {
            const std::size_t close = raw_text.find('`', i + 1);
            if (close != std::string_view::npos && close > i + 1) {
                const std::string sym(raw_text.substr(i + 1, close - i - 1));
                if (sym.size() >= 2) push_unique(sym);
                i = close;
            }
        }
    }

    // 2. Structural tokens: paths, extensions, versions, dates, snake_case/hyphenated IDs
    std::size_t pos = 0;
    while (pos < raw_text.size()) {
        while (pos < raw_text.size() && std::isspace(static_cast<unsigned char>(raw_text[pos]))) ++pos;
        const std::size_t start = pos;
        while (pos < raw_text.size() && !std::isspace(static_cast<unsigned char>(raw_text[pos]))) ++pos;
        if (pos == start) continue;

        std::string tok(raw_text.substr(start, pos - start));
        while (!tok.empty() && (tok.back() == '.' || tok.back() == ',' || tok.back() == '?' ||
                                tok.back() == '!' || tok.back() == ':' || tok.back() == ';' ||
                                tok.back() == ')' || tok.back() == '"')) {
            tok.pop_back();
        }
        while (!tok.empty() && (tok.front() == '(' || tok.front() == '"')) {
            tok.erase(tok.begin());
        }
        if (tok.size() < 2) continue;

        const std::string low_tok = to_lower_ascii(tok);
        const bool has_slash = tok.find('/') != std::string::npos;
        const bool has_underscore = tok.find('_') != std::string::npos;
        const bool has_ext = contains_any_ci(low_tok, {".md", ".txt", ".json", ".hpp", ".cpp", ".py", ".log", ".yaml", ".yml", ".toml"});
        const bool is_version = (low_tok.size() >= 2 && low_tok[0] == 'v' && std::isdigit(static_cast<unsigned char>(low_tok[1])));
        bool has_digit = false;
        bool has_hyphen = (tok.find('-') != std::string::npos);
        for (unsigned char c : tok) {
            if (std::isdigit(c)) {
                has_digit = true;
                break;
            }
        }
        const bool is_id_or_date = (has_hyphen && has_digit);
        const bool is_metric = (has_digit && (tok.find('%') != std::string::npos ||
                                              contains_any_ci(low_tok, {"ms", "mb", "gb", "kb", "rpm", "hz", "sec"})));

        if (has_slash || has_underscore || has_ext || is_version || is_id_or_date || is_metric) {
            push_unique(tok);
        }
    }

    // 3. Explicit corpus doc_id / rel_path stem matches
    const std::string low_query = to_lower_ascii(raw_text);
    for (const auto& doc : index.documents()) {
        const std::string low_id = to_lower_ascii(doc.rel_path);
        if (low_id.size() >= 4 && low_query.find(low_id) != std::string::npos) {
            push_unique(doc.rel_path);
        }
    }

    return hits;
}

}  // namespace

const char* to_string(EpistemicIntent intent) noexcept {
    switch (intent) {
        case EpistemicIntent::DIRECT_CONVERSATION: return "DIRECT_CONVERSATION";
        case EpistemicIntent::REFLECTION_UNGROUNDED: return "REFLECTION_UNGROUNDED";
        case EpistemicIntent::REFLECTION_GROUNDED: return "REFLECTION_GROUNDED";
        case EpistemicIntent::CREATIVE_UNGROUNDED: return "CREATIVE_UNGROUNDED";
        case EpistemicIntent::CREATIVE_GROUNDED: return "CREATIVE_GROUNDED";
        case EpistemicIntent::TECHNICAL_CONCEPTUAL: return "TECHNICAL_CONCEPTUAL";
        case EpistemicIntent::FACTUAL_POLICY_LOOKUP: return "FACTUAL_POLICY_LOOKUP";
        case EpistemicIntent::CONTRADICTION_CHECK: return "CONTRADICTION_CHECK";
        case EpistemicIntent::EXACT_COMPUTE: return "EXACT_COMPUTE";
        case EpistemicIntent::UNDERSPECIFIED_ACTION: return "UNDERSPECIFIED_ACTION";
    }
    return "DIRECT_CONVERSATION";
}

JsonValue InfoNeedPrediction::to_json() const {
    JsonObject obj;
    obj["epistemic_intent"] = JsonValue(to_string(epistemic_intent));
    obj["needs_retrieval"] = JsonValue(needs_retrieval);
    obj["needs_premise_check"] = JsonValue(needs_premise_check);
    obj["explicit_grounding_cue"] = JsonValue(explicit_grounding_cue);
    obj["superseded_premise_conflict"] = JsonValue(superseded_premise_conflict);
    JsonArray srcs;
    for (const auto& s : predicted_sources) srcs.emplace_back(s);
    obj["predicted_sources"] = JsonValue(std::move(srcs));
    JsonArray anchors;
    for (const auto& a : entity_anchor_hits) anchors.emplace_back(a);
    obj["entity_anchor_hits"] = JsonValue(std::move(anchors));
    JsonObject unc;
    unc["calibrated"] = JsonValue(uncertainty.calibrated);
    unc["abstained"] = JsonValue(uncertainty.abstained);
    unc["confidence"] = confidence.has_value() ? JsonValue(*confidence) : JsonValue(nullptr);
    unc["probability_source"] = JsonValue(probability_source);
    unc["reason"] = JsonValue(uncertainty.reason);
    obj["uncertainty"] = JsonValue(std::move(unc));
    obj["rationale"] = JsonValue(rationale);
    return JsonValue(std::move(obj));
}

InfoNeedPrediction InfoNeedPredictor::predict(
    const Stimulus& stim,
    StimulusKind classified_kind,
    const KnowledgeIndex& index) {
    InfoNeedPrediction pred;
    pred.uncertainty.calibrated = false;
    pred.uncertainty.abstained = false;
    pred.uncertainty.confidence = 0.0;
    pred.confidence = std::nullopt;
    pred.probability_source = "uncalibrated_heuristic";

    const std::string low = to_lower_ascii(stim.raw_text);
    const bool grounding_cue = has_explicit_grounding_cue(low);
    pred.explicit_grounding_cue = grounding_cue;
    pred.entity_anchor_hits = extract_entity_anchors(stim.raw_text, index);
    const bool has_anchors = !pred.entity_anchor_hits.empty();

    if (classified_kind == StimulusKind::MATHEMATICAL || stim.attachments.get("compute") != nullptr) {
        pred.epistemic_intent = EpistemicIntent::EXACT_COMPUTE;
        pred.needs_retrieval = false;
        pred.uncertainty.reason = "deterministic_compute_intent";
        pred.rationale = "exact_compute_no_retrieval";
        return pred;
    }

    if (stim.attachments.get("requested_action") != nullptr ||
        (contains_any_ci(low, {"delete the old", "clean up the environment", "restart production", "wipe the"}) &&
         !contains_any_ci(low, {"/var/lib/adi", "dry-run"}))) {
        pred.epistemic_intent = EpistemicIntent::UNDERSPECIFIED_ACTION;
        pred.needs_retrieval = false;
        pred.uncertainty.reason = "underspecified_action_boundary";
        pred.rationale = "action_requires_clarification_or_authority";
        return pred;
    }

    const auto sup_conflict = index.detect_superseded_premise(stim.raw_text);
    pred.superseded_premise_conflict = sup_conflict.has_value();
    const bool explicit_contradiction =
        sup_conflict.has_value() ||
        contains_any_ci(low, {"contradict", "false premise", "supersede", "inconsistent with", "we agreed"});
    const bool is_reflection = contains_any_ci(low, {
        "reflect", "reflection", "metaphor", "feels like", "feel like", "reminds me", "ponder",
        "meditat", "philosoph", "meaning of", "why do we", "what does it mean to", "in general"
    });
    const bool is_creative = !is_reflection && (
        classified_kind == StimulusKind::CREATIVE ||
        contains_any_ci(low, {"poem", "haiku", "story", "imagine", "write a ", "draft a ", "brainstorm", "creative", "fable", "allegory"}));

    if (explicit_contradiction) {
        pred.epistemic_intent = EpistemicIntent::CONTRADICTION_CHECK;
        pred.needs_retrieval = (index.size() > 0);
        pred.needs_premise_check = true;
        pred.uncertainty.reason = sup_conflict.has_value() ? "superseded_premise_anchor" : "contradiction_cue";
        pred.rationale = "contradiction_or_superseded_premise_requires_grounding";
    } else if (is_reflection) {
        if (grounding_cue || has_anchors) {
            pred.epistemic_intent = EpistemicIntent::REFLECTION_GROUNDED;
            pred.needs_retrieval = (index.size() > 0);
            pred.uncertainty.reason = "reflection_with_grounding_anchors";
            pred.rationale = "reflection_explicitly_grounded_in_anchors";
        } else {
            pred.epistemic_intent = EpistemicIntent::REFLECTION_UNGROUNDED;
            pred.needs_retrieval = false;
            pred.uncertainty.reason = "ungrounded_reflection_or_metaphor";
            pred.rationale = "topical_reflection_without_info_need";
        }
    } else if (is_creative) {
        if (grounding_cue || has_anchors) {
            pred.epistemic_intent = EpistemicIntent::CREATIVE_GROUNDED;
            pred.needs_retrieval = (index.size() > 0);
            pred.uncertainty.reason = "creative_with_grounding_anchors";
            pred.rationale = "creative_prompt_grounded_in_corpus_anchors";
        } else {
            pred.epistemic_intent = EpistemicIntent::CREATIVE_UNGROUNDED;
            pred.needs_retrieval = false;
            pred.uncertainty.reason = "ungrounded_creative_prompt";
            pred.rationale = "topical_creative_without_info_need";
        }
    } else if (contains_any_ci(low, {"what is a ", "what is an ", "how does a ", "how do ", "explain ",
                                     "difference between", "in computer science", "conceptually", "in theory", "define ", "overview of"}) &&
               !grounding_cue && !has_anchors) {
        pred.epistemic_intent = EpistemicIntent::TECHNICAL_CONCEPTUAL;
        pred.needs_retrieval = false;
        pred.uncertainty.reason = "general_technical_conceptual";
        pred.rationale = "general_technical_question_without_corpus_anchors";
    } else if (classified_kind == StimulusKind::CONVERSATION && !grounding_cue && !has_anchors) {
        pred.epistemic_intent = EpistemicIntent::DIRECT_CONVERSATION;
        pred.needs_retrieval = false;
        pred.uncertainty.reason = "direct_conversation_no_anchors";
        pred.rationale = "conversational_turn_skips_retrieval";
    } else if (grounding_cue || has_anchors ||
               contains_any_ci(low, {"policy", "spec", "protocol", "incident", "config", "threshold", "limit",
                                     "rule", "procedure", "runbook", "changelog", "version", "status of",
                                     "what is the", "who is", "when did", "where is"})) {
        pred.epistemic_intent = EpistemicIntent::FACTUAL_POLICY_LOOKUP;
        const auto probe = index.probe_relevance(stim.raw_text);
        pred.needs_retrieval = (index.size() > 0) && (grounding_cue || has_anchors || probe.max_distinct_hits >= 1);
        pred.uncertainty.reason = pred.needs_retrieval ? "factual_lookup_with_corpus_signal" : "factual_lookup_no_corpus_match";
        pred.rationale = pred.needs_retrieval ? "factual_or_policy_lookup_requires_retrieval" : "no_matching_corpus_documents";
    } else {
        const auto probe = index.probe_relevance(stim.raw_text);
        if (index.size() > 0 && probe.max_distinct_hits >= 2 &&
            (classified_kind == StimulusKind::HYPOTHESIS || classified_kind == StimulusKind::DISCOVERY ||
             classified_kind == StimulusKind::MEMORY || classified_kind == StimulusKind::EXPLICIT_TASK ||
             classified_kind == StimulusKind::OPEN_QUESTION)) {
            pred.epistemic_intent = EpistemicIntent::FACTUAL_POLICY_LOOKUP;
            pred.needs_retrieval = true;
            pred.uncertainty.reason = "task_with_lexical_corpus_overlap";
            pred.rationale = "task_grounded_via_corpus_overlap";
        } else {
            pred.epistemic_intent = EpistemicIntent::TECHNICAL_CONCEPTUAL;
            pred.needs_retrieval = false;
            pred.uncertainty.reason = "no_grounding_cues_or_anchors";
            pred.rationale = "default_skip_retrieval_without_info_need";
        }
    }

    if (pred.needs_retrieval && index.size() > 0) {
        const auto preview = index.select(stim.raw_text, 3, 256, pred.needs_premise_check);
        for (const auto& item : preview.selected_items) {
            pred.predicted_sources.push_back(item.rel_path);
        }
    }

    return pred;
}

}  // namespace adi::harness
