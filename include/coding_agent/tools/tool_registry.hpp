/**
 * @file tool_registry.hpp
 * @brief Central registry for tool discovery and management
 * 
 * Provides a singleton registry where tools can be registered
 * and looked up by name or category.
 */

#ifndef CODING_AGENT_TOOLS_TOOL_REGISTRY_HPP
#define CODING_AGENT_TOOLS_TOOL_REGISTRY_HPP

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/tools/tool.hpp"

namespace coding_agent {

/**
 * @brief Factory function type for creating tools
 */
using ToolFactory = std::function<ToolUniquePtr()>;

/**
 * @brief Central registry for tool management
 * 
 * The ToolRegistry is a singleton that manages all available tools.
 * Tools can be registered either as instances or factories.
 * 
 * Example usage:
 * @code
 * auto& registry = ToolRegistry::instance();
 * 
 * // Register a tool instance
 * registry.register_tool(std::make_unique<ShellTool>());
 * 
 * // Register a tool factory
 * registry.register_factory("git", []() {
 *     return std::make_unique<GitTool>();
 * });
 * 
 * // Get a tool
 * auto tool = registry.get_tool("shell");
 * if (tool) {
 *     auto result = tool->execute({{"command", "ls"}}, ctx);
 * }
 * 
 * // Get all tool definitions for LLM
 * auto definitions = registry.get_all_definitions();
 * @endcode
 */
class ToolRegistry {
public:
    // ========================================================================
    // Singleton Access
    // ========================================================================

    /**
     * @brief Get the global tool registry instance
     */
    static ToolRegistry& instance();

    // ========================================================================
    // Registration
    // ========================================================================

    /**
     * @brief Register a tool instance
     * 
     * @param tool The tool to register
     * @return true if registered successfully, false if name already exists
     */
    bool register_tool(ToolUniquePtr tool);

    /**
     * @brief Register a tool factory
     * 
     * Factories are useful for tools that need fresh instances
     * or have configuration dependencies.
     * 
     * @param name Tool name
     * @param factory Factory function
     * @return true if registered successfully
     */
    bool register_factory(const std::string& name, ToolFactory factory);

    /**
     * @brief Unregister a tool by name
     */
    bool unregister_tool(const std::string& name);

    /**
     * @brief Clear all registered tools
     */
    void clear();

    // ========================================================================
    // Lookup
    // ========================================================================

    /**
     * @brief Get a tool by name
     * 
     * @param name Tool name
     * @return Pointer to tool or nullptr if not found
     */
    [[nodiscard]] Tool* get_tool(const std::string& name);

    /**
     * @brief Create a new tool instance by name (from factory)
     * 
     * @param name Tool name
     * @return New tool instance or nullptr
     */
    [[nodiscard]] ToolUniquePtr create_tool(const std::string& name);

    /**
     * @brief Check if a tool exists
     */
    [[nodiscard]] bool has_tool(const std::string& name) const;

    /**
     * @brief Get all registered tool names
     */
    [[nodiscard]] std::vector<std::string> get_tool_names() const;

    /**
     * @brief Get tools by category
     */
    [[nodiscard]] std::vector<Tool*> get_tools_by_category(
        const std::string& category);

    // ========================================================================
    // Definitions
    // ========================================================================

    /**
     * @brief Get tool definition for LLM function calling
     */
    [[nodiscard]] std::optional<nlohmann::json> get_definition(
        const std::string& name);

    /**
     * @brief Get all tool definitions
     */
    [[nodiscard]] nlohmann::json get_all_definitions();

    /**
     * @brief Get definitions for specific tools
     */
    [[nodiscard]] nlohmann::json get_definitions(
        const std::vector<std::string>& names);

    // ========================================================================
    // Execution
    // ========================================================================

    /**
     * @brief Execute a tool by name
     * 
     * Convenience method that looks up and executes a tool.
     */
    [[nodiscard]] ToolResult execute_tool(
        const std::string& name,
        const nlohmann::json& input,
        const ExecutionContext& ctx);

    // ========================================================================
    // Bulk Registration
    // ========================================================================

    /**
     * @brief Register all built-in tools
     * 
     * Registers: shell, git, compiler, test_runner, web
     */
    void register_builtin_tools();

private:
    ToolRegistry() = default;
    ~ToolRegistry() = default;

    // Prevent copying
    ToolRegistry(const ToolRegistry&) = delete;
    ToolRegistry& operator=(const ToolRegistry&) = delete;

    mutable std::mutex mutex_;
    std::unordered_map<std::string, ToolUniquePtr> tools_;
    std::unordered_map<std::string, ToolFactory> factories_;
};

/**
 * @brief RAII helper for temporary tool registration
 * 
 * Automatically unregisters tool when scope ends.
 */
class ScopedToolRegistration {
public:
    ScopedToolRegistration(ToolUniquePtr tool)
        : name_(tool->name()) {
        ToolRegistry::instance().register_tool(std::move(tool));
    }

    ~ScopedToolRegistration() {
        ToolRegistry::instance().unregister_tool(name_);
    }

    // Non-copyable, non-movable
    ScopedToolRegistration(const ScopedToolRegistration&) = delete;
    ScopedToolRegistration& operator=(const ScopedToolRegistration&) = delete;

private:
    std::string name_;
};

}  // namespace coding_agent

#endif  // CODING_AGENT_TOOLS_TOOL_REGISTRY_HPP
