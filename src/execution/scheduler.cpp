/**
 * @file scheduler.cpp
 * @brief Async task scheduler with thread pool
 */

#include "coding_agent/execution/scheduler.hpp"
#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// Scheduler Implementation
// ============================================================================

Scheduler::Scheduler(SchedulerConfig config)
    : config_(std::move(config)), running_(false) {}

Scheduler::~Scheduler() {
    shutdown();
}

void Scheduler::start() {
    if (running_.exchange(true)) return;
    
    spdlog::info("Starting scheduler with {} workers", config_.num_workers);
    
    // Create worker threads
    for (size_t i = 0; i < config_.num_workers; ++i) {
        workers_.emplace_back([this, i] { worker_loop(i); });
    }
}

void Scheduler::shutdown() {
    if (!running_.exchange(false)) return;
    
    spdlog::info("Shutting down scheduler");
    
    queue_cv_.notify_all();
    
    for (auto& worker : workers_) {
        if (worker.joinable()) worker.join();
    }
    workers_.clear();
}

void Scheduler::pause() {
    paused_ = true;
}

void Scheduler::resume() {
    paused_ = false;
    queue_cv_.notify_all();
}

// ============================================================================
// Task Submission
// ============================================================================

std::future<Result<nlohmann::json, Error>> Scheduler::submit(
    TaskFunc task,
    int priority) 
{
    auto promise = std::make_shared<std::promise<Result<nlohmann::json, Error>>>();
    auto future = promise->get_future();
    
    {
        std::lock_guard<std::mutex> lock(queue_mutex_);
        task_queue_.push(ScheduledTask{
            std::move(task), priority, std::move(promise)});
    }
    
    queue_cv_.notify_one();
    return future;
}

std::future<Result<nlohmann::json, Error>> Scheduler::submit_delayed(
    TaskFunc task,
    std::chrono::milliseconds delay,
    int priority) 
{
    auto promise = std::make_shared<std::promise<Result<nlohmann::json, Error>>>();
    auto future = promise->get_future();
    
    // Schedule delayed execution
    std::thread([this, task = std::move(task), delay, priority, promise]() mutable {
        std::this_thread::sleep_for(delay);
        if (running_) {
            std::lock_guard<std::mutex> lock(queue_mutex_);
            task_queue_.push(ScheduledTask{
                std::move(task), priority, std::move(promise)});
            queue_cv_.notify_one();
        }
    }).detach();
    
    return future;
}

// ============================================================================
// Graph Execution
// ============================================================================

std::future<Result<nlohmann::json, Error>> Scheduler::execute_graph(
    std::shared_ptr<TaskGraph> graph,
    TaskExecutor executor) 
{
    auto promise = std::make_shared<std::promise<Result<nlohmann::json, Error>>>();
    auto future = promise->get_future();
    
    // Start graph execution in a separate thread
    std::thread([this, graph, executor = std::move(executor), promise]() mutable {
        nlohmann::json results = nlohmann::json::object();
        
        while (!graph->is_complete() && running_) {
            // Wait if paused
            while (paused_ && running_) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            
            auto ready = graph->get_ready_tasks();
            if (ready.empty()) {
                if (graph->running_count() == 0) break;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                continue;
            }
            
            // Submit ready tasks
            std::vector<std::future<Result<nlohmann::json, Error>>> futures;
            for (const auto& task_id : ready) {
                auto* node = graph->get_task(task_id);
                if (!node) continue;
                
                graph->mark_running(task_id);
                
                auto task_future = submit([this, graph, task_id, node, executor]() {
                    return executor(node->definition);
                }, node->definition.priority);
                
                futures.push_back(std::move(task_future));
            }
            
            // Wait for submitted tasks
            for (size_t i = 0; i < futures.size(); ++i) {
                if (i >= ready.size()) break;
                const auto& task_id = ready[i];
                
                try {
                    auto result = futures[i].get();
                    if (result.is_ok()) {
                        TaskResult tr;
                        tr.success = true;
                        tr.data = result.unwrap();
                        graph->mark_completed(task_id, tr);
                        results[task_id] = tr.data;
                    } else {
                        graph->mark_failed(task_id, result.error());
                    }
                } catch (const std::exception& e) {
                    graph->mark_failed(task_id, Error{
                        ErrorType::kInternalError, e.what()});
                }
            }
        }
        
        if (graph->has_failed()) {
            promise->set_value(Result<nlohmann::json, Error>::err(Error{
                ErrorType::kExecutionFailed, "One or more tasks failed"}));
        } else {
            promise->set_value(Result<nlohmann::json, Error>::ok(std::move(results)));
        }
    }).detach();
    
    return future;
}

