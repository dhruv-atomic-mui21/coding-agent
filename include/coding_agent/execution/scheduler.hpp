/**
 * @file scheduler.hpp
 * @brief Async task scheduler with thread pool
 * 
 * Provides concurrent task execution with priority queuing,
 * cancellation, and progress tracking.
 */

#ifndef CODING_AGENT_EXECUTION_SCHEDULER_HPP
#define CODING_AGENT_EXECUTION_SCHEDULER_HPP

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <queue>
#include <thread>
#include <vector>

#include "coding_agent/core/types.hpp"
#include "coding_agent/execution/task_graph.hpp"

namespace coding_agent {

// Forward declarations
class Agent;

/**
 * @brief Scheduler configuration
 */
struct SchedulerConfig {
    int max_concurrent_tasks = 4;
    std::chrono::seconds default_timeout{300};
    bool enable_priority_queue = true;
    bool auto_retry_transient = true;
    int max_retries = 3;
    std::chrono::milliseconds retry_delay{1000};
};

/**
 * @brief Task execution context for scheduler
 */
struct ScheduledTask {
    TaskId id;
    TaskDefinition definition;
    std::function<Result<Response, Error>()> executor;
    Priority priority;
    std::chrono::steady_clock::time_point scheduled_at;
    std::optional<std::chrono::steady_clock::time_point> deadline;

    // Comparison for priority queue (higher priority first)
    bool operator<(const ScheduledTask& other) const {
        if (priority != other.priority) {
            return priority < other.priority;
        }
        return scheduled_at > other.scheduled_at;  // FIFO for same priority
    }
};

/**
 * @brief Scheduler statistics
 */
struct SchedulerStats {
    int tasks_executed = 0;
    int tasks_succeeded = 0;
    int tasks_failed = 0;
    int tasks_cancelled = 0;
    int tasks_timed_out = 0;
    int current_queue_size = 0;
    int active_workers = 0;
    std::chrono::milliseconds total_execution_time{0};
    std::chrono::milliseconds average_wait_time{0};

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Async task scheduler
 * 
 * Manages concurrent execution of tasks from a TaskGraph using
 * a thread pool. Features:
 * - Priority-based scheduling
 * - Configurable concurrency
 * - Automatic retry for transient failures
 * - Timeout handling
 * - Cancellation support
 * - Progress callbacks
 * 
 * Example usage:
 * @code
 * Scheduler scheduler(SchedulerConfig{.max_concurrent_tasks = 4});
 * scheduler.start();
 * 
 * // Execute a task graph
 * TaskGraph graph;
 * // ... populate graph ...
 * 
 * auto future = scheduler.execute_graph(graph, agent_resolver);
 * auto results = future.get();
 * 
 * scheduler.stop();
 * @endcode
 */
class Scheduler {
public:
    explicit Scheduler(SchedulerConfig config = {});
    ~Scheduler();

    // Prevent copying
    Scheduler(const Scheduler&) = delete;
    Scheduler& operator=(const Scheduler&) = delete;

    // ========================================================================
    // Lifecycle
    // ========================================================================

    /**
     * @brief Start the scheduler
     */
    void start();

    /**
     * @brief Stop the scheduler
     * 
     * @param wait_for_current Wait for currently running tasks to complete
     */
    void stop(bool wait_for_current = true);

    /**
     * @brief Check if scheduler is running
     */
    [[nodiscard]] bool is_running() const { return running_; }

    // ========================================================================
    // Task Submission
    // ========================================================================

    /**
     * @brief Schedule a single task
     * 
     * @param task Task definition
     * @param executor Function to execute the task
     * @return Future for task result
     */
    std::future<TaskResult> schedule(
        TaskDefinition task,
        std::function<Result<Response, Error>()> executor);

    /**
     * @brief Schedule a task with priority
     */
    std::future<TaskResult> schedule_with_priority(
        TaskDefinition task,
        std::function<Result<Response, Error>()> executor,
        Priority priority);

    /**
     * @brief Execute an entire task graph
     * 
     * @param graph The task graph to execute
     * @param agent_resolver Function to get agent for each task
     * @return Future for all results
     */
    using AgentResolver = std::function<std::shared_ptr<Agent>(const TaskDefinition&)>;
    
    std::future<std::unordered_map<TaskId, TaskResult>> execute_graph(
        TaskGraph& graph,
        AgentResolver agent_resolver);

    // ========================================================================
    // Control
    // ========================================================================

