/**
 * @file manager_agent.cpp
 * @brief Manager/Director Agent implementation
 */

#include "coding_agent/agents/manager_agent.hpp"
#include "coding_agent/core/logger.hpp"

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// ExecutionPlan
// ============================================================================

nlohmann::json ExecutionPlan::to_json() const {
    nlohmann::json j;
    j["goal"] = goal;
    j["rationale"] = rationale;
    j["estimated_duration_ms"] = estimated_duration.count();
    j["requires_confirmation"] = requires_confirmation;
    
    j["tasks"] = nlohmann::json::array();
    for (const auto& task : tasks) {
        j["tasks"].push_back(task.to_json());
    }
    
    j["dependencies"] = nlohmann::json::array();
    for (const auto& [from, to] : dependencies) {
        j["dependencies"].push_back({{"from", from}, {"to", to}});
    }
    
    return j;
}

ExecutionPlan ExecutionPlan::from_json(const nlohmann::json& j) {
    ExecutionPlan plan;
    plan.goal = j.value("goal", "");
    plan.rationale = j.value("rationale", "");
    plan.estimated_duration = std::chrono::milliseconds(
        j.value("estimated_duration_ms", 0));
    plan.requires_confirmation = j.value("requires_confirmation", false);
    
    if (j.contains("tasks")) {
        for (const auto& t : j["tasks"]) {
            plan.tasks.push_back(TaskDefinition::from_json(t));
        }
    }
    
    if (j.contains("dependencies")) {
        for (const auto& d : j["dependencies"]) {
            plan.dependencies.emplace_back(
                d["from"].get<std::string>(),
                d["to"].get<std::string>()
            );
        }
    }
    
    return plan;
}

// ============================================================================
// ManagerAgent Implementation
// ============================================================================

ManagerAgent::ManagerAgent(ManagerAgentConfig config)
    : config_(std::move(config)) {}

void ManagerAgent::initialize(const Config& config) {
    LOG_INFO("Initializing Manager Agent");
    
    // Apply config overrides if present
    if (auto tool_config = config.get_tool_config("manager")) {
        // Apply any manager-specific settings
    }
    
    mark_initialized();
    LOG_INFO("Manager Agent initialized");
}

void ManagerAgent::shutdown() {
    LOG_INFO("Shutting down Manager Agent");
    cancel();
    agents_.clear();
}

Result<Response, Error> ManagerAgent::execute(const Request& request) {
    if (!is_initialized()) {
        return Result<Response, Error>::err(Error{
            ErrorType::kInvalidState,
            "Agent not initialized"
        });
    }
    
    stats_.requests_handled++;
    auto start = std::chrono::steady_clock::now();
    
    Result<Response, Error> result;
    
    if (request.action == "plan") {
        auto goal = request.parameters.value("goal", "");
        auto context = request.parameters.value("context", nlohmann::json::object());
        
        auto plan_result = create_plan(goal, context);
        if (plan_result.is_ok()) {
            result = Result<Response, Error>::ok(
                Response::ok(request.id, plan_result.unwrap().to_json()));
        } else {
            result = Result<Response, Error>::err(plan_result.error());
        }
    }
    else if (request.action == "execute_plan") {
        auto plan = ExecutionPlan::from_json(request.parameters["plan"]);
        auto exec_result = execute_plan(plan);
        if (exec_result.is_ok()) {
            result = Result<Response, Error>::ok(
                Response::ok(request.id, exec_result.unwrap()));
        } else {
            result = Result<Response, Error>::err(exec_result.error());
        }
    }
    else if (request.action == "run") {
        auto goal = request.parameters.value("goal", "");
        auto context = request.parameters.value("context", nlohmann::json::object());
        
        auto run_result = run(goal, context);
        if (run_result.is_ok()) {
            result = Result<Response, Error>::ok(
                Response::ok(request.id, run_result.unwrap()));
        } else {
            result = Result<Response, Error>::err(run_result.error());
        }
    }
    else if (request.action == "status") {
        result = Result<Response, Error>::ok(
            Response::ok(request.id, get_status()));
    }
    else if (request.action == "cancel") {
        cancel();
        result = Result<Response, Error>::ok(
            Response::ok(request.id, {{"cancelled", true}}));
    }
    else if (request.action == "list_agents") {
        nlohmann::json agents = nlohmann::json::array();
        for (const auto& [id, agent] : agents_) {
            agents.push_back({
                {"id", agent->id()},
                {"name", agent->name()},
                {"type", to_string(agent->type())},
                {"capabilities", agent->capabilities().to_json()}
            });
        }
        result = Result<Response, Error>::ok(
            Response::ok(request.id, {{"agents", agents}}));
    }
    else {
        result = Result<Response, Error>::err(Error{
            ErrorType::kInvalidRequest,
            "Unknown action: " + request.action
        });
    }
    
    auto elapsed = std::chrono::steady_clock::now() - start;
    stats_.total_execution_time += 
        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    
    if (result.is_ok()) {
        stats_.successful_requests++;
    } else {
        stats_.failed_requests++;
    }
    
    return result;
}

