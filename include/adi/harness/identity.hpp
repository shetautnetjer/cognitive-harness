#pragma once

#include "adi/json.hpp"

#include <cstdint>
#include <optional>
#include <string>

namespace adi::harness {

struct IdentityProjection {
    bool loaded{false};
    std::string runtime_id{};
    std::string activation_status{"not_loaded"};
    std::string manifest_sha256{};
    std::uint64_t prompt_chars{0};
    bool provider_is_identity{false};
    std::string prompt_header{};

    [[nodiscard]] static std::optional<IdentityProjection> load(
        const std::string& identity_dir,
        const std::string& manifest_path,
        std::string* err = nullptr);

    [[nodiscard]] JsonValue to_json() const;
};

}  // namespace adi::harness
