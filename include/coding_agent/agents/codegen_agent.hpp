/**
 * @file codegen_agent.hpp
 * @brief Code Generation Agent
 * 
 * Specialized agent for generating, modifying, and refactoring code.
 * Produces diff-aware outputs and integrates with tooling.
 */

#ifndef CODING_AGENT_AGENTS_CODEGEN_AGENT_HPP
#define CODING_AGENT_AGENTS_CODEGEN_AGENT_HPP

#include <filesystem>
#include <string>
#include <vector>

#include "coding_agent/agents/agent.hpp"

namespace coding_agent {

/**
 * @brief Code change operation type
 */
enum class ChangeType {
    kCreate,   // New file
    kModify,   // Modify existing file
    kDelete,   // Delete file
    kRename,   // Rename file
    kPatch     // Apply patch/diff
};

/**
 * @brief Single code change
 */
struct CodeChange {
    ChangeType type;
    std::string path;
    std::optional<std::string> original_path;  // For renames
    std::optional<std::string> content;        // Full content or patch
    std::optional<std::string> original_content;
    std::string description;
    int start_line = 0;
    int end_line = 0;

    [[nodiscard]] nlohmann::json to_json() const;
    static CodeChange from_json(const nlohmann::json& j);
};

/**
 * @brief Set of related code changes
 */
struct ChangeSet {
    std::string id;
    std::string description;
    std::vector<CodeChange> changes;
    std::chrono::system_clock::time_point created_at;

    [[nodiscard]] nlohmann::json to_json() const;
    static ChangeSet from_json(const nlohmann::json& j);

    /**
     * @brief Get unified diff for all changes
     */
    [[nodiscard]] std::string to_diff() const;
};

/**
 * @brief Configuration for code generation agent
 */
struct CodeGenAgentConfig {
    std::string default_model = "gpt-4";
    double temperature = 0.2;  // Lower for more deterministic code
    int max_tokens = 8192;
    bool require_documentation_lookup = true;
    bool generate_tests = true;
    bool validate_syntax = true;
    std::vector<std::string> supported_languages;
};

/**
 * @brief Code Generation Agent
 * 
 * Specialized agent for code-related tasks:
 * - Generating new code files
 * - Modifying existing code (diff-aware)
 * - Refactoring code
 * - Adding features
 * - Fixing bugs (delegated from QA agent)
 * 
 * Key characteristics:
 * - Produces structured diffs/patches, not free-form text
 * - Looks up documentation before generating unfamiliar code
 * - Validates syntax of generated code
 * - Tracks changes for rollback
 * 
 * Supported actions:
 * - "generate": Generate new code file
 * - "modify": Modify existing code
 * - "refactor": Refactor code (rename, extract, etc.)
 * - "fix": Apply a fix to code
 * - "complete": Complete partial code
 * - "explain": Explain code (no changes)
 * 
 * Example usage:
 * @code
 * Request req;
 * req.action = "generate";
 * req.parameters = {
 *     {"description", "Create a REST API endpoint for user registration"},
 *     {"language", "python"},
 *     {"framework", "fastapi"},
 *     {"output_path", "src/api/auth.py"}
 * };
 * 
 * auto result = codegen->execute(req);
 * @endcode
 */
class CodeGenAgent : public Agent {
public:
    explicit CodeGenAgent(CodeGenAgentConfig config = {});
    ~CodeGenAgent() override = default;

    // ========================================================================
    // Agent Interface
    // ========================================================================

    [[nodiscard]] AgentId id() const override { return "codegen"; }

    [[nodiscard]] AgentType type() const override { return AgentType::kCodeGen; }

    [[nodiscard]] std::string name() const override { return "Code Generation Agent"; }

    [[nodiscard]] std::string description() const override {
        return "Generates, modifies, and refactors code with diff-aware outputs";
    }

    [[nodiscard]] AgentCapabilities capabilities() const override {
        return AgentCapabilities{
            .can_use_tools = true,
            .can_call_llm = true,
            .can_spawn_subtasks = false,
            .can_access_filesystem = true,
            .can_access_network = true,  // For docs lookup
            .requires_confirmation = true,
            .allowed_tools = {"shell", "git", "web", "file_read", "file_write"}
        };
    }

    void initialize(const Config& config) override;

    [[nodiscard]] Result<Response, Error> execute(
        const Request& request) override;

    [[nodiscard]] bool can_handle(const std::string& action) const override;

