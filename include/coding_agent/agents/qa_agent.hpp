/**
 * @file qa_agent.hpp
 * @brief QA & Validation Agent
 * 
 * Specialized agent for testing, validation, and quality assurance.
 * Handles test generation, execution, static analysis, and coverage.
 */

#ifndef CODING_AGENT_AGENTS_QA_AGENT_HPP
#define CODING_AGENT_AGENTS_QA_AGENT_HPP

#include <filesystem>
#include <string>
#include <vector>

#include "coding_agent/agents/agent.hpp"

namespace coding_agent {

/**
 * @brief Test result status
 */
enum class TestStatus {
    kPassed,
    kFailed,
    kSkipped,
    kError,
    kTimeout
};

/**
 * @brief Single test case result
 */
struct TestCaseResult {
    std::string name;
    std::string suite;
    TestStatus status;
    std::chrono::milliseconds duration;
    std::optional<std::string> failure_message;
    std::optional<std::string> stack_trace;
    std::optional<std::string> stdout_output;
    std::optional<std::string> stderr_output;

    [[nodiscard]] nlohmann::json to_json() const;
    static TestCaseResult from_json(const nlohmann::json& j);
};

/**
 * @brief Test suite results
 */
struct TestSuiteResult {
    std::string name;
    std::vector<TestCaseResult> tests;
    int passed = 0;
    int failed = 0;
    int skipped = 0;
    int errors = 0;
    std::chrono::milliseconds total_duration;
    std::optional<double> coverage_percent;

    [[nodiscard]] bool success() const { return failed == 0 && errors == 0; }
    [[nodiscard]] nlohmann::json to_json() const;
    static TestSuiteResult from_json(const nlohmann::json& j);
};

/**
 * @brief Static analysis issue
 */
struct AnalysisIssue {
    std::string rule_id;
    std::string severity;  // error, warning, info, hint
    std::string message;
    std::string file_path;
    int line;
    int column;
    std::optional<std::string> suggestion;

    [[nodiscard]] nlohmann::json to_json() const;
    static AnalysisIssue from_json(const nlohmann::json& j);
};

/**
 * @brief Code coverage information
 */
struct CoverageReport {
    double line_percent = 0;
    double branch_percent = 0;
    double function_percent = 0;
    int lines_covered = 0;
    int lines_total = 0;
    std::unordered_map<std::string, double> file_coverage;

    [[nodiscard]] nlohmann::json to_json() const;
    static CoverageReport from_json(const nlohmann::json& j);
};

/**
 * @brief Configuration for QA agent
 */
struct QAAgentConfig {
    std::string default_model = "gpt-4";
    double temperature = 0.2;
    std::chrono::seconds test_timeout{300};
    bool generate_coverage = true;
    std::vector<std::string> test_frameworks;  // gtest, pytest, jest, etc.
    std::vector<std::string> linters;          // eslint, pylint, clang-tidy, etc.
    double min_coverage_threshold = 0.8;
};

/**
 * @brief QA & Validation Agent
 * 
 * Specialized agent for testing and quality assurance:
 * - Generating unit tests
 * - Running test suites
 * - Static analysis (linting)
 * - Code coverage
 * - Type checking
 * - Security scanning
 * 
 * Key characteristics:
 * - Integrates with popular test frameworks
 * - Generates structured test reports
 * - Tracks coverage over time
 * - Provides actionable feedback
 * 
 * Supported actions:
 * - "generate_tests": Generate unit tests for code
 * - "run_tests": Run test suite
 * - "lint": Run static analysis
 * - "coverage": Generate coverage report
 * - "type_check": Run type checker
 * - "validate": Full validation (tests + lint + coverage)
 * 
 * Example usage:
 * @code
 * Request req;
 * req.action = "generate_tests";
 * req.parameters = {
 *     {"file_path", "src/utils.py"},
 *     {"framework", "pytest"},
 *     {"coverage_target", 0.9}
 * };
 * 
 * auto result = qa->execute(req);
 * @endcode
 */
class QAAgent : public Agent {
public:
    explicit QAAgent(QAAgentConfig config = {});
    ~QAAgent() override = default;

    // ========================================================================
    // Agent Interface
    // ========================================================================

    [[nodiscard]] AgentId id() const override { return "qa"; }

    [[nodiscard]] AgentType type() const override { return AgentType::kQA; }

    [[nodiscard]] std::string name() const override { return "QA & Validation Agent"; }

    [[nodiscard]] std::string description() const override {
        return "Performs testing, validation, and quality assurance";
    }

    [[nodiscard]] AgentCapabilities capabilities() const override {
        return AgentCapabilities{
            .can_use_tools = true,
            .can_call_llm = true,
            .can_spawn_subtasks = false,
            .can_access_filesystem = true,
            .can_access_network = false,
            .requires_confirmation = false,
            .allowed_tools = {"shell", "file_read", "file_write", "compiler"}
        };
    }

    void initialize(const Config& config) override;

    [[nodiscard]] Result<Response, Error> execute(
        const Request& request) override;

    [[nodiscard]] bool can_handle(const std::string& action) const override;

    [[nodiscard]] std::vector<std::string> supported_actions() const override {
        return {"generate_tests", "run_tests", "lint", "coverage", 
                "type_check", "validate", "fix_tests"};
    }

