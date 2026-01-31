/**
 * @file generic_provider.cpp  
 * @brief Generic LLM provider implementation
 */

#include "coding_agent/llm/generic_provider.hpp"

#include <curl/curl.h>
#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// HTTP Client (Internal)
// ============================================================================

namespace {

struct HttpResponse {
    std::string body;
    int status_code = 0;
};

size_t write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* response = static_cast<HttpResponse*>(userdata);
    response->body.append(ptr, size * nmemb);
    return size * nmemb;
}

class CurlHandle {
public:
    CurlHandle() : handle_(curl_easy_init()) {}
    ~CurlHandle() { if (handle_) curl_easy_cleanup(handle_); }
    
    CurlHandle(const CurlHandle&) = delete;
    CurlHandle& operator=(const CurlHandle&) = delete;
    
    CURL* get() { return handle_; }
    
private:
    CURL* handle_;
};

Result<HttpResponse, std::string> http_post(
    const std::string& url,
    const std::string& body,
    const std::vector<std::string>& headers,
    std::chrono::seconds timeout) 
{
    CurlHandle curl;
    if (!curl.get()) {
        return Result<HttpResponse, std::string>::err("Failed to initialize CURL");
    }

    HttpResponse response;
    
    curl_easy_setopt(curl.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl.get(), CURLOPT_POSTFIELDSIZE, body.size());
    curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, &response);
    curl_easy_setopt(curl.get(), CURLOPT_TIMEOUT, static_cast<long>(timeout.count()));

    struct curl_slist* header_list = nullptr;
    for (const auto& h : headers) {
        header_list = curl_slist_append(header_list, h.c_str());
    }
    curl_easy_setopt(curl.get(), CURLOPT_HTTPHEADER, header_list);

    CURLcode res = curl_easy_perform(curl.get());
    curl_slist_free_all(header_list);

    if (res != CURLE_OK) {
        return Result<HttpResponse, std::string>::err(
            std::string("CURL error: ") + curl_easy_strerror(res));
    }

    curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &response.status_code);
    return Result<HttpResponse, std::string>::ok(std::move(response));
}

}  // namespace

// ============================================================================
// GenericLLMProvider Implementation
// ============================================================================

class GenericLLMProvider::Impl {
public:
    std::string base_url;
    std::string api_key;
    std::string default_model;
    std::chrono::seconds timeout{60};
    int max_retries = 3;
    bool initialized = false;

    std::string build_auth_header() const {
        if (api_key.empty()) return "";
        return "Authorization: Bearer " + api_key;
    }

    Result<nlohmann::json, LLMError> make_request(
        const std::string& endpoint,
        const nlohmann::json& payload) 
    {
        std::string url = base_url;
        if (!url.empty() && url.back() == '/') {
            url.pop_back();
        }
        url += endpoint;

        std::vector<std::string> headers = {
            "Content-Type: application/json"
        };
        
        auto auth = build_auth_header();
        if (!auth.empty()) {
            headers.push_back(auth);
        }

        std::string body = payload.dump();
        
        for (int attempt = 0; attempt <= max_retries; ++attempt) {
            auto result = http_post(url, body, headers, timeout);
            
            if (result.is_err()) {
                if (attempt == max_retries) {
                    return Result<nlohmann::json, LLMError>::err(LLMError{
                        LLMErrorType::kNetworkError,
                        result.error()
                    });
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(100 * (attempt + 1)));
                continue;
            }

            auto response = result.unwrap();
            
            if (response.status_code >= 500) {
                if (attempt == max_retries) {
                    return Result<nlohmann::json, LLMError>::err(LLMError{
                        LLMErrorType::kProviderError,
                        "Server error: " + std::to_string(response.status_code)
                    });
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500 * (attempt + 1)));
                continue;
            }

            if (response.status_code == 429) {
                return Result<nlohmann::json, LLMError>::err(LLMError{
                    LLMErrorType::kRateLimitExceeded,
                    "Rate limit exceeded"
                });
            }

            if (response.status_code == 401 || response.status_code == 403) {
                return Result<nlohmann::json, LLMError>::err(LLMError{
                    LLMErrorType::kAuthenticationError,
                    "Authentication failed"
                });
            }

            if (response.status_code >= 400) {
                return Result<nlohmann::json, LLMError>::err(LLMError{
                    LLMErrorType::kInvalidRequest,
                    "Bad request: " + response.body
                });
            }

            try {
                return Result<nlohmann::json, LLMError>::ok(
                    nlohmann::json::parse(response.body));
            } catch (const nlohmann::json::exception& e) {
                return Result<nlohmann::json, LLMError>::err(LLMError{
                    LLMErrorType::kParseError,
                    "Failed to parse response: " + std::string(e.what())
                });
            }
        }

        return Result<nlohmann::json, LLMError>::err(LLMError{
            LLMErrorType::kNetworkError,
            "Max retries exceeded"
        });
    }
};

GenericLLMProvider::GenericLLMProvider() : impl_(std::make_unique<Impl>()) {}
GenericLLMProvider::~GenericLLMProvider() = default;

