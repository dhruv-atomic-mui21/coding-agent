/**
 * @file generic_provider.hpp
 * @brief Generic LLM provider implementation
 * 
 * A universal LLM provider that works with any OpenAI-compatible API.
 * Supports cloud providers (OpenAI, Anthropic, Together, Groq, etc.)
 * and local servers (Ollama, llama.cpp, vLLM, LM Studio).
 */

#ifndef CODING_AGENT_LLM_GENERIC_PROVIDER_HPP
#define CODING_AGENT_LLM_GENERIC_PROVIDER_HPP

#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>

#include "coding_agent/llm/provider.hpp"

namespace coding_agent {

/**
 * @brief API format type for different providers
 */
enum class ApiFormat {
    kOpenAI,      // OpenAI-compatible (default)
    kAnthropic,   // Anthropic Messages API
    kOllama,      // Ollama native API
    kAuto         // Auto-detect from URL
};

/**
 * @brief Configuration for generic LLM provider
 */
struct GenericProviderConfig {
    std::string base_url;
    std::string api_key;
    std::string name = "generic";
    std::string default_model;
    ApiFormat api_format = ApiFormat::kAuto;
    
    // Connection settings
    std::chrono::seconds timeout{60};
    int max_retries = 3;
    std::chrono::milliseconds retry_delay{1000};
    
    // Request settings
    double default_temperature = 0.7;
    int default_max_tokens = 4096;
    
    // Headers
    std::unordered_map<std::string, std::string> extra_headers;
    
    // SSL/TLS
    bool verify_ssl = true;
    std::optional<std::string> ca_cert_path;

    /**
     * @brief Create config from URL and API key
     */
    static GenericProviderConfig from_url(
        const std::string& url,
        const std::string& api_key = "");
};

/**
 * @brief Generic LLM provider implementation
 * 
 * Works with any OpenAI-compatible API endpoint by simply providing
 * the base URL and API key. Automatically handles:
 * - Request/response format conversion
 * - Retry logic with exponential backoff
 * - Rate limit handling
 * - Streaming responses
 * - Tool/function calling
 * 
 * Supported providers:
 * - OpenAI: https://api.openai.com/v1
 * - Anthropic: https://api.anthropic.com/v1 (auto-converts format)
 * - Azure OpenAI: https://{resource}.openai.azure.com/openai/deployments/{deployment}
 * - Together: https://api.together.xyz/v1
 * - Groq: https://api.groq.com/openai/v1
 * - Ollama: http://localhost:11434/v1
 * - LM Studio: http://localhost:1234/v1
 * - vLLM: http://localhost:8000/v1
 * - Any OpenAI-compatible server
 * 
 * Example usage:
 * @code
 * // OpenAI
 * auto openai = GenericLLMProvider::create(
 *     "https://api.openai.com/v1",
 *     std::getenv("OPENAI_API_KEY")
 * );
 * 
 * // Local Ollama
 * auto ollama = GenericLLMProvider::create(
 *     "http://localhost:11434/v1"
 * );
 * 
 * // Custom server
 * auto custom = GenericLLMProvider::create(
 *     "https://my-llm-server.com/v1",
 *     "my-api-key"
 * );
 * 
 * // Use it
 * auto response = openai->ask("What is 2+2?");
 * @endcode
 */
class GenericLLMProvider : public LLMProvider {
public:
    /**
     * @brief Create provider with full configuration
     */
    explicit GenericLLMProvider(GenericProviderConfig config);

    /**
     * @brief Create provider from URL and optional API key
     */
    static std::shared_ptr<GenericLLMProvider> create(
        const std::string& base_url,
        const std::string& api_key = "");

    /**
     * @brief Create provider from configuration struct
     */
    static std::shared_ptr<GenericLLMProvider> create(
        const GenericProviderConfig& config);

    ~GenericLLMProvider() override = default;

    // ========================================================================
    // Provider Interface
    // ========================================================================

    [[nodiscard]] std::string name() const override { return config_.name; }

    [[nodiscard]] std::string base_url() const override { 
        return config_.base_url; 
    }

    [[nodiscard]] std::vector<std::string> available_models() const override;

    [[nodiscard]] std::string default_model() const override {
        return config_.default_model;
    }

    [[nodiscard]] std::future<Result<CompletionResponse, LLMError>>
        complete(const CompletionRequest& request) override;

    [[nodiscard]] Result<CompletionResponse, LLMError>
        complete_sync(const CompletionRequest& request) override;

    [[nodiscard]] Result<CompletionResponse, LLMError>
        stream(const CompletionRequest& request, StreamCallback callback) override;

    // ========================================================================
    // Configuration
    // ========================================================================

