/**
 * @file manager_agent.hpp
 * @brief Manager/Director Agent for orchestration
 * 
 * The Manager Agent is the central orchestrator that:
 * - Decomposes high-level goals into subtasks
 * - Schedules and coordinates other agents
 * - Manages workflow state and task graph
 * - Acts as decision gatekeeper
 */

#ifndef CODING_AGENT_AGENTS_MANAGER_AGENT_HPP
#define CODING_AGENT_AGENTS_MANAGER_AGENT_HPP

#include <functional>
#include <memory>
#include <queue>
#include <string>
#include <unordered_map>
#include <vector>

#include "coding_agent/agents/agent.hpp"
#include "coding_agent/execution/task_graph.hpp"

namespace coding_agent {

// Forward declarations
class Scheduler;
class Workflow;

/**
 * @brief Goal decomposition plan
 */
struct ExecutionPlan {
    std::string goal;
    std::string rationale;
    std::vector<TaskDefinition> tasks;
    std::vector<std::pair<TaskId, TaskId>> dependencies;  // from -> to
    std::chrono::milliseconds estimated_duration;
    bool requires_confirmation = false;

    [[nodiscard]] nlohmann::json to_json() const;
    static ExecutionPlan from_json(const nlohmann::json& j);
};

/**
 * @brief Manager Agent configuration
 */
struct ManagerAgentConfig {
    std::string planning_model = "gpt-4";
    double planning_temperature = 0.3;
    int max_plan_retries = 3;
    int max_concurrent_agents = 4;
    bool auto_approve_plans = false;
    bool validate_tool_calls = true;
    std::chrono::seconds plan_timeout{120};
};

/**
 * @brief Manager/Director Agent
 * 
 * The Manager Agent serves as the central orchestrator in the multi-agent
 * system. It does NOT execute code or perform side effects directly.
 * Instead, it:
 * 
 * 1. **Plans**: Decomposes high-level goals into structured task graphs
 * 2. **Schedules**: Assigns tasks to appropriate specialized agents
 * 3. **Coordinates**: Manages inter-agent communication and data flow
 * 4. **Monitors**: Tracks execution progress and handles failures
 * 5. **Decides**: Acts as gatekeeper for important decisions
 * 
 * Supported actions:
 * - "plan": Create execution plan from goal
 * - "execute_plan": Execute a previously created plan
 * - "run": Plan and execute in one step
 * - "status": Get current execution status
 * - "cancel": Cancel running execution
 * 
 * Example usage:
 * @code
 * Request req;
 * req.action = "run";
 * req.parameters = {
 *     {"goal", "Add a new REST endpoint for user authentication"},
 *     {"context", {
 *         {"project_path", "/path/to/project"},
 *         {"language", "python"}
 *     }}
 * };
 * 
 * auto result = manager->execute(req);
 * @endcode
 */
class ManagerAgent : public Agent {
public:
    explicit ManagerAgent(ManagerAgentConfig config = {});
    ~ManagerAgent() override = default;

    // ========================================================================
    // Agent Interface
    // ========================================================================

    [[nodiscard]] AgentId id() const override { return "manager"; }

    [[nodiscard]] AgentType type() const override { return AgentType::kManager; }

    [[nodiscard]] std::string name() const override { return "Manager Agent"; }

    [[nodiscard]] std::string description() const override {
        return "Central orchestrator for planning and coordinating multi-agent workflows";
    }

    [[nodiscard]] AgentCapabilities capabilities() const override {
        return AgentCapabilities{
            .can_use_tools = false,  // Delegates to other agents
            .can_call_llm = true,
            .can_spawn_subtasks = true,
            .can_access_filesystem = false,
            .can_access_network = false,
            .requires_confirmation = true
        };
    }

    void initialize(const Config& config) override;
    void shutdown() override;

    [[nodiscard]] Result<Response, Error> execute(
        const Request& request) override;

    [[nodiscard]] bool can_handle(const std::string& action) const override;

    [[nodiscard]] std::vector<std::string> supported_actions() const override {
        return {"plan", "execute_plan", "run", "status", "cancel", "list_agents"};
    }

    void save_state(Checkpoint& checkpoint) const override;
    void restore_state(const Checkpoint& checkpoint) override;
    void clear_state() override;

    // ========================================================================
    // Agent Management
    // ========================================================================

    /**
     * @brief Register a specialized agent
     */
    void register_agent(AgentPtr agent);

    /**
     * @brief Unregister an agent
     */
    void unregister_agent(const AgentId& agent_id);