std::shared_ptr<GenericLLMProvider> GenericLLMProvider::create(
    const std::string& base_url,
    const std::string& api_key) 
{
    auto provider = std::make_shared<GenericLLMProvider>();
    provider->impl_->base_url = base_url;
    provider->impl_->api_key = api_key;
    provider->impl_->initialized = true;
    return provider;
}

std::shared_ptr<GenericLLMProvider> GenericLLMProvider::from_config(
    const LLMProviderConfig& config) 
{
    auto provider = create(config.base_url, config.api_key);
    provider->impl_->default_model = config.default_model;
    provider->impl_->timeout = config.timeout;
    provider->impl_->max_retries = config.max_retries;
    return provider;
}

std::string GenericLLMProvider::name() const { return "generic"; }

std::string GenericLLMProvider::provider_type() const {
    // Try to detect provider type from URL
    const auto& url = impl_->base_url;
    if (url.find("openai") != std::string::npos) return "openai";
    if (url.find("anthropic") != std::string::npos) return "anthropic";
    if (url.find("localhost") != std::string::npos || 
        url.find("127.0.0.1") != std::string::npos) return "local";
    return "generic";
}

std::vector<std::string> GenericLLMProvider::available_models() const {
    // Would need to call /models endpoint for this
    return {impl_->default_model};
}

bool GenericLLMProvider::supports_tool_calling() const {
    return true;  // Assume OpenAI-compatible API
}

bool GenericLLMProvider::supports_streaming() const {
    return true;
}

bool GenericLLMProvider::validate_connection() const {
    if (!impl_->initialized) return false;
    
    // Try to list models
    auto result = const_cast<GenericLLMProvider*>(this)->impl_->make_request(
        "/models", nlohmann::json::object());
    return result.is_ok();
}

std::future<Result<CompletionResponse, LLMError>> GenericLLMProvider::complete(
    const CompletionRequest& request) 
{
    return std::async(std::launch::async, [this, request]() {
        return complete_sync(request);
    });
}

Result<CompletionResponse, LLMError> GenericLLMProvider::complete_sync(
    const CompletionRequest& request) 
{
    // Build OpenAI-compatible request
    nlohmann::json payload;
    payload["model"] = request.model.empty() ? impl_->default_model : request.model;
    payload["temperature"] = request.temperature;
    if (request.max_tokens > 0) {
        payload["max_tokens"] = request.max_tokens;
    }

    // Convert messages
    payload["messages"] = nlohmann::json::array();
    for (const auto& msg : request.messages) {
        nlohmann::json m;
        m["role"] = to_string(msg.role);
        m["content"] = msg.content;
        payload["messages"].push_back(m);
    }

    // Add tools if present
    if (!request.tools.empty()) {
        payload["tools"] = nlohmann::json::array();
        for (const auto& tool : request.tools) {
            payload["tools"].push_back({
                {"type", "function"},
                {"function", {
                    {"name", tool.name},
                    {"description", tool.description},
                    {"parameters", tool.parameters}
                }}
            });
        }
    }

    auto result = impl_->make_request("/chat/completions", payload);
    if (result.is_err()) {
        return Result<CompletionResponse, LLMError>::err(result.error());
    }

    try {
        auto json = result.unwrap();
        CompletionResponse response;
        response.id = json.value("id", "");
        response.model = json.value("model", request.model);

        if (json.contains("choices") && !json["choices"].empty()) {
            const auto& choice = json["choices"][0];
            const auto& message = choice["message"];
            
            response.content = message.value("content", "");
            response.finish_reason = choice.value("finish_reason", "stop");

            // Parse tool calls
            if (message.contains("tool_calls")) {
                for (const auto& tc : message["tool_calls"]) {
                    ToolCall tool_call;
                    tool_call.id = tc.value("id", "");
                    tool_call.name = tc["function"].value("name", "");
                    tool_call.arguments = tc["function"].value("arguments", "");
                    response.tool_calls.push_back(tool_call);
                }
            }
        }

        // Parse usage
        if (json.contains("usage")) {
            response.usage.prompt_tokens = json["usage"].value("prompt_tokens", 0);
            response.usage.completion_tokens = json["usage"].value("completion_tokens", 0);
            response.usage.total_tokens = json["usage"].value("total_tokens", 0);
        }

        return Result<CompletionResponse, LLMError>::ok(std::move(response));
    } catch (const std::exception& e) {
        return Result<CompletionResponse, LLMError>::err(LLMError{
            LLMErrorType::kParseError,
            std::string("Failed to parse response: ") + e.what()
        });
    }
}

void GenericLLMProvider::complete_streaming(
    const CompletionRequest& request,
    StreamCallback callback) 
{
    // Simplified: just do sync and call callback with full response
    auto result = complete_sync(request);
    if (result.is_ok()) {
        auto response = result.unwrap();
        StreamEvent event;
        event.done = true;
        event.content = response.content;
        callback(Result<StreamEvent, LLMError>::ok(std::move(event)));
    } else {
        callback(Result<StreamEvent, LLMError>::err(result.error()));
    }
}

void GenericLLMProvider::set_default_model(const std::string& model) {
    impl_->default_model = model;
}

void GenericLLMProvider::set_timeout(std::chrono::seconds timeout) {
    impl_->timeout = timeout;
}

void GenericLLMProvider::set_max_retries(int retries) {
    impl_->max_retries = retries;
}

}  // namespace coding_agent