    /**
     * @brief Update configuration
     */
    void set_config(const GenericProviderConfig& config);

    /**
     * @brief Get current configuration
     */
    [[nodiscard]] const GenericProviderConfig& config() const { 
        return config_; 
    }

    /**
     * @brief Set API key
     */
    void set_api_key(const std::string& key) { config_.api_key = key; }

    /**
     * @brief Add extra header
     */
    void add_header(const std::string& key, const std::string& value) {
        config_.extra_headers[key] = value;
    }

    // ========================================================================
    // Health Check
    // ========================================================================

    /**
     * @brief Check if provider is reachable
     */
    [[nodiscard]] bool is_available() const;

    /**
     * @brief Get provider health status
     */
    [[nodiscard]] nlohmann::json health_check() const;

private:
    GenericProviderConfig config_;
    mutable std::mutex mutex_;
    
    // Rate limiting state
    std::atomic<int> request_count_{0};
    std::chrono::steady_clock::time_point rate_limit_reset_;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Detect API format from URL
     */
    [[nodiscard]] ApiFormat detect_api_format() const;

    /**
     * @brief Build request headers
     */
    [[nodiscard]] std::unordered_map<std::string, std::string> 
        build_headers() const;

    /**
     * @brief Build request body
     */
    [[nodiscard]] nlohmann::json build_request_body(
        const CompletionRequest& request) const;

    /**
     * @brief Parse response based on API format
     */
    [[nodiscard]] Result<CompletionResponse, LLMError> parse_response(
        const std::string& response_body,
        std::chrono::milliseconds latency) const;

    /**
     * @brief Perform HTTP request with retries
     */
    [[nodiscard]] Result<std::string, LLMError> do_request(
        const std::string& endpoint,
        const nlohmann::json& body) const;

    /**
     * @brief Handle rate limit response
     */
    void handle_rate_limit(int retry_after_seconds);

    /**
     * @brief Convert Anthropic format to standard
     */
    [[nodiscard]] nlohmann::json convert_to_anthropic_format(
        const CompletionRequest& request) const;

    /**
     * @brief Convert Anthropic response to standard
     */
    [[nodiscard]] CompletionResponse convert_from_anthropic_response(
        const nlohmann::json& response,
        std::chrono::milliseconds latency) const;
};

// ============================================================================
// Provider Factory
// ============================================================================

/**
 * @brief Factory for creating LLM providers
 */
class LLMProviderFactory {
public:
    /**
     * @brief Register a provider factory
     */
    static void register_provider(
        const std::string& name,
        std::function<LLMProviderPtr(const nlohmann::json& config)> factory);

    /**
     * @brief Create provider from configuration
     */
    static LLMProviderPtr create(const nlohmann::json& config);

    /**
     * @brief Create provider from name and basic params
     */
    static LLMProviderPtr create(
        const std::string& name,
        const std::string& base_url,
        const std::string& api_key);

    /**
     * @brief Get registered provider names
     */
    static std::vector<std::string> registered_providers();

private:
    static std::unordered_map<
        std::string, 
        std::function<LLMProviderPtr(const nlohmann::json&)>
    >& get_registry();
};

// ============================================================================
// Common Provider Presets
// ============================================================================

namespace providers {

/**
 * @brief Create OpenAI provider
 */
inline LLMProviderPtr openai(const std::string& api_key) {
    return GenericLLMProvider::create(
        "https://api.openai.com/v1",
        api_key
    );
}

/**
 * @brief Create Anthropic provider
 */
inline LLMProviderPtr anthropic(const std::string& api_key) {
    GenericProviderConfig config;
    config.base_url = "https://api.anthropic.com/v1";
    config.api_key = api_key;
    config.api_format = ApiFormat::kAnthropic;
    config.default_model = "claude-3-sonnet-20240229";
    return GenericLLMProvider::create(config);
}

/**
 * @brief Create local Ollama provider
 */
inline LLMProviderPtr ollama(
    const std::string& host = "localhost",
    int port = 11434) {
    return GenericLLMProvider::create(
        "http://" + host + ":" + std::to_string(port) + "/v1"
    );
}

/**
 * @brief Create Together.ai provider
 */
inline LLMProviderPtr together(const std::string& api_key) {
    return GenericLLMProvider::create(
        "https://api.together.xyz/v1",
        api_key
    );
}

/**
 * @brief Create Groq provider
 */
inline LLMProviderPtr groq(const std::string& api_key) {
    return GenericLLMProvider::create(
        "https://api.groq.com/openai/v1",
        api_key
    );
}

}  // namespace providers

}  // namespace coding_agent

#endif  // CODING_AGENT_LLM_GENERIC_PROVIDER_HPP
