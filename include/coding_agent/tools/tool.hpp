/**
 * @file tool.hpp
 * @brief Abstract tool interface with schema enforcement
 * 
 * Defines the base Tool class that all tools must implement.
 * Tools are the external interface for agents to interact with
 * the system, files, network, and other resources.
 */

#ifndef CODING_AGENT_TOOLS_TOOL_HPP
#define CODING_AGENT_TOOLS_TOOL_HPP

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "coding_agent/core/result.hpp"
#include "coding_agent/core/types.hpp"

namespace coding_agent {

/**
 * @brief Error specific to tool execution
 */
struct ToolError {
    std::string tool_name;
    ErrorType type;
    std::string code;
    std::string message;
    std::optional<nlohmann::json> details;

    /**
     * @brief Create a tool error
     */
    static ToolError create(
        std::string tool_name,
        ErrorType type,
        std::string code,
        std::string message) {
        return ToolError{
            .tool_name = std::move(tool_name),
            .type = type,
            .code = std::move(code),
            .message = std::move(message),
            .details = std::nullopt
        };
    }

    [[nodiscard]] nlohmann::json to_json() const {
        nlohmann::json j = {
            {"tool_name", tool_name},
            {"type", std::string(to_string(type))},
            {"code", code},
            {"message", message}
        };
        if (details) j["details"] = *details;
        return j;
    }
};

/**
 * @brief Execution context passed to tools
 */
struct ExecutionContext {
    std::string request_id;           ///< Request ID for tracing
    std::optional<AgentId> agent_id;  ///< Calling agent
    std::optional<TaskId> task_id;    ///< Parent task
    std::filesystem::path working_dir; ///< Working directory
    std::optional<std::chrono::milliseconds> timeout;
    nlohmann::json environment;       ///< Environment variables/context

    /**
     * @brief Create a default execution context
     */
    static ExecutionContext create_default();
};

/**
 * @brief Result of tool execution
 */
using ToolResult = Result<nlohmann::json, ToolError>;

/**
 * @brief Abstract base class for all tools
 * 
 * Tools are the external interface for agents to interact with
 * the system. Each tool:
 * - Has a unique name and description
 * - Defines input/output JSON schemas
 * - Implements execute() to perform the action
 * 
 * Example tool implementation:
 * @code
 * class EchoTool : public Tool {
 * public:
 *     std::string name() const override { return "echo"; }
 *     std::string description() const override { 
 *         return "Echoes the input message"; 
 *     }
 *     
 *     nlohmann::json input_schema() const override {
 *         return {
 *             {"type", "object"},
 *             {"properties", {
 *                 {"message", {{"type", "string"}}}
 *             }},
 *             {"required", {"message"}}
 *         };
 *     }
 *     
 *     ToolResult execute(const nlohmann::json& input, 
 *                        const ExecutionContext& ctx) override {
 *         return ToolResult::ok({{"echo", input["message"]}});
 *     }
 * };
 * @endcode
 */
class Tool {
public:
    virtual ~Tool() = default;

    // ========================================================================
    // Identity
    // ========================================================================

    /**
     * @brief Get the unique tool name
     */
    [[nodiscard]] virtual std::string name() const = 0;

    /**
     * @brief Get human-readable description
     */
    [[nodiscard]] virtual std::string description() const = 0;

    /**
     * @brief Get tool category (e.g., "file", "git", "shell")
     */
    [[nodiscard]] virtual std::string category() const { return "general"; }

    // ========================================================================
    // Schema Definition
    // ========================================================================

    /**
     * @brief Get JSON Schema for input validation
     * 
     * Should return a valid JSON Schema (draft-07) object.
     */
    [[nodiscard]] virtual nlohmann::json input_schema() const = 0;

    /**
     * @brief Get JSON Schema for output validation
     * 
     * Should return a valid JSON Schema (draft-07) object.
     */
    [[nodiscard]] virtual nlohmann::json output_schema() const {
        return {{"type", "object"}};
    }

    /**
     * @brief Get full tool definition for LLM function calling
     */
    [[nodiscard]] virtual nlohmann::json get_definition() const {
        return {
            {"name", name()},
            {"description", description()},
            {"parameters", input_schema()}
        };
    }

    // ========================================================================
    // Execution
    // ========================================================================

    /**
     * @brief Execute the tool with given input
     * 
     * @param input Input parameters (validated against input_schema)
     * @param ctx Execution context
     * @return Result containing output JSON or error
     */
    [[nodiscard]] virtual ToolResult execute(
        const nlohmann::json& input,
        const ExecutionContext& ctx) = 0;

    /**
     * @brief Execute with input validation
     */
    [[nodiscard]] ToolResult execute_validated(
        const nlohmann::json& input,
        const ExecutionContext& ctx);

    // ========================================================================
    // Validation
    // ========================================================================

    /**
     * @brief Validate input against schema
     */
    [[nodiscard]] virtual bool validate_input(
        const nlohmann::json& input) const;

    /**
     * @brief Validate output against schema
     */
    [[nodiscard]] virtual bool validate_output(
        const nlohmann::json& output) const;

    /**
     * @brief Get validation errors for input
     */
    [[nodiscard]] virtual std::vector<std::string> get_input_errors(
        const nlohmann::json& input) const;

    // ========================================================================
    // Capabilities
    // ========================================================================

    /**
     * @brief Check if tool requires confirmation for execution
     */
    [[nodiscard]] virtual bool requires_confirmation() const { return false; }

    /**
     * @brief Check if tool has side effects
     */
    [[nodiscard]] virtual bool has_side_effects() const { return false; }

    /**
     * @brief Check if tool requires network access
     */
    [[nodiscard]] virtual bool requires_network() const { return false; }

    /**
     * @brief Check if tool requires file system access
     */
    [[nodiscard]] virtual bool requires_filesystem() const { return false; }

    /**
     * @brief Get required permissions
     */
    [[nodiscard]] virtual std::vector<std::string> required_permissions() const {
        return {};
    }
};

/**
 * @brief Shared pointer to Tool
 */
using ToolPtr = std::shared_ptr<Tool>;

/**
 * @brief Unique pointer to Tool
 */
using ToolUniquePtr = std::unique_ptr<Tool>;

}  // namespace coding_agent

#endif  // CODING_AGENT_TOOLS_TOOL_HPP
