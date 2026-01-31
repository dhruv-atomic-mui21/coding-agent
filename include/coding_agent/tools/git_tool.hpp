/**
 * @file git_tool.hpp
 * @brief Git version control operations tool
 * 
 * Provides Git operations like status, diff, commit, and push
 * with structured output for agent consumption.
 */

#ifndef CODING_AGENT_TOOLS_GIT_TOOL_HPP
#define CODING_AGENT_TOOLS_GIT_TOOL_HPP

#include <filesystem>
#include <string>
#include <vector>

#include "coding_agent/tools/tool.hpp"

namespace coding_agent {

/**
 * @brief Git file status
 */
enum class GitFileStatus {
    kUnmodified,
    kModified,
    kAdded,
    kDeleted,
    kRenamed,
    kCopied,
    kUntracked,
    kIgnored,
    kConflicted
};

/**
 * @brief Single file status entry
 */
struct GitStatusEntry {
    std::string path;
    GitFileStatus status;
    std::optional<std::string> original_path;  // For renames

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Repository status
 */
struct GitStatus {
    std::string branch;
    std::optional<std::string> upstream;
    int ahead = 0;
    int behind = 0;
    std::vector<GitStatusEntry> staged;
    std::vector<GitStatusEntry> unstaged;
    std::vector<GitStatusEntry> untracked;
    bool has_conflicts = false;
    bool is_clean = true;

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Diff hunk information
 */
struct DiffHunk {
    int old_start;
    int old_count;
    int new_start;
    int new_count;
    std::string content;
};

/**
 * @brief File diff information
 */
struct FileDiffInfo {
    std::string path;
    GitFileStatus status;
    std::vector<DiffHunk> hunks;
    int additions = 0;
    int deletions = 0;

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Commit information
 */
struct CommitInfo {
    std::string hash;
    std::string short_hash;
    std::string author;
    std::string email;
    std::string message;
    std::string timestamp;
    std::vector<std::string> parents;

    [[nodiscard]] nlohmann::json to_json() const;
};

/**
 * @brief Tool for Git version control operations
 * 
 * Supported operations:
 * - status: Get repository status
 * - diff: Get file diffs
 * - add: Stage files
 * - commit: Create commits
 * - push: Push to remote
 * - pull: Pull from remote
 * - log: Get commit history
 * - branch: Branch operations
 * 
 * Example usage:
 * @code
 * {
 *     "operation": "status",
 *     "repo_path": "/path/to/repo"
 * }
 * 
 * {
 *     "operation": "commit",
 *     "message": "Fix bug in parser",
 *     "files": ["src/parser.cpp"]
 * }
 * @endcode
 */
class GitTool : public Tool {
public:
    explicit GitTool(std::filesystem::path default_repo = {});
    ~GitTool() override = default;

    // ========================================================================
    // Tool Interface
    // ========================================================================

    [[nodiscard]] std::string name() const override { return "git"; }

    [[nodiscard]] std::string description() const override {
        return "Perform Git version control operations";
    }

    [[nodiscard]] std::string category() const override { return "vcs"; }

    [[nodiscard]] nlohmann::json input_schema() const override {
        return {
            {"type", "object"},
            {"properties", {
                {"operation", {
                    {"type", "string"},
                    {"enum", {"status", "diff", "add", "commit", "push", 
                              "pull", "log", "branch", "checkout", "reset"}},
                    {"description", "The Git operation to perform"}
                }},
                {"repo_path", {
                    {"type", "string"},
                    {"description", "Path to the Git repository"}
                }},
                {"files", {
                    {"type", "array"},
                    {"items", {{"type", "string"}}},
                    {"description", "Files to operate on"}
                }},
                {"message", {
                    {"type", "string"},
                    {"description", "Commit message"}
                }},
                {"branch", {
                    {"type", "string"},
                    {"description", "Branch name"}
                }},
                {"remote", {
                    {"type", "string"},
                    {"description", "Remote name (default: origin)"}
                }},
                {"count", {
                    {"type", "integer"},
                    {"description", "Number of commits for log"}
                }}
            }},
            {"required", {"operation"}}
        };
    }