    [[nodiscard]] std::vector<std::string> supported_actions() const override {
        return {"generate", "modify", "refactor", "fix", "complete", "explain"};
    }

    void save_state(Checkpoint& checkpoint) const override;
    void restore_state(const Checkpoint& checkpoint) override;

    // ========================================================================
    // Code Generation
    // ========================================================================

    /**
     * @brief Generate new code
     */
    [[nodiscard]] Result<ChangeSet, Error> generate_code(
        const std::string& description,
        const std::string& language,
        const std::filesystem::path& output_path,
        const nlohmann::json& context = {});

    /**
     * @brief Modify existing code
     */
    [[nodiscard]] Result<ChangeSet, Error> modify_code(
        const std::filesystem::path& file_path,
        const std::string& instructions,
        const nlohmann::json& context = {});

    /**
     * @brief Refactor code
     */
    [[nodiscard]] Result<ChangeSet, Error> refactor(
        const std::filesystem::path& file_path,
        const std::string& refactor_type,  // rename, extract, inline, etc.
        const nlohmann::json& parameters);

    /**
     * @brief Apply a fix to code
     */
    [[nodiscard]] Result<ChangeSet, Error> apply_fix(
        const std::filesystem::path& file_path,
        const std::string& issue_description,
        const std::optional<std::string>& suggested_fix = std::nullopt);

    /**
     * @brief Complete partial code
     */
    [[nodiscard]] Result<std::string, Error> complete_code(
        const std::string& partial_code,
        const std::string& language,
        const std::string& context = "");

    /**
     * @brief Explain code
     */
    [[nodiscard]] Result<std::string, Error> explain_code(
        const std::string& code,
        const std::string& language,
        const std::string& detail_level = "medium");

    // ========================================================================
    // Change Management
    // ========================================================================

    /**
     * @brief Apply changes to filesystem
     */
    [[nodiscard]] Result<void, Error> apply_changes(
        const ChangeSet& changes,
        bool create_backup = true);

    /**
     * @brief Preview changes (dry run)
     */
    [[nodiscard]] std::string preview_changes(const ChangeSet& changes) const;

    /**
     * @brief Rollback changes
     */
    [[nodiscard]] Result<void, Error> rollback(const std::string& changeset_id);

    /**
     * @brief Get history of change sets
     */
    [[nodiscard]] std::vector<ChangeSet> get_change_history() const;

    // ========================================================================
    // Utilities
    // ========================================================================

    /**
     * @brief Read file content
     */
    [[nodiscard]] Result<std::string, Error> read_file(
        const std::filesystem::path& path) const;

    /**
     * @brief Detect language from file extension
     */
    [[nodiscard]] static std::string detect_language(
        const std::filesystem::path& path);

    /**
     * @brief Validate syntax for language
     */
    [[nodiscard]] Result<void, std::string> validate_syntax(
        const std::string& code,
        const std::string& language) const;

    // ========================================================================
    // Configuration
    // ========================================================================

    void set_config(const CodeGenAgentConfig& config) { config_ = config; }
    [[nodiscard]] const CodeGenAgentConfig& config() const { return config_; }

private:
    CodeGenAgentConfig config_;
    std::vector<ChangeSet> change_history_;
    std::unordered_map<std::string, std::string> file_backups_;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Build prompt for code generation
     */
    [[nodiscard]] std::string build_generation_prompt(
        const std::string& description,
        const std::string& language,
        const nlohmann::json& context) const;

    /**
     * @brief Build prompt for code modification
     */
    [[nodiscard]] std::string build_modification_prompt(
        const std::string& current_code,
        const std::string& instructions,
        const std::string& language) const;

    /**
     * @brief Parse LLM response into code
     */
    [[nodiscard]] Result<std::string, std::string> extract_code_from_response(
        const std::string& response,
        const std::string& language) const;

    /**
     * @brief Generate diff between old and new content
     */
    [[nodiscard]] std::string generate_diff(
        const std::string& old_content,
        const std::string& new_content,
        const std::string& path) const;

    /**
     * @brief Look up documentation for APIs
     */
    [[nodiscard]] Result<std::string, Error> lookup_documentation(
        const std::string& query,
        const std::string& language) const;

    /**
     * @brief Action handlers
     */
    [[nodiscard]] Result<Response, Error> handle_generate(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_modify(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_refactor(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_fix(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_complete(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_explain(const Request& req);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_AGENTS_CODEGEN_AGENT_HPP
