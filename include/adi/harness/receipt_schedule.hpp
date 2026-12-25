#pragma once

#include "adi/receipt_delta.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace adi::harness {

struct ReceiptUpdate {
    bool accepted;
    std::set<std::string> recheck;
};

// One serialized schedule per trust scope and immutable dependency graph.
// The host owns outstanding work. An empty delta never clears its pending queue.
template<class Mirror>
class BasicReceiptSchedule {
public:
    using Reads = std::map<std::string, std::set<std::string>>;

    explicit BasicReceiptSchedule(const Reads& receipts_by_work,
                             const Reads& upstream_work_by_work = {}) {
        for (const auto& [work, ids] : receipts_by_work) {
            if (work.empty() || ids.empty())
                throw std::invalid_argument("each work item needs a name and receipt dependencies");
            all_.insert(work);
            for (const auto& id : ids) {
                if (id.empty() || id.size() > 64 || id.find_first_not_of(
                        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")
                        != std::string::npos)
                    throw std::invalid_argument("invalid receipt id");
                readers_[id].insert(work);
            }
        }
        for (const auto& [work, parents] : upstream_work_by_work) {
            if (!all_.contains(work)) throw std::invalid_argument("unknown work");
            for (const auto& parent : parents) {
                if (!all_.contains(parent)) throw std::invalid_argument("unknown parent");
                downstream_[parent].insert(work);
            }
        }
    }

    // Pins come from the trusted host. No decision here grants effect authority.
    [[nodiscard]] ReceiptUpdate apply(const std::string& frame,
                                      const std::string& trusted_scope,
                                      std::uint64_t trusted_epoch,
                                      const std::string& trusted_root) {
        const bool recovering = !ready_;
        ready_ = false;
        try {
            mirror_.apply(frame, trusted_scope, trusted_epoch, trusted_root);
        } catch (const std::invalid_argument&) {
            return {false, all_};
        }

        const auto& active = mirror_.receipts();
        std::set<std::string> dirty;
        for (const auto& [id, work] : readers_) {
            auto it = active.find(id);
            if (it == active.end()) {
                watched_.erase(id);
                dirty.insert(work.begin(), work.end());
            } else if (!watched_.contains(id) || watched_.at(id) != it->second) {
                watched_[id] = it->second;
                dirty.insert(work.begin(), work.end());
            }
        }
        if (recovering) {
            dirty = all_;
        } else {
            // Cycles are permitted. Each affected job is scheduled at most once.
            std::vector<std::string> pending(dirty.begin(), dirty.end());
            while (!pending.empty()) {
                auto it = downstream_.find(pending.back());
                pending.pop_back();
                if (it == downstream_.end()) continue;
                for (const auto& job : it->second)
                    if (dirty.insert(job).second) pending.push_back(job);
            }
        }
        ready_ = true;
        return {true, std::move(dirty)};
    }

private:
    Mirror mirror_;
    Reads readers_;
    Reads downstream_;
    std::set<std::string> all_;
    std::map<std::string, std::string> watched_;
    bool ready_{};
};

class ReceiptSchedule : public BasicReceiptSchedule<adi::replay::ReceiptMirror> {
public:
    using BasicReceiptSchedule::BasicReceiptSchedule;
};

} // namespace adi::harness
