/**
 * @file types.hpp
 * @brief Core type definitions for the Coding Agent system
 * 
 * This file contains fundamental types, enumerations, and structures
 * used throughout the codebase. Following Google C++ Style Guide.
 */

#ifndef CODING_AGENT_CORE_TYPES_HPP
#define CODING_AGENT_CORE_TYPES_HPP

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

namespace coding_agent {

// ============================================================================
// Type Aliases
// ============================================================================

/// Unique identifier for tasks
using TaskId = std::string;

/// Unique identifier for agents
using AgentId = std::string;

/// Unique identifier for tools
using ToolId = std::string;

/// Unique identifier for workflows
using WorkflowId = std::string;

/// JSON type alias
using Json = nlohmann::json;

/// Timestamp type
using Timestamp = std::chrono::system_clock::time_point;

/// Duration type
using Duration = std::chrono::milliseconds;

// ============================================================================
// Enumerations
// ============================================================================

/**
 * @brief Types of agents in the system
 */
enum class AgentType : uint8_t {
    kManager,    ///< Director/Orchestrator agent
    kCodeGen,    ///< Code generation agent
    kResearch,   ///< Documentation/research agent
    kQA,         ///< Quality assurance agent
    kCustom      ///< User-defined custom agent
};

/**
 * @brief Status of a task in the execution graph
 */
enum class TaskStatus : uint8_t {
    kPending,     ///< Task is waiting to be executed
    kQueued,      ///< Task is queued for execution
    kRunning,     ///< Task is currently executing
    kCompleted,   ///< Task completed successfully
    kFailed,      ///< Task failed with an error
    kCancelled,   ///< Task was cancelled
    kBlocked      ///< Task is blocked by dependencies
};

/**
 * @brief Classification of errors for recovery strategies
 */
enum class ErrorType : uint8_t {
    kTransient,      ///< Temporary error, retry with backoff
    kToolFailure,    ///< Tool-specific failure, try alternative
    kValidation,     ///< Input/output validation failure
    kPermission,     ///< Permission or policy violation
    kResource,       ///< Resource exhaustion (memory, rate limit)
    kCritical        ///< Critical error, requires human intervention
};

/**
 * @brief Priority levels for tasks
 */
enum class Priority : uint8_t {
    kLow = 0,
    kNormal = 1,
    kHigh = 2,
    kCritical = 3
};

/**
 * @brief Log levels for the logging system
 */
enum class LogLevel : uint8_t {
    kTrace,
    kDebug,
    kInfo,
    kWarn,
    kError,
    kCritical
};

// ============================================================================
// String Conversions
// ============================================================================

/**
 * @brief Convert AgentType to string representation
 */
[[nodiscard]] constexpr std::string_view to_string(AgentType type) noexcept {
    switch (type) {
        case AgentType::kManager:  return "Manager";
        case AgentType::kCodeGen:  return "CodeGen";
        case AgentType::kResearch: return "Research";
        case AgentType::kQA:       return "QA";
        case AgentType::kCustom:   return "Custom";
    }
    return "Unknown";
}

/**
 * @brief Convert TaskStatus to string representation
 */
[[nodiscard]] constexpr std::string_view to_string(TaskStatus status) noexcept {
    switch (status) {
        case TaskStatus::kPending:   return "Pending";
        case TaskStatus::kQueued:    return "Queued";
        case TaskStatus::kRunning:   return "Running";
        case TaskStatus::kCompleted: return "Completed";
        case TaskStatus::kFailed:    return "Failed";
        case TaskStatus::kCancelled: return "Cancelled";
        case TaskStatus::kBlocked:   return "Blocked";
    }
    return "Unknown";
}

/**
 * @brief Convert ErrorType to string representation
 */
[[nodiscard]] constexpr std::string_view to_string(ErrorType type) noexcept {
    switch (type) {
        case ErrorType::kTransient:   return "Transient";
        case ErrorType::kToolFailure: return "ToolFailure";
        case ErrorType::kValidation:  return "Validation";
        case ErrorType::kPermission:  return "Permission";
        case ErrorType::kResource:    return "Resource";
        case ErrorType::kCritical:    return "Critical";
    }
    return "Unknown";
}

// ============================================================================
// Core Structures
// ============================================================================

/**
 * @brief Error information structure
 */
struct Error {
    ErrorType type;
    std::string code;
    std::string message;
    std::optional<std::string> details;
    std::optional<Json> context;
    Timestamp timestamp;

