/**
 * @file agent.hpp
 * @brief Abstract base class for all agents
 * 
 * Defines the Agent interface that all specialized agents
 * (Manager, CodeGen, Research, QA) must implement.
 */

#ifndef CODING_AGENT_AGENTS_AGENT_HPP
#define CODING_AGENT_AGENTS_AGENT_HPP

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "coding_agent/core/config.hpp"
#include "coding_agent/core/result.hpp"
#include "coding_agent/core/types.hpp"
#include "coding_agent/llm/provider.hpp"
#include "coding_agent/tools/tool_registry.hpp"

namespace coding_agent {

// Forward declarations
class StateManager;
class Checkpoint;

/**
 * @brief Agent capabilities flags
 */
struct AgentCapabilities {
    bool can_use_tools = true;
    bool can_call_llm = true;
    bool can_spawn_subtasks = false;
    bool can_access_filesystem = false;
    bool can_access_network = false;
    bool requires_confirmation = false;
    std::vector<std::string> allowed_tools;

    [[nodiscard]] nlohmann::json to_json() const;
    static AgentCapabilities from_json(const nlohmann::json& j);
};

/**
 * @brief Agent execution statistics
 */
struct AgentStats {
    int requests_handled = 0;
    int successful_requests = 0;
    int failed_requests = 0;
    int llm_calls = 0;
    int tool_calls = 0;
    int tokens_used = 0;
    std::chrono::milliseconds total_execution_time{0};
    std::chrono::milliseconds total_llm_time{0};

    [[nodiscard]] nlohmann::json to_json() const;
    void reset();
};

/**
 * @brief Abstract base class for all agents
 * 
 * Agents are autonomous units that can:
 * - Receive and process requests
 * - Use LLM providers for reasoning
 * - Call tools to interact with external systems
 * - Maintain state across requests
 * - Be checkpointed and restored
 * 
 * Lifecycle:
 * 1. Construction with dependencies
 * 2. initialize() - Setup internal state
 * 3. execute() - Handle requests (can be called multiple times)
 * 4. shutdown() - Cleanup
 * 
 * Example implementation:
 * @code
 * class MyAgent : public Agent {
 * public:
 *     std::string id() const override { return "my_agent"; }
 *     AgentType type() const override { return AgentType::kCustom; }
 *     
 *     void initialize(const Config& config) override {
 *         // Setup
 *     }
 *     
 *     Result<Response, Error> execute(const Request& request) override {
 *         // Process request
 *         auto llm_result = llm_provider_->ask("...");
 *         // ...
 *         return Response::ok(request.id, result);
 *     }
 * };
 * @endcode
 */
class Agent {
public:
    virtual ~Agent() = default;

    // ========================================================================
    // Identity
    // ========================================================================

    /**
     * @brief Get unique agent identifier
     */
    [[nodiscard]] virtual AgentId id() const = 0;

    /**
     * @brief Get agent type
     */
    [[nodiscard]] virtual AgentType type() const = 0;

    /**
     * @brief Get human-readable name
     */
    [[nodiscard]] virtual std::string name() const { return std::string(to_string(type())); }

    /**
     * @brief Get agent description
     */
    [[nodiscard]] virtual std::string description() const { return ""; }

    /**
     * @brief Get agent capabilities
     */
    [[nodiscard]] virtual AgentCapabilities capabilities() const {
        return AgentCapabilities{};
    }

    // ========================================================================
    // Lifecycle
    // ========================================================================

    /**
     * @brief Initialize the agent
     * 
     * Called once before any execute() calls.
     * 
     * @param config Agent configuration
     */
    virtual void initialize(const Config& config) = 0;

    /**
     * @brief Shutdown the agent
     * 
     * Called when agent is being destroyed. Release resources.
     */
    virtual void shutdown() {}

    /**
     * @brief Check if agent is initialized
     */
    [[nodiscard]] bool is_initialized() const { return initialized_; }

    // ========================================================================
    // Execution
    // ========================================================================

    /**
     * @brief Execute a request
     * 
     * This is the main entry point for agent functionality.
     * Agents should process the request and return a response.
     * 
     * @param request The request to process
     * @return Response containing result or error
     */
    [[nodiscard]] virtual Result<Response, Error> execute(
        const Request& request) = 0;

    /**
     * @brief Execute with timeout
     */
    [[nodiscard]] Result<Response, Error> execute_with_timeout(
        const Request& request,
        std::chrono::milliseconds timeout);

