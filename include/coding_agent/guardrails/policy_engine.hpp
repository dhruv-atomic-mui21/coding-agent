/**
 * @file policy_engine.hpp
 * @brief Guardrail and security policy engine
 * 
 * Enforces security policies, permissions, and safety guardrails
 * for agent actions and tool usage.
 */

#ifndef CODING_AGENT_GUARDRAILS_POLICY_ENGINE_HPP
#define CODING_AGENT_GUARDRAILS_POLICY_ENGINE_HPP

#include <filesystem>
#include <functional>
#include <memory>
#include <regex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/core/result.hpp"
#include "coding_agent/core/types.hpp"

namespace coding_agent {

// Forward declarations
class Agent;
class Tool;

/**
 * @brief Policy violation severity
 */
enum class ViolationSeverity {
    kInfo,     // Informational, allow
    kWarning,  // Warning, allow with logging
    kError,    // Block action
    kCritical  // Block and escalate
};

/**
 * @brief Policy violation record
 */
struct PolicyViolation {
    std::string policy_name;
    std::string rule_id;
    ViolationSeverity severity;
    std::string message;
    nlohmann::json context;
    std::chrono::system_clock::time_point timestamp;

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Action to be checked against policies
 */
struct PolicyAction {
    std::string action_type;  // tool_call, file_access, network_access, etc.
    std::optional<AgentId> agent_id;
    std::optional<ToolId> tool_id;
    nlohmann::json parameters;
    nlohmann::json context;
};

/**
 * @brief Policy check result
 */
struct PolicyCheckResult {
    bool allowed;
    std::vector<PolicyViolation> violations;
    std::optional<std::string> required_confirmation_message;

    [[nodiscard]] bool has_errors() const;
    [[nodiscard]] bool has_warnings() const;
};

/**
 * @brief Abstract policy rule
 */
class PolicyRule {
public:
    virtual ~PolicyRule() = default;

    [[nodiscard]] virtual std::string id() const = 0;
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::string description() const = 0;

    /**
     * @brief Check if this rule applies to the action
     */
    [[nodiscard]] virtual bool applies_to(const PolicyAction& action) const = 0;

    /**
     * @brief Evaluate the rule
     */
    [[nodiscard]] virtual PolicyCheckResult evaluate(
        const PolicyAction& action) const = 0;
};

/**
 * @brief File system access policy
 */
class FileSystemPolicy : public PolicyRule {
public:
    FileSystemPolicy();

    [[nodiscard]] std::string id() const override { return "fs_policy"; }
    [[nodiscard]] std::string name() const override { return "File System Policy"; }
    [[nodiscard]] std::string description() const override {
        return "Controls file system access";
    }

    [[nodiscard]] bool applies_to(const PolicyAction& action) const override;
    [[nodiscard]] PolicyCheckResult evaluate(const PolicyAction& action) const override;

    /**
     * @brief Add allowed path pattern
     */
    void allow_path(const std::string& pattern);

    /**
     * @brief Add blocked path pattern
     */
    void block_path(const std::string& pattern);

    /**
     * @brief Set whether write access is allowed
     */
    void set_allow_write(bool allow) { allow_write_ = allow; }

    /**
     * @brief Set whether delete is allowed
     */
    void set_allow_delete(bool allow) { allow_delete_ = allow; }

private:
    std::vector<std::regex> allowed_patterns_;
    std::vector<std::regex> blocked_patterns_;
    bool allow_write_ = true;
    bool allow_delete_ = false;
};

/**
 * @brief Network access policy
 */
class NetworkPolicy : public PolicyRule {
public:
    NetworkPolicy();

    [[nodiscard]] std::string id() const override { return "net_policy"; }
    [[nodiscard]] std::string name() const override { return "Network Policy"; }
    [[nodiscard]] std::string description() const override {
        return "Controls network access";
    }

    [[nodiscard]] bool applies_to(const PolicyAction& action) const override;
    [[nodiscard]] PolicyCheckResult evaluate(const PolicyAction& action) const override;

    /**
     * @brief Add allowed domain
     */
    void allow_domain(const std::string& domain);

    /**
     * @brief Block a domain
     */
    void block_domain(const std::string& domain);

    /**
     * @brief Set allowed ports
     */
    void set_allowed_ports(const std::vector<int>& ports);

private:
    std::unordered_set<std::string> allowed_domains_;
    std::unordered_set<std::string> blocked_domains_;
    std::unordered_set<int> allowed_ports_;
    bool allow_all_domains_ = false;
};

/**
 * @brief Command execution policy
 */
class CommandPolicy : public PolicyRule {
public:
    CommandPolicy();

    [[nodiscard]] std::string id() const override { return "cmd_policy"; }
    [[nodiscard]] std::string name() const override { return "Command Policy"; }
    [[nodiscard]] std::string description() const override {
        return "Controls command execution";
    }

    [[nodiscard]] bool applies_to(const PolicyAction& action) const override;
    [[nodiscard]] PolicyCheckResult evaluate(const PolicyAction& action) const override;

    /**
     * @brief Block a command
     */
    void block_command(const std::string& command);