    /**
     * @brief Cancel a specific task
     */
    bool cancel_task(const TaskId& id);

    /**
     * @brief Cancel all pending tasks
     */
    void cancel_all();

    /**
     * @brief Pause scheduling (running tasks continue)
     */
    void pause();

    /**
     * @brief Resume scheduling
     */
    void resume();

    /**
     * @brief Check if paused
     */
    [[nodiscard]] bool is_paused() const { return paused_; }

    /**
     * @brief Wait for all tasks to complete
     */
    void wait_all();

    /**
     * @brief Wait with timeout
     */
    bool wait_for(std::chrono::milliseconds timeout);

    // ========================================================================
    // Status
    // ========================================================================

    /**
     * @brief Get current queue size
     */
    [[nodiscard]] size_t queue_size() const;

    /**
     * @brief Get number of running tasks
     */
    [[nodiscard]] int running_count() const { return active_count_; }

    /**
     * @brief Get scheduler statistics
     */
    [[nodiscard]] SchedulerStats get_stats() const;

    /**
     * @brief Get task status
     */
    [[nodiscard]] std::optional<TaskStatus> get_task_status(const TaskId& id) const;

    // ========================================================================
    // Callbacks
    // ========================================================================

    using TaskStartCallback = std::function<void(const TaskId&)>;
    using TaskCompleteCallback = std::function<void(const TaskId&, const TaskResult&)>;
    using ProgressCallback = std::function<void(int completed, int total)>;

    /**
     * @brief Set callback for task start
     */
    void set_on_task_start(TaskStartCallback callback) {
        on_task_start_ = std::move(callback);
    }

    /**
     * @brief Set callback for task completion
     */
    void set_on_task_complete(TaskCompleteCallback callback) {
        on_task_complete_ = std::move(callback);
    }

    /**
     * @brief Set callback for overall progress
     */
    void set_on_progress(ProgressCallback callback) {
        on_progress_ = std::move(callback);
    }

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Update configuration (takes effect on next start)
     */
    void set_config(const SchedulerConfig& config) { config_ = config; }

    /**
     * @brief Get current configuration
     */
    [[nodiscard]] const SchedulerConfig& config() const { return config_; }

private:
    SchedulerConfig config_;
    std::vector<std::thread> workers_;
    std::priority_queue<ScheduledTask> task_queue_;
    std::unordered_map<TaskId, std::promise<TaskResult>> task_promises_;
    std::unordered_map<TaskId, TaskStatus> task_status_;
    std::unordered_set<TaskId> cancelled_tasks_;

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable completion_cv_;

    std::atomic<bool> running_{false};
    std::atomic<bool> paused_{false};
    std::atomic<int> active_count_{0};
    std::atomic<int> completed_count_{0};
    std::atomic<int> total_count_{0};

    // Statistics
    SchedulerStats stats_;

    // Callbacks
    TaskStartCallback on_task_start_;
    TaskCompleteCallback on_task_complete_;
    ProgressCallback on_progress_;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Worker thread function
     */
    void worker_loop();

    /**
     * @brief Execute a single task
     */
    TaskResult execute_task(const ScheduledTask& task);

    /**
     * @brief Handle task completion
     */
    void on_task_finished(const TaskId& id, TaskResult result);

    /**
     * @brief Check if should retry
     */
    bool should_retry(const TaskResult& result, int retry_count) const;

    /**
     * @brief Notify progress
     */
    void notify_progress();
};

// ============================================================================
// Convenience Functions
// ============================================================================

/**
 * @brief Execute tasks in parallel
 */
template<typename Func>
std::vector<std::future<std::invoke_result_t<Func>>> parallel_for(
    Scheduler& scheduler,
    int count,
    Func&& func) 
{
    using ResultType = std::invoke_result_t<Func>;
    std::vector<std::future<ResultType>> futures;
    futures.reserve(count);

    for (int i = 0; i < count; ++i) {
        TaskDefinition def;
        def.id = "parallel_" + std::to_string(i);
        def.name = "Parallel Task " + std::to_string(i);
        
        futures.push_back(scheduler.schedule(
            std::move(def),
            [f = std::forward<Func>(func)]() -> Result<Response, Error> {
                // Execute and wrap result
                auto result = f();
                return Response::ok("", nlohmann::json{{"result", result}});
            }
        ));
    }

    return futures;
}

}  // namespace coding_agent

#endif  // CODING_AGENT_EXECUTION_SCHEDULER_HPP
