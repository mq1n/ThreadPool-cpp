#include "../include/ThreadPool.hpp"
#include <iostream>
#include <chrono>
#include <vector>
#include <random>
#include <string>

int main() {
    std::cout << "=== ThreadPool Priority Example ===" << std::endl;
    
    // Create a thread pool with 2 threads to better demonstrate priority
    ThreadPool pool(2);
    std::cout << "Thread pool created with " << pool.GetThreadCount() << " threads" << std::endl;
    
    // Random number generator
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> priority_dist(0, 255);
    
    // Submit tasks with different priorities
    std::vector<std::future<std::string>> futures;
    std::vector<int> priorities;
    
    std::cout << "\nSubmitting tasks with random priorities..." << std::endl;
    
    // Submit 20 tasks with random priorities
    for (int i = 0; i < 20; ++i) {
        int priority = priority_dist(gen);
        priorities.push_back(priority);
        
        futures.push_back(pool.SubmitPriority(priority, [i, priority]() {
            // Simulate some work
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            return "Task " + std::to_string(i) + " (priority: " + std::to_string(priority) + ")";
        }));
        
        std::cout << "Submitted task " << i << " with priority " << priority << std::endl;
    }
    
    // Now submit some high-priority tasks
    std::cout << "\nSubmitting HIGH priority tasks..." << std::endl;
    for (int i = 20; i < 25; ++i) {
        futures.push_back(pool.SubmitPriority(255, [i]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            return "HIGH PRIORITY Task " + std::to_string(i) + " (priority: 255)";
        }));
        priorities.push_back(255);
    }
    
    // And some low-priority tasks
    std::cout << "\nSubmitting LOW priority tasks..." << std::endl;
    for (int i = 25; i < 30; ++i) {
        futures.push_back(pool.SubmitPriority(0, [i]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            return "LOW PRIORITY Task " + std::to_string(i) + " (priority: 0)";
        }));
        priorities.push_back(0);
    }
    
    // Collect results (tasks will complete in priority order, not submission order)
    std::cout << "\n=== Task Completion Order ===" << std::endl;
    for (size_t i = 0; i < futures.size(); ++i) {
        std::cout << futures[i].get() << " - completed" << std::endl;
    }
    
    // Demonstrate real-time priority adjustment
    std::cout << "\n=== Real-time Priority Example ===" << std::endl;
    
    // Submit a long-running low priority task
    auto low_priority_future = pool.SubmitPriority(10, []() {
        std::cout << "Low priority task started" << std::endl;
        std::this_thread::sleep_for(std::chrono::seconds(2));
        return "Low priority task completed";
    });
    
    // Give it time to start
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    
    // Now submit a high priority task that should execute next
    auto high_priority_future = pool.SubmitPriority(250, []() {
        std::cout << "High priority task started (should run before other queued tasks)" << std::endl;
        return "High priority task completed";
    });
    
    // Submit more low priority tasks
    std::vector<std::future<std::string>> low_futures;
    for (int i = 0; i < 5; ++i) {
        low_futures.push_back(pool.SubmitPriority(10, [i]() {
            std::cout << "Additional low priority task " << i << " executed" << std::endl;
            return "Low task " + std::to_string(i);
        }));
    }
    
    // Collect all results
    std::cout << high_priority_future.get() << std::endl;
    std::cout << low_priority_future.get() << std::endl;
    for (auto& fut : low_futures) {
        std::cout << fut.get() << std::endl;
    }
    
    // Print statistics
    std::cout << "\n=== Thread Pool Statistics ===" << std::endl;
    const auto& stats = pool.GetStats();
    std::cout << "Tasks submitted: " << stats.tasksSubmitted << std::endl;
    std::cout << "Tasks completed: " << stats.tasksCompleted << std::endl;
    std::cout << "Steal attempts: " << stats.stealAttempts << std::endl;
    std::cout << "Successful steals: " << stats.stealSuccesses << std::endl;
    
    return 0;
}