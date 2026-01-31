/**
 * @file research_agent.hpp
 * @brief Research Agent for documentation and API lookup
 * 
 * Specialized agent for searching and retrieving documentation,
 * API references, and technical information.
 */

#ifndef CODING_AGENT_AGENTS_RESEARCH_AGENT_HPP
#define CODING_AGENT_AGENTS_RESEARCH_AGENT_HPP

#include <chrono>
#include <string>
#include <unordered_map>
#include <vector>

#include "coding_agent/agents/agent.hpp"

namespace coding_agent {

/**
 * @brief Source type for research results
 */
enum class SourceType {
    kOfficialDocs,   // Official documentation
    kApiReference,   // API reference
    kTutorial,       // Tutorial/guide
    kStackoverflow,  // Stack Overflow
    kGithub,         // GitHub (code examples, issues)
    kBlogPost,       // Technical blog
    kBook,           // Technical book
    kOther           // Other sources
};

/**
 * @brief Single research result
 */
struct ResearchResult {
    std::string title;
    std::string url;
    std::string snippet;
    std::string full_content;
    SourceType source_type;
    double relevance_score = 0.0;
    std::string language;
    std::optional<std::string> version;

    [[nodiscard]] nlohmann::json to_json() const;
    static ResearchResult from_json(const nlohmann::json& j);
};

/**
 * @brief Research summary with sources
 */
struct ResearchSummary {
    std::string query;
    std::string summary;
    std::vector<ResearchResult> sources;
    std::vector<std::string> key_findings;
    std::vector<CodeSnippet> code_examples;
    std::chrono::system_clock::time_point researched_at;

    [[nodiscard]] nlohmann::json to_json() const;
    static ResearchSummary from_json(const nlohmann::json& j);
};

/**
 * @brief Configuration for research agent
 */
struct ResearchAgentConfig {
    std::string default_model = "gpt-4";
    double temperature = 0.3;
    int max_search_results = 10;
    int max_content_length = 50000;  // Characters per source
    bool cache_results = true;
    std::chrono::minutes cache_ttl{60};
    std::vector<std::string> preferred_sources;
    std::vector<std::string> blocked_domains;
};

/**
 * @brief Research Agent
 * 
 * Specialized agent for retrieving and synthesizing technical information:
 * - Official documentation lookup
 * - API reference search
 * - Code example finding
 * - Technical Q&A
 * 
 * Key characteristics:
 * - Grounds responses in verified documentation
 * - Caches research results for efficiency
 * - Provides citations for all information
 * - Avoids hallucination through source verification
 * 
 * Supported actions:
 * - "search": Search for documentation/information
 * - "lookup_api": Look up specific API/function
 * - "find_examples": Find code examples
 * - "summarize_docs": Summarize documentation
 * - "compare": Compare alternatives
 * 
 * Example usage:
 * @code
 * Request req;
 * req.action = "lookup_api";
 * req.parameters = {
 *     {"library", "pandas"},
 *     {"function", "DataFrame.groupby"},
 *     {"language", "python"}
 * };
 * 
 * auto result = research->execute(req);
 * @endcode
 */
class ResearchAgent : public Agent {
public:
    explicit ResearchAgent(ResearchAgentConfig config = {});
    ~ResearchAgent() override = default;

    // ========================================================================
    // Agent Interface
    // ========================================================================

    [[nodiscard]] AgentId id() const override { return "research"; }

    [[nodiscard]] AgentType type() const override { return AgentType::kResearch; }

    [[nodiscard]] std::string name() const override { return "Research Agent"; }

    [[nodiscard]] std::string description() const override {
        return "Searches and synthesizes documentation, APIs, and technical information";
    }

    [[nodiscard]] AgentCapabilities capabilities() const override {
        return AgentCapabilities{
            .can_use_tools = true,
            .can_call_llm = true,
            .can_spawn_subtasks = false,
            .can_access_filesystem = false,
            .can_access_network = true,
            .requires_confirmation = false,
            .allowed_tools = {"web"}
        };
    }

    void initialize(const Config& config) override;

    [[nodiscard]] Result<Response, Error> execute(
        const Request& request) override;

