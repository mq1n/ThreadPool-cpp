#ifndef THREADPOOL_HPP
#define THREADPOOL_HPP

#pragma once

#include <functional>
#include <future>
#include <memory>
#include <queue>
#include <thread>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <type_traits>

// Thread pool with work-stealing and priority scheduling
class ThreadPool
{
public:
    // Constructor - pass 0 threads for auto-detection
    explicit ThreadPool(
        size_t numThreads = 0, 
        size_t maxQueueSize = 10000,
        bool enableAffinity = false
    );

    // Destructor waits for all tasks to complete
    ~ThreadPool();

    // Non-copyable, non-movable
    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;
    ThreadPool(ThreadPool&&) = delete;
    ThreadPool& operator=(ThreadPool&&) = delete;

    // Submit a task and get a future for the result
    template<class F, class... Args>
    auto Submit(F&& f, Args&&... args) 
        -> std::future<std::invoke_result_t<F, Args...>>;

    // Submit a task with priority (0-255, higher = more urgent)
    template<class F, class... Args>
    auto SubmitPriority(uint8_t priority, F&& f, Args&&... args)
        -> std::future<std::invoke_result_t<F, Args...>>;

    // Get worker thread count
    size_t GetThreadCount() const { return m_workers.size(); }

    // Get total pending tasks
    size_t GetPendingTaskCount() const;

    // Thread pool statistics
    struct Stats
    {
        std::atomic<uint64_t> tasksSubmitted{0};
        std::atomic<uint64_t> tasksCompleted{0};
        std::atomic<uint64_t> tasksRejected{0};
        std::atomic<uint64_t> exceptionsThrown{0};
        // Work stealing stats
        std::atomic<uint64_t> stealAttempts{0};
        std::atomic<uint64_t> stealSuccesses{0};
        std::atomic<uint64_t> stealLockFails{0};
        std::atomic<uint64_t> stealNoVictim{0};
        size_t activeThreads{0};
        size_t pendingTasks{0};
    };

    const Stats& GetStats() const { return m_stats; }

    // Wait for all tasks to finish (returns false on timeout)
    bool WaitForCompletion(uint32_t timeoutMs = 0);

    // Shutdown the pool (graceful = wait for tasks)
    void Shutdown(bool graceful = true);

private:
    struct Task
    {
        std::function<void()> function;
        uint8_t priority = 0;
        uint64_t sequence = 0;

        bool operator<(const Task& other) const
        {
            if (priority != other.priority)
                return priority < other.priority;
            return sequence > other.sequence;
        }
    };


    struct WorkerData
    {
        std::priority_queue<Task> taskQueue;
        std::mutex mutex;
        std::condition_variable condition;
        std::atomic<bool> hasWork{false};
        std::atomic<size_t> taskCount{0};
        uint32_t threadId;
    };

    static constexpr size_t kMaxStealRetries = 4;
    static constexpr uint32_t kBackoffBaseUs = 1;

    void WorkerThread(size_t workerId);
    Task StealWork(size_t excludeWorker);
    void SetThreadAffinity(size_t threadId);
    size_t GetLeastBusyWorker() const;

    std::vector<std::thread> m_workers;
    std::vector<std::unique_ptr<WorkerData>> m_workerData;
    
    std::atomic<bool> m_shutdown{false};
    std::atomic_flag m_shutdownCalled = ATOMIC_FLAG_INIT;
    std::atomic<bool> m_accepting{true};


    std::atomic<uint64_t> m_pendingTasks{0};
    mutable std::mutex m_completionMutex;
    std::condition_variable m_completionCv;
    std::atomic<uint64_t> m_nextSequence{0};
    mutable Stats m_stats;
    
    size_t m_maxQueueSize;
    bool m_enableAffinity;
    
    
};

template<class F, class... Args>
auto ThreadPool::Submit(F&& f, Args&&... args) 
    -> std::future<std::invoke_result_t<F, Args...>>
{
    return SubmitPriority(128, std::forward<F>(f), std::forward<Args>(args)...);
}

template<class F, class... Args>
auto ThreadPool::SubmitPriority(uint8_t priority, F&& f, Args&&... args)
    -> std::future<std::invoke_result_t<F, Args...>>
{
    using return_type = std::invoke_result_t<F, Args...>;

    if (!m_accepting.load(std::memory_order_acquire) || m_shutdown.load(std::memory_order_acquire))
    {
        m_stats.tasksRejected.fetch_add(1, std::memory_order_relaxed);
        throw std::runtime_error("ThreadPool is shutting down");
    }

    auto task = std::make_shared<std::packaged_task<return_type()>>(
        std::bind(std::forward<F>(f), std::forward<Args>(args)...)
    );

    std::future<return_type> result = task->get_future();

    // Find least busy worker
    size_t workerId = GetLeastBusyWorker();
    auto& worker = m_workerData[workerId];

    {
        std::unique_lock<std::mutex> lock(worker->mutex);
        
        // Check queue size limit
        if (m_maxQueueSize > 0 && worker->taskQueue.size() >= m_maxQueueSize)
        {
            m_stats.tasksRejected.fetch_add(1, std::memory_order_relaxed);
            throw std::runtime_error("Worker queue is full");
        }

        Task newTask;
        newTask.function = [task]() { (*task)(); };
        newTask.priority = priority;
        newTask.sequence = m_nextSequence.fetch_add(1, std::memory_order_relaxed);

        worker->taskQueue.push(std::move(newTask));
        worker->taskCount.fetch_add(1, std::memory_order_relaxed);
        worker->hasWork.store(true, std::memory_order_release);

        worker->condition.notify_one();
    }

    m_stats.tasksSubmitted.fetch_add(1, std::memory_order_relaxed);
    m_pendingTasks.fetch_add(1, std::memory_order_release);

    return result;
}

#endif // THREADPOOL_HPP