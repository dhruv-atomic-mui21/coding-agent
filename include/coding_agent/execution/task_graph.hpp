/**
 * @file task_graph.hpp
 * @brief DAG-based task execution graph
 * 
 * Provides a directed acyclic graph structure for organizing
 * and tracking task execution with dependencies.
 */

#ifndef CODING_AGENT_EXECUTION_TASK_GRAPH_HPP
#define CODING_AGENT_EXECUTION_TASK_GRAPH_HPP

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "coding_agent/core/types.hpp"

namespace coding_agent {

/**
 * @brief Node in the task graph
 */
struct TaskNode {
    TaskDefinition definition;
    TaskStatus status = TaskStatus::kPending;
    std::optional<TaskResult> result;
    std::vector<TaskId> dependencies;
    std::vector<TaskId> dependents;
    int retry_count = 0;
    std::chrono::steady_clock::time_point queued_at;
    std::optional<std::chrono::steady_clock::time_point> started_at;
    std::optional<std::chrono::steady_clock::time_point> completed_at;

    [[nodiscard]] nlohmann::json to_json() const;
    static TaskNode from_json(const nlohmann::json& j);
};

/**
 * @brief Task graph statistics
 */
struct TaskGraphStats {
    int total_tasks = 0;
    int pending_tasks = 0;
    int running_tasks = 0;
    int completed_tasks = 0;
    int failed_tasks = 0;
    int cancelled_tasks = 0;
    std::chrono::milliseconds elapsed_time{0};

    [[nodiscard]] double completion_percent() const {
        return total_tasks > 0 
            ? 100.0 * (completed_tasks + failed_tasks) / total_tasks 
            : 0.0;
    }

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Directed Acyclic Graph for task execution
 * 
 * The TaskGraph organizes tasks with their dependencies and tracks
 * execution state. It provides:
 * - Topological ordering of tasks
 * - Ready task identification
 * - Cycle detection
 * - Progress tracking
 * - Serialization for checkpointing
 * 
 * Example usage:
 * @code
 * TaskGraph graph;
 * 
 * // Add tasks
 * auto id1 = graph.add_task(task1);
 * auto id2 = graph.add_task(task2);
 * auto id3 = graph.add_task(task3);
 * 
 * // Add dependencies: task3 depends on task1 and task2
 * graph.add_dependency(id1, id3);
 * graph.add_dependency(id2, id3);
 * 
 * // Get tasks ready to execute
 * auto ready = graph.get_ready_tasks();  // Returns [id1, id2]
 * 
 * // Mark completion
 * graph.mark_completed(id1, result1);
 * @endcode
 */
class TaskGraph {
public:
    TaskGraph() = default;
    explicit TaskGraph(const std::string& name);

    // ========================================================================
    // Graph Construction
    // ========================================================================

    /**
     * @brief Add a task to the graph
     * 
     * @param definition Task definition
     * @return Task ID
     */
    TaskId add_task(TaskDefinition definition);

    /**
     * @brief Add a dependency between tasks
     * 
     * @param from_id Task that must complete first
     * @param to_id Task that depends on from_id
     * @return true if dependency added, false if would create cycle
     */
    bool add_dependency(const TaskId& from_id, const TaskId& to_id);

    /**
     * @brief Remove a task from the graph
     */
    bool remove_task(const TaskId& id);

    /**
     * @brief Clear all tasks
     */
    void clear();

    // ========================================================================
    // Task Access
    // ========================================================================

    /**
     * @brief Get task node by ID
     */
    [[nodiscard]] TaskNode* get_task(const TaskId& id);
    [[nodiscard]] const TaskNode* get_task(const TaskId& id) const;

    /**
     * @brief Check if task exists
     */
    [[nodiscard]] bool has_task(const TaskId& id) const;

    /**
     * @brief Get all task IDs
     */
    [[nodiscard]] std::vector<TaskId> get_all_task_ids() const;

    /**
     * @brief Get tasks by status
     */
    [[nodiscard]] std::vector<TaskId> get_tasks_by_status(TaskStatus status) const;

    // ========================================================================
    // Execution Control
    // ========================================================================

