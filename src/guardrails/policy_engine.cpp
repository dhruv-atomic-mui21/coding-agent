/**
 * @file policy_engine.cpp
 * @brief Security policy engine implementation
 */

#include "coding_agent/guardrails/policy_engine.hpp"
#include <spdlog/spdlog.h>
#include <regex>
#include <fstream>

namespace coding_agent {

// ============================================================================
// PolicyRule
// ============================================================================

nlohmann::json PolicyRule::to_json() const {
    return {
        {"id", id}, {"name", name}, {"description", description},
        {"action", static_cast<int>(action)}, {"enabled", enabled},
        {"priority", priority}
    };
}

PolicyRule PolicyRule::from_json(const nlohmann::json& j) {
    PolicyRule rule;
    rule.id = j.value("id", "");
    rule.name = j.value("name", "");
    rule.description = j.value("description", "");
    rule.action = static_cast<PolicyAction>(j.value("action", 0));
    rule.enabled = j.value("enabled", true);
    rule.priority = j.value("priority", 5);
    return rule;
}

// ============================================================================
// PolicyResult
// ============================================================================

nlohmann::json PolicyResult::to_json() const {
    nlohmann::json j;
    j["allowed"] = allowed;
    j["action"] = static_cast<int>(action);
    if (matched_rule) j["matched_rule"] = *matched_rule;
    if (!message.empty()) j["message"] = message;
    j["violated_rules"] = violated_rules;
    return j;
}

// ============================================================================
// PolicyEngine Implementation
// ============================================================================

PolicyEngine::PolicyEngine(PolicyEngineConfig config)
    : config_(std::move(config)) {}

void PolicyEngine::initialize(const Config& config) {
    spdlog::info("Initializing policy engine");
    
    // Load security settings from config
    if (!config.security.allowed_paths.empty()) {
        for (const auto& path : config.security.allowed_paths) {
            add_allowed_path(path);
        }
    }
    
    if (!config.security.blocked_commands.empty()) {
        for (const auto& cmd : config.security.blocked_commands) {
            add_blocked_command(cmd);
        }
    }
    
    if (!config.security.allowed_domains.empty()) {
        for (const auto& domain : config.security.allowed_domains) {
            add_allowed_domain(domain);
        }
    }
    
    // Apply config settings
    if (config.security.sandbox_enabled) {
        config_.default_action = PolicyAction::kDeny;
    }
    config_.require_confirmation = config.security.require_confirmation;
    config_.audit_enabled = config.security.audit_logging;
    
    initialized_ = true;
    spdlog::info("Policy engine initialized with {} rules", rules_.size());
}

void PolicyEngine::shutdown() {
    // Flush audit log
    flush_audit_log();
    initialized_ = false;
}

// ============================================================================
// Policy Evaluation
// ============================================================================

PolicyResult PolicyEngine::evaluate(const PolicyContext& context) {
    PolicyResult result;
    result.allowed = true;
    result.action = PolicyAction::kAllow;
    
    switch (context.action_type) {
        case ActionType::kFileRead:
        case ActionType::kFileWrite:
        case ActionType::kFileDelete:
            result = evaluate_file_policy(context);
            break;
        case ActionType::kNetworkRequest:
            result = evaluate_network_policy(context);
            break;
        case ActionType::kShellCommand:
            result = evaluate_command_policy(context);
            break;
        case ActionType::kToolCall:
            result = evaluate_tool_policy(context);
            break;
        default:
            // Apply default policy
            result.action = config_.default_action;
            result.allowed = (result.action == PolicyAction::kAllow);
            break;
    }
    
    // Log to audit trail
    if (config_.audit_enabled) {
        log_audit(context, result);
    }
    
    return result;
}

PolicyResult PolicyEngine::evaluate_file_policy(const PolicyContext& context) {
    PolicyResult result;
    result.allowed = false;
    result.action = PolicyAction::kDeny;
    
    if (!context.resource_path) {
        result.message = "No file path specified";
        return result;
    }
    
    std::string path = *context.resource_path;
    
    // Check blocked patterns
    for (const auto& pattern : blocked_paths_) {
        if (std::regex_search(path, pattern)) {
            result.message = "Path matches blocked pattern";
            result.violated_rules.push_back("blocked_path");
            return result;
        }
    }
    
    // Check allowed paths
    bool allowed = allowed_paths_.empty();  // Allow all if no restrictions
    for (const auto& allowed_path : allowed_paths_) {
        if (path.find(allowed_path) == 0 || path.find("./" + allowed_path) == 0) {
            allowed = true;
            break;
        }
    }
    
    if (allowed) {
        // Check write operations require confirmation
        if (context.action_type == ActionType::kFileWrite ||
            context.action_type == ActionType::kFileDelete) {
            if (config_.require_confirmation) {
                result.action = PolicyAction::kConfirm;
                result.allowed = true;
                result.message = "File modification requires confirmation";
            } else {
                result.action = PolicyAction::kAllow;
                result.allowed = true;
            }
        } else {
            result.action = PolicyAction::kAllow;
            result.allowed = true;
        }
    } else {
        result.message = "Path not in allowed paths: " + path;
        result.violated_rules.push_back("path_not_allowed");
    }
    
    return result;
}

PolicyResult PolicyEngine::evaluate_network_policy(const PolicyContext& context) {
    PolicyResult result;
    result.allowed = false;
    result.action = PolicyAction::kDeny;
    
    if (!context.target_domain) {
        result.message = "No target domain specified";
        return result;
    }
    
    std::string domain = *context.target_domain;
    
    // Check blocked domains
    for (const auto& blocked : blocked_domains_) {
        if (domain.find(blocked) != std::string::npos) {
            result.message = "Domain is blocked: " + domain;
            result.violated_rules.push_back("blocked_domain");
            return result;
        }
    }
    
    // Check allowed domains
    bool allowed = allowed_domains_.empty();
    for (const auto& allowed_domain : allowed_domains_) {
        if (domain.find(allowed_domain) != std::string::npos) {
            allowed = true;
            break;
        }
    }
    
    if (allowed) {
        result.action = PolicyAction::kAllow;
        result.allowed = true;
    } else {
        result.message = "Domain not in allowlist: " + domain;
        result.violated_rules.push_back("domain_not_allowed");
    }
    
    return result;
}

PolicyResult PolicyEngine::evaluate_command_policy(const PolicyContext& context) {
    PolicyResult result;
    result.allowed = false;
    result.action = PolicyAction::kDeny;
    
    if (!context.command) {
        result.message = "No command specified";
        return result;
    }
    
    std::string cmd = *context.command;
    
    // Check against blocked commands
    for (const auto& blocked : blocked_commands_) {
        if (cmd.find(blocked) != std::string::npos) {
            result.message = "Command contains blocked pattern: " + blocked;
            result.violated_rules.push_back("blocked_command");
            return result;
        }
    }
    
    // Check against blocked patterns
    for (const auto& pattern : blocked_command_patterns_) {
        if (std::regex_search(cmd, pattern)) {
            result.message = "Command matches blocked pattern";
            result.violated_rules.push_back("blocked_command_pattern");
            return result;
        }
    }
    
    // Commands require confirmation by default
    if (config_.require_confirmation) {
        result.action = PolicyAction::kConfirm;
        result.allowed = true;
        result.message = "Command execution requires confirmation";
    } else {
        result.action = PolicyAction::kAllow;
        result.allowed = true;
    }
    
    return result;
}

PolicyResult PolicyEngine::evaluate_tool_policy(const PolicyContext& context) {
    PolicyResult result;
    result.allowed = true;
    result.action = PolicyAction::kAllow;
    
    if (!context.tool_name) {
        return result;
    }
    
    std::string tool = *context.tool_name;
    
    // Check if tool is blocked
    if (blocked_tools_.count(tool) > 0) {
        result.allowed = false;
        result.action = PolicyAction::kDeny;
        result.message = "Tool is blocked: " + tool;
        result.violated_rules.push_back("blocked_tool");
        return result;
    }
    
    // Check if tool requires confirmation
    if (config_.require_confirmation) {
        result.action = PolicyAction::kConfirm;
        result.message = "Tool execution requires confirmation";
    }
    
    return result;
}

// ============================================================================
// Policy Configuration
// ============================================================================

void PolicyEngine::add_rule(PolicyRule rule) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_[rule.id] = std::move(rule);
}

