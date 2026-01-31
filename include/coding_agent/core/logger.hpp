/**
 * @file logger.hpp
 * @brief Logging system interface
 * 
 * Provides a centralized logging interface with support for
 * structured logging, multiple sinks, and log rotation.
 */

#ifndef CODING_AGENT_CORE_LOGGER_HPP
#define CODING_AGENT_CORE_LOGGER_HPP

#include <filesystem>
#include <memory>
#include <source_location>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>
#include <nlohmann/json.hpp>

#include "coding_agent/core/types.hpp"
#include "coding_agent/core/config.hpp"

namespace coding_agent {

/**
 * @brief Logger class providing centralized logging functionality
 * 
 * Example usage:
 * @code
 * auto& logger = Logger::instance();
 * logger.info("Processing task {}", task_id);
 * logger.error("Failed to connect: {}", error_message);
 * 
 * // Structured logging
 * logger.log_structured(LogLevel::kInfo, "task_completed", {
 *     {"task_id", "123"},
 *     {"duration_ms", 150}
 * });
 * @endcode
 */
class Logger {
public:
    // ========================================================================
    // Singleton Access
    // ========================================================================

    /**
     * @brief Get the global logger instance
     */
    static Logger& instance();

    /**
     * @brief Initialize the logger with configuration
     */
    static void initialize(const LoggingConfig& config);

    /**
     * @brief Shutdown and flush all loggers
     */
    static void shutdown();

    // ========================================================================
    // Basic Logging
    // ========================================================================

    /**
     * @brief Log a trace message
     */
    template<typename... Args>
    void trace(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->trace(fmt, std::forward<Args>(args)...);
    }

    /**
     * @brief Log a debug message
     */
    template<typename... Args>
    void debug(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->debug(fmt, std::forward<Args>(args)...);
    }

    /**
     * @brief Log an info message
     */
    template<typename... Args>
    void info(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->info(fmt, std::forward<Args>(args)...);
    }

    /**
     * @brief Log a warning message
     */
    template<typename... Args>
    void warn(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->warn(fmt, std::forward<Args>(args)...);
    }

    /**
     * @brief Log an error message
     */
    template<typename... Args>
    void error(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->error(fmt, std::forward<Args>(args)...);
    }

    /**
     * @brief Log a critical message
     */
    template<typename... Args>
    void critical(spdlog::format_string_t<Args...> fmt, Args&&... args) {
        logger_->critical(fmt, std::forward<Args>(args)...);
    }

    // ========================================================================
    // Structured Logging
    // ========================================================================

    /**
     * @brief Log a structured event with JSON context
     * 
     * @param level Log level
     * @param event Event name/type
     * @param context Additional context as JSON
     */
    void log_structured(
        LogLevel level,
        std::string_view event,
        const nlohmann::json& context = {});

    /**
     * @brief Log a structured event with location
     */
    void log_structured(
        LogLevel level,
        std::string_view event,
        const nlohmann::json& context,
        const std::source_location& location);

    // ========================================================================
    // Agent-Specific Logging
    // ========================================================================

    /**
     * @brief Log an agent action
     */
    void log_agent_action(
        const AgentId& agent_id,
        std::string_view action,
        const nlohmann::json& details = {});

    /**
     * @brief Log a tool invocation
     */
    void log_tool_invocation(
        const ToolId& tool_id,
        const nlohmann::json& input,
        const nlohmann::json& output,
        std::chrono::milliseconds duration);

    /**
     * @brief Log an LLM request/response
     */
    void log_llm_interaction(
        std::string_view provider,
        std::string_view model,
        const nlohmann::json& request,
        const nlohmann::json& response,
        std::chrono::milliseconds duration,
        int tokens_used);

    /**
     * @brief Log a task state transition
     */
    void log_task_transition(
        const TaskId& task_id,
        TaskStatus from_status,
        TaskStatus to_status);

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Set log level
     */
    void set_level(LogLevel level);

    /**
     * @brief Get current log level
     */
    [[nodiscard]] LogLevel get_level() const;

    /**
     * @brief Flush all sinks
     */
    void flush();

    // ========================================================================
    // Named Loggers
    // ========================================================================

    /**
     * @brief Get or create a named logger
     */
    static std::shared_ptr<spdlog::logger> get_logger(const std::string& name);

private:
    Logger();
    ~Logger();

    // Prevent copying
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    /**
     * @brief Convert LogLevel to spdlog level
     */
    static spdlog::level::level_enum to_spdlog_level(LogLevel level);

    /**
     * @brief Convert spdlog level to LogLevel
     */
    static LogLevel from_spdlog_level(spdlog::level::level_enum level);

    std::shared_ptr<spdlog::logger> logger_;
    bool json_format_ = false;
};

// ============================================================================
// Convenience Macros
// ============================================================================

/**
 * @brief Log with source location
 */
#define LOG_TRACE(...) \
    coding_agent::Logger::instance().trace(__VA_ARGS__)

#define LOG_DEBUG(...) \
    coding_agent::Logger::instance().debug(__VA_ARGS__)

#define LOG_INFO(...) \
    coding_agent::Logger::instance().info(__VA_ARGS__)

#define LOG_WARN(...) \
    coding_agent::Logger::instance().warn(__VA_ARGS__)

#define LOG_ERROR(...) \
    coding_agent::Logger::instance().error(__VA_ARGS__)

#define LOG_CRITICAL(...) \
    coding_agent::Logger::instance().critical(__VA_ARGS__)

/**
 * @brief Structured logging macro with automatic location
 */
#define LOG_EVENT(level, event, ...) \
    coding_agent::Logger::instance().log_structured( \
        level, event, __VA_ARGS__, std::source_location::current())

}  // namespace coding_agent

#endif  // CODING_AGENT_CORE_LOGGER_HPP
