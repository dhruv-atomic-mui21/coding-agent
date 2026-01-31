/**
 * @file config.hpp
 * @brief Configuration management system
 * 
 * Provides hierarchical configuration loading from YAML files
 * with support for environment variable overrides and defaults.
 */

#ifndef CODING_AGENT_CORE_CONFIG_HPP
#define CODING_AGENT_CORE_CONFIG_HPP

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/core/result.hpp"

namespace coding_agent {

/**
 * @brief LLM Provider configuration
 */
struct LLMProviderConfig {
    std::string name;          ///< Provider identifier
    std::string base_url;      ///< API endpoint URL
    std::string api_key;       ///< API key (can use env var reference)
    std::string default_model; ///< Default model to use
    int timeout_seconds = 60;  ///< Request timeout
    int max_retries = 3;       ///< Max retry attempts
    double temperature = 0.7;  ///< Default temperature
    int max_tokens = 4096;     ///< Default max tokens
    
    [[nodiscard]] nlohmann::json to_json() const;
    static LLMProviderConfig from_json(const nlohmann::json& j);
};

/**
 * @brief Tool configuration
 */
struct ToolConfig {
    std::string name;
    bool enabled = true;
    nlohmann::json settings;
    
    [[nodiscard]] nlohmann::json to_json() const;
    static ToolConfig from_json(const nlohmann::json& j);
};

/**
 * @brief Logging configuration
 */
struct LoggingConfig {
    std::string level = "info";       ///< Log level: trace, debug, info, warn, error, critical
    std::string format = "text";      ///< Output format: text, json
    std::string output = "console";   ///< Output destination: console, file, both
    std::filesystem::path log_file;   ///< Log file path (if output includes file)
    size_t max_file_size = 10485760;  ///< Max log file size (10MB)
    int max_files = 5;                ///< Max number of rotated files
    
    [[nodiscard]] nlohmann::json to_json() const;
    static LoggingConfig from_json(const nlohmann::json& j);
};

/**
 * @brief State/memory storage configuration
 */
struct StorageConfig {
    std::filesystem::path data_dir;   ///< Base data directory
    std::string database_type = "sqlite";  ///< Database type
    std::filesystem::path database_path;   ///< Database file path
    int vector_dimensions = 1536;     ///< Embedding vector dimensions
    int max_memory_items = 10000;     ///< Max items in long-term memory
    
    [[nodiscard]] nlohmann::json to_json() const;
    static StorageConfig from_json(const nlohmann::json& j);
};

/**
 * @brief Execution engine configuration
 */
struct ExecutionConfig {
    int max_concurrent_tasks = 4;     ///< Max parallel task executions
    int default_timeout_seconds = 300; ///< Default task timeout
    int max_retries = 3;              ///< Default max retries
    bool enable_checkpoints = true;   ///< Enable state checkpointing
    
    [[nodiscard]] nlohmann::json to_json() const;
    static ExecutionConfig from_json(const nlohmann::json& j);
};

/**
 * @brief Security and guardrail configuration
 */
struct SecurityConfig {
    bool sandbox_enabled = true;      ///< Enable sandboxed execution
    std::vector<std::string> allowed_paths;      ///< Paths tools can access
    std::vector<std::string> blocked_commands;   ///< Blocked shell commands
    std::vector<std::string> allowed_domains;    ///< Allowed network domains
    bool require_confirmation = true; ///< Require user confirmation for dangerous ops
    bool audit_logging = true;        ///< Enable audit logging
    
    [[nodiscard]] nlohmann::json to_json() const;
    static SecurityConfig from_json(const nlohmann::json& j);
};

/**
 * @brief Main configuration container
 */
class Config {
public:
    // ========================================================================
    // Loading
    // ========================================================================

    /**
     * @brief Load configuration from a YAML file
     */
    static Result<Config, std::string> load_from_file(
        const std::filesystem::path& path);

    /**
     * @brief Load configuration from YAML string
     */
    static Result<Config, std::string> load_from_string(
        const std::string& yaml_content);

    /**
     * @brief Load default configuration
     */
    static Config load_defaults();

    /**
     * @brief Merge another config (other takes precedence)
     */
    void merge(const Config& other);

    // ========================================================================
    // Serialization
    // ========================================================================

    /**
     * @brief Save configuration to YAML file
     */
    Result<void, std::string> save_to_file(
        const std::filesystem::path& path) const;

    /**
     * @brief Convert to JSON
     */
    [[nodiscard]] nlohmann::json to_json() const;

    // ========================================================================
    // Configuration Sections
    // ========================================================================

    /// LLM provider configurations
    std::vector<LLMProviderConfig> providers;

    /// Active provider name
    std::string active_provider;

    /// Tool configurations
    std::vector<ToolConfig> tools;

    /// Logging configuration
    LoggingConfig logging;

    /// Storage configuration
    StorageConfig storage;

    /// Execution configuration
    ExecutionConfig execution;

    /// Security configuration
    SecurityConfig security;

    // ========================================================================
    // Accessors
    // ========================================================================

    /**
     * @brief Get provider config by name
     */
    [[nodiscard]] std::optional<LLMProviderConfig> get_provider(
        const std::string& name) const;

    /**
     * @brief Get the active provider config
     */
    [[nodiscard]] std::optional<LLMProviderConfig> get_active_provider() const;

    /**
     * @brief Get tool config by name
     */
    [[nodiscard]] std::optional<ToolConfig> get_tool(
        const std::string& name) const;

    /**
     * @brief Check if a tool is enabled
     */
    [[nodiscard]] bool is_tool_enabled(const std::string& name) const;

    // ========================================================================
    // Environment Variable Resolution
    // ========================================================================

    /**
     * @brief Resolve environment variable references in a string
     * 
     * Supports ${VAR_NAME} or $VAR_NAME syntax
     */
    static std::string resolve_env_vars(const std::string& input);

    /**
     * @brief Get environment variable with optional default
     */
    static std::string get_env(
        const std::string& name, 
        const std::string& default_value = "");

private:
    /**
     * @brief Parse YAML node into config
     */
    static Result<Config, std::string> parse_yaml(const std::string& content);
};

/**
 * @brief Global configuration singleton access
 * 
 * Thread-safe lazy initialization of global config.
 */
class GlobalConfig {
public:
    /**
     * @brief Get the global configuration instance
     */
    static Config& instance();

    /**
     * @brief Initialize global config from file
     */
    static Result<void, std::string> initialize(
        const std::filesystem::path& path);

    /**
     * @brief Reset to defaults
     */
    static void reset();

    // Prevent copying
    GlobalConfig(const GlobalConfig&) = delete;
    GlobalConfig& operator=(const GlobalConfig&) = delete;

private:
    GlobalConfig() = default;
    static Config config_;
    static bool initialized_;
};

}  // namespace coding_agent

#endif  // CODING_AGENT_CORE_CONFIG_HPP
