/**
 * @file research_agent.cpp
 * @brief Research Agent implementation
 */

#include "coding_agent/agents/research_agent.hpp"
#include "coding_agent/core/logger.hpp"

#include <sstream>
#include <regex>

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// ResearchResult
// ============================================================================

nlohmann::json ResearchResult::to_json() const {
    return {
        {"title", title},
        {"url", url},
        {"snippet", snippet},
        {"source_type", static_cast<int>(source_type)},
        {"relevance_score", relevance_score},
        {"language", language}
    };
}

ResearchResult ResearchResult::from_json(const nlohmann::json& j) {
    ResearchResult result;
    result.title = j.value("title", "");
    result.url = j.value("url", "");
    result.snippet = j.value("snippet", "");
    result.source_type = static_cast<SourceType>(j.value("source_type", 0));
    result.relevance_score = j.value("relevance_score", 0.0);
    result.language = j.value("language", "");
    return result;
}

// ============================================================================
// ResearchSummary
// ============================================================================

nlohmann::json ResearchSummary::to_json() const {
    nlohmann::json j;
    j["query"] = query;
    j["summary"] = summary;
    
    j["sources"] = nlohmann::json::array();
    for (const auto& src : sources) {
        j["sources"].push_back(src.to_json());
    }
    
    j["key_findings"] = key_findings;
    
    j["code_examples"] = nlohmann::json::array();
    for (const auto& ex : code_examples) {
        j["code_examples"].push_back(ex.to_json());
    }
    
    return j;
}

ResearchSummary ResearchSummary::from_json(const nlohmann::json& j) {
    ResearchSummary summary;
    summary.query = j.value("query", "");
    summary.summary = j.value("summary", "");
    
    if (j.contains("sources")) {
        for (const auto& s : j["sources"]) {
            summary.sources.push_back(ResearchResult::from_json(s));
        }
    }
    
    if (j.contains("key_findings")) {
        for (const auto& f : j["key_findings"]) {
            summary.key_findings.push_back(f.get<std::string>());
        }
    }
    
    if (j.contains("code_examples")) {
        for (const auto& ex : j["code_examples"]) {
            summary.code_examples.push_back(CodeSnippet::from_json(ex));
        }
    }
    
    return summary;
}

// ============================================================================
// ResearchAgent Implementation
// ============================================================================

ResearchAgent::ResearchAgent(ResearchAgentConfig config)
    : config_(std::move(config)) {}

void ResearchAgent::initialize(const Config& config) {
    LOG_INFO("Initializing Research Agent");
    mark_initialized();
}

Result<Response, Error> ResearchAgent::execute(const Request& request) {
    if (!is_initialized()) {
        return Result<Response, Error>::err(Error{
            ErrorType::kInvalidState,
            "Agent not initialized"
        });
    }
    
    stats_.requests_handled++;
    
    if (request.action == "search") {
        return handle_search(request);
    } else if (request.action == "lookup_api") {
        return handle_lookup_api(request);
    } else if (request.action == "find_examples") {
        return handle_find_examples(request);
    } else if (request.action == "summarize_docs") {
        return handle_summarize_docs(request);
    } else if (request.action == "compare") {
        return handle_compare(request);
    }
    
    return Result<Response, Error>::err(Error{
        ErrorType::kInvalidRequest,
        "Unknown action: " + request.action
    });
}

bool ResearchAgent::can_handle(const std::string& action) const {
    static const std::unordered_set<std::string> actions = {
        "search", "lookup_api", "find_examples", "summarize_docs", "compare"
    };
    return actions.count(action) > 0;
}

void ResearchAgent::save_state(Checkpoint& checkpoint) const {
    checkpoint.set("cache_hits", cache_hits_);
    checkpoint.set("cache_misses", cache_misses_);
}

