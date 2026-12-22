#pragma once
#include "adi/json.hpp"

namespace adi::harness {
// Research adapter. Ten categorical integer fields and one historical
// sensitivity table per output. The runner retains authority over evidence.
[[nodiscard]] JsonValue reopen(const JsonValue& request);
}
