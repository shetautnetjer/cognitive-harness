#include "adi/harness/identity.hpp"

#include "adi/sha256.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace adi::harness {

namespace {

std::optional<std::string> read_file_exact(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return std::nullopt;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

bool contains_hermes_ref(std::string_view text) {
    std::string low;
    low.reserve(text.size());
    for (unsigned char c : text) {
        low.push_back(static_cast<char>(std::tolower(c)));
    }
    return low.find(".hermes") != std::string::npos ||
           low.find("hermes/soul") != std::string::npos;
}

std::string trim_copy(std::string_view sv) {
    std::size_t b = 0;
    while (b < sv.size() && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    std::size_t e = sv.size();
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

}  // namespace

JsonValue IdentityProjection::to_json() const {
    JsonObject obj;
    obj["loaded"] = JsonValue(loaded);
    obj["runtime_id"] = JsonValue(runtime_id);
    obj["activation_status"] = JsonValue(activation_status);
    obj["manifest_sha256"] = JsonValue(manifest_sha256);
    obj["prompt_chars"] = JsonValue(prompt_chars);
    obj["provider_is_identity"] = JsonValue(provider_is_identity);
    return JsonValue(std::move(obj));
}

std::optional<IdentityProjection> IdentityProjection::load(
    const std::string& identity_dir,
    const std::string& manifest_path,
    std::string* err) {
    namespace fs = std::filesystem;

    const auto manifest_raw = read_file_exact(manifest_path);
    if (!manifest_raw) {
        if (err) *err = "cannot_open_runtime_identity_manifest: " + manifest_path;
        return std::nullopt;
    }
    if (contains_hermes_ref(*manifest_raw)) {
        if (err) *err = "forbidden_hermes_reference_in_manifest";
        return std::nullopt;
    }

    std::string parse_err;
    const auto parsed = JsonValue::parse(*manifest_raw, &parse_err);
    if (!parsed || !parsed->is_object()) {
        if (err) *err = "invalid_runtime_identity_json: " + parse_err;
        return std::nullopt;
    }

    const auto* prot = parsed->get("protected_authority");
    if (!prot || !prot->is_object() || !prot->get_bool("hermes_soul_excluded", false)) {
        if (err) *err = "hermes_soul_excluded_not_true";
        return std::nullopt;
    }

    const auto* logical = parsed->get("logical_identity");
    const auto* proj_files = logical ? logical->get("projection_files") : nullptr;
    if (!proj_files || !proj_files->is_object()) {
        if (err) *err = "missing_logical_identity_projection_files";
        return std::nullopt;
    }

    struct FileSpec {
        const char* filename;
        const char* stem;
    };
    static constexpr FileSpec kRequiredFiles[] = {
        {"SOUL.md", "SOUL"},
        {"MISSION.md", "MISSION"},
        {"AGENTS.md", "AGENTS"},
        {"PROVENANCE.md", "PROVENANCE"},
    };

    std::string soul_text;
    std::string mission_text;
    std::string agents_text;

    const fs::path id_root(identity_dir);
    for (const auto& spec : kRequiredFiles) {
        const auto* entry = proj_files->get(spec.filename);
        if (!entry) entry = proj_files->get(spec.stem);
        if (!entry || !entry->is_object()) {
            if (err) *err = std::string("missing_projection_file_manifest_entry: ") + spec.filename;
            return std::nullopt;
        }
        const std::string expected_sha = entry->get_string("sha256", "");
        if (expected_sha.size() != 64) {
            if (err) *err = std::string("invalid_expected_sha256: ") + spec.filename;
            return std::nullopt;
        }

        const auto content = read_file_exact(id_root / spec.filename);
        if (!content) {
            if (err) *err = std::string("missing_identity_file: ") + (id_root / spec.filename).string();
            return std::nullopt;
        }
        if (contains_hermes_ref(*content)) {
            if (err) *err = std::string("forbidden_hermes_reference_in_file: ") + spec.filename;
            return std::nullopt;
        }
        const std::string actual_sha = Sha256::hash_hex(*content);
        if (actual_sha != expected_sha) {
            if (err) *err = std::string("identity_file_sha256_mismatch: ") + spec.filename;
            return std::nullopt;
        }

        if (std::string_view(spec.filename) == "SOUL.md") soul_text = *content;
        else if (std::string_view(spec.filename) == "MISSION.md") mission_text = *content;
        else if (std::string_view(spec.filename) == "AGENTS.md") agents_text = *content;
    }

    IdentityProjection out;
    out.loaded = true;
    out.runtime_id = parsed->get_string("runtime_id", "");
    if (out.runtime_id.empty()) {
        if (const auto* ri = parsed->get("runtime_instance"); ri && ri->is_object()) {
            out.runtime_id = ri->get_string("runtime_id", "");
        }
    }
    out.activation_status = parsed->get_string("activation_status", "activated_readonly_guest");
    out.manifest_sha256 = Sha256::hash_hex(*manifest_raw);
    out.provider_is_identity = false;

    std::ostringstream hdr;
    hdr << "[Runtime Identity Projection | runtime_id=" << out.runtime_id
        << " | status=" << out.activation_status
        << " | provider_is_identity=false]\n";
    hdr << "### SOUL\n" << trim_copy(soul_text) << "\n\n";
    hdr << "### MISSION\n" << trim_copy(mission_text) << "\n\n";
    hdr << "### AGENTS\n" << trim_copy(agents_text) << "\n\n";
    hdr << "[Discoverable References (on-demand only, not preloaded)]:\n"
        << "- Rich Reference Library: shetautnetjer/aya-core@e5b4dffe481c3136c3ff4997fb7ca760426791a7\n"
        << "- Verbatim Origin Texts: Creator's Note & Page 11 (see PROVENANCE.md)\n"
        << "- Speech/Style Reference: ALF (host-only reference; not loaded in guest)\n";

    out.prompt_header = hdr.str();
    out.prompt_chars = out.prompt_header.size();
    return out;
}

}  // namespace adi::harness