void ResearchAgent::restore_state(const Checkpoint& checkpoint) {
    if (auto hits = checkpoint.get("cache_hits")) {
        cache_hits_ = hits->get<int>();
    }
    if (auto misses = checkpoint.get("cache_misses")) {
        cache_misses_ = misses->get<int>();
    }
}

void ResearchAgent::clear_state() {
    clear_cache();
}

// ============================================================================
// Research Operations
// ============================================================================

Result<ResearchSummary, Error> ResearchAgent::search(
    const std::string& query,
    const std::string& language,
    int max_results) 
{
    LOG_INFO("Researching: {}", query);
    report_progress("Searching documentation", 0.0);
    
    // Check cache
    std::string cache_key = build_cache_key(query, language);
    if (auto cached = get_cached(query)) {
        cache_hits_++;
        return Result<ResearchSummary, Error>::ok(*cached);
    }
    cache_misses_++;
    
    // Use LLM to synthesize research results
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = config_.temperature;
    request.max_tokens = 4096;
    
    std::string system_prompt = R"(You are a research assistant specializing in programming and software development.
Your task is to provide accurate, well-sourced information about programming topics.

For each query:
1. Provide a clear, concise summary
2. List key findings as bullet points
3. Include relevant code examples when appropriate
4. Cite sources (official documentation when possible)

Format your response as JSON:
{
  "summary": "Overview of the topic",
  "key_findings": ["Finding 1", "Finding 2"],
  "code_examples": [
    {"language": "python", "code": "example code", "description": "what it does"}
  ],
  "sources": [
    {"title": "Source name", "url": "https://...", "type": "official_docs"}
  ]
})";

    std::string user_prompt = "Research query: " + query;
    if (!language.empty()) {
        user_prompt += "\nProgramming language context: " + language;
    }
    
    request.messages = {
        ChatMessage{MessageRole::kSystem, system_prompt},
        ChatMessage{MessageRole::kUser, user_prompt}
    };
    
    report_progress("Querying knowledge base", 0.5);
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<ResearchSummary, Error>::err(Error{
            ErrorType::kExternalService,
            "LLM call failed: " + result.error().message
        });
    }
    
    report_progress("Synthesizing results", 0.8);
    
    // Parse response
    ResearchSummary summary;
    summary.query = query;
    summary.researched_at = std::chrono::system_clock::now();
    
    try {
        std::string content = result.unwrap().content;
        
        // Extract JSON from response
        auto json_start = content.find('{');
        auto json_end = content.rfind('}');
        if (json_start != std::string::npos && json_end != std::string::npos) {
            std::string json_str = content.substr(json_start, json_end - json_start + 1);
            auto j = nlohmann::json::parse(json_str);
            
            summary.summary = j.value("summary", content);
            
            if (j.contains("key_findings")) {
                for (const auto& f : j["key_findings"]) {
                    summary.key_findings.push_back(f.get<std::string>());
                }
            }
            
            if (j.contains("code_examples")) {
                for (const auto& ex : j["code_examples"]) {
                    CodeSnippet snippet;
                    snippet.language = ex.value("language", "");
                    snippet.code = ex.value("code", "");
                    snippet.description = ex.value("description", "");
                    summary.code_examples.push_back(snippet);
                }
            }
            
            if (j.contains("sources")) {
                for (const auto& s : j["sources"]) {
                    ResearchResult src;
                    src.title = s.value("title", "");
                    src.url = s.value("url", "");
                    src.source_type = SourceType::kOfficialDocs;
                    summary.sources.push_back(src);
                }
            }
        } else {
            summary.summary = content;
        }
    } catch (const std::exception& e) {
        summary.summary = result.unwrap().content;
    }
    
    // Cache result
    if (config_.cache_results) {
        cache_[cache_key] = {summary, std::chrono::steady_clock::now()};
    }
    
    report_progress("Complete", 1.0);
    return Result<ResearchSummary, Error>::ok(std::move(summary));
}

