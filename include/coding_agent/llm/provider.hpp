/**
 * @file provider.hpp
 * @brief Abstract LLM provider interface
 * 
 * Defines the interface for LLM providers. Supports both cloud APIs
 * (OpenAI, Anthropic, etc.) and local models (Ollama, llama.cpp).
 */

#ifndef CODING_AGENT_LLM_PROVIDER_HPP
#define CODING_AGENT_LLM_PROVIDER_HPP

#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/core/result.hpp"
#include "coding_agent/core/types.hpp"

namespace coding_agent {

// Forward declarations
class Tool;

/**
 * @brief Role in a conversation
 */
enum class MessageRole {
    kSystem,
    kUser,
    kAssistant,
    kTool
};

/**
 * @brief Convert MessageRole to string
 */
[[nodiscard]] constexpr std::string_view to_string(MessageRole role) noexcept {
    switch (role) {
        case MessageRole::kSystem:    return "system";
        case MessageRole::kUser:      return "user";
        case MessageRole::kAssistant: return "assistant";
        case MessageRole::kTool:      return "tool";
    }
    return "unknown";
}

/**
 * @brief Parse MessageRole from string
 */
[[nodiscard]] MessageRole parse_message_role(std::string_view role);

/**
 * @brief Chat message in a conversation
 */
struct ChatMessage {
    MessageRole role;
    std::string content;
    std::optional<std::string> name;          // For tool messages
    std::optional<std::string> tool_call_id;  // For tool responses
    std::optional<nlohmann::json> tool_calls; // Tool calls from assistant

    [[nodiscard]] nlohmann::json to_json() const;
    static ChatMessage from_json(const nlohmann::json& j);

    // Convenience constructors
    static ChatMessage system(std::string content);
    static ChatMessage user(std::string content);
    static ChatMessage assistant(std::string content);
    static ChatMessage tool_result(std::string tool_call_id, std::string content);
};

/**
 * @brief Tool call request from the model
 */
struct ToolCall {
    std::string id;
    std::string name;
    nlohmann::json arguments;

    [[nodiscard]] nlohmann::json to_json() const;
    static ToolCall from_json(const nlohmann::json& j);
};

/**
 * @brief Tool definition for function calling
 */
struct ToolDefinition {
    std::string name;
    std::string description;
    nlohmann::json parameters;  // JSON Schema

    [[nodiscard]] nlohmann::json to_json() const;
    static ToolDefinition from_json(const nlohmann::json& j);
    static ToolDefinition from_tool(const Tool& tool);
};

/**
 * @brief Completion request parameters
 */
struct CompletionRequest {
    std::vector<ChatMessage> messages;
    std::string model;
    
    // Generation parameters
    std::optional<double> temperature;
    std::optional<double> top_p;
    std::optional<int> max_tokens;
    std::optional<int> n;  // Number of completions
    std::optional<std::vector<std::string>> stop;
    
    // Tool/Function calling
    std::optional<std::vector<ToolDefinition>> tools;
    std::optional<std::string> tool_choice;  // "auto", "none", or specific tool
    
    // Response format
    std::optional<nlohmann::json> response_format;  // {"type": "json_object"}
    
    // Metadata
    std::optional<std::string> user;
    nlohmann::json extra_params;  // Provider-specific parameters

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Token usage statistics
 */
struct TokenUsage {
    int prompt_tokens = 0;
    int completion_tokens = 0;
    int total_tokens = 0;

    [[nodiscard]] nlohmann::json to_json() const;
    static TokenUsage from_json(const nlohmann::json& j);
};

/**
 * @brief Single completion choice
 */
struct CompletionChoice {
    int index = 0;
    ChatMessage message;
    std::string finish_reason;  // "stop", "length", "tool_calls"
    std::optional<std::vector<ToolCall>> tool_calls;

    [[nodiscard]] nlohmann::json to_json() const;
    static CompletionChoice from_json(const nlohmann::json& j);
};

/**
 * @brief Completion response
 */
struct CompletionResponse {
    std::string id;
    std::string model;
    std::vector<CompletionChoice> choices;
    TokenUsage usage;
    std::chrono::milliseconds latency;

    // Convenience accessors
    [[nodiscard]] const std::string& content() const;
    [[nodiscard]] bool has_tool_calls() const;
    [[nodiscard]] std::vector<ToolCall> get_tool_calls() const;