bool ManagerAgent::can_handle(const std::string& action) const {
    static const std::unordered_set<std::string> actions = {
        "plan", "execute_plan", "run", "status", "cancel", "list_agents"
    };
    return actions.count(action) > 0;
}

void ManagerAgent::save_state(Checkpoint& checkpoint) const {
    checkpoint.set("current_plan", current_plan_.to_json());
    checkpoint.set("running", running_.load());
}

void ManagerAgent::restore_state(const Checkpoint& checkpoint) {
    if (auto plan = checkpoint.get("current_plan")) {
        current_plan_ = ExecutionPlan::from_json(*plan);
    }
}

void ManagerAgent::clear_state() {
    current_plan_ = ExecutionPlan{};
    current_task_graph_.reset();
}

// ============================================================================
// Agent Management
// ============================================================================

void ManagerAgent::register_agent(AgentPtr agent) {
    if (!agent) return;
    
    LOG_INFO("Registering agent: {} ({})", agent->name(), agent->id());
    agents_[agent->id()] = std::move(agent);
}

void ManagerAgent::unregister_agent(const AgentId& agent_id) {
    agents_.erase(agent_id);
}

AgentPtr ManagerAgent::get_agent(const AgentId& agent_id) const {
    auto it = agents_.find(agent_id);
    return it != agents_.end() ? it->second : nullptr;
}

std::vector<AgentPtr> ManagerAgent::get_agents() const {
    std::vector<AgentPtr> result;
    result.reserve(agents_.size());
    for (const auto& [_, agent] : agents_) {
        result.push_back(agent);
    }
    return result;
}

std::vector<AgentPtr> ManagerAgent::get_agents_by_type(AgentType type) const {
    std::vector<AgentPtr> result;
    for (const auto& [_, agent] : agents_) {
        if (agent->type() == type) {
            result.push_back(agent);
        }
    }
    return result;
}

// ============================================================================
// Planning
// ============================================================================

Result<ExecutionPlan, Error> ManagerAgent::create_plan(
    const std::string& goal,
    const nlohmann::json& context) 
{
    LOG_INFO("Creating plan for goal: {}", goal);
    report_progress("Analyzing goal and creating plan", 0.0);
    
    return generate_plan_with_llm(goal, context);
}

Result<void, std::string> ManagerAgent::validate_plan(
    const ExecutionPlan& plan) const 
{
    if (plan.goal.empty()) {
        return Result<void, std::string>::err("Plan has no goal");
    }
    
    if (plan.tasks.empty()) {
        return Result<void, std::string>::err("Plan has no tasks");
    }
    
    // Check that all task dependencies reference valid tasks
    std::unordered_set<TaskId> task_ids;
    for (const auto& task : plan.tasks) {
        task_ids.insert(task.id);
    }
    
    for (const auto& [from, to] : plan.dependencies) {
        if (task_ids.count(from) == 0) {
            return Result<void, std::string>::err(
                "Dependency references unknown task: " + from);
        }
        if (task_ids.count(to) == 0) {
            return Result<void, std::string>::err(
                "Dependency references unknown task: " + to);
        }
    }
    
    return Result<void, std::string>::ok();
}

Result<ExecutionPlan, Error> ManagerAgent::refine_plan(
    const ExecutionPlan& current_plan,
    const std::string& feedback) 
{
    LOG_INFO("Refining plan based on feedback");
    
    // Build refinement prompt
    CompletionRequest request;
    request.model = config_.planning_model;
    request.temperature = config_.planning_temperature;
    
    request.messages = {
        ChatMessage{
            MessageRole::kSystem,
            "You are a planning agent. Refine the following execution plan based on user feedback."
        },
        ChatMessage{
            MessageRole::kUser,
            "Current plan:\n" + current_plan.to_json().dump(2) + 
            "\n\nFeedback:\n" + feedback +
            "\n\nProvide a refined plan in JSON format."
        }
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<ExecutionPlan, Error>::err(Error{
            ErrorType::kExternalService,
            "LLM call failed: " + result.error().message
        });
    }
    
    return parse_plan_response(result.unwrap().content)
        .map_err([](const std::string& e) {
            return Error{ErrorType::kInvalidResponse, e};
        });
}

// ============================================================================
// Execution
// ============================================================================