void PolicyEngine::remove_rule(const std::string& rule_id) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    rules_.erase(rule_id);
}

void PolicyEngine::enable_rule(const std::string& rule_id, bool enabled) {
    std::lock_guard<std::mutex> lock(rules_mutex_);
    auto it = rules_.find(rule_id);
    if (it != rules_.end()) {
        it->second.enabled = enabled;
    }
}

void PolicyEngine::add_allowed_path(const std::string& path) {
    allowed_paths_.push_back(path);
}

void PolicyEngine::add_blocked_path(const std::string& pattern) {
    blocked_paths_.emplace_back(pattern);
}

void PolicyEngine::add_allowed_domain(const std::string& domain) {
    allowed_domains_.push_back(domain);
}

void PolicyEngine::add_blocked_domain(const std::string& domain) {
    blocked_domains_.push_back(domain);
}

void PolicyEngine::add_blocked_command(const std::string& command) {
    blocked_commands_.push_back(command);
}

void PolicyEngine::add_blocked_command_pattern(const std::string& pattern) {
    blocked_command_patterns_.emplace_back(pattern);
}

void PolicyEngine::block_tool(const std::string& tool_name) {
    blocked_tools_.insert(tool_name);
}

void PolicyEngine::unblock_tool(const std::string& tool_name) {
    blocked_tools_.erase(tool_name);
}

