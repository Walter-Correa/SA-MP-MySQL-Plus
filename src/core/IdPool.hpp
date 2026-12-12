#pragma once

#include <cstdint>
#include <iterator>
#include <set>

namespace mysqlplus {

// Allocates the smallest free ID >= 1 in O(log N) time.
class IdPool {
public:
    std::uint32_t Acquire() {
        if (!free_ids_.empty()) {
            auto it = free_ids_.begin();
            const std::uint32_t id = *it;
            free_ids_.erase(it);
            return id;
        }
        return next_id_++;
    }

    void Release(std::uint32_t id) {
        if (id == 0 || id >= next_id_) {
            return;
        }
        if (id + 1 == next_id_) {
            --next_id_;
            while (next_id_ > 1 && !free_ids_.empty()) {
                auto last = std::prev(free_ids_.end());
                if (*last + 1 != next_id_) {
                    break;
                }
                free_ids_.erase(last);
                --next_id_;
            }
            return;
        }
        free_ids_.insert(id);
    }

    void Reset() {
        free_ids_.clear();
        next_id_ = 1;
    }

private:
    std::set<std::uint32_t> free_ids_;
    std::uint32_t next_id_ = 1;
};

} // namespace mysqlplus