    [[nodiscard]] ToolResult execute(
        const nlohmann::json& input,
        const ExecutionContext& ctx) override;

    [[nodiscard]] bool requires_confirmation() const override { return true; }
    [[nodiscard]] bool has_side_effects() const override { return true; }
    [[nodiscard]] bool requires_filesystem() const override { return true; }

    // ========================================================================
    // Direct API - Status
    // ========================================================================

    /**
     * @brief Get repository status
     */
    [[nodiscard]] Result<GitStatus, ToolError> status(
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Check if path is a Git repository
     */
    [[nodiscard]] bool is_git_repo(const std::filesystem::path& path) const;

    // ========================================================================
    // Direct API - Diff
    // ========================================================================

    /**
     * @brief Get staged diff
     */
    [[nodiscard]] Result<std::vector<FileDiffInfo>, ToolError> diff_staged(
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Get unstaged diff
     */
    [[nodiscard]] Result<std::vector<FileDiffInfo>, ToolError> diff_unstaged(
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Get diff for specific file
     */
    [[nodiscard]] Result<FileDiffInfo, ToolError> diff_file(
        const std::string& file_path,
        const std::filesystem::path& repo_path = {});

    // ========================================================================
    // Direct API - Staging
    // ========================================================================

    /**
     * @brief Stage files
     */
    [[nodiscard]] Result<void, ToolError> add(
        const std::vector<std::string>& files,
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Stage all changes
     */
    [[nodiscard]] Result<void, ToolError> add_all(
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Unstage files
     */
    [[nodiscard]] Result<void, ToolError> reset(
        const std::vector<std::string>& files,
        const std::filesystem::path& repo_path = {});

    // ========================================================================
    // Direct API - Commits
    // ========================================================================

    /**
     * @brief Create a commit
     */
    [[nodiscard]] Result<CommitInfo, ToolError> commit(
        const std::string& message,
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Get commit log
     */
    [[nodiscard]] Result<std::vector<CommitInfo>, ToolError> log(
        int count = 10,
        const std::filesystem::path& repo_path = {});

    // ========================================================================
    // Direct API - Remote
    // ========================================================================

    /**
     * @brief Push to remote
     */
    [[nodiscard]] Result<void, ToolError> push(
        const std::string& remote = "origin",
        const std::string& branch = "",
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Pull from remote
     */
    [[nodiscard]] Result<void, ToolError> pull(
        const std::string& remote = "origin",
        const std::string& branch = "",
        const std::filesystem::path& repo_path = {});

    // ========================================================================
    // Direct API - Branches
    // ========================================================================

    /**
     * @brief Get current branch name
     */
    [[nodiscard]] Result<std::string, ToolError> current_branch(
        const std::filesystem::path& repo_path = {});

    /**
     * @brief List branches
     */
    [[nodiscard]] Result<std::vector<std::string>, ToolError> list_branches(
        bool remote = false,
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Create a new branch
     */
    [[nodiscard]] Result<void, ToolError> create_branch(
        const std::string& branch_name,
        const std::filesystem::path& repo_path = {});

    /**
     * @brief Checkout a branch
     */
    [[nodiscard]] Result<void, ToolError> checkout(
        const std::string& ref,
        const std::filesystem::path& repo_path = {});

private:
    std::filesystem::path default_repo_;

    /**
     * @brief Get the effective repo path
     */
    [[nodiscard]] std::filesystem::path get_repo_path(
        const std::filesystem::path& repo_path,
        const ExecutionContext& ctx) const;

    /**
     * @brief Run git command and get output
     */
    [[nodiscard]] Result<std::string, ToolError> run_git(
        const std::vector<std::string>& args,
        const std::filesystem::path& repo_path);

    /**
     * @brief Parse git status output
     */
    [[nodiscard]] GitStatus parse_status_output(const std::string& output);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_TOOLS_GIT_TOOL_HPP
