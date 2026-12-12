#pragma once

#include <cstddef>
#include <functional>
#include <mutex>
#include <vector>

namespace mysqlplus {

// Thread-safe server-tick task queue that swaps and executes callbacks without holding its mutex.
class Dispatcher {
public:
    using TaskFn = std::function<void()>;

    static Dispatcher& Instance();

    void Post(TaskFn task);
    std::size_t Process();
    void Clear();
    std::size_t PendingCount() const;

private:
    Dispatcher() = default;

    // Two vectors take turns: workers append to queue_ while the server thread runs the previous batch
    // in running_. Their storage is kept between ticks (a deque would allocate one block per task) up to
    // kKeepCapacity tasks; a larger burst gives its storage back once it has run.
    static constexpr std::size_t kKeepCapacity = 1024u;

    mutable std::mutex mutex_;
    std::vector<TaskFn> queue_;
    std::vector<TaskFn> running_;  // server thread only
    bool processing_ = false;      // server thread only
};

} // namespace mysqlplus
