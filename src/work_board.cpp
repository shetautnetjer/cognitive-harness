#include "work_board.hpp"
#include "cog01_weights.hpp"
#include "adi/work_plan.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

namespace adi::harness {
namespace {
// Features follow LANG-17. A model score only changes the order of eligible work.
std::optional<double> score(const JsonValue* features) {
    using namespace cog01;
    const auto* x = features ? features->as_array() : nullptr;
    if (!x || x->size() != 10) return std::nullopt;
    constexpr int low[] = {0,0,0,0,1,0,0,0,0,-1};
    constexpr int high[] = {3,3,1,1,2,1,12,1,1,144};
    double hidden[12]{};
    for (std::size_t i = 0; i < 10; ++i) {
        auto v = x->at(i).as_int();
        if (!v || *v < low[i] || *v > high[i]) return std::nullopt;
        const double normalized = scale[i] ? (*v - center[i]) / scale[i] : 0;
        for (std::size_t j = 0; j < 12; ++j) hidden[j] += normalized * w1[i*12+j];
    }
    if (x->at(1).as_int() > x->at(0).as_int()) return std::nullopt;
    double out = 0.0;
    for (std::size_t j = 0; j < 12; ++j)
        out += std::max(0.0, hidden[j] + b1[j]) * w2[j];
    const double raw = output[0] + output[1] * (out + b2[0]);
    if (!std::isfinite(raw)) return std::nullopt;
    return std::clamp(raw, 0.0, 1.0);
}
JsonValue invalid() {
    return JsonObject{{"status","invalid"},{"selected",JsonArray{}}};
}
} // namespace

JsonValue plan_board(const JsonValue& board) {
    if (!board.get("ranker")) return plan_work(board);
    if (board.get_string("ranker") != "boros-cog01") return invalid();
    const auto* field = board.get("jobs");
    const auto* jobs = field ? field->as_array() : nullptr;
    if (!jobs || jobs->empty() || jobs->size()>256) return invalid();
    JsonArray ranked;
    JsonObject scores;
    for (const auto& item : *jobs) {
        if (!item.is_object() || item.get("score")) return invalid();
        const auto s = score(item.get("signals"));
        if (!s) return invalid();
        auto row = *item.as_object();
        row["score"] = *s;
        scores[item.get_string("id")] = *s;
        ranked.emplace_back(std::move(row));
    }
    auto copy = *board.as_object();
    copy["jobs"] = std::move(ranked);
    auto decision = plan_work(copy);
    if (decision.get_string("status")=="invalid") return decision;
    auto result = *decision.as_object();
    result["scores"] = std::move(scores);
    result["model_sha256"] = cog01::model_id;
    return result;
}
} // namespace adi::harness