    /**
     * @brief Check if agent can handle a specific action
     */
    [[nodiscard]] virtual bool can_handle(const std::string& action) const {
        return true;
    }

    /**
     * @brief Get list of supported actions
     */
    [[nodiscard]] virtual std::vector<std::string> supported_actions() const {
        return {};
    }

    // ========================================================================
    // State Management
    // ========================================================================

    /**
     * @brief Save agent state to checkpoint
     */
    virtual void save_state(Checkpoint& checkpoint) const {}

    /**
     * @brief Restore agent state from checkpoint
     */
    virtual void restore_state(const Checkpoint& checkpoint) {}

    /**
     * @brief Clear agent state
     */
    virtual void clear_state() {}

    // ========================================================================
    // Dependencies
    // ========================================================================

    /**
     * @brief Set LLM provider
     */
    void set_llm_provider(LLMProviderPtr provider) {
        llm_provider_ = std::move(provider);
    }

    /**
     * @brief Get LLM provider
     */
    [[nodiscard]] LLMProviderPtr llm_provider() const { return llm_provider_; }

    /**
     * @brief Set tool registry
     */
    void set_tool_registry(std::shared_ptr<ToolRegistry> registry) {
        tool_registry_ = std::move(registry);
    }

    /**
     * @brief Set state manager
     */
    void set_state_manager(std::shared_ptr<StateManager> manager) {
        state_manager_ = std::move(manager);
    }

    // ========================================================================
    // Statistics
    // ========================================================================

    /**
     * @brief Get execution statistics
     */
    [[nodiscard]] const AgentStats& stats() const { return stats_; }

    /**
     * @brief Reset statistics
     */
    void reset_stats() { stats_.reset(); }

    // ========================================================================
    // Callbacks
    // ========================================================================

    using ProgressCallback = std::function<void(const std::string& message, double progress)>;
    using ToolCallCallback = std::function<bool(const std::string& tool, const nlohmann::json& args)>;

    /**
     * @brief Set progress callback
     */
    void set_progress_callback(ProgressCallback callback) {
        progress_callback_ = std::move(callback);
    }

    /**
     * @brief Set tool call confirmation callback
     */
    void set_tool_call_callback(ToolCallCallback callback) {
        tool_call_callback_ = std::move(callback);
    }

protected:
    LLMProviderPtr llm_provider_;
    std::shared_ptr<ToolRegistry> tool_registry_;
    std::shared_ptr<StateManager> state_manager_;
    bool initialized_ = false;
    AgentStats stats_;
    ProgressCallback progress_callback_;
    ToolCallCallback tool_call_callback_;

    // ========================================================================
    // Helper Methods
    // ========================================================================

    /**
     * @brief Call LLM and track statistics
     */
    [[nodiscard]] Result<CompletionResponse, LLMError> call_llm(
        const CompletionRequest& request);

    /**
     * @brief Execute a tool and track statistics
     */
    [[nodiscard]] ToolResult call_tool(
        const std::string& tool_name,
        const nlohmann::json& input,
        const ExecutionContext& ctx);

    /**
     * @brief Report progress
     */
    void report_progress(const std::string& message, double progress = -1);

    /**
     * @brief Mark as initialized
     */
    void mark_initialized() { initialized_ = true; }
};

/**
 * @brief Shared pointer to Agent
 */
using AgentPtr = std::shared_ptr<Agent>;

/**
 * @brief Unique pointer to Agent
 */
using AgentUniquePtr = std::unique_ptr<Agent>;

// ============================================================================
// Agent Factory
// ============================================================================

/**
 * @brief Factory for creating agents
 */
class AgentFactory {
public:
    using CreatorFunc = std::function<AgentUniquePtr()>;

    /**
     * @brief Register an agent type
     */
    static void register_agent(AgentType type, CreatorFunc creator);

    /**
     * @brief Register an agent by name
     */
    static void register_agent(const std::string& name, CreatorFunc creator);

    /**
     * @brief Create an agent
     */
    static AgentUniquePtr create(AgentType type);

    /**
     * @brief Create an agent by name
     */
    static AgentUniquePtr create(const std::string& name);

    /**
     * @brief Get registered agent types
     */
    static std::vector<std::string> registered_agents();

private:
    static std::unordered_map<std::string, CreatorFunc>& registry();
};

}  // namespace coding_agent

#endif  // CODING_AGENT_AGENTS_AGENT_HPP