    /**
     * @brief Create a new error with current timestamp
     */
    static Error create(ErrorType type, std::string code, std::string message) {
        return Error{
            .type = type,
            .code = std::move(code),
            .message = std::move(message),
            .details = std::nullopt,
            .context = std::nullopt,
            .timestamp = std::chrono::system_clock::now()
        };
    }

    /**
     * @brief Convert error to JSON
     */
    [[nodiscard]] Json to_json() const {
        Json j = {
            {"type", std::string(to_string(type))},
            {"code", code},
            {"message", message}
        };
        if (details) j["details"] = *details;
        if (context) j["context"] = *context;
        return j;
    }
};

/**
 * @brief Message structure for inter-agent communication
 */
struct Message {
    std::string id;
    AgentId from;
    AgentId to;
    std::string content;
    Json metadata;
    Timestamp timestamp;
    Priority priority = Priority::kNormal;

    /**
     * @brief Create a new message with generated ID and timestamp
     */
    static Message create(AgentId from, AgentId to, std::string content);

    /**
     * @brief Convert message to JSON
     */
    [[nodiscard]] Json to_json() const {
        return {
            {"id", id},
            {"from", from},
            {"to", to},
            {"content", content},
            {"metadata", metadata},
            {"priority", static_cast<int>(priority)}
        };
    }

    /**
     * @brief Create message from JSON
     */
    static Message from_json(const Json& j);
};

/**
 * @brief Request structure sent to agents
 */
struct Request {
    std::string id;
    std::string action;
    Json parameters;
    std::optional<TaskId> parent_task_id;
    Priority priority = Priority::kNormal;
    std::optional<Duration> timeout;
    Timestamp created_at;

    /**
     * @brief Create a new request with generated ID
     */
    static Request create(std::string action, Json parameters = {});

    [[nodiscard]] Json to_json() const;
    static Request from_json(const Json& j);
};

/**
 * @brief Response structure returned by agents
 */
struct Response {
    std::string request_id;
    bool success;
    std::variant<Json, Error> result;
    Duration execution_time;
    Timestamp completed_at;

    /**
     * @brief Create a successful response
     */
    static Response ok(std::string request_id, Json data);

    /**
     * @brief Create a failed response
     */
    static Response err(std::string request_id, Error error);

    /**
     * @brief Check if response is successful
     */
    [[nodiscard]] bool is_ok() const noexcept { return success; }

    /**
     * @brief Get the result data (throws if error)
     */
    [[nodiscard]] const Json& data() const;

    /**
     * @brief Get the error (throws if success)
     */
    [[nodiscard]] const Error& error() const;

    [[nodiscard]] Json to_json() const;
    static Response from_json(const Json& j);
};

/**
 * @brief Task definition in the execution graph
 */
struct TaskDefinition {
    TaskId id;
    std::string name;
    std::string description;
    AgentType target_agent;
    Request request;
    std::vector<TaskId> dependencies;
    Priority priority = Priority::kNormal;
    std::optional<Duration> timeout;
    int max_retries = 3;

    [[nodiscard]] Json to_json() const;
    static TaskDefinition from_json(const Json& j);
};

/**
 * @brief Result of task execution
 */
struct TaskResult {
    TaskId task_id;
    TaskStatus status;
    std::optional<Response> response;
    std::optional<Error> error;
    Duration execution_time;
    int retry_count = 0;
    Timestamp started_at;
    Timestamp completed_at;

    [[nodiscard]] Json to_json() const;
    static TaskResult from_json(const Json& j);
};

// ============================================================================
// Utility Types
// ============================================================================

/**
 * @brief Key-value metadata container
 */
using Metadata = std::unordered_map<std::string, std::string>;

/**
 * @brief File diff representation
 */
struct FileDiff {
    std::string path;
    std::string old_content;
    std::string new_content;
    std::vector<std::string> hunks;

    [[nodiscard]] Json to_json() const;
    static FileDiff from_json(const Json& j);
};

/**
 * @brief Code snippet with context
 */
struct CodeSnippet {
    std::string language;
    std::string content;
    std::optional<std::string> file_path;
    std::optional<int> start_line;
    std::optional<int> end_line;

    [[nodiscard]] Json to_json() const;
    static CodeSnippet from_json(const Json& j);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_CORE_TYPES_HPP