Result<nlohmann::json, Error> ManagerAgent::execute_plan(
    const ExecutionPlan& plan) 
{
    LOG_INFO("Executing plan: {}", plan.goal);
    
    auto validation = validate_plan(plan);
    if (validation.is_err()) {
        return Result<nlohmann::json, Error>::err(Error{
            ErrorType::kInvalidRequest,
            validation.error()
        });
    }
    
    // Check for approval if required
    if (plan.requires_confirmation && plan_approval_callback_) {
        if (!plan_approval_callback_(plan)) {
            return Result<nlohmann::json, Error>::err(Error{
                ErrorType::kCancelled,
                "Plan execution was not approved"
            });
        }
    }
    
    running_ = true;
    cancelled_ = false;
    current_plan_ = plan;
    
    // Build task graph
    current_task_graph_ = build_task_graph(plan);
    
    nlohmann::json results = nlohmann::json::object();
    
    // Execute tasks in topological order
    while (!current_task_graph_->is_complete() && !cancelled_) {
        auto ready_tasks = current_task_graph_->get_ready_tasks();
        
        if (ready_tasks.empty() && !current_task_graph_->is_complete()) {
            // Deadlock or all tasks running
            break;
        }
        
        for (const auto& task_id : ready_tasks) {
            if (cancelled_) break;
            
            auto* node = current_task_graph_->get_task(task_id);
            if (!node) continue;
            
            current_task_graph_->mark_running(task_id);
            report_progress("Executing: " + node->definition.name, 
                           current_task_graph_->get_stats().completion_percent() / 100.0);
            
            auto task_result = delegate_task(node->definition);
            
            if (task_result.is_ok()) {
                TaskResult tr;
                tr.success = true;
                tr.data = task_result.unwrap().data();
                current_task_graph_->mark_completed(task_id, tr);
                results[task_id] = tr.data;
                
                if (task_completed_callback_) {
                    task_completed_callback_(task_id, tr);
                }
            } else {
                if (!handle_task_failure(task_id, task_result.error())) {
                    current_task_graph_->mark_failed(task_id, task_result.error());
                }
            }
        }
    }
    
    running_ = false;
    
    if (cancelled_) {
        return Result<nlohmann::json, Error>::err(Error{
            ErrorType::kCancelled,
            "Execution was cancelled"
        });
    }
    
    if (current_task_graph_->has_failed()) {
        return Result<nlohmann::json, Error>::err(Error{
            ErrorType::kExecutionFailed,
            "One or more tasks failed"
        });
    }
    
    return Result<nlohmann::json, Error>::ok(std::move(results));
}

Result<nlohmann::json, Error> ManagerAgent::run(
    const std::string& goal,
    const nlohmann::json& context) 
{
    // Plan
    auto plan_result = create_plan(goal, context);
    if (plan_result.is_err()) {
        return Result<nlohmann::json, Error>::err(plan_result.error());
    }
    
    // Execute
    return execute_plan(plan_result.unwrap());
}

nlohmann::json ManagerAgent::get_status() const {
    nlohmann::json status;
    status["running"] = running_.load();
    status["cancelled"] = cancelled_.load();
    status["stats"] = stats_.to_json();
    status["registered_agents"] = agents_.size();
    
    if (current_task_graph_) {
        status["task_graph"] = current_task_graph_->get_stats().to_json();
    }
    
    return status;
}

void ManagerAgent::cancel() {
    cancelled_ = true;
    if (current_task_graph_) {
        current_task_graph_->cancel_all();
    }
}

// ============================================================================
// Task Delegation
// ============================================================================

Result<Response, Error> ManagerAgent::delegate_task(
    const TaskDefinition& task) 
{
    auto agent = select_agent_for_task(task);
    if (!agent) {
        return Result<Response, Error>::err(Error{
            ErrorType::kNotFound,
            "No suitable agent found for task: " + task.name
        });
    }
    
    LOG_DEBUG("Delegating task '{}' to agent '{}'", task.name, agent->id());
    
    Request request = Request::create(task.action);
    request.parameters = task.parameters;
    request.context = task.context;
    
    return agent->execute(request);
}