    /**
     * @brief Add allowed command pattern
     */
    void allow_command_pattern(const std::string& pattern);

    /**
     * @brief Set commands that require confirmation
     */
    void require_confirmation_for(const std::string& pattern);

private:
    std::unordered_set<std::string> blocked_commands_;
    std::vector<std::regex> allowed_patterns_;
    std::vector<std::regex> confirmation_patterns_;
};

/**
 * @brief Tool usage policy
 */
class ToolPolicy : public PolicyRule {
public:
    ToolPolicy();

    [[nodiscard]] std::string id() const override { return "tool_policy"; }
    [[nodiscard]] std::string name() const override { return "Tool Policy"; }
    [[nodiscard]] std::string description() const override {
        return "Controls tool access by agents";
    }

    [[nodiscard]] bool applies_to(const PolicyAction& action) const override;
    [[nodiscard]] PolicyCheckResult evaluate(const PolicyAction& action) const override;

    /**
     * @brief Set allowed tools for an agent
     */
    void set_agent_tools(
        const AgentId& agent_id, 
        const std::vector<std::string>& tools);

    /**
     * @brief Block a tool globally
     */
    void block_tool(const std::string& tool_name);

private:
    std::unordered_map<AgentId, std::unordered_set<std::string>> agent_tools_;
    std::unordered_set<std::string> blocked_tools_;
};

/**
 * @brief Policy Engine
 * 
 * Central policy enforcement system that:
 * - Checks actions against registered policies
 * - Logs violations
 * - Enforces guardrails
 * - Requires confirmation for dangerous operations
 * 
 * Example usage:
 * @code
 * PolicyEngine engine;
 * 
 * // Register policies
 * engine.add_policy(std::make_unique<FileSystemPolicy>());
 * engine.add_policy(std::make_unique<CommandPolicy>());
 * 
 * // Check an action
 * PolicyAction action{
 *     .action_type = "tool_call",
 *     .tool_id = "shell",
 *     .parameters = {{"command", "rm -rf /"}}
 * };
 * 
 * auto result = engine.check(action);
 * if (!result.allowed) {
 *     // Action blocked
 * }
 * @endcode
 */
class PolicyEngine {
public:
    PolicyEngine();
    ~PolicyEngine() = default;

    // ========================================================================
    // Policy Management
    // ========================================================================

    /**
     * @brief Add a policy
     */
    void add_policy(std::unique_ptr<PolicyRule> policy);

    /**
     * @brief Remove a policy by ID
     */
    bool remove_policy(const std::string& policy_id);

    /**
     * @brief Get a policy by ID
     */
    [[nodiscard]] PolicyRule* get_policy(const std::string& policy_id);

    /**
     * @brief List all policy IDs
     */
    [[nodiscard]] std::vector<std::string> list_policies() const;

    /**
     * @brief Clear all policies
     */
    void clear_policies();

    // ========================================================================
    // Policy Checking
    // ========================================================================

    /**
     * @brief Check action against all policies
     */
    [[nodiscard]] PolicyCheckResult check(const PolicyAction& action) const;

    /**
     * @brief Check tool invocation
     */
    [[nodiscard]] PolicyCheckResult check_tool(
        const Tool& tool,
        const Agent& agent,
        const nlohmann::json& params) const;

    /**
     * @brief Check file access
     */
    [[nodiscard]] PolicyCheckResult check_file_access(
        const std::filesystem::path& path,
        const std::string& mode = "read") const;

    /**
     * @brief Check network access
     */
    [[nodiscard]] PolicyCheckResult check_network(const std::string& url) const;

    /**
     * @brief Check command execution
     */
    [[nodiscard]] PolicyCheckResult check_command(
        const std::string& command) const;

    // ========================================================================
    // Audit
    // ========================================================================

    /**
     * @brief Get violation history
     */
    [[nodiscard]] std::vector<PolicyViolation> get_violations() const;

    /**
     * @brief Clear violation history
     */
    void clear_violations();

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Load policies from configuration
     */
    Result<void, std::string> load_from_config(const SecurityConfig& config);

    /**
     * @brief Load default policies
     */
    void load_defaults();

    /**
     * @brief Set strict mode (block on any violation)
     */
    void set_strict_mode(bool strict) { strict_mode_ = strict; }

    /**
     * @brief Enable/disable policy engine
     */
    void set_enabled(bool enabled) { enabled_ = enabled; }

    /**
     * @brief Check if enabled
     */
    [[nodiscard]] bool is_enabled() const { return enabled_; }

private:
    std::vector<std::unique_ptr<PolicyRule>> policies_;
    mutable std::vector<PolicyViolation> violations_;
    mutable std::mutex mutex_;
    bool strict_mode_ = false;
    bool enabled_ = true;

    /**
     * @brief Record a violation
     */
    void record_violation(const PolicyViolation& violation) const;
};

// ============================================================================
// Global Policy Engine Access
// ============================================================================

/**
 * @brief Get global policy engine instance
 */
PolicyEngine& global_policy_engine();

}  // namespace coding_agent

#endif  // CODING_AGENT_GUARDRAILS_POLICY_ENGINE_HPP