Result<ResearchResult, Error> ResearchAgent::lookup_api(
    const std::string& library,
    const std::string& function,
    const std::string& language,
    const std::optional<std::string>& version) 
{
    std::string query = library + "." + function;
    if (version) {
        query += " (version " + *version + ")";
    }
    query += " " + language + " API reference";
    
    auto result = search(query, language, 1);
    if (result.is_err()) {
        return Result<ResearchResult, Error>::err(result.error());
    }
    
    auto summary = result.unwrap();
    
    ResearchResult api_result;
    api_result.title = library + "." + function;
    api_result.snippet = summary.summary;
    api_result.source_type = SourceType::kApiReference;
    api_result.language = language;
    
    if (!summary.sources.empty()) {
        api_result.url = summary.sources[0].url;
    }
    
    return Result<ResearchResult, Error>::ok(std::move(api_result));
}

Result<std::vector<CodeSnippet>, Error> ResearchAgent::find_examples(
    const std::string& query,
    const std::string& language,
    int max_examples) 
{
    std::string search_query = query + " example code " + language;
    
    auto result = search(search_query, language, max_examples);
    if (result.is_err()) {
        return Result<std::vector<CodeSnippet>, Error>::err(result.error());
    }
    
    return Result<std::vector<CodeSnippet>, Error>::ok(
        result.unwrap().code_examples);
}

Result<std::string, Error> ResearchAgent::summarize_docs(
    const std::string& url,
    const std::string& focus) 
{
    // Would fetch URL content and summarize
    // For now, use LLM to describe what such docs would contain
    
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = 0.3;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "Summarize the key information from the given documentation URL."},
        ChatMessage{MessageRole::kUser,
            "URL: " + url + (focus.empty() ? "" : "\nFocus on: " + focus)}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kExternalService,
            result.error().message
        });
    }
    
    return Result<std::string, Error>::ok(result.unwrap().content);
}

Result<std::string, Error> ResearchAgent::compare(
    const std::vector<std::string>& options,
    const std::string& criteria,
    const std::string& context) 
{
    std::ostringstream ss;
    ss << "Compare the following options:\n";
    for (size_t i = 0; i < options.size(); ++i) {
        ss << (i + 1) << ". " << options[i] << "\n";
    }
    ss << "\nCriteria: " << criteria;
    if (!context.empty()) {
        ss << "\nContext: " << context;
    }
    
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = 0.3;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "Provide a balanced comparison of the given options based on the criteria."},
        ChatMessage{MessageRole::kUser, ss.str()}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kExternalService,
            result.error().message
        });
    }
    
    return Result<std::string, Error>::ok(result.unwrap().content);
}

// ============================================================================
// Cache Management
// ============================================================================

std::optional<ResearchSummary> ResearchAgent::get_cached(
    const std::string& query) const 
{
    auto it = cache_.find(query);
    if (it != cache_.end() && is_cache_valid(it->second.second)) {
        return it->second.first;
    }
    return std::nullopt;
}

void ResearchAgent::clear_cache() {
    cache_.clear();
    cache_hits_ = 0;
    cache_misses_ = 0;
}

nlohmann::json ResearchAgent::cache_stats() const {
    return {
        {"size", cache_.size()},
        {"hits", cache_hits_},
        {"misses", cache_misses_},
        {"hit_rate", cache_hits_ + cache_misses_ > 0 
            ? static_cast<double>(cache_hits_) / (cache_hits_ + cache_misses_) 
            : 0.0}
    };
}

// ============================================================================
// Source Management
// ============================================================================

void ResearchAgent::add_source(const std::string& url_pattern, SourceType type) {
    config_.preferred_sources.push_back(url_pattern);
}

void ResearchAgent::block_domain(const std::string& domain) {
    config_.blocked_domains.push_back(domain);
}

// ============================================================================
// Internal Methods
// ============================================================================

Result<std::vector<ResearchResult>, Error> ResearchAgent::perform_search(
    const std::string& query,
    int max_results) 
{
    // Would use web tool to perform actual search
    // For now, return empty
    return Result<std::vector<ResearchResult>, Error>::ok({});
}

