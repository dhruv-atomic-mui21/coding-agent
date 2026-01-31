/**
 * @file web_tool.hpp
 * @brief HTTP/Web request tool for documentation lookup
 * 
 * Provides HTTP client capabilities for fetching documentation,
 * API references, and web resources.
 */

#ifndef CODING_AGENT_TOOLS_WEB_TOOL_HPP
#define CODING_AGENT_TOOLS_WEB_TOOL_HPP

#include <chrono>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "coding_agent/tools/tool.hpp"

namespace coding_agent {

/**
 * @brief HTTP method enum
 */
enum class HttpMethod {
    kGet,
    kPost,
    kPut,
    kDelete,
    kPatch,
    kHead
};

/**
 * @brief HTTP request configuration
 */
struct HttpRequest {
    std::string url;
    HttpMethod method = HttpMethod::kGet;
    std::unordered_map<std::string, std::string> headers;
    std::optional<std::string> body;
    std::chrono::seconds timeout{30};
    bool follow_redirects = true;
    int max_redirects = 5;

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief HTTP response data
 */
struct HttpResponse {
    int status_code;
    std::string status_message;
    std::unordered_map<std::string, std::string> headers;
    std::string body;
    std::string content_type;
    size_t content_length = 0;
    std::chrono::milliseconds response_time;
    std::string final_url;  // After redirects

    [[nodiscard]] bool is_success() const { 
        return status_code >= 200 && status_code < 300; 
    }

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Configuration for web tool
 */
struct WebToolConfig {
    std::chrono::seconds default_timeout{30};
    size_t max_response_size = 10 * 1024 * 1024;  // 10MB
    std::vector<std::string> allowed_domains;     // Empty = allow all
    std::vector<std::string> blocked_domains;
    std::string user_agent = "CodingAgent/1.0";
    bool verify_ssl = true;
    std::optional<std::string> proxy_url;
    int rate_limit_requests = 10;      // Requests per window
    int rate_limit_window_seconds = 60; // Window size
};

/**
 * @brief Tool for making HTTP requests
 * 
 * Used by agents to:
 * - Fetch documentation
 * - Look up API references
 * - Search for information
 * - Validate URLs
 * 
 * Example usage:
 * @code
 * {
 *     "operation": "get",
 *     "url": "https://docs.python.org/3/library/json.html"
 * }
 * 
 * {
 *     "operation": "post",
 *     "url": "https://api.example.com/search",
 *     "body": {"query": "json parsing"},
 *     "headers": {"Content-Type": "application/json"}
 * }
 * @endcode
 */
class WebTool : public Tool {
public:
    explicit WebTool(WebToolConfig config = {});
    ~WebTool() override = default;

    // ========================================================================
    // Tool Interface
    // ========================================================================

    [[nodiscard]] std::string name() const override { return "web"; }

    [[nodiscard]] std::string description() const override {
        return "Make HTTP requests to fetch documentation and web resources";
    }

    [[nodiscard]] std::string category() const override { return "network"; }

    [[nodiscard]] nlohmann::json input_schema() const override {
        return {
            {"type", "object"},
            {"properties", {
                {"operation", {
                    {"type", "string"},
                    {"enum", {"get", "post", "put", "delete", "head"}},
                    {"description", "HTTP method"}
                }},
                {"url", {
                    {"type", "string"},
                    {"format", "uri"},
                    {"description", "URL to request"}
                }},
                {"headers", {
                    {"type", "object"},
                    {"description", "HTTP headers"},
                    {"additionalProperties", {{"type", "string"}}}
                }},
                {"body", {
                    {"description", "Request body (string or object)"}
                }},
                {"timeout_seconds", {
                    {"type", "integer"},
                    {"description", "Request timeout in seconds"}
                }},
                {"extract_text", {
                    {"type", "boolean"},
                    {"description", "Extract plain text from HTML"},
                    {"default", false}
                }}
            }},
            {"required", {"url"}}
        };
    }

    [[nodiscard]] nlohmann::json output_schema() const override {
        return {
            {"type", "object"},
            {"properties", {
                {"status_code", {{"type", "integer"}}},
                {"body", {{"type", "string"}}},
                {"headers", {
                    {"type", "object"},
                    {"additionalProperties", {{"type", "string"}}}
                }},
                {"success", {{"type", "boolean"}}}
            }}
        };
    }

    [[nodiscard]] ToolResult execute(
        const nlohmann::json& input,
        const ExecutionContext& ctx) override;

    [[nodiscard]] bool requires_network() const override { return true; }

    // ========================================================================
    // Direct API
    // ========================================================================

    /**
     * @brief Perform GET request
     */
    [[nodiscard]] Result<HttpResponse, ToolError> get(
        const std::string& url,
        const std::unordered_map<std::string, std::string>& headers = {});

    /**
     * @brief Perform POST request
     */
    [[nodiscard]] Result<HttpResponse, ToolError> post(
        const std::string& url,
        const std::string& body,
        const std::unordered_map<std::string, std::string>& headers = {});

    /**
     * @brief Perform generic HTTP request
     */
    [[nodiscard]] Result<HttpResponse, ToolError> request(
        const HttpRequest& req);

    /**
     * @brief Fetch and extract text content from URL
     */
    [[nodiscard]] Result<std::string, ToolError> fetch_text(
        const std::string& url);

    /**
     * @brief Fetch JSON from URL
     */
    [[nodiscard]] Result<nlohmann::json, ToolError> fetch_json(
        const std::string& url);

    // ========================================================================
    // Utility
    // ========================================================================

    /**
     * @brief Check if URL is allowed by policy
     */
    [[nodiscard]] bool is_url_allowed(const std::string& url) const;

    /**
     * @brief Extract plain text from HTML content
     */
    [[nodiscard]] static std::string extract_text_from_html(
        const std::string& html);

    /**
     * @brief Extract domain from URL
     */
    [[nodiscard]] static std::string extract_domain(const std::string& url);

    // ========================================================================
    // Configuration
    // ========================================================================

    void set_config(const WebToolConfig& config) { config_ = config; }
    [[nodiscard]] const WebToolConfig& config() const { return config_; }

private:
    WebToolConfig config_;

    /**
     * @brief Check and update rate limit
     */
    [[nodiscard]] bool check_rate_limit(const std::string& domain);

    /**
     * @brief Perform the actual HTTP request
     */
    [[nodiscard]] Result<HttpResponse, ToolError> perform_request(
        const HttpRequest& req);

    // Rate limiting state
    std::unordered_map<std::string, std::vector<std::chrono::steady_clock::time_point>> 
        request_history_;
};

}  // namespace coding_agent

#endif  // CODING_AGENT_TOOLS_WEB_TOOL_HPP