    void save_state(Checkpoint& checkpoint) const override;
    void restore_state(const Checkpoint& checkpoint) override;

    // ========================================================================
    // Test Generation
    // ========================================================================

    /**
     * @brief Generate tests for a file
     */
    [[nodiscard]] Result<std::string, Error> generate_tests(
        const std::filesystem::path& file_path,
        const std::string& framework = "",
        double coverage_target = 0.8);

    /**
     * @brief Generate tests for a function
     */
    [[nodiscard]] Result<std::string, Error> generate_function_tests(
        const std::string& function_code,
        const std::string& function_name,
        const std::string& language,
        const std::string& framework = "");

    /**
     * @brief Generate edge case tests
     */
    [[nodiscard]] Result<std::string, Error> generate_edge_case_tests(
        const std::filesystem::path& file_path,
        const std::string& function_name);

    // ========================================================================
    // Test Execution
    // ========================================================================

    /**
     * @brief Run tests in a directory/file
     */
    [[nodiscard]] Result<TestSuiteResult, Error> run_tests(
        const std::filesystem::path& path,
        const std::string& framework = "",
        const std::vector<std::string>& filter = {});

    /**
     * @brief Run specific test by name
     */
    [[nodiscard]] Result<TestCaseResult, Error> run_single_test(
        const std::filesystem::path& test_file,
        const std::string& test_name);

    /**
     * @brief Rerun failed tests
     */
    [[nodiscard]] Result<TestSuiteResult, Error> rerun_failed(
        const TestSuiteResult& previous_results);

    // ========================================================================
    // Static Analysis
    // ========================================================================

    /**
     * @brief Run linter on file/directory
     */
    [[nodiscard]] Result<std::vector<AnalysisIssue>, Error> lint(
        const std::filesystem::path& path,
        const std::string& linter = "");

    /**
     * @brief Run type checker
     */
    [[nodiscard]] Result<std::vector<AnalysisIssue>, Error> type_check(
        const std::filesystem::path& path);

    /**
     * @brief Check code style
     */
    [[nodiscard]] Result<std::vector<AnalysisIssue>, Error> check_style(
        const std::filesystem::path& path);

    // ========================================================================
    // Coverage
    // ========================================================================

    /**
     * @brief Generate coverage report
     */
    [[nodiscard]] Result<CoverageReport, Error> coverage(
        const std::filesystem::path& test_path,
        const std::filesystem::path& source_path = "");

    /**
     * @brief Get uncovered lines for a file
     */
    [[nodiscard]] Result<std::vector<int>, Error> get_uncovered_lines(
        const std::filesystem::path& file_path,
        const CoverageReport& report);

    // ========================================================================
    // Full Validation
    // ========================================================================

    /**
     * @brief Run full validation pipeline
     */
    [[nodiscard]] Result<nlohmann::json, Error> validate(
        const std::filesystem::path& project_path);

    // ========================================================================
    // Test Fixing
    // ========================================================================

    /**
     * @brief Analyze and suggest fixes for failing tests
     */
    [[nodiscard]] Result<std::string, Error> analyze_failure(
        const TestCaseResult& failed_test);

    /**
     * @brief Automatically fix failing tests
     */
    [[nodiscard]] Result<std::string, Error> fix_tests(
        const std::filesystem::path& test_file,
        const TestSuiteResult& results);

    // ========================================================================
    // Configuration
    // ========================================================================

    void set_config(const QAAgentConfig& config) { config_ = config; }
    [[nodiscard]] const QAAgentConfig& config() const { return config_; }

private:
    QAAgentConfig config_;
    std::optional<TestSuiteResult> last_results_;
    std::optional<CoverageReport> last_coverage_;

    // ========================================================================
    // Internal Methods
    // ========================================================================

    /**
     * @brief Detect test framework from project
     */
    [[nodiscard]] std::string detect_test_framework(
        const std::filesystem::path& path) const;

    /**
     * @brief Detect linter for language
     */
    [[nodiscard]] std::string detect_linter(
        const std::filesystem::path& path) const;

    /**
     * @brief Build test run command
     */
    [[nodiscard]] std::string build_test_command(
        const std::filesystem::path& path,
        const std::string& framework,
        const std::vector<std::string>& filter) const;

    /**
     * @brief Parse test output
     */
    [[nodiscard]] TestSuiteResult parse_test_output(
        const std::string& output,
        const std::string& framework) const;

    /**
     * @brief Parse linter output
     */
    [[nodiscard]] std::vector<AnalysisIssue> parse_linter_output(
        const std::string& output,
        const std::string& linter) const;

    /**
     * @brief Generate test with LLM
     */
    [[nodiscard]] Result<std::string, Error> generate_tests_with_llm(
        const std::string& code,
        const std::string& language,
        const std::string& framework);

    /**
     * @brief Action handlers
     */
    [[nodiscard]] Result<Response, Error> handle_generate_tests(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_run_tests(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_lint(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_coverage(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_type_check(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_validate(const Request& req);
    [[nodiscard]] Result<Response, Error> handle_fix_tests(const Request& req);
};

}  // namespace coding_agent

#endif  // CODING_AGENT_AGENTS_QA_AGENT_HPP
