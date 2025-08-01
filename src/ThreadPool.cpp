#include "../include/ThreadPool.hpp"
#include <algorithm>
#include <chrono>
#include <random>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <processthreadsapi.h>
#else
#include <pthread.h>
#include <unistd.h>
#endif

#include <iostream>
#include <iomanip>

using namespace std::chrono_literals;

// Simple logging macros
#define LOG_INFO(msg) std::cout << "[INFO] " << msg << std::endl
#define LOG_WARN(msg) std::cerr << "[WARN] " << msg << std::endl
#define LOG_ERROR(msg) std::cerr << "[ERROR] " << msg << std::endl
#define LOG_DEBUG(msg) // Disabled in release

ThreadPool::ThreadPool(size_t numThreads, size_t maxQueueSize, bool enableAffinity) :
	m_maxQueueSize(maxQueueSize), m_enableAffinity(enableAffinity)
{
	if (numThreads == 0)
	{
		numThreads = std::max<size_t>(static_cast<size_t>(1), std::thread::hardware_concurrency());
		LOG_INFO("ThreadPool: Auto-detected " << numThreads << " threads");
	}
	else
	{
		LOG_INFO("ThreadPool: Using " << numThreads << " configured threads");
	}

	if (numThreads > 64)
	{
		LOG_WARN("ThreadPool: Large thread count (" << numThreads << "), capping at 64");
		numThreads = 64;
	}

	m_workerData.reserve(numThreads);
	for (size_t i = 0; i < numThreads; ++i)
	{
		auto worker = std::make_unique<WorkerData>();
		worker->threadId = static_cast<uint32_t>(i);
		m_workerData.push_back(std::move(worker));
	}

	m_workers.reserve(numThreads);
	for (size_t i = 0; i < numThreads; ++i)
	{
		m_workers.emplace_back([this, i] { WorkerThread(i); });
	}

	m_stats.activeThreads = numThreads;
	LOG_INFO("ThreadPool: Started with " << numThreads << " workers");
}
ThreadPool::~ThreadPool()
{
	Shutdown(true);
}

void ThreadPool::WorkerThread(size_t workerId)
{
	if (m_enableAffinity)
	{
		SetThreadAffinity(workerId);
	}

	auto& worker = m_workerData[workerId];

	LOG_DEBUG("Worker " << workerId << " started");

	while (!m_shutdown.load(std::memory_order_acquire))
	{
		Task task;
		bool hasTask = false;

		{
			std::unique_lock<std::mutex> lock(worker->mutex);

			worker->condition.wait(lock, [&] {
				return !worker->taskQueue.empty() || m_shutdown.load(std::memory_order_acquire);
			});

			if (!worker->taskQueue.empty())
			{
				task = worker->taskQueue.top();
				worker->taskQueue.pop();
				worker->taskCount.fetch_sub(1, std::memory_order_relaxed);
				hasTask = true;

				if (worker->taskQueue.empty())
				{
					worker->hasWork.store(false, std::memory_order_release);
				}
			}
		}

		if (!hasTask && !m_shutdown.load(std::memory_order_acquire))
		{
			task = StealWork(workerId);
			hasTask = task.function != nullptr;
		}

		if (hasTask)
		{
			try
			{
				task.function();

				m_stats.tasksCompleted.fetch_add(1, std::memory_order_relaxed);

				if (m_pendingTasks.fetch_sub(1, std::memory_order_acq_rel) == 1)
				{
					std::lock_guard<std::mutex> lk(m_completionMutex);
					m_completionCv.notify_all();
				}
			}
			catch (const std::exception& e)
			{
				LOG_ERROR("Worker " << workerId << " task exception: " << e.what());
				m_stats.exceptionsThrown.fetch_add(1, std::memory_order_relaxed);
			}
			catch (...)
			{
				LOG_ERROR("Worker " << workerId << " unknown task exception");
				m_stats.exceptionsThrown.fetch_add(1, std::memory_order_relaxed);
			}
		}
	}

	LOG_DEBUG("Worker " << workerId << " finished");
}

