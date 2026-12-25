#pragma once
#include "adi/harness/receipt_schedule.hpp"

namespace adi::harness {
// Requires an SDK with ComponentMirror. Keep legacy consumers on receipt_schedule.hpp.
using ComponentSchedule = BasicReceiptSchedule<adi::replay::ComponentMirror>;
} // namespace adi::harness
