/**
 * @file agent.cpp
 * @brief Base agent implementation
 */

#include "coding_agent/agents/agent.hpp"

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// AgentCapabilities
// ============================================================================

nlohmann::json AgentCapabilities::to_json() const {
    return {
        {"can_use_tools", can_use_tools},
        {"can_call_llm", can_call_llm},
        {"can_spawn_subtasks", can_spawn_subtasks},
        {"can_access_filesystem", can_access_filesystem},
        {"can_access_network", can_access_network},
        {"requires_confirmation", requires_confirmation},
        {"allowed_tools", allowed_tools}
    };
}

AgentCapabilities AgentCapabilities::from_json(const nlohmann::json& j) {
    AgentCapabilities caps;
    if (j.contains("can_use_tools")) caps.can_use_tools = j["can_use_tools"];
    if (j.contains("can_call_llm")) caps.can_call_llm = j["can_call_llm"];
    if (j.contains("can_spawn_subtasks")) caps.can_spawn_subtasks = j["can_spawn_subtasks"];
    if (j.contains("can_access_filesystem")) caps.can_access_filesystem = j["can_access_filesystem"];
    if (j.contains("can_access_network")) caps.can_access_network = j["can_access_network"];
    if (j.contains("requires_confirmation")) caps.requires_confirmation = j["requires_confirmation"];
    if (j.contains("allowed_tools")) {
        for (const auto& tool : j["allowed_tools"]) {
            caps.allowed_tools.push_back(tool.get<std::string>());
        }
    }
    return caps;
}

// ============================================================================
// AgentStats
// ============================================================================

nlohmann::json AgentStats::to_json() const {
    return {
        {"requests_handled", requests_handled},
        {"successful_requests", successful_requests},
        {"failed_requests", failed_requests},
        {"llm_calls", llm_calls},
        {"tool_calls", tool_calls},
        {"tokens_used", tokens_used},
        {"total_execution_time_ms", total_execution_time.count()},
        {"total_llm_time_ms", total_llm_time.count()}
    };
}

void AgentStats::reset() {
    requests_handled = 0;
    successful_requests = 0;
    failed_requests = 0;
    llm_calls = 0;
    tool_calls = 0;
    tokens_used = 0;
    total_execution_time = std::chrono::milliseconds{0};
    total_llm_time = std::chrono::milliseconds{0};
}

// ============================================================================
// Agent Implementation
// ============================================================================

Result<Response, Error> Agent::execute_with_timeout(
    const Request& request,
    std::chrono::milliseconds timeout) 
{
    auto start = std::chrono::steady_clock::now();
    
    // Execute in current thread with timeout check
    // For true async timeout, we'd need a separate thread
    auto result = execute(request);
    
    auto elapsed = std::chrono::steady_clock::now() - start;
    if (elapsed > timeout) {
        return Result<Response, Error>::err(Error{
            ErrorType::kTimeout,
            "Request timed out after " + 
            std::to_string(std::chrono::duration_cast<std::chrono::seconds>(elapsed).count()) + 
            " seconds"
        });
    }
    
    return result;
}

Result<CompletionResponse, LLMError> Agent::call_llm(
    const CompletionRequest& request) 
{
    if (!llm_provider_) {
        return Result<CompletionResponse, LLMError>::err(LLMError{
            LLMErrorType::kProviderError,
            "No LLM provider configured"
        });
    }
    
    auto start = std::chrono::steady_clock::now();
    
    auto result = llm_provider_->complete_sync(request);
    
    auto elapsed = std::chrono::steady_clock::now() - start;
    
    // Update stats
    stats_.llm_calls++;
    stats_.total_llm_time += std::chrono::duration_cast<std::chrono::milliseconds>(elapsed);
    
    if (result.is_ok()) {
        stats_.tokens_used += result.value().usage.total_tokens;
    }
    
    return result;
}

ToolResult Agent::call_tool(
    const std::string& tool_name,
    const nlohmann::json& input,
    const ExecutionContext& ctx) 
{
    if (!tool_registry_) {
        ToolResult result;
        result.success = false;
        result.error = "No tool registry configured";
        return result;
    }
    
    // Check if confirmation is required
    if (tool_call_callback_) {
        if (!tool_call_callback_(tool_name, input)) {
            ToolResult result;
            result.success = false;
            result.error = "Tool call rejected by user";
            return result;
        }
    }
    
    auto result = tool_registry_->execute(tool_name, input, ctx);
    
    // Update stats
    stats_.tool_calls++;
    
    return result;
}

void Agent::report_progress(const std::string& message, double progress) {
    if (progress_callback_) {
        progress_callback_(message, progress);
    }
    spdlog::debug("[{}] Progress: {} ({}%)", id(), message, 
                  progress >= 0 ? std::to_string(static_cast<int>(progress * 100)) : "N/A");
}

// ============================================================================
// AgentFactory
// ============================================================================

std::unordered_map<std::string, AgentFactory::CreatorFunc>& AgentFactory::registry() {
    static std::unordered_map<std::string, CreatorFunc> instance;
    return instance;
}

void AgentFactory::register_agent(AgentType type, CreatorFunc creator) {
    register_agent(std::string(to_string(type)), std::move(creator));
}

void AgentFactory::register_agent(const std::string& name, CreatorFunc creator) {
    registry()[name] = std::move(creator);
}

AgentUniquePtr AgentFactory::create(AgentType type) {
    return create(std::string(to_string(type)));
}

AgentUniquePtr AgentFactory::create(const std::string& name) {
    auto& reg = registry();
    auto it = reg.find(name);
    if (it != reg.end()) {
        return it->second();
    }
    return nullptr;
}

std::vector<std::string> AgentFactory::registered_agents() {
    std::vector<std::string> names;
    for (const auto& [name, _] : registry()) {
        names.push_back(name);
    }
    return names;
}

}  // namespace coding_agent