    [[nodiscard]] nlohmann::json to_json() const;
    static CompletionResponse from_json(const nlohmann::json& j);
};

/**
 * @brief LLM provider error
 */
struct LLMError {
    ErrorType type;
    std::string code;
    std::string message;
    std::optional<int> http_status;
    std::optional<nlohmann::json> details;

    [[nodiscard]] nlohmann::json to_json() const;

    static LLMError rate_limited(std::string message);
    static LLMError timeout(std::string message);
    static LLMError api_error(int status, std::string message);
    static LLMError parse_error(std::string message);
};

/**
 * @brief Streaming callback for token-by-token output
 */
using StreamCallback = std::function<void(const std::string& token, bool done)>;

/**
 * @brief Abstract LLM provider interface
 * 
 * This is a generic interface that works with any LLM API that follows
 * the OpenAI-compatible chat completions format. Both cloud providers
 * (OpenAI, Anthropic, Together, etc.) and local servers (Ollama, 
 * llama.cpp, vLLM) can be used by providing the appropriate URL.
 * 
 * Example usage:
 * @code
 * // Create provider for OpenAI
 * auto provider = GenericLLMProvider::create(
 *     "https://api.openai.com/v1",
 *     std::getenv("OPENAI_API_KEY")
 * );
 * 
 * // Create provider for local Ollama
 * auto local = GenericLLMProvider::create(
 *     "http://localhost:11434/v1",
 *     ""  // No API key needed
 * );
 * 
 * CompletionRequest req;
 * req.messages = {ChatMessage::user("Hello!")};
 * req.model = "gpt-4";
 * 
 * auto result = provider->complete(req).get();
 * if (result.is_ok()) {
 *     std::cout << result.unwrap().content() << std::endl;
 * }
 * @endcode
 */
class LLMProvider {
public:
    virtual ~LLMProvider() = default;

    // ========================================================================
    // Provider Information
    // ========================================================================

    /**
     * @brief Get provider name
     */
    [[nodiscard]] virtual std::string name() const = 0;

    /**
     * @brief Get base URL
     */
    [[nodiscard]] virtual std::string base_url() const = 0;

    /**
     * @brief Get list of available models
     */
    [[nodiscard]] virtual std::vector<std::string> available_models() const = 0;

    /**
     * @brief Get the default model
     */
    [[nodiscard]] virtual std::string default_model() const = 0;

    // ========================================================================
    // Completion API
    // ========================================================================

    /**
     * @brief Perform a chat completion (async)
     */
    [[nodiscard]] virtual std::future<Result<CompletionResponse, LLMError>>
        complete(const CompletionRequest& request) = 0;

    /**
     * @brief Perform a chat completion (sync)
     */
    [[nodiscard]] virtual Result<CompletionResponse, LLMError>
        complete_sync(const CompletionRequest& request) = 0;

    /**
     * @brief Stream a chat completion
     */
    [[nodiscard]] virtual Result<CompletionResponse, LLMError>
        stream(const CompletionRequest& request, StreamCallback callback) = 0;

    // ========================================================================
    // Convenience Methods
    // ========================================================================

    /**
     * @brief Simple completion with just a prompt
     */
    [[nodiscard]] Result<std::string, LLMError> ask(
        const std::string& prompt,
        const std::string& model = "");

    /**
     * @brief Completion with system prompt
     */
    [[nodiscard]] Result<std::string, LLMError> ask_with_system(
        const std::string& system_prompt,
        const std::string& user_prompt,
        const std::string& model = "");

    /**
     * @brief Completion with tool calls
     */
    [[nodiscard]] Result<CompletionResponse, LLMError> ask_with_tools(
        const std::vector<ChatMessage>& messages,
        const std::vector<ToolDefinition>& tools,
        const std::string& model = "");

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Set default temperature
     */
    void set_default_temperature(double temp) { default_temperature_ = temp; }

    /**
     * @brief Set default max tokens
     */
    void set_default_max_tokens(int tokens) { default_max_tokens_ = tokens; }

    /**
     * @brief Set request timeout
     */
    void set_timeout(std::chrono::seconds timeout) { timeout_ = timeout; }

    /**
     * @brief Set maximum retries
     */
    void set_max_retries(int retries) { max_retries_ = retries; }

protected:
    double default_temperature_ = 0.7;
    int default_max_tokens_ = 4096;
    std::chrono::seconds timeout_{60};
    int max_retries_ = 3;
};

/**
 * @brief Shared pointer to LLM provider
 */
using LLMProviderPtr = std::shared_ptr<LLMProvider>;

}  // namespace coding_agent

#endif  // CODING_AGENT_LLM_PROVIDER_HPP