    /**
     * @brief Get registered agent by ID
     */
    [[nodiscard]] AgentPtr get_agent(const AgentId& agent_id) const;

    /**
     * @brief Get all registered agents
     */
    [[nodiscard]] std::vector<AgentPtr> get_agents() const;

    /**
     * @brief Get agents by type
     */
    [[nodiscard]] std::vector<AgentPtr> get_agents_by_type(AgentType type) const;

    // ========================================================================
    // Planning
    // ========================================================================

    /**
     * @brief Create execution plan from goal
     */
    [[nodiscard]] Result<ExecutionPlan, Error> create_plan(
        const std::string& goal,
        const nlohmann::json& context = {});

    /**
     * @brief Validate a plan
     */
    [[nodiscard]] Result<void, std::string> validate_plan(
        const ExecutionPlan& plan) const;

    /**
     * @brief Refine a plan based on feedback
     */
    [[nodiscard]] Result<ExecutionPlan, Error> refine_plan(
        const ExecutionPlan& current_plan,
        const std::string& feedback);

    // ========================================================================
    // Execution
    // ========================================================================

    /**
     * @brief Execute a plan
     */
    [[nodiscard]] Result<nlohmann::json, Error> execute_plan(
        const ExecutionPlan& plan);

    /**
     * @brief Execute goal directly (plan + execute)
     */
    [[nodiscard]] Result<nlohmann::json, Error> run(
        const std::string& goal,
        const nlohmann::json& context = {});

    /**
     * @brief Get current execution status
     */
    [[nodiscard]] nlohmann::json get_status() const;

    /**
     * @brief Cancel current execution
     */
    void cancel();

    /**
     * @brief Check if execution is in progress
     */
    [[nodiscard]] bool is_running() const { return running_; }

    // ========================================================================
    // Task Delegation
    // ========================================================================

    /**
     * @brief Delegate task to appropriate agent
     */
    [[nodiscard]] Result<Response, Error> delegate_task(
        const TaskDefinition& task);

    /**
     * @brief Select agent for task
     */
    [[nodiscard]] AgentPtr select_agent_for_task(
        const TaskDefinition& task) const;

    // ========================================================================
    // Callbacks
    // ========================================================================

    using PlanApprovalCallback = std::function<bool(const ExecutionPlan&)>;
    using TaskCompletedCallback = std::function<void(const TaskId&, const TaskResult&)>;

    /**
     * @brief Set callback for plan approval
     */
    void set_plan_approval_callback(PlanApprovalCallback callback) {
        plan_approval_callback_ = std::move(callback);
    }

    /**
     * @brief Set callback for task completion
     */
    void set_task_completed_callback(TaskCompletedCallback callback) {
        task_completed_callback_ = std::move(callback);
    }

    // ========================================================================
    // Configuration
    // ========================================================================

    void set_config(const ManagerAgentConfig& config) { config_ = config; }
    [[nodiscard]] const ManagerAgentConfig& config() const { return config_; }

private:
    ManagerAgentConfig config_;
    std::unordered_map<AgentId, AgentPtr> agents_;
    std::unique_ptr<TaskGraph> current_task_graph_;
    std::unique_ptr<Scheduler> scheduler_;
    ExecutionPlan current_plan_;
    std::atomic<bool> running_{false};
    std::atomic<bool> cancelled_{false};

    PlanApprovalCallback plan_approval_callback_;
    TaskCompletedCallback task_completed_callback_;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Generate plan using LLM
     */
    [[nodiscard]] Result<ExecutionPlan, Error> generate_plan_with_llm(
        const std::string& goal,
        const nlohmann::json& context);

    /**
     * @brief Parse LLM response into plan
     */
    [[nodiscard]] Result<ExecutionPlan, std::string> parse_plan_response(
        const std::string& response);

    /**
     * @brief Build task graph from plan
     */
    [[nodiscard]] std::unique_ptr<TaskGraph> build_task_graph(
        const ExecutionPlan& plan);

    /**
     * @brief Execute next ready tasks
     */
    void execute_ready_tasks();

    /**
     * @brief Handle task completion
     */
    void on_task_completed(const TaskId& id, const TaskResult& result);

    /**
     * @brief Handle task failure
     */
    [[nodiscard]] bool handle_task_failure(
        const TaskId& id,
        const Error& error);

    /**
     * @brief Get agent capability description for LLM
     */
    [[nodiscard]] std::string get_agent_capabilities_prompt() const;
};

}  // namespace coding_agent

#endif  // CODING_AGENT_AGENTS_MANAGER_AGENT_HPP
