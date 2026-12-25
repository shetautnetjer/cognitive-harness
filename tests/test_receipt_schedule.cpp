#include "adi/harness/component_schedule.hpp"
#include "adi/harness/receipt_schedule.hpp"
#include "adi/sha256.hpp"

#include <cstdint>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace {

using adi::harness::ReceiptSchedule;
using adi::harness::ReceiptUpdate;
using Work = std::set<std::string>;
using Table = std::map<std::string, std::string>;

void expect(const ReceiptUpdate& result, bool accepted, const Work& expected) {
    if (result.accepted != accepted || result.recheck != expected)
        throw std::runtime_error("wrong admission or work set");
}

void invalid(const ReceiptSchedule::Reads& readers, const ReceiptSchedule::Reads& parents) {
    try {
        ReceiptSchedule ignored(readers, parents);
    } catch (const std::invalid_argument&) {
        return;
    }
    throw std::runtime_error("accepted malformed graph");
}

struct Step {
    std::string frame;
    std::string root;
};

Step make(std::uint64_t epoch, const std::string& prior, const Table& state,
          const std::string& delta, unsigned count) {
    const auto header = "ptah33 sample " + std::to_string(epoch);
    auto snapshot = header + "\n";
    for (const auto& [key, sha] : state) snapshot += key + " " + sha + "\n";
    const auto root = adi::Sha256::hash_hex(snapshot);
    return {header + " " + prior + " " + root + " " + std::to_string(count)
            + "\n" + delta + "end\n", root};
}

void exercise() {
    invalid({{"task", {}}}, {});
    invalid({{"task", {"bad id"}}}, {});
    invalid({{"task", {"a"}}}, {{"task", {"unknown"}}});
    invalid({{"task", {"a"}}}, {{"unknown", {"task"}}});

    ReceiptSchedule schedule({{"parse", {"a"}}, {"build", {"b"}},
                              {"test", {"b"}}, {"docs", {"c"}}},
                             {{"build", {"parse", "test"}}, {"test", {"build"}}});
    const Work all{"parse", "build", "test", "docs"};
    const Work chain{"parse", "build", "test"};
    const std::string one(64, '1'), two(64, '2');
    Table state{{"a", one}, {"b", one}, {"c", one}};
    const auto first = make(1, "-", state, "put a " + one + "\nput b " + one
                                          + "\nput c " + one + "\n", 3);
    expect(schedule.apply(first.frame, "sample", 1, first.root), true, all);

    state["other"] = two;
    auto prev = make(2, first.root, state, "put other " + two + "\n", 1);
    expect(schedule.apply(prev.frame, "sample", 2, prev.root), true, {});

    state["a"] = two;
    prev = make(4, prev.root, state, "put a " + two + "\n", 1);
    expect(schedule.apply(prev.frame, "sample", 4, prev.root), true, chain);
    state.erase("b");
    prev = make(5, prev.root, state, "drop b\n", 1);
    expect(schedule.apply(prev.frame, "sample", 5, prev.root), true, {"test", "build"});
    prev = make(6, prev.root, state, "", 0);
    expect(schedule.apply(prev.frame, "sample", 6, prev.root), true, {"test", "build"});
    state["b"] = one;
    prev = make(7, prev.root, state, "put b " + one + "\n", 1);
    expect(schedule.apply(prev.frame, "sample", 7, prev.root), true, {"test", "build"});

    expect(schedule.apply(prev.frame, "sample", 7, prev.root), false, all);
    const auto next = make(8, prev.root, state, "", 0);
    expect(schedule.apply(next.frame, "sample", 8, next.root), true, all);
    const auto clean = make(9, next.root, state, "", 0);
    expect(schedule.apply(clean.frame, "sample", 9, clean.root), true, {});
    const auto last = make(10, clean.root, state, "", 0);
    expect(schedule.apply(last.frame + "x", "sample", 10, last.root), false, all);
    expect(schedule.apply(last.frame, "sample", 10, one), false, all);
    expect(schedule.apply(last.frame, "foreign", 10, last.root), false, all);
    expect(schedule.apply(last.frame, "sample", 10, last.root), true, all);

    // Even an unrelated change must reopen everything after a rejected pin.
    state["other"] = one;
    const auto retry = make(11, last.root, state, "put other " + one + "\n", 1);
    expect(schedule.apply(retry.frame, "sample", 11, two), false, all);
    expect(schedule.apply(retry.frame, "sample", 11, retry.root), true, all);
    state["a"] = one;
    const auto resumed = make(12, retry.root, state, "put a " + one + "\n", 1);
    expect(schedule.apply(resumed.frame, "sample", 12, resumed.root), true, chain);
}

} // namespace

int main() {
    exercise();
    adi::harness::ComponentSchedule session(
        ReceiptSchedule::Reads{{"build", {"A"}}, {"docs", {"z"}}});
    const std::string c1 = "447afb485e9ccc44256d3c1216628044125775ce316a62cfafa46e439504d9f6";
    const std::string c2 = "079f607a397095f0d91507697385bfe1fadc5d467be775182687183f7ee7c95c";
    const auto first = "ptah36 Repo_1 1 - " + c1 + " 2\nput A " + std::string(64,'a') +
                       "\nput z " + std::string(64,'b') + "\nend\n";
    const auto second = "ptah36 Repo_1 2 " + c1 + " " + c2 + " 1\ndrop z\nend\n";
    const Work jobs{"build","docs"};
    expect(session.apply("ptah33" + first.substr(6), "Repo_1", 1, c1), false, jobs);
    expect(session.apply(first, "Repo_1", 1, c1), true, jobs);
    expect(session.apply(second, "Repo_1", 2, c2), true, {"docs"});
    expect(session.apply(second, "Repo_1", 2, c2), false, jobs);
    std::cout << "receipt scheduler checks passed\n";
}