Result<std::string, Error> ResearchAgent::fetch_content(const std::string& url) {
    // Would use web tool to fetch content
    return Result<std::string, Error>::ok("");
}

std::string ResearchAgent::extract_relevant_content(
    const std::string& html,
    const std::string& query) 
{
    // Simple extraction - would use proper HTML parsing
    return html;
}

Result<ResearchSummary, Error> ResearchAgent::synthesize_results(
    const std::string& query,
    const std::vector<ResearchResult>& results) 
{
    ResearchSummary summary;
    summary.query = query;
    summary.sources = results;
    return Result<ResearchSummary, Error>::ok(std::move(summary));
}

SourceType ResearchAgent::classify_source(const std::string& url) const {
    if (url.find("docs.") != std::string::npos || 
        url.find("documentation") != std::string::npos) {
        return SourceType::kOfficialDocs;
    }
    if (url.find("stackoverflow") != std::string::npos) {
        return SourceType::kStackoverflow;
    }
    if (url.find("github") != std::string::npos) {
        return SourceType::kGithub;
    }
    return SourceType::kOther;
}

std::string ResearchAgent::build_cache_key(
    const std::string& query,
    const std::string& language) const 
{
    return query + "|" + language;
}

bool ResearchAgent::is_cache_valid(
    const std::chrono::steady_clock::time_point& timestamp) const 
{
    auto elapsed = std::chrono::steady_clock::now() - timestamp;
    return elapsed < config_.cache_ttl;
}

// ============================================================================
// Action Handlers
// ============================================================================

Result<Response, Error> ResearchAgent::handle_search(const Request& req) {
    std::string query = req.parameters.value("query", "");
    std::string language = req.parameters.value("language", "");
    int max_results = req.parameters.value("max_results", 5);
    
    auto result = search(query, language, max_results);
    if (result.is_ok()) {
        auto summary = result.unwrap();
        auto response = Response::ok(req.id, summary.to_json());
        response.data()["summary"] = summary.summary;
        return Result<Response, Error>::ok(std::move(response));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> ResearchAgent::handle_lookup_api(const Request& req) {
    std::string library = req.parameters.value("library", "");
    std::string function = req.parameters.value("function", "");
    std::string language = req.parameters.value("language", "");
    
    std::optional<std::string> version;
    if (req.parameters.contains("version")) {
        version = req.parameters["version"].get<std::string>();
    }
    
    auto result = lookup_api(library, function, language, version);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, result.unwrap().to_json()));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> ResearchAgent::handle_find_examples(const Request& req) {
    std::string query = req.parameters.value("query", "");
    std::string language = req.parameters.value("language", "");
    int max_examples = req.parameters.value("max_examples", 5);
    
    auto result = find_examples(query, language, max_examples);
    if (result.is_ok()) {
        nlohmann::json examples = nlohmann::json::array();
        for (const auto& ex : result.unwrap()) {
            examples.push_back(ex.to_json());
        }
        return Result<Response, Error>::ok(
            Response::ok(req.id, {{"examples", examples}}));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> ResearchAgent::handle_summarize_docs(const Request& req) {
    std::string url = req.parameters.value("url", "");
    std::string focus = req.parameters.value("focus", "");
    
    auto result = summarize_docs(url, focus);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, {{"summary", result.unwrap()}}));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> ResearchAgent::handle_compare(const Request& req) {
    std::vector<std::string> options;
    if (req.parameters.contains("options")) {
        for (const auto& opt : req.parameters["options"]) {
            options.push_back(opt.get<std::string>());
        }
    }
    std::string criteria = req.parameters.value("criteria", "");
    std::string context = req.parameters.value("context", "");
    
    auto result = compare(options, criteria, context);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, {{"comparison", result.unwrap()}}));
    }
    return Result<Response, Error>::err(result.error());
}

}  // namespace coding_agent
