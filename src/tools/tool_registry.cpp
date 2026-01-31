/**
 * @file tool_registry.cpp
 * @brief Tool registry implementation
 */

#include "coding_agent/tools/tool_registry.hpp"
#include "coding_agent/tools/shell_tool.hpp"
#include "coding_agent/tools/git_tool.hpp"
#include "coding_agent/tools/web_tool.hpp"

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// Singleton Instance
// ============================================================================

ToolRegistry& ToolRegistry::instance() {
    static ToolRegistry registry;
    return registry;
}

// ============================================================================
// Tool Registration
// ============================================================================

bool ToolRegistry::register_tool(std::unique_ptr<Tool> tool) {
    if (!tool) return false;
    
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::string name = tool->name();
    if (tools_.count(name) > 0) {
        spdlog::warn("Tool already registered: {}", name);
        return false;
    }
    
    spdlog::debug("Registering tool: {}", name);
    tools_[name] = std::move(tool);
    return true;
}

bool ToolRegistry::register_factory(
    const std::string& name,
    ToolFactory factory) 
{
    std::lock_guard<std::mutex> lock(mutex_);
    
    if (factories_.count(name) > 0) {
        spdlog::warn("Tool factory already registered: {}", name);
        return false;
    }
    
    factories_[name] = std::move(factory);
    return true;
}

void ToolRegistry::unregister_tool(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    tools_.erase(name);
    factories_.erase(name);
}

// ============================================================================
// Tool Access
// ============================================================================

Tool* ToolRegistry::get_tool(const std::string& name) {
    std::lock_guard<std::mutex> lock(mutex_);
    
    auto it = tools_.find(name);
    if (it != tools_.end()) {
        return it->second.get();
    }
    
    // Try to create from factory
    auto factory_it = factories_.find(name);
    if (factory_it != factories_.end()) {
        auto tool = factory_it->second();
        if (tool) {
            Tool* ptr = tool.get();
            tools_[name] = std::move(tool);
            return ptr;
        }
    }
    
    return nullptr;
}

const Tool* ToolRegistry::get_tool(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = tools_.find(name);
    return it != tools_.end() ? it->second.get() : nullptr;
}

bool ToolRegistry::has_tool(const std::string& name) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return tools_.count(name) > 0 || factories_.count(name) > 0;
}

std::vector<std::string> ToolRegistry::get_tool_names() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::set<std::string> names;
    for (const auto& [name, _] : tools_) {
        names.insert(name);
    }
    for (const auto& [name, _] : factories_) {
        names.insert(name);
    }
    
    return std::vector<std::string>(names.begin(), names.end());
}

std::vector<Tool*> ToolRegistry::get_all_tools() {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<Tool*> result;
    result.reserve(tools_.size());
    for (auto& [_, tool] : tools_) {
        result.push_back(tool.get());
    }
    return result;
}

std::vector<const Tool*> ToolRegistry::get_all_tools() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    std::vector<const Tool*> result;
    result.reserve(tools_.size());
    for (const auto& [_, tool] : tools_) {
        result.push_back(tool.get());
    }
    return result;
}

// ============================================================================
// Builtin Tools
// ============================================================================

void ToolRegistry::register_builtin_tools() {
    spdlog::info("Registering builtin tools");
    
    // Shell tool
    register_tool(std::make_unique<ShellTool>());
    
    // Git tool
    register_tool(std::make_unique<GitTool>());
    
    // Web tool
    register_tool(std::make_unique<WebTool>());
    
    spdlog::info("Registered {} builtin tools", tools_.size());
}

// ============================================================================
// Schema Generation
// ============================================================================

nlohmann::json ToolRegistry::get_all_schemas() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    nlohmann::json schemas = nlohmann::json::array();
    for (const auto& [name, tool] : tools_) {
        schemas.push_back({
            {"name", tool->name()},
            {"description", tool->description()},
            {"parameters", tool->input_schema()}
        });
    }
    return schemas;
}

nlohmann::json ToolRegistry::get_openai_tools() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& [name, tool] : tools_) {
        tools.push_back({
            {"type", "function"},
            {"function", {
                {"name", tool->name()},
                {"description", tool->description()},
                {"parameters", tool->input_schema()}
            }}
        });
    }
    return tools;
}

nlohmann::json ToolRegistry::get_anthropic_tools() const {
    std::lock_guard<std::mutex> lock(mutex_);
    
    nlohmann::json tools = nlohmann::json::array();
    for (const auto& [name, tool] : tools_) {
        tools.push_back({
            {"name", tool->name()},
            {"description", tool->description()},
            {"input_schema", tool->input_schema()}
        });
    }
    return tools;
}

// ============================================================================
// Tool Execution
// ============================================================================

ToolResult ToolRegistry::execute(
    const std::string& tool_name,
    const nlohmann::json& input,
    const ExecutionContext& ctx) 
{
    Tool* tool = get_tool(tool_name);
    if (!tool) {
        ToolResult result;
        result.success = false;
        result.error = "Tool not found: " + tool_name;
        return result;
    }
    
    return tool->execute(input, ctx);
}

void ToolRegistry::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    tools_.clear();
    factories_.clear();
}

size_t ToolRegistry::count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return tools_.size();
}

}  // namespace coding_agent