ThreadPool::Task ThreadPool::StealWork(size_t excludeWorker)
{
	constexpr size_t MAX_RETRIES = ThreadPool::kMaxStealRetries;
	Task stolen{};

	m_stats.stealAttempts.fetch_add(1, std::memory_order_relaxed);

	// Find workers with multiple tasks
	std::vector<size_t> victims;
	victims.reserve(m_workerData.size());

	for (size_t i = 0; i < m_workerData.size(); ++i)
	{
		if (i == excludeWorker)
			continue;

		if (m_workerData[i]->taskCount.load(std::memory_order_relaxed) > 1)
			victims.push_back(i);
	}
	if (victims.empty())
		return stolen;

	thread_local std::mt19937 rng{ std::random_device{}() };
	std::shuffle(victims.begin(), victims.end(), rng);

	size_t tries = 0;
	for (size_t victimId : victims)
	{
		if (tries >= MAX_RETRIES)
			break;

		++tries;

		auto& victim = m_workerData[victimId];

		std::unique_lock<std::mutex> lock(victim->mutex, std::try_to_lock);
		if (!lock.owns_lock())
		{
			m_stats.stealLockFails.fetch_add(1, std::memory_order_relaxed);
			std::this_thread::sleep_for(std::chrono::microseconds(1 << tries));
			continue;
		}

		if (victim->taskQueue.size() <= 1)
			continue;

		stolen = victim->taskQueue.top();

		victim->taskQueue.pop();
		victim->taskCount.fetch_sub(1, std::memory_order_relaxed);

		if (victim->taskQueue.empty())
			victim->hasWork.store(false, std::memory_order_release);

		m_stats.stealSuccesses.fetch_add(1, std::memory_order_relaxed);
		LOG_DEBUG("Worker " << excludeWorker << " stole from worker " << victimId);
		break;
	}

	if (stolen.function == nullptr)
	{
		m_stats.stealNoVictim.fetch_add(1, std::memory_order_relaxed);
	}

	return stolen;
}

void ThreadPool::SetThreadAffinity(size_t threadId)
{
#ifdef _WIN32
	DWORD_PTR mask = 1ULL << (threadId % 64);
	if (SetThreadAffinityMask(GetCurrentThread(), mask) == 0)
	{
		LOG_WARN("Failed to set affinity for worker " << threadId);
	}
	else
	{
		LOG_DEBUG("Set affinity for worker " << threadId);
	}
#else
	cpu_set_t cpuset;
	CPU_ZERO(&cpuset);
	CPU_SET(threadId % sysconf(_SC_NPROCESSORS_ONLN), &cpuset);

	if (pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) != 0)
	{
		LOG_WARN("Failed to set affinity for worker " << threadId);
	}
	else
	{
		LOG_DEBUG("Set affinity for worker " << threadId);
	}
#endif
}

size_t ThreadPool::GetLeastBusyWorker() const
{
	size_t minTasks = SIZE_MAX;
	size_t bestWorker = 0;

	for (size_t i = 0; i < m_workerData.size(); ++i)
	{
		size_t taskCount = m_workerData[i]->taskCount.load(std::memory_order_relaxed);
		if (taskCount < minTasks)
		{
			minTasks = taskCount;
			bestWorker = i;
		}
	}

	return bestWorker;
}

size_t ThreadPool::GetPendingTaskCount() const
{
	size_t total = 0;

	for (const auto& worker : m_workerData)
	{
		total += worker->taskCount.load(std::memory_order_relaxed);
	}

	return total;
}

bool ThreadPool::WaitForCompletion(uint32_t timeoutMs)
{
	std::unique_lock<std::mutex> lock(m_completionMutex);

	if (timeoutMs == 0)
	{
		m_completionCv.wait(lock, [this] {
			return m_pendingTasks.load(std::memory_order_acquire) == 0;
		});

		return true;
	}
	else
	{
		auto dur = std::chrono::milliseconds(timeoutMs);
		bool done = m_completionCv.wait_for(lock, dur, [this] {
			return m_pendingTasks.load(std::memory_order_acquire) == 0;
		});
		if (!done)
		{
			LOG_WARN("WaitForCompletion timed out with " << m_pendingTasks.load() << " pending tasks");
		}

		return done;
	}
}

void ThreadPool::Shutdown(bool graceful)
{
	if (m_shutdownCalled.test_and_set())
	{
		return;
	}

	LOG_INFO("Shutting down " << m_workers.size() << " workers");

	m_accepting.store(false, std::memory_order_release);

	if (graceful)
	{
		if (!WaitForCompletion(30000))
		{
			LOG_WARN("Graceful shutdown timed out");
		}
	}

	m_shutdown.store(true, std::memory_order_release);

	for (auto& worker : m_workerData)
	{
		worker->condition.notify_all();
	}

	for (auto& thread : m_workers)
	{
		if (thread.joinable())
		{
			thread.join();
		}
	}

	size_t droppedTasks = 0;
	for (auto& worker : m_workerData)
	{
		std::lock_guard<std::mutex> lock(worker->mutex);

		droppedTasks += worker->taskQueue.size();
		while (!worker->taskQueue.empty())
		{
			worker->taskQueue.pop();
		}

		worker->taskCount.store(0, std::memory_order_relaxed);
	}

	if (droppedTasks > 0)
	{
		LOG_WARN("Dropped " << droppedTasks << " pending tasks during shutdown");
		m_stats.tasksRejected.fetch_add(droppedTasks, std::memory_order_relaxed);
	}

	m_stats.activeThreads = 0;
	LOG_INFO(
		"Shutdown complete. Submitted: " << m_stats.tasksSubmitted.load()
		<< ", Completed: " << m_stats.tasksCompleted.load()
		<< ", Rejected: " << m_stats.tasksRejected.load()
	);
}
