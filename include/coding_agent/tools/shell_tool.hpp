/**
 * @file shell_tool.hpp
 * @brief Sandboxed shell command execution tool
 * 
 * Provides safe command execution with timeout, output capture,
 * and policy-based restrictions.
 */

#ifndef CODING_AGENT_TOOLS_SHELL_TOOL_HPP
#define CODING_AGENT_TOOLS_SHELL_TOOL_HPP

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "coding_agent/tools/tool.hpp"

namespace coding_agent {

/**
 * @brief Configuration for shell tool
 */
struct ShellToolConfig {
    std::chrono::seconds default_timeout{60};
    size_t max_output_size = 1024 * 1024;  // 1MB
    std::vector<std::string> blocked_commands;
    std::vector<std::string> allowed_commands;  // Empty = allow all (except blocked)
    std::filesystem::path default_working_dir;
    bool capture_stderr = true;
    bool shell_mode = true;  // Use shell to interpret commands
};

/**
 * @brief Result of shell command execution
 */
struct ShellResult {
    int exit_code;
    std::string stdout_output;
    std::string stderr_output;
    std::chrono::milliseconds duration;
    bool timed_out = false;
    bool was_killed = false;

    [[nodiscard]] bool success() const { return exit_code == 0; }

    [[nodiscard]] nlohmann::json to_json() const {
        return {
            {"exit_code", exit_code},
            {"stdout", stdout_output},
            {"stderr", stderr_output},
            {"duration_ms", duration.count()},
            {"timed_out", timed_out},
            {"was_killed", was_killed},
            {"success", success()}
        };
    }
};

/**
 * @brief Tool for executing shell commands
 * 
 * Supports:
 * - Command execution with timeout
 * - Working directory specification
 * - Environment variable setting
 * - Output capture (stdout/stderr)
 * - Command blocking/allowlisting
 * 
 * Example usage via tool interface:
 * @code
 * {
 *     "command": "ls -la",
 *     "working_dir": "/path/to/dir",
 *     "timeout_seconds": 30,
 *     "env": {
 *         "MY_VAR": "value"
 *     }
 * }
 * @endcode
 */
class ShellTool : public Tool {
public:
    explicit ShellTool(ShellToolConfig config = {});
    ~ShellTool() override = default;

    // ========================================================================
    // Tool Interface
    // ========================================================================

    [[nodiscard]] std::string name() const override { return "shell"; }

    [[nodiscard]] std::string description() const override {
        return "Execute shell commands with output capture and timeout support";
    }

    [[nodiscard]] std::string category() const override { return "system"; }

    [[nodiscard]] nlohmann::json input_schema() const override {
        return {
            {"type", "object"},
            {"properties", {
                {"command", {
                    {"type", "string"},
                    {"description", "The command to execute"}
                }},
                {"working_dir", {
                    {"type", "string"},
                    {"description", "Working directory for command execution"}
                }},
                {"timeout_seconds", {
                    {"type", "integer"},
                    {"description", "Command timeout in seconds"},
                    {"minimum", 1},
                    {"maximum", 3600}
                }},
                {"env", {
                    {"type", "object"},
                    {"description", "Environment variables to set"},
                    {"additionalProperties", {{"type", "string"}}}
                }}
            }},
            {"required", {"command"}}
        };
    }

    [[nodiscard]] nlohmann::json output_schema() const override {
        return {
            {"type", "object"},
            {"properties", {
                {"exit_code", {{"type", "integer"}}},
                {"stdout", {{"type", "string"}}},
                {"stderr", {{"type", "string"}}},
                {"duration_ms", {{"type", "integer"}}},
                {"timed_out", {{"type", "boolean"}}},
                {"success", {{"type", "boolean"}}}
            }}
        };
    }

    [[nodiscard]] ToolResult execute(
        const nlohmann::json& input,
        const ExecutionContext& ctx) override;

    [[nodiscard]] bool requires_confirmation() const override { return true; }
    [[nodiscard]] bool has_side_effects() const override { return true; }
    [[nodiscard]] bool requires_filesystem() const override { return true; }

    // ========================================================================
    // Direct API
    // ========================================================================

    /**
     * @brief Execute a command directly
     */
    [[nodiscard]] Result<ShellResult, ToolError> run_command(
        const std::string& command,
        const std::filesystem::path& working_dir = {},
        std::chrono::seconds timeout = std::chrono::seconds{60},
        const std::unordered_map<std::string, std::string>& env = {});

    /**
     * @brief Execute a command and return just the output
     */
    [[nodiscard]] Result<std::string, ToolError> run_and_get_output(
        const std::string& command,
        const std::filesystem::path& working_dir = {});

    /**
     * @brief Check if a command is allowed
     */
    [[nodiscard]] bool is_command_allowed(const std::string& command) const;

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Update configuration
     */
    void set_config(const ShellToolConfig& config) { config_ = config; }

    /**
     * @brief Get current configuration
     */
    [[nodiscard]] const ShellToolConfig& config() const { return config_; }

private:
    ShellToolConfig config_;

    /**
     * @brief Extract the base command (first token)
     */
    [[nodiscard]] std::string extract_base_command(
        const std::string& command) const;

    /**
     * @brief Platform-specific command execution
     */
    [[nodiscard]] Result<ShellResult, ToolError> execute_platform(
        const std::string& command,
        const std::filesystem::path& working_dir,
        std::chrono::seconds timeout,
        const std::unordered_map<std::string, std::string>& env);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_TOOLS_SHELL_TOOL_HPP
