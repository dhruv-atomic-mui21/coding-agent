/**
 * @file task_graph.cpp
 * @brief DAG-based task graph implementation
 */

#include "coding_agent/execution/task_graph.hpp"
#include <spdlog/spdlog.h>
#include <queue>
#include <algorithm>

namespace coding_agent {

// ============================================================================
// TaskDefinition
// ============================================================================

nlohmann::json TaskDefinition::to_json() const {
    return {
        {"id", id}, {"name", name}, {"action", action},
        {"parameters", parameters}, {"context", context},
        {"priority", priority}, {"timeout_ms", timeout.count()}
    };
}

TaskDefinition TaskDefinition::from_json(const nlohmann::json& j) {
    TaskDefinition td;
    td.id = j.value("id", "");
    td.name = j.value("name", "");
    td.action = j.value("action", "");
    if (j.contains("parameters")) td.parameters = j["parameters"];
    if (j.contains("context")) td.context = j["context"];
    td.priority = j.value("priority", 5);
    td.timeout = std::chrono::milliseconds(j.value("timeout_ms", 300000));
    return td;
}

// ============================================================================
// TaskGraph Implementation
// ============================================================================

TaskGraph::TaskGraph(std::string name) : name_(std::move(name)) {}

void TaskGraph::add_task(const TaskDefinition& definition) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (nodes_.count(definition.id) > 0) {
        spdlog::warn("Task already exists: {}", definition.id);
        return;
    }
    
    auto node = std::make_unique<TaskNode>();
    node->definition = definition;
    node->status = TaskStatus::kPending;
    nodes_[definition.id] = std::move(node);
    
    spdlog::debug("Added task: {} ({})", definition.name, definition.id);
}

void TaskGraph::add_dependency(const TaskId& from, const TaskId& to) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it_from = nodes_.find(from);
    auto it_to = nodes_.find(to);
    
    if (it_from == nodes_.end() || it_to == nodes_.end()) {
        spdlog::warn("Cannot add dependency: task not found");
        return;
    }
    
    it_to->second->dependencies.insert(from);
    it_from->second->dependents.insert(to);
    
    spdlog::debug("Added dependency: {} -> {}", from, to);
}

TaskNode* TaskGraph::get_task(const TaskId& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    return it != nodes_.end() ? it->second.get() : nullptr;
}

const TaskNode* TaskGraph::get_task(const TaskId& id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    return it != nodes_.end() ? it->second.get() : nullptr;
}

std::vector<TaskId> TaskGraph::get_ready_tasks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<TaskId> ready;
    
    for (const auto& [id, node] : nodes_) {
        if (node->status != TaskStatus::kPending) continue;
        
        bool deps_complete = true;
        for (const auto& dep_id : node->dependencies) {
            auto it = nodes_.find(dep_id);
            if (it == nodes_.end() || it->second->status != TaskStatus::kCompleted) {
                deps_complete = false;
                break;
            }
        }
        
        if (deps_complete) ready.push_back(id);
    }
    
    // Sort by priority (higher = first)
    std::sort(ready.begin(), ready.end(), [this](const TaskId& a, const TaskId& b) {
        return nodes_.at(a)->definition.priority > nodes_.at(b)->definition.priority;
    });
    
    return ready;
}

std::vector<TaskId> TaskGraph::topological_sort() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::unordered_map<TaskId, int> in_degree;
    for (const auto& [id, node] : nodes_) {
        in_degree[id] = static_cast<int>(node->dependencies.size());
    }
    
    std::queue<TaskId> queue;
    for (const auto& [id, degree] : in_degree) {
        if (degree == 0) queue.push(id);
    }
    
    std::vector<TaskId> result;
    while (!queue.empty()) {
        TaskId id = queue.front();
        queue.pop();
        result.push_back(id);
        
        for (const auto& dep_id : nodes_.at(id)->dependents) {
            if (--in_degree[dep_id] == 0) queue.push(dep_id);
        }
    }
    
    return result;
}

bool TaskGraph::has_cycle() const {
    return topological_sort().size() != nodes_.size();
}

// ============================================================================
// Status Management
// ============================================================================

void TaskGraph::mark_running(const TaskId& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    if (it != nodes_.end()) {
        it->second->status = TaskStatus::kRunning;
        it->second->started_at = std::chrono::system_clock::now();
        spdlog::debug("Task running: {}", id);
    }
}