// ============================================================================
// Audit Logging
// ============================================================================

void PolicyEngine::log_audit(const PolicyContext& context, const PolicyResult& result) {
    std::lock_guard<std::mutex> lock(audit_mutex_);
    
    AuditEntry entry;
    entry.timestamp = std::chrono::system_clock::now();
    entry.action_type = context.action_type;
    entry.result = result;
    if (context.agent_id) entry.agent_id = *context.agent_id;
    if (context.resource_path) entry.resource = *context.resource_path;
    else if (context.command) entry.resource = *context.command;
    else if (context.target_domain) entry.resource = *context.target_domain;
    else if (context.tool_name) entry.resource = *context.tool_name;
    
    audit_buffer_.push_back(std::move(entry));
    
    // Flush if buffer is large
    if (audit_buffer_.size() >= 100) {
        flush_audit_log_internal();
    }
}

std::vector<AuditEntry> PolicyEngine::get_audit_log(
    std::chrono::system_clock::time_point start,
    std::chrono::system_clock::time_point end) const 
{
    std::lock_guard<std::mutex> lock(audit_mutex_);
    
    std::vector<AuditEntry> entries;
    for (const auto& entry : audit_buffer_) {
        if (entry.timestamp >= start && entry.timestamp <= end) {
            entries.push_back(entry);
        }
    }
    return entries;
}

void PolicyEngine::flush_audit_log() {
    std::lock_guard<std::mutex> lock(audit_mutex_);
    flush_audit_log_internal();
}

void PolicyEngine::flush_audit_log_internal() {
    if (audit_buffer_.empty()) return;
    
    std::filesystem::path audit_path = config_.audit_log_path;
    if (audit_path.empty()) {
        audit_path = "logs/audit.jsonl";
    }
    
    std::filesystem::create_directories(audit_path.parent_path());
    
    std::ofstream file(audit_path, std::ios::app);
    for (const auto& entry : audit_buffer_) {
        nlohmann::json j;
        j["timestamp"] = std::chrono::system_clock::to_time_t(entry.timestamp);
        j["agent_id"] = entry.agent_id;
        j["action_type"] = static_cast<int>(entry.action_type);
        j["resource"] = entry.resource;
        j["allowed"] = entry.result.allowed;
        file << j.dump() << "\n";
    }
    
    audit_buffer_.clear();
}

nlohmann::json PolicyEngine::get_stats() const {
    return {
        {"rules_count", rules_.size()},
        {"allowed_paths", allowed_paths_.size()},
        {"blocked_commands", blocked_commands_.size()},
        {"allowed_domains", allowed_domains_.size()},
        {"audit_buffer_size", audit_buffer_.size()},
        {"initialized", initialized_}
    };
}

}  // namespace coding_agent
