/**
 * @file web_tool.cpp
 * @brief HTTP client tool implementation
 */

#include "coding_agent/tools/web_tool.hpp"
#include <spdlog/spdlog.h>
#include <curl/curl.h>
#include <chrono>

namespace coding_agent {

// ============================================================================
// CURL Helpers
// ============================================================================

namespace {

size_t write_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* response = static_cast<std::string*>(userdata);
    response->append(ptr, size * nmemb);
    return size * nmemb;
}

size_t header_callback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* headers = static_cast<std::vector<std::pair<std::string, std::string>>*>(userdata);
    std::string header(ptr, size * nmemb);
    
    size_t colon = header.find(':');
    if (colon != std::string::npos) {
        std::string name = header.substr(0, colon);
        std::string value = header.substr(colon + 1);
        
        // Trim whitespace
        size_t start = value.find_first_not_of(" \t\r\n");
        size_t end = value.find_last_not_of(" \t\r\n");
        if (start != std::string::npos) {
            value = value.substr(start, end - start + 1);
        }
        
        headers->emplace_back(name, value);
    }
    
    return size * nmemb;
}

}  // namespace

// ============================================================================
// WebTool Implementation
// ============================================================================

nlohmann::json WebTool::input_schema() const {
    return {
        {"type", "object"},
        {"properties", {
            {"url", {
                {"type", "string"},
                {"description", "URL to request"}
            }},
            {"method", {
                {"type", "string"},
                {"enum", {"GET", "POST", "PUT", "DELETE", "PATCH", "HEAD"}},
                {"default", "GET"},
                {"description", "HTTP method"}
            }},
            {"headers", {
                {"type", "object"},
                {"description", "Request headers"}
            }},
            {"body", {
                {"type", "string"},
                {"description", "Request body (for POST, PUT, PATCH)"}
            }},
            {"timeout", {
                {"type", "integer"},
                {"description", "Timeout in seconds"},
                {"default", 30}
            }}
        }},
        {"required", {"url"}}
    };
}

ToolResult WebTool::execute(const nlohmann::json& input, const ExecutionContext& ctx) {
    ToolResult result;
    
    std::string url = input.value("url", "");
    std::string method = input.value("method", "GET");
    int timeout = input.value("timeout", 30);
    
    if (url.empty()) {
        result.success = false;
        result.error = "URL is required";
        return result;
    }
    
    spdlog::debug("HTTP {} {}", method, url);
    
    // Check rate limiting
    if (!check_rate_limit(url)) {
        result.success = false;
        result.error = "Rate limit exceeded";
        return result;
    }
    
    // Check domain allowlist
    std::string domain = extract_domain(url);
    if (!is_domain_allowed(domain)) {
        result.success = false;
        result.error = "Domain not allowed: " + domain;
        return result;
    }
    
    // Initialize CURL
    CURL* curl = curl_easy_init();
    if (!curl) {
        result.success = false;
        result.error = "Failed to initialize CURL";
        return result;
    }
    
    std::string response_body;
    std::vector<std::pair<std::string, std::string>> response_headers;
    
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response_body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, header_callback);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response_headers);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, static_cast<long>(timeout));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, 
                     "CodingAgent/1.0 (https://github.com/coding-agent)");
    
    // Set method
    if (method == "POST") {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
    } else if (method == "PUT") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PUT");
    } else if (method == "DELETE") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "DELETE");
    } else if (method == "PATCH") {
        curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, "PATCH");
    } else if (method == "HEAD") {
        curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    }
    
    // Set headers
    struct curl_slist* header_list = nullptr;
    if (input.contains("headers")) {
        for (auto& [key, value] : input["headers"].items()) {
            std::string header = key + ": " + value.get<std::string>();
            header_list = curl_slist_append(header_list, header.c_str());
        }
    }
    
    if (header_list) {
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);
    }
    
    // Set body
    std::string body;
    if (input.contains("body")) {
        body = input["body"].get<std::string>();
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, body.size());
    }
    
    // Perform request
    auto start = std::chrono::steady_clock::now();
    CURLcode res = curl_easy_perform(curl);
    auto elapsed = std::chrono::steady_clock::now() - start;
    
    if (header_list) {
        curl_slist_free_all(header_list);
    }
    
    if (res != CURLE_OK) {
        result.success = false;
        result.error = "HTTP request failed: " + std::string(curl_easy_strerror(res));
        curl_easy_cleanup(curl);
        return result;
    }
    
    // Get response info
    long status_code;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status_code);
    
    char* content_type = nullptr;
    curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &content_type);
    
    curl_easy_cleanup(curl);
    
    // Build response
    result.success = (status_code >= 200 && status_code < 400);
    result.output = {
        {"status_code", status_code},
        {"body", response_body},
        {"content_type", content_type ? std::string(content_type) : ""},
        {"duration_ms", std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()}
    };
    
    nlohmann::json headers_json = nlohmann::json::object();
    for (const auto& [name, value] : response_headers) {
        headers_json[name] = value;
    }
    result.output["headers"] = headers_json;
    
    if (!result.success) {
        result.error = "HTTP " + std::to_string(status_code);
    }
    
    // Update rate limiting
    update_rate_limit(url);
    
    return result;
}