void TaskGraph::mark_completed(const TaskId& id, const TaskResult& result) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    if (it != nodes_.end()) {
        it->second->status = TaskStatus::kCompleted;
        it->second->completed_at = std::chrono::system_clock::now();
        it->second->result = result;
        spdlog::debug("Task completed: {}", id);
    }
}

void TaskGraph::mark_failed(const TaskId& id, const Error& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    if (it != nodes_.end()) {
        it->second->status = TaskStatus::kFailed;
        it->second->completed_at = std::chrono::system_clock::now();
        it->second->error = error;
        spdlog::warn("Task failed: {} - {}", id, error.message);
    }
}

void TaskGraph::mark_cancelled(const TaskId& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    if (it != nodes_.end() && 
        (it->second->status == TaskStatus::kPending || 
         it->second->status == TaskStatus::kRunning)) {
        it->second->status = TaskStatus::kCancelled;
    }
}

bool TaskGraph::mark_retry(const TaskId& id) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = nodes_.find(id);
    if (it != nodes_.end()) {
        if (it->second->retry_count >= it->second->max_retries) return false;
        it->second->retry_count++;
        it->second->status = TaskStatus::kPending;
        it->second->error = std::nullopt;
        return true;
    }
    return false;
}

// ============================================================================
// Graph Queries
// ============================================================================

bool TaskGraph::is_complete() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kPending || 
            node->status == TaskStatus::kRunning) {
            return false;
        }
    }
    return true;
}

bool TaskGraph::has_failed() const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kFailed) return true;
    }
    return false;
}

size_t TaskGraph::pending_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0;
    for (const auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kPending) count++;
    }
    return count;
}

size_t TaskGraph::running_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0;
    for (const auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kRunning) count++;
    }
    return count;
}

size_t TaskGraph::completed_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t count = 0;
    for (const auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kCompleted) count++;
    }
    return count;
}

void TaskGraph::cancel_all() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [_, node] : nodes_) {
        if (node->status == TaskStatus::kPending || 
            node->status == TaskStatus::kRunning) {
            node->status = TaskStatus::kCancelled;
        }
    }
}

void TaskGraph::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& [_, node] : nodes_) {
        node->status = TaskStatus::kPending;
        node->result = std::nullopt;
        node->error = std::nullopt;
        node->retry_count = 0;
    }
}

// ============================================================================
// Statistics & Serialization
// ============================================================================

TaskGraphStats TaskGraph::get_stats() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    TaskGraphStats stats;
    stats.total_tasks = nodes_.size();
    
    for (const auto& [_, node] : nodes_) {
        switch (node->status) {
            case TaskStatus::kPending: stats.pending++; break;
            case TaskStatus::kRunning: stats.running++; break;
            case TaskStatus::kCompleted: stats.completed++; break;
            case TaskStatus::kFailed: stats.failed++; break;
            case TaskStatus::kCancelled: stats.cancelled++; break;
            default: break;
        }
    }
    
    return stats;
}

nlohmann::json TaskGraph::to_json() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    nlohmann::json j;
    j["name"] = name_;
    j["tasks"] = nlohmann::json::array();
    
    for (const auto& [id, node] : nodes_) {
        nlohmann::json task_j;
        task_j["id"] = id;
        task_j["definition"] = node->definition.to_json();
        task_j["status"] = static_cast<int>(node->status);
        task_j["dependencies"] = std::vector<TaskId>(
            node->dependencies.begin(), node->dependencies.end());
        task_j["retry_count"] = node->retry_count;
        j["tasks"].push_back(task_j);
    }
    
    j["stats"] = get_stats().to_json();
    return j;
}

TaskGraph TaskGraph::from_json(const nlohmann::json& j) {
    TaskGraph graph(j.value("name", ""));
    
    for (const auto& task_j : j["tasks"]) {
        auto def = TaskDefinition::from_json(task_j["definition"]);
        graph.add_task(def);
    }
    
    for (const auto& task_j : j["tasks"]) {
        TaskId id = task_j["id"];
        for (const auto& dep : task_j["dependencies"]) {
            graph.add_dependency(dep.get<std::string>(), id);
        }
    }
    
    return graph;
}

nlohmann::json TaskGraphStats::to_json() const {
    return {
        {"total_tasks", total_tasks},
        {"pending", pending},
        {"running", running},
        {"completed", completed},
        {"failed", failed},
        {"cancelled", cancelled},
        {"completion_percent", total_tasks > 0 ? 
            100.0 * completed / total_tasks : 0.0}
    };
}

}  // namespace coding_agent
