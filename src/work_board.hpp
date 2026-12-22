#pragma once
#include "adi/json.hpp"

namespace adi::harness {
// Pure decision. No jobs executed, no grant of authority.
[[nodiscard]] JsonValue plan_board(const JsonValue& board);
}