// ============================================================================
// Batch Operations
// ============================================================================

std::vector<std::future<Result<nlohmann::json, Error>>> Scheduler::submit_batch(
    const std::vector<TaskFunc>& tasks,
    int priority) 
{
    std::vector<std::future<Result<nlohmann::json, Error>>> futures;
    futures.reserve(tasks.size());
    
    for (const auto& task : tasks) {
        futures.push_back(submit(task, priority));
    }
    
    return futures;
}

void Scheduler::wait_all(
    std::vector<std::future<Result<nlohmann::json, Error>>>& futures) 
{
    for (auto& future : futures) {
        future.wait();
    }
}

Result<nlohmann::json, Error> Scheduler::wait_any(
    std::vector<std::future<Result<nlohmann::json, Error>>>& futures) 
{
    while (true) {
        for (auto& future : futures) {
            if (future.wait_for(std::chrono::milliseconds(10)) == 
                std::future_status::ready) {
                return future.get();
            }
        }
    }
}

// ============================================================================
// Statistics
// ============================================================================

SchedulerStats Scheduler::get_stats() const {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    return stats_;
}

void Scheduler::reset_stats() {
    std::lock_guard<std::mutex> lock(stats_mutex_);
    stats_ = SchedulerStats{};
}

size_t Scheduler::queue_size() const {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    return task_queue_.size();
}

size_t Scheduler::active_tasks() const {
    return active_count_.load();
}

// ============================================================================
// Worker Implementation
// ============================================================================

void Scheduler::worker_loop(size_t worker_id) {
    spdlog::debug("Worker {} started", worker_id);
    
    while (running_) {
        ScheduledTask task;
        
        {
            std::unique_lock<std::mutex> lock(queue_mutex_);
            queue_cv_.wait(lock, [this] {
                return !running_ || (!paused_ && !task_queue_.empty());
            });
            
            if (!running_) break;
            if (task_queue_.empty()) continue;
            
            task = std::move(const_cast<ScheduledTask&>(task_queue_.top()));
            task_queue_.pop();
        }
        
        active_count_++;
        auto start = std::chrono::steady_clock::now();
        
        try {
            auto result = task.func();
            task.promise->set_value(std::move(result));
            
            std::lock_guard<std::mutex> lock(stats_mutex_);
            stats_.tasks_completed++;
        } catch (const std::exception& e) {
            task.promise->set_value(Result<nlohmann::json, Error>::err(Error{
                ErrorType::kInternalError, e.what()}));
            
            std::lock_guard<std::mutex> lock(stats_mutex_);
            stats_.tasks_failed++;
        }
        
        auto elapsed = std::chrono::steady_clock::now() - start;
        {
            std::lock_guard<std::mutex> lock(stats_mutex_);
            stats_.total_execution_time += 
                std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
        }
        
        active_count_--;
    }
    
    spdlog::debug("Worker {} stopped", worker_id);
}

nlohmann::json SchedulerStats::to_json() const {
    return {
        {"tasks_submitted", tasks_submitted},
        {"tasks_completed", tasks_completed},
        {"tasks_failed", tasks_failed},
        {"tasks_cancelled", tasks_cancelled},
        {"total_execution_time_ms", total_execution_time.count()}
    };
}

}  // namespace coding_agent
