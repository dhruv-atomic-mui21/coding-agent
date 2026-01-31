/**
 * @file config.cpp
 * @brief Configuration system implementation
 */

#include "coding_agent/core/config.hpp"

#include <fstream>
#include <regex>
#include <sstream>

#include <yaml-cpp/yaml.h>

namespace coding_agent {

// ============================================================================
// Environment Variable Resolution
// ============================================================================

std::string Config::resolve_env_vars(const std::string& value) {
    static const std::regex env_pattern(R"(\$\{([A-Z_][A-Z0-9_]*)\})");
    
    std::string result = value;
    std::smatch match;
    
    while (std::regex_search(result, match, env_pattern)) {
        std::string var_name = match[1].str();
        std::string var_value = get_env(var_name);
        result = match.prefix().str() + var_value + match.suffix().str();
    }
    
    return result;
}

std::string Config::get_env(const std::string& name, const std::string& default_value) {
    const char* value = std::getenv(name.c_str());
    return value ? std::string(value) : default_value;
}

// ============================================================================
// YAML Loading
// ============================================================================

namespace {

void parse_provider(const YAML::Node& node, LLMProviderConfig& config) {
    if (node["name"]) config.name = node["name"].as<std::string>();
    if (node["base_url"]) config.base_url = node["base_url"].as<std::string>();
    if (node["api_key"]) config.api_key = node["api_key"].as<std::string>();
    if (node["default_model"]) config.default_model = node["default_model"].as<std::string>();
    if (node["timeout_seconds"]) {
        config.timeout = std::chrono::seconds(node["timeout_seconds"].as<int>());
    }
    if (node["max_retries"]) config.max_retries = node["max_retries"].as<int>();
    if (node["temperature"]) config.temperature = node["temperature"].as<double>();
    if (node["max_tokens"]) config.max_tokens = node["max_tokens"].as<int>();
}

void parse_tool(const YAML::Node& node, ToolConfig& config) {
    if (node["name"]) config.name = node["name"].as<std::string>();
    if (node["enabled"]) config.enabled = node["enabled"].as<bool>();
    if (node["settings"]) {
        for (const auto& kv : node["settings"]) {
            std::string key = kv.first.as<std::string>();
            if (kv.second.IsScalar()) {
                config.settings[key] = kv.second.as<std::string>();
            } else if (kv.second.IsSequence()) {
                nlohmann::json arr = nlohmann::json::array();
                for (const auto& item : kv.second) {
                    arr.push_back(item.as<std::string>());
                }
                config.settings[key] = arr;
            }
        }
    }
}

void parse_logging(const YAML::Node& node, LoggingConfig& config) {
    if (node["level"]) config.level = node["level"].as<std::string>();
    if (node["format"]) config.format = node["format"].as<std::string>();
    if (node["output"]) config.output = node["output"].as<std::string>();
    if (node["log_file"]) config.log_file = node["log_file"].as<std::string>();
    if (node["max_file_size"]) config.max_file_size = node["max_file_size"].as<size_t>();
    if (node["max_files"]) config.max_files = node["max_files"].as<int>();
}

void parse_storage(const YAML::Node& node, StorageConfig& config) {
    if (node["data_dir"]) config.data_dir = node["data_dir"].as<std::string>();
    if (node["database_type"]) config.database_type = node["database_type"].as<std::string>();
    if (node["database_path"]) config.database_path = node["database_path"].as<std::string>();
    if (node["vector_dimensions"]) config.vector_dimensions = node["vector_dimensions"].as<int>();
    if (node["max_memory_items"]) config.max_memory_items = node["max_memory_items"].as<int>();
}

void parse_execution(const YAML::Node& node, ExecutionConfig& config) {
    if (node["max_concurrent_tasks"]) {
        config.max_concurrent_tasks = node["max_concurrent_tasks"].as<int>();
    }
    if (node["default_timeout_seconds"]) {
        config.default_timeout = std::chrono::seconds(
            node["default_timeout_seconds"].as<int>());
    }
    if (node["max_retries"]) config.max_retries = node["max_retries"].as<int>();
    if (node["enable_checkpoints"]) {
        config.enable_checkpoints = node["enable_checkpoints"].as<bool>();
    }
}

void parse_security(const YAML::Node& node, SecurityConfig& config) {
    if (node["sandbox_enabled"]) config.sandbox_enabled = node["sandbox_enabled"].as<bool>();
    if (node["require_confirmation"]) {
        config.require_confirmation = node["require_confirmation"].as<bool>();
    }
    if (node["audit_logging"]) config.audit_logging = node["audit_logging"].as<bool>();
    
    if (node["allowed_paths"]) {
        for (const auto& path : node["allowed_paths"]) {
            config.allowed_paths.push_back(path.as<std::string>());
        }
    }
    if (node["blocked_commands"]) {
        for (const auto& cmd : node["blocked_commands"]) {
            config.blocked_commands.push_back(cmd.as<std::string>());
        }
    }
    if (node["allowed_domains"]) {
        for (const auto& domain : node["allowed_domains"]) {
            config.allowed_domains.push_back(domain.as<std::string>());
        }
    }
}

}  // namespace

Result<Config, std::string> Config::load_from_file(
    const std::filesystem::path& path) 
{
    try {
        if (!std::filesystem::exists(path)) {
            return Result<Config, std::string>::err(
                "Config file not found: " + path.string());
        }

        YAML::Node root = YAML::LoadFile(path.string());
        Config config;

        // Parse providers
        if (root["providers"]) {
            for (const auto& node : root["providers"]) {
                LLMProviderConfig provider;
                parse_provider(node, provider);
                config.providers.push_back(provider);
            }
        }

        if (root["active_provider"]) {
            config.active_provider = root["active_provider"].as<std::string>();
        }

        // Parse tools
        if (root["tools"]) {
            for (const auto& node : root["tools"]) {
                ToolConfig tool;
                parse_tool(node, tool);
                config.tools.push_back(tool);
            }
        }

        // Parse other sections
        if (root["logging"]) parse_logging(root["logging"], config.logging);
        if (root["storage"]) parse_storage(root["storage"], config.storage);
        if (root["execution"]) parse_execution(root["execution"], config.execution);
        if (root["security"]) parse_security(root["security"], config.security);

        return Result<Config, std::string>::ok(std::move(config));
    } catch (const YAML::Exception& e) {
        return Result<Config, std::string>::err(
            "YAML parse error: " + std::string(e.what()));
    } catch (const std::exception& e) {
        return Result<Config, std::string>::err(
            "Failed to load config: " + std::string(e.what()));
    }
}

// ============================================================================
// Default Configuration
// ============================================================================

Config Config::load_defaults() {
    Config config;

    // Default provider (uses environment variable)
    LLMProviderConfig openai;
    openai.name = "openai";
    openai.base_url = "https://api.openai.com/v1";
    openai.api_key = "${OPENAI_API_KEY}";
    openai.default_model = "gpt-4";
    openai.timeout = std::chrono::seconds(60);
    openai.max_retries = 3;
    openai.temperature = 0.7;
    openai.max_tokens = 4096;
    config.providers.push_back(openai);
    config.active_provider = "openai";

    // Default tools
    ToolConfig shell_tool;
    shell_tool.name = "shell";
    shell_tool.enabled = true;
    config.tools.push_back(shell_tool);

    ToolConfig git_tool;
    git_tool.name = "git";
    git_tool.enabled = true;
    config.tools.push_back(git_tool);

    ToolConfig web_tool;
    web_tool.name = "web";
    web_tool.enabled = true;
    config.tools.push_back(web_tool);

    // Default logging
    config.logging.level = "info";
    config.logging.format = "text";
    config.logging.output = "console";
    config.logging.log_file = "logs/coding-agent.log";
    config.logging.max_file_size = 10 * 1024 * 1024;  // 10MB
    config.logging.max_files = 5;

    // Default storage
    config.storage.data_dir = "data";
    config.storage.database_type = "sqlite";
    config.storage.database_path = "data/memory.db";
    config.storage.vector_dimensions = 1536;
    config.storage.max_memory_items = 10000;

    // Default execution
    config.execution.max_concurrent_tasks = 4;
    config.execution.default_timeout = std::chrono::seconds(300);
    config.execution.max_retries = 3;
    config.execution.enable_checkpoints = true;

    // Default security
    config.security.sandbox_enabled = true;
    config.security.require_confirmation = true;
    config.security.audit_logging = true;
    config.security.allowed_paths = {".", "src", "tests", "docs"};
    config.security.blocked_commands = {"rm -rf /", "rm -rf ~", "format", "mkfs"};
    config.security.allowed_domains = {
        "api.openai.com", "api.anthropic.com", 
        "github.com", "stackoverflow.com"
    };

    return config;
}

// ============================================================================
// Saving
// ============================================================================

Result<void, std::string> Config::save_to_file(
    const std::filesystem::path& path) const 
{
    try {
        // Create parent directories if needed
        if (path.has_parent_path()) {
            std::filesystem::create_directories(path.parent_path());
        }

        YAML::Emitter out;
        out << YAML::BeginMap;

        // Providers
        out << YAML::Key << "providers" << YAML::Value << YAML::BeginSeq;
        for (const auto& provider : providers) {
            out << YAML::BeginMap;
            out << YAML::Key << "name" << YAML::Value << provider.name;
            out << YAML::Key << "base_url" << YAML::Value << provider.base_url;
            out << YAML::Key << "api_key" << YAML::Value << provider.api_key;
            out << YAML::Key << "default_model" << YAML::Value << provider.default_model;
            out << YAML::Key << "timeout_seconds" << YAML::Value << provider.timeout.count();
            out << YAML::Key << "max_retries" << YAML::Value << provider.max_retries;
            out << YAML::Key << "temperature" << YAML::Value << provider.temperature;
            out << YAML::Key << "max_tokens" << YAML::Value << provider.max_tokens;
            out << YAML::EndMap;
        }
        out << YAML::EndSeq;

        out << YAML::Key << "active_provider" << YAML::Value << active_provider;

        // Logging
        out << YAML::Key << "logging" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "level" << YAML::Value << logging.level;
        out << YAML::Key << "format" << YAML::Value << logging.format;
        out << YAML::Key << "output" << YAML::Value << logging.output;
        out << YAML::Key << "log_file" << YAML::Value << logging.log_file;
        out << YAML::EndMap;

        // Storage
        out << YAML::Key << "storage" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "data_dir" << YAML::Value << storage.data_dir;
        out << YAML::Key << "database_type" << YAML::Value << storage.database_type;
        out << YAML::Key << "database_path" << YAML::Value << storage.database_path;
        out << YAML::EndMap;

        // Security
        out << YAML::Key << "security" << YAML::Value << YAML::BeginMap;
        out << YAML::Key << "sandbox_enabled" << YAML::Value << security.sandbox_enabled;
        out << YAML::Key << "require_confirmation" << YAML::Value << security.require_confirmation;
        out << YAML::Key << "audit_logging" << YAML::Value << security.audit_logging;
        out << YAML::EndMap;

        out << YAML::EndMap;

        std::ofstream file(path);
        file << out.c_str();
        
        return Result<void, std::string>::ok();
    } catch (const std::exception& e) {
        return Result<void, std::string>::err(
            "Failed to save config: " + std::string(e.what()));
    }
}

// ============================================================================
// Helpers
// ============================================================================

std::optional<LLMProviderConfig> Config::get_active_provider() const {
    for (const auto& provider : providers) {
        if (provider.name == active_provider) {
            return provider;
        }
    }
    return std::nullopt;
}

std::optional<ToolConfig> Config::get_tool_config(const std::string& name) const {
    for (const auto& tool : tools) {
        if (tool.name == name) {
            return tool;
        }
    }
    return std::nullopt;
}

nlohmann::json Config::to_json() const {
    nlohmann::json j;
    
    j["active_provider"] = active_provider;
    j["providers"] = nlohmann::json::array();
    for (const auto& p : providers) {
        j["providers"].push_back({
            {"name", p.name},
            {"base_url", p.base_url},
            {"default_model", p.default_model},
            {"timeout_seconds", p.timeout.count()}
        });
    }
    
    j["logging"] = {
        {"level", logging.level},
        {"format", logging.format},
        {"output", logging.output}
    };
    
    j["security"] = {
        {"sandbox_enabled", security.sandbox_enabled},
        {"require_confirmation", security.require_confirmation}
    };
    
    return j;
}

}  // namespace coding_agent