    [[nodiscard]] bool can_handle(const std::string& action) const override;

    [[nodiscard]] std::vector<std::string> supported_actions() const override {
        return {"search", "lookup_api", "find_examples", "summarize_docs", "compare"};
    }

    void save_state(Checkpoint& checkpoint) const override;
    void restore_state(const Checkpoint& checkpoint) override;
    void clear_state() override;

    // ========================================================================
    // Research Operations
    // ========================================================================

    /**
     * @brief Search for documentation/information
     */
    [[nodiscard]] Result<ResearchSummary, Error> search(
        const std::string& query,
        const std::string& language = "",
        int max_results = 5);

    /**
     * @brief Look up specific API or function
     */
    [[nodiscard]] Result<ResearchResult, Error> lookup_api(
        const std::string& library,
        const std::string& function,
        const std::string& language,
        const std::optional<std::string>& version = std::nullopt);

    /**
     * @brief Find code examples
     */
    [[nodiscard]] Result<std::vector<CodeSnippet>, Error> find_examples(
        const std::string& query,
        const std::string& language,
        int max_examples = 5);

    /**
     * @brief Summarize documentation
     */
    [[nodiscard]] Result<std::string, Error> summarize_docs(
        const std::string& url,
        const std::string& focus = "");

    /**
     * @brief Compare alternatives
     */
    [[nodiscard]] Result<std::string, Error> compare(
        const std::vector<std::string>& options,
        const std::string& criteria,
        const std::string& context = "");

    // ========================================================================
    // Cache Management
    // ========================================================================

    /**
     * @brief Get cached result
     */
    [[nodiscard]] std::optional<ResearchSummary> get_cached(
        const std::string& query) const;

    /**
     * @brief Clear cache
     */
    void clear_cache();

    /**
     * @brief Get cache statistics
     */
    [[nodiscard]] nlohmann::json cache_stats() const;

    // ========================================================================
    // Source Management
    // ========================================================================

    /**
     * @brief Add preferred documentation source
     */
    void add_source(const std::string& url_pattern, SourceType type);

    /**
     * @brief Block a domain
     */
    void block_domain(const std::string& domain);

    // ========================================================================
    // Configuration
    // ========================================================================

    void set_config(const ResearchAgentConfig& config) { config_ = config; }
    [[nodiscard]] const ResearchAgentConfig& config() const { return config_; }

private:
    ResearchAgentConfig config_;
    
    // Cache: query -> (result, timestamp)
    mutable std::unordered_map<
        std::string, 
        std::pair<ResearchSummary, std::chrono::steady_clock::time_point>
    > cache_;
    
    mutable int cache_hits_ = 0;
    mutable int cache_misses_ = 0;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Perform web search
     */
    [[nodiscard]] Result<std::vector<ResearchResult>, Error> perform_search(
        const std::string& query,
        int max_results);

    /**
     * @brief Fetch and parse content from URL
     */
    [[nodiscard]] Result<std::string, Error> fetch_content(
        const std::string& url);

    /**
     * @brief Extract relevant content from HTML
     */
    [[nodiscard]] std::string extract_relevant_content(
        const std::string& html,
        const std::string& query);

    /**
     * @brief Synthesize results into summary
     */
    [[nodiscard]] Result<ResearchSummary, Error> synthesize_results(
        const std::string& query,
        const std::vector<ResearchResult>& results);

    /**
     * @brief Classify source type from URL
     */
    [[nodiscard]] SourceType classify_source(const std::string& url) const;

    /**
     * @brief Build cache key
     */
    [[nodiscard]] std::string build_cache_key(
        const std::string& query,
        const std::string& language) const;

    /**
     * @brief Check if cache entry is valid
     */
    [[nodiscard]] bool is_cache_valid(
        const std::chrono::steady_clock::time_point& timestamp) const;

    /**
     * @brief Action handlers
     */
    [[nodiscard]] Result<Response, Error> handle_search(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_lookup_api(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_find_examples(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_summarize_docs(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_compare(const Request& req);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_AGENTS_RESEARCH_AGENT_HPP
