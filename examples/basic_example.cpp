#include "../include/ThreadPool.hpp"
#include <iostream>
#include <chrono>
#include <vector>

int main() {
    std::cout << "=== Basic ThreadPool Example ===" << std::endl;
    
    // Create a thread pool with automatic thread count detection
    ThreadPool pool;
    std::cout << "Thread pool created with " << pool.GetThreadCount() << " threads" << std::endl;
    
    // Example 1: Simple task submission
    std::cout << "\n1. Simple task submission:" << std::endl;
    auto future1 = pool.Submit([]() {
        std::cout << "Hello from thread: " << std::this_thread::get_id() << std::endl;
        return 42;
    });
    std::cout << "Task result: " << future1.get() << std::endl;
    
    // Example 2: Multiple tasks
    std::cout << "\n2. Multiple tasks:" << std::endl;
    std::vector<std::future<int>> futures;
    
    for (int i = 0; i < 10; ++i) {
        futures.push_back(pool.Submit([i]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            return i * i;
        }));
    }
    
    std::cout << "Results: ";
    for (auto& fut : futures) {
        std::cout << fut.get() << " ";
    }
    std::cout << std::endl;
    
    // Example 3: Task with arguments
    std::cout << "\n3. Task with arguments:" << std::endl;
    auto add = [](int a, int b) { return a + b; };
    auto future2 = pool.Submit(add, 10, 20);
    std::cout << "10 + 20 = " << future2.get() << std::endl;
    
    // Example 4: Exception handling
    std::cout << "\n4. Exception handling:" << std::endl;
    auto future3 = pool.Submit([]() -> int {
        throw std::runtime_error("Task exception!");
    });
    
    try {
        future3.get();
    } catch (const std::exception& e) {
        std::cout << "Caught exception: " << e.what() << std::endl;
    }
    
    // Wait for all tasks to complete
    pool.WaitForCompletion();
    
    // Print statistics
    std::cout << "\n=== Thread Pool Statistics ===" << std::endl;
    const auto& stats = pool.GetStats();
    std::cout << "Tasks submitted: " << stats.tasksSubmitted << std::endl;
    std::cout << "Tasks completed: " << stats.tasksCompleted << std::endl;
    std::cout << "Tasks rejected: " << stats.tasksRejected << std::endl;
    std::cout << "Exceptions thrown: " << stats.exceptionsThrown << std::endl;
    
    return 0;
}