// ============================================================================
// Rate Limiting
// ============================================================================

bool WebTool::check_rate_limit(const std::string& url) const {
    std::string domain = extract_domain(url);
    
    std::lock_guard<std::mutex> lock(rate_limit_mutex_);
    
    auto it = rate_limits_.find(domain);
    if (it == rate_limits_.end()) return true;
    
    auto now = std::chrono::steady_clock::now();
    const auto& record = it->second;
    
    // Simple rate limiting: max requests per minute
    auto elapsed = now - record.window_start;
    if (elapsed >= std::chrono::minutes(1)) {
        return true;  // Window has passed
    }
    
    return record.request_count < max_requests_per_minute_;
}

void WebTool::update_rate_limit(const std::string& url) {
    std::string domain = extract_domain(url);
    
    std::lock_guard<std::mutex> lock(rate_limit_mutex_);
    
    auto now = std::chrono::steady_clock::now();
    auto& record = rate_limits_[domain];
    
    auto elapsed = now - record.window_start;
    if (elapsed >= std::chrono::minutes(1)) {
        // Reset window
        record.window_start = now;
        record.request_count = 1;
    } else {
        record.request_count++;
    }
}

// ============================================================================
// Domain Filtering
// ============================================================================

bool WebTool::is_domain_allowed(const std::string& domain) const {
    // Check blocklist first
    for (const auto& blocked : blocked_domains_) {
        if (domain.find(blocked) != std::string::npos) {
            return false;
        }
    }
    
    // If allowlist is empty, allow all (not blocked)
    if (allowed_domains_.empty()) return true;
    
    // Check allowlist
    for (const auto& allowed : allowed_domains_) {
        if (domain.find(allowed) != std::string::npos) {
            return true;
        }
    }
    
    return false;
}

std::string WebTool::extract_domain(const std::string& url) const {
    // Simple domain extraction
    std::string domain = url;
    
    // Remove protocol
    size_t pos = domain.find("://");
    if (pos != std::string::npos) {
        domain = domain.substr(pos + 3);
    }
    
    // Remove path
    pos = domain.find('/');
    if (pos != std::string::npos) {
        domain = domain.substr(0, pos);
    }
    
    // Remove port
    pos = domain.find(':');
    if (pos != std::string::npos) {
        domain = domain.substr(0, pos);
    }
    
    return domain;
}

// ============================================================================
// Configuration
// ============================================================================

void WebTool::configure(const nlohmann::json& config) {
    if (config.contains("allowed_domains")) {
        allowed_domains_.clear();
        for (const auto& domain : config["allowed_domains"]) {
            allowed_domains_.push_back(domain.get<std::string>());
        }
    }
    
    if (config.contains("blocked_domains")) {
        blocked_domains_.clear();
        for (const auto& domain : config["blocked_domains"]) {
            blocked_domains_.push_back(domain.get<std::string>());
        }
    }
    
    if (config.contains("max_requests_per_minute")) {
        max_requests_per_minute_ = config["max_requests_per_minute"].get<int>();
    }
    
    if (config.contains("default_timeout")) {
        default_timeout_ = std::chrono::seconds(config["default_timeout"].get<int>());
    }
}

void WebTool::add_allowed_domain(const std::string& domain) {
    allowed_domains_.push_back(domain);
}

void WebTool::add_blocked_domain(const std::string& domain) {
    blocked_domains_.push_back(domain);
}

void WebTool::clear_rate_limits() {
    std::lock_guard<std::mutex> lock(rate_limit_mutex_);
    rate_limits_.clear();
}

}  // namespace coding_agent
