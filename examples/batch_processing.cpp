#include "../include/ThreadPool.hpp"
#include <iostream>
#include <vector>
#include <numeric>
#include <algorithm>
#include <chrono>
#include <cmath>

// Simulate CPU-intensive work
double cpu_intensive_task(const std::vector<double>& data) {
    double result = 0.0;
    for (size_t i = 0; i < 1000; ++i) {
        for (double val : data) {
            result += std::sin(val) * std::cos(val) + std::sqrt(std::abs(val));
        }
    }
    return result;
}

// Process a chunk of data
struct DataChunk {
    std::vector<double> data;
    size_t start_index;
    size_t end_index;
};

int main() {
    std::cout << "=== ThreadPool Batch Processing Example ===" << std::endl;
    
    // Create thread pool
    ThreadPool pool;
    std::cout << "Thread pool created with " << pool.GetThreadCount() << " threads" << std::endl;
    
    // Generate large dataset
    const size_t DATA_SIZE = 1'000'000;
    std::vector<double> large_dataset(DATA_SIZE);
    
    std::cout << "\nGenerating dataset with " << DATA_SIZE << " elements..." << std::endl;
    for (size_t i = 0; i < DATA_SIZE; ++i) {
        large_dataset[i] = static_cast<double>(i) / 1000.0;
    }
    
    // Example 1: Parallel map operation
    std::cout << "\n1. Parallel Map Operation:" << std::endl;
    auto map_start = std::chrono::high_resolution_clock::now();
    
    const size_t CHUNK_SIZE = 10000;
    std::vector<std::future<std::vector<double>>> map_futures;
    
    for (size_t i = 0; i < DATA_SIZE; i += CHUNK_SIZE) {
        size_t end = std::min(i + CHUNK_SIZE, DATA_SIZE);
        
        map_futures.push_back(pool.Submit([&large_dataset, i, end]() {
            std::vector<double> result;
            result.reserve(end - i);
            
            for (size_t j = i; j < end; ++j) {
                result.push_back(std::sqrt(large_dataset[j]) * 2.0);
            }
            
            return result;
        }));
    }
    
    // Collect results
    std::vector<double> mapped_data;
    mapped_data.reserve(DATA_SIZE);
    
    for (auto& fut : map_futures) {
        auto chunk_result = fut.get();
        mapped_data.insert(mapped_data.end(), chunk_result.begin(), chunk_result.end());
    }
    
    auto map_end = std::chrono::high_resolution_clock::now();
    auto map_duration = std::chrono::duration_cast<std::chrono::milliseconds>(map_end - map_start);
    std::cout << "Parallel map completed in " << map_duration.count() << " ms" << std::endl;
    std::cout << "Processed " << mapped_data.size() << " elements" << std::endl;
    
    // Example 2: Parallel reduce operation
    std::cout << "\n2. Parallel Reduce Operation:" << std::endl;
    auto reduce_start = std::chrono::high_resolution_clock::now();
    
    std::vector<std::future<double>> reduce_futures;
    
    for (size_t i = 0; i < DATA_SIZE; i += CHUNK_SIZE) {
        size_t end = std::min(i + CHUNK_SIZE, DATA_SIZE);
        
        reduce_futures.push_back(pool.Submit([&large_dataset, i, end]() {
            return std::accumulate(large_dataset.begin() + i, 
                                 large_dataset.begin() + end, 
                                 0.0);
        }));
    }
    
    // Combine partial sums
    double total_sum = 0.0;
    for (auto& fut : reduce_futures) {
        total_sum += fut.get();
    }
    
    auto reduce_end = std::chrono::high_resolution_clock::now();
    auto reduce_duration = std::chrono::duration_cast<std::chrono::milliseconds>(reduce_end - reduce_start);
    std::cout << "Parallel reduce completed in " << reduce_duration.count() << " ms" << std::endl;
    std::cout << "Sum: " << total_sum << std::endl;
    
    // Example 3: Parallel search
    std::cout << "\n3. Parallel Search Operation:" << std::endl;
    double search_target = 567.890;
    large_dataset[567890] = search_target; // Plant the target
    
    auto search_start = std::chrono::high_resolution_clock::now();
    
    std::vector<std::future<int>> search_futures;
    std::atomic<bool> found(false);
    
    for (size_t i = 0; i < DATA_SIZE && !found; i += CHUNK_SIZE) {
        size_t end = std::min(i + CHUNK_SIZE, DATA_SIZE);
        
        search_futures.push_back(pool.Submit([&large_dataset, &found, i, end, search_target]() -> int {
            for (size_t j = i; j < end && !found; ++j) {
                if (large_dataset[j] == search_target) {
                    found = true;
                    return static_cast<int>(j);
                }
            }
            return -1;
        }));
    }
    
    int found_index = -1;
    for (auto& fut : search_futures) {
        int result = fut.get();
        if (result != -1) {
            found_index = result;
            break;
        }
    }
    
    auto search_end = std::chrono::high_resolution_clock::now();
    auto search_duration = std::chrono::duration_cast<std::chrono::microseconds>(search_end - search_start);
    std::cout << "Parallel search completed in " << search_duration.count() << " µs" << std::endl;
    std::cout << "Found at index: " << found_index << std::endl;
    
    // Example 4: Complex batch processing with priorities
    std::cout << "\n4. Complex Batch Processing with Priorities:" << std::endl;
    
    struct BatchJob {
        std::vector<double> data;
        int priority;
        std::string name;
    };
    
    std::vector<BatchJob> jobs = {
        {std::vector<double>(1000, 1.0), 100, "Normal Job 1"},
        {std::vector<double>(1000, 2.0), 200, "High Priority Job"},
        {std::vector<double>(1000, 3.0), 50, "Low Priority Job"},
        {std::vector<double>(1000, 4.0), 100, "Normal Job 2"},
        {std::vector<double>(1000, 5.0), 255, "Critical Job"}
    };
    
    std::vector<std::pair<std::string, std::future<double>>> job_futures;
    
    auto batch_start = std::chrono::high_resolution_clock::now();
    
    for (const auto& job : jobs) {
        job_futures.push_back({
            job.name,
            pool.SubmitPriority(job.priority, cpu_intensive_task, job.data)
        });
        std::cout << "Submitted: " << job.name << " (priority: " << job.priority << ")" << std::endl;
    }
    
    std::cout << "\nJob completion order:" << std::endl;
    for (auto& [name, fut] : job_futures) {
        double result = fut.get();
        std::cout << name << " completed with result: " << result << std::endl;
    }
    
    auto batch_end = std::chrono::high_resolution_clock::now();
    auto batch_duration = std::chrono::duration_cast<std::chrono::milliseconds>(batch_end - batch_start);
    std::cout << "Batch processing completed in " << batch_duration.count() << " ms" << std::endl;
    
    // Wait for all tasks and print statistics
    pool.WaitForCompletion();
    
    std::cout << "\n=== Thread Pool Statistics ===" << std::endl;
    const auto& stats = pool.GetStats();
    std::cout << "Tasks submitted: " << stats.tasksSubmitted << std::endl;
    std::cout << "Tasks completed: " << stats.tasksCompleted << std::endl;
    std::cout << "Steal attempts: " << stats.stealAttempts << std::endl;
    std::cout << "Successful steals: " << stats.stealSuccesses << std::endl;
    
    return 0;
}