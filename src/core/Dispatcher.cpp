#include "core/Dispatcher.hpp"

#include "core/Logger.hpp"

#include <exception>
#include <utility>

namespace mysqlplus {

Dispatcher& Dispatcher::Instance() {
    static Dispatcher instance;
    return instance;
}

void Dispatcher::Post(TaskFn task) {
    if (!task) {
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.push_back(std::move(task));
}

std::size_t Dispatcher::Process() {
    // A task that ends up calling Process() again gets a batch of its own, so the outer batch is never
    // touched while it runs.
    std::vector<TaskFn> nested;
    const bool outer = !processing_;
    std::vector<TaskFn>& batch = outer ? running_ : nested;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.empty()) {
            return 0;
        }
        batch.swap(queue_);
    }

    // Runs on every way out of this function: the finished tasks are destroyed and the flag restored.
    struct BatchScope {
        Dispatcher& self;
        std::vector<TaskFn>& batch;
        bool outer;
        ~BatchScope() {
            batch.clear();
            if (batch.capacity() > kKeepCapacity) {
                std::vector<TaskFn>().swap(batch);
            }
            if (outer) {
                self.processing_ = false;
            }
        }
    } scope{*this, batch, outer};
    processing_ = true;
    std::size_t executed = 0;
    for (std::size_t i = 0; i < batch.size(); ++i) {
        TaskFn& task = batch[i];
        if (!task) {
            continue;
        }
        try {
            task();
        } catch (const std::exception& ex) {
            Logger::Instance().Log(LogLevel::Error, std::string("Dispatcher: unhandled exception in task: ") + ex.what());
        } catch (...) {
            Logger::Instance().Log(LogLevel::Error, "Dispatcher: unhandled unknown exception in task");
        }
        ++executed;
    }
    return executed;
}

void Dispatcher::Clear() {
    std::vector<TaskFn> discarded;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        discarded.swap(queue_);
    }
    if (!processing_) {
        std::vector<TaskFn>().swap(running_);
    }
}

std::size_t Dispatcher::PendingCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

} // namespace mysqlplus
