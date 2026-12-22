#pragma once
#include "adi/json.hpp"

namespace adi::harness {
// Trusted examiner provides independent references. The candidate can supply
// observations only, in another process. A work proposal grants no authority.
[[nodiscard]] JsonValue trial(const JsonValue& request);
}
