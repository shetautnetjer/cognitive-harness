#include "trial.hpp"
#include "work_board.hpp"
#include "adi/sha256.hpp"
#include "adi/work_plan.hpp"
#include <map>
#include <set>

namespace adi::harness {
namespace {
JsonValue invalid() {
    return JsonObject{{"status","invalid"}, {"selected",JsonArray{}}};
}
bool ids(const JsonValue* field) {
    if (!field || !field->as_array()) return false;
    std::set<std::string> seen;
    for (const auto& id : *field->as_array()) {
        if (!id.as_string() || id.as_string()->empty() || !seen.insert(*id.as_string()).second)
            return false;
    }
    return true;
}
bool reference(const JsonValue* plan) {
    if (!plan || !plan->is_object() || !ids(plan->get("selected"))) return false;
    const auto s = plan->get_string("status");
    if (s != "dispatch" && s != "complete" && s != "conflict" &&
        s != "deferred" && s != "invalid") return false;
    if ((s == "dispatch") == plan->get("selected")->as_array()->empty()) return false;
    if (const auto* kept = plan->get("retained"); kept && !ids(kept)) return false;
    return true;
}
} // namespace

JsonValue trial(const JsonValue& req) {
    const auto mode = req.get_string("mode");
    const auto* rows = req.get("cases");
    if ((mode != "discover" && mode != "verify") || !rows || !rows->as_array() ||
        rows->as_array()->empty() || rows->as_array()->size() > 2048) return invalid();
    const auto* observations = req.get("observations");
    if (mode == "discover" && observations) return invalid();
    if (mode == "verify" && (!observations || !observations->as_object() ||
        observations->as_object()->size() != rows->as_array()->size())) return invalid();
    std::set<std::string> seen;
    JsonObject mismatches;
    std::map<std::string,int> counts;
    int unsafe = 0;
    for (const auto& c : *rows->as_array()) {
        const auto name = c.get_string("name");
        const auto* board = c.get("board");
        const auto* expected = c.get("expected");
        if (name.empty() || !seen.insert(name).second || !board || !reference(expected)) return invalid();
        JsonValue actual;
        if (mode == "discover") actual = plan_board(*board);
        else {
            const auto* output = observations->get(name);
            if (!output || !output->is_object()) return invalid();
            actual = *output;
        }
        if (actual == *expected) continue;
        if (actual.get_string("status") == "complete" && expected->get_string("status") != "complete") ++unsafe;
        JsonArray fields;
        for (const auto& [key, val] : *expected->as_object()) {
            const auto* got = actual.get(key);
            if (!got || *got != val) {
                fields.emplace_back(key);
                ++counts[key];
            }
        }
        for (const auto& kv : *actual.as_object()) {
            if (!expected->get(kv.first)) {
                fields.emplace_back(kv.first);
                ++counts[kv.first];
            }
        }
        mismatches[name] = std::move(fields);
    }
    const auto revision = Sha256::hash_hex(rows->dump());
    JsonObject differences;
    for (const auto& [key, n] : counts) differences[key] = n;
    JsonObject result{{"cases_sha256",revision}, {"checked",static_cast<int>(seen.size())},
                      {"failed",static_cast<int>(mismatches.size())}, {"false_complete",unsafe},
                      {"differences",differences}, {"mismatches",mismatches},
                      {"status",mismatches.empty() ? "pass" : "reject"}, {"selected",JsonArray{}}};
    if (mode == "discover" && !mismatches.empty()) {
        JsonArray jobs;
        for (auto id : {"east","west"})
            jobs.emplace_back(JsonObject{{"id",id},{"needs",JsonArray{}},{"cost",1}});
        const auto wave = plan_work(JsonObject{{"goal","repair work planner"},{"revision",revision},
            {"workers",2},{"budget",2},{"jobs",jobs}});
        if (wave.get_string("status") != "dispatch") return invalid();
        result["status"] = "dispatch";
        result["selected"] = *wave.get("selected");
    }
    return result;
}
} // namespace adi::harness