    /**
     * @brief Get tasks ready for execution
     * 
     * Returns tasks that:
     * - Are in pending status
     * - Have all dependencies completed successfully
     */
    [[nodiscard]] std::vector<TaskId> get_ready_tasks() const;

    /**
     * @brief Mark task as running
     */
    void mark_running(const TaskId& id);

    /**
     * @brief Mark task as completed
     */
    void mark_completed(const TaskId& id, TaskResult result);

    /**
     * @brief Mark task as failed
     */
    void mark_failed(const TaskId& id, Error error);

    /**
     * @brief Mark task for retry
     */
    bool mark_retry(const TaskId& id);

    /**
     * @brief Cancel a task and its dependents
     */
    void cancel_task(const TaskId& id);

    /**
     * @brief Cancel all pending tasks
     */
    void cancel_all();

    // ========================================================================
    // Graph Analysis
    // ========================================================================

    /**
     * @brief Check if graph has cycles
     */
    [[nodiscard]] bool has_cycle() const;

    /**
     * @brief Get topological order of tasks
     */
    [[nodiscard]] std::vector<TaskId> topological_order() const;

    /**
     * @brief Get critical path (longest path through graph)
     */
    [[nodiscard]] std::vector<TaskId> critical_path() const;

    /**
     * @brief Get dependencies for a task
     */
    [[nodiscard]] std::vector<TaskId> get_dependencies(const TaskId& id) const;

    /**
     * @brief Get dependents of a task
     */
    [[nodiscard]] std::vector<TaskId> get_dependents(const TaskId& id) const;

    /**
     * @brief Check if all dependencies are satisfied
     */
    [[nodiscard]] bool dependencies_satisfied(const TaskId& id) const;

    // ========================================================================
    // Status
    // ========================================================================

    /**
     * @brief Check if all tasks are complete
     */
    [[nodiscard]] bool is_complete() const;

    /**
     * @brief Check if any task has failed
     */
    [[nodiscard]] bool has_failed() const;

    /**
     * @brief Get graph statistics
     */
    [[nodiscard]] TaskGraphStats get_stats() const;

    /**
     * @brief Get number of tasks
     */
    [[nodiscard]] size_t size() const { return nodes_.size(); }

    /**
     * @brief Check if graph is empty
     */
    [[nodiscard]] bool empty() const { return nodes_.empty(); }

    // ========================================================================
    // Callbacks
    // ========================================================================

    using TaskCallback = std::function<void(const TaskId&, const TaskNode&)>;

    /**
     * @brief Set callback for task state changes
     */
    void set_on_state_change(TaskCallback callback) {
        on_state_change_ = std::move(callback);
    }

    // ========================================================================
    // Serialization
    // ========================================================================

    /**
     * @brief Convert to JSON
     */
    [[nodiscard]] nlohmann::json to_json() const;

    /**
     * @brief Load from JSON
     */
    static TaskGraph from_json(const nlohmann::json& j);

    // ========================================================================
    // Visualization
    // ========================================================================

    /**
     * @brief Generate DOT format for visualization
     */
    [[nodiscard]] std::string to_dot() const;

    /**
     * @brief Generate Mermaid format for visualization
     */
    [[nodiscard]] std::string to_mermaid() const;

    // ========================================================================
    // Thread Safety
    // ========================================================================

    /**
     * @brief Lock the graph for batch operations
     */
    std::unique_lock<std::mutex> lock() {
        return std::unique_lock<std::mutex>(mutex_);
    }

private:
    std::string name_;
    std::unordered_map<TaskId, TaskNode> nodes_;
    mutable std::mutex mutex_;
    std::chrono::steady_clock::time_point start_time_;
    TaskCallback on_state_change_;

    /**
     * @brief Generate unique task ID
     */
    [[nodiscard]] TaskId generate_id() const;

    /**
     * @brief DFS helper for cycle detection
     */
    [[nodiscard]] bool has_cycle_dfs(
        const TaskId& id,
        std::unordered_set<TaskId>& visited,
        std::unordered_set<TaskId>& rec_stack) const;

    /**
     * @brief Notify state change
     */
    void notify_state_change(const TaskId& id);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_EXECUTION_TASK_GRAPH_HPP