AgentPtr ManagerAgent::select_agent_for_task(
    const TaskDefinition& task) const 
{
    // Map task types to agent types
    static const std::unordered_map<std::string, AgentType> action_to_agent = {
        {"generate", AgentType::kCodeGen},
        {"modify", AgentType::kCodeGen},
        {"refactor", AgentType::kCodeGen},
        {"fix", AgentType::kCodeGen},
        {"search", AgentType::kResearch},
        {"lookup_api", AgentType::kResearch},
        {"find_examples", AgentType::kResearch},
        {"generate_tests", AgentType::kQA},
        {"run_tests", AgentType::kQA},
        {"lint", AgentType::kQA},
        {"validate", AgentType::kQA}
    };
    
    auto it = action_to_agent.find(task.action);
    if (it != action_to_agent.end()) {
        auto agents = get_agents_by_type(it->second);
        if (!agents.empty()) {
            return agents[0];
        }
    }
    
    // Fallback: try to find by agent_type in task
    if (task.parameters.contains("agent_type")) {
        auto agent_id = task.parameters["agent_type"].get<std::string>();
        return get_agent(agent_id);
    }
    
    return nullptr;
}

// ============================================================================
// Internal Methods
// ============================================================================

Result<ExecutionPlan, Error> ManagerAgent::generate_plan_with_llm(
    const std::string& goal,
    const nlohmann::json& context) 
{
    if (!llm_provider_) {
        return Result<ExecutionPlan, Error>::err(Error{
            ErrorType::kInvalidState,
            "No LLM provider configured"
        });
    }
    
    CompletionRequest request;
    request.model = config_.planning_model;
    request.temperature = config_.planning_temperature;
    request.max_tokens = 4096;
    
    std::string system_prompt = R"(You are a planning agent that decomposes coding tasks into subtasks.

Available agents and their capabilities:
)" + get_agent_capabilities_prompt() + R"(

Given a goal, create an execution plan with:
1. A list of tasks with unique IDs
2. Dependencies between tasks
3. The appropriate agent type for each task

Respond with a JSON object containing:
{
  "goal": "the original goal",
  "rationale": "brief explanation of the approach",
  "tasks": [
    {
      "id": "unique_task_id",
      "name": "Task Name",
      "action": "action_type",
      "parameters": {},
      "priority": 5
    }
  ],
  "dependencies": [
    {"from": "task_id_1", "to": "task_id_2"}
  ]
})";

    std::string user_prompt = "Goal: " + goal;
    if (!context.empty()) {
        user_prompt += "\n\nContext:\n" + context.dump(2);
    }
    
    request.messages = {
        ChatMessage{MessageRole::kSystem, system_prompt},
        ChatMessage{MessageRole::kUser, user_prompt}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<ExecutionPlan, Error>::err(Error{
            ErrorType::kExternalService,
            "LLM call failed: " + result.error().message
        });
    }
    
    return parse_plan_response(result.unwrap().content)
        .map_err([](const std::string& e) {
            return Error{ErrorType::kInvalidResponse, e};
        });
}

Result<ExecutionPlan, std::string> ManagerAgent::parse_plan_response(
    const std::string& response) 
{
    try {
        // Extract JSON from response (may be wrapped in markdown code blocks)
        std::string json_str = response;
        
        // Remove markdown code blocks if present
        auto json_start = response.find('{');
        auto json_end = response.rfind('}');
        if (json_start != std::string::npos && json_end != std::string::npos) {
            json_str = response.substr(json_start, json_end - json_start + 1);
        }
        
        auto j = nlohmann::json::parse(json_str);
        return Result<ExecutionPlan, std::string>::ok(ExecutionPlan::from_json(j));
    } catch (const std::exception& e) {
        return Result<ExecutionPlan, std::string>::err(
            "Failed to parse plan: " + std::string(e.what()));
    }
}

std::unique_ptr<TaskGraph> ManagerAgent::build_task_graph(
    const ExecutionPlan& plan) 
{
    auto graph = std::make_unique<TaskGraph>(plan.goal);
    
    for (const auto& task : plan.tasks) {
        graph->add_task(task);
    }
    
    for (const auto& [from, to] : plan.dependencies) {
        graph->add_dependency(from, to);
    }
    
    return graph;
}

bool ManagerAgent::handle_task_failure(
    const TaskId& id,
    const Error& error) 
{
    LOG_WARN("Task failed: {} - {}", id, error.message);
    
    auto* node = current_task_graph_->get_task(id);
    if (!node) return false;
    
    // Check if we should retry
    if (node->retry_count < config_.max_plan_retries) {
        return current_task_graph_->mark_retry(id);
    }
    
    return false;
}

std::string ManagerAgent::get_agent_capabilities_prompt() const {
    std::string prompt;
    for (const auto& [id, agent] : agents_) {
        prompt += "- " + agent->name() + " (" + std::string(id) + "): ";
        prompt += agent->description() + "\n";
        prompt += "  Actions: ";
        auto actions = agent->supported_actions();
        for (size_t i = 0; i < actions.size(); ++i) {
            prompt += actions[i];
            if (i < actions.size() - 1) prompt += ", ";
        }
        prompt += "\n";
    }
    return prompt;
}

}  // namespace coding_agent
