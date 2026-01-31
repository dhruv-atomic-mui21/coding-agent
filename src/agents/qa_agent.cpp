/**
 * @file qa_agent.cpp
 * @brief QA & Validation Agent implementation
 */

#include "coding_agent/agents/qa_agent.hpp"
#include "coding_agent/core/logger.hpp"

#include <fstream>
#include <sstream>
#include <regex>

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// JSON Serialization
// ============================================================================

nlohmann::json TestCaseResult::to_json() const {
    nlohmann::json j;
    j["name"] = name;
    j["suite"] = suite;
    j["status"] = static_cast<int>(status);
    j["duration_ms"] = duration.count();
    if (failure_message) j["failure_message"] = *failure_message;
    if (stack_trace) j["stack_trace"] = *stack_trace;
    return j;
}

nlohmann::json TestSuiteResult::to_json() const {
    nlohmann::json j;
    j["name"] = name;
    j["passed"] = passed;
    j["failed"] = failed;
    j["skipped"] = skipped;
    j["total_duration_ms"] = total_duration.count();
    j["tests"] = nlohmann::json::array();
    for (const auto& test : tests) j["tests"].push_back(test.to_json());
    return j;
}

nlohmann::json AnalysisIssue::to_json() const {
    return {{"rule_id", rule_id}, {"severity", severity}, {"message", message},
            {"file_path", file_path}, {"line", line}, {"column", column}};
}

nlohmann::json CoverageReport::to_json() const {
    return {{"line_percent", line_percent}, {"branch_percent", branch_percent},
            {"function_percent", function_percent}, {"lines_covered", lines_covered},
            {"lines_total", lines_total}};
}

// ============================================================================
// QAAgent Implementation
// ============================================================================

QAAgent::QAAgent(QAAgentConfig config) : config_(std::move(config)) {}

void QAAgent::initialize(const Config& config) {
    LOG_INFO("Initializing QA & Validation Agent");
    mark_initialized();
}

Result<Response, Error> QAAgent::execute(const Request& request) {
    if (!is_initialized()) {
        return Result<Response, Error>::err(Error{
            ErrorType::kInvalidState, "Agent not initialized"});
    }
    
    stats_.requests_handled++;
    
    if (request.action == "generate_tests") return handle_generate_tests(request);
    if (request.action == "run_tests") return handle_run_tests(request);
    if (request.action == "lint") return handle_lint(request);
    if (request.action == "validate") return handle_validate(request);
    
    return Result<Response, Error>::err(Error{
        ErrorType::kInvalidRequest, "Unknown action: " + request.action});
}

bool QAAgent::can_handle(const std::string& action) const {
    static const std::unordered_set<std::string> actions = {
        "generate_tests", "run_tests", "lint", "coverage", "type_check", "validate"};
    return actions.count(action) > 0;
}

// ============================================================================
// Test Generation
// ============================================================================

Result<std::string, Error> QAAgent::generate_tests(
    const std::filesystem::path& file_path,
    const std::string& framework,
    double coverage_target) 
{
    LOG_INFO("Generating tests for: {}", file_path.string());
    
    if (!std::filesystem::exists(file_path)) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kNotFound, "File not found: " + file_path.string()});
    }
    
    std::ifstream file(file_path);
    std::stringstream buffer;
    buffer << file.rdbuf();
    
    std::string ext = file_path.extension().string();
    std::string language = (ext == ".py") ? "python" : 
                          (ext == ".cpp" || ext == ".cc") ? "cpp" :
                          (ext == ".js" || ext == ".ts") ? "javascript" : "unknown";
    
    std::string test_framework = framework.empty() ? detect_test_framework(file_path) : framework;
    
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = config_.temperature;
    request.max_tokens = 4096;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "Generate comprehensive unit tests. Include edge cases and error handling."},
        ChatMessage{MessageRole::kUser,
            "Language: " + language + "\nFramework: " + test_framework + 
            "\n\nCode:\n```\n" + buffer.str() + "\n```"}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kExternalService, result.error().message});
    }
    
    return Result<std::string, Error>::ok(result.unwrap().content);
}

// ============================================================================
// Test Execution
// ============================================================================

Result<TestSuiteResult, Error> QAAgent::run_tests(
    const std::filesystem::path& path,
    const std::string& framework,
    const std::vector<std::string>& filter) 
{
    LOG_INFO("Running tests in: {}", path.string());
    
    std::string test_framework = framework.empty() ? detect_test_framework(path) : framework;
    std::string command = build_test_command(path, test_framework, filter);
    
    nlohmann::json tool_input = {
        {"command", command},
        {"working_dir", path.parent_path().string()},
        {"timeout", static_cast<int>(config_.test_timeout.count())}
    };
    
    ExecutionContext ctx;
    auto tool_result = call_tool("shell", tool_input, ctx);
    
    std::string output = tool_result.output.value("stdout", "");
    auto result = parse_test_output(output, test_framework);
    last_results_ = result;
    
    return Result<TestSuiteResult, Error>::ok(std::move(result));
}

// ============================================================================
// Static Analysis
// ============================================================================

Result<std::vector<AnalysisIssue>, Error> QAAgent::lint(
    const std::filesystem::path& path,
    const std::string& linter) 
{
    std::string linter_cmd = linter.empty() ? detect_linter(path) : linter;
    std::string command = linter_cmd + " " + path.string();
    
    nlohmann::json tool_input = {{"command", command}, {"timeout", 120}};
    ExecutionContext ctx;
    auto tool_result = call_tool("shell", tool_input, ctx);
    
    std::string output = tool_result.output.value("stdout", "") + 
                         tool_result.output.value("stderr", "");
    
    return Result<std::vector<AnalysisIssue>, Error>::ok(
        parse_linter_output(output, linter_cmd));
}

Result<nlohmann::json, Error> QAAgent::validate(const std::filesystem::path& project_path) {
    nlohmann::json results;
    
    auto lint_result = lint(project_path);
    if (lint_result.is_ok()) {
        results["lint_issues"] = nlohmann::json::array();
        for (const auto& issue : lint_result.unwrap())
            results["lint_issues"].push_back(issue.to_json());
    }
    
    auto test_result = run_tests(project_path);
    if (test_result.is_ok())
        results["test_results"] = test_result.unwrap().to_json();
    
    results["passed"] = lint_result.is_ok() && test_result.is_ok() &&
                        test_result.unwrap().failed == 0;
    
    return Result<nlohmann::json, Error>::ok(std::move(results));
}

// ============================================================================
// Internal Methods
// ============================================================================

std::string QAAgent::detect_test_framework(const std::filesystem::path& path) const {
    if (std::filesystem::exists(path / "pytest.ini")) return "pytest";
    if (std::filesystem::exists(path / "jest.config.js")) return "jest";
    if (path.extension() == ".py") return "pytest";
    if (path.extension() == ".js" || path.extension() == ".ts") return "jest";
    if (path.extension() == ".cpp") return "gtest";
    return "unknown";
}

std::string QAAgent::detect_linter(const std::filesystem::path& path) const {
    std::string ext = path.extension().string();
    if (ext == ".py") return "pylint";
    if (ext == ".js" || ext == ".ts") return "eslint";
    if (ext == ".cpp" || ext == ".cc") return "clang-tidy";
    return "echo No linter";
}

std::string QAAgent::build_test_command(
    const std::filesystem::path& path,
    const std::string& framework,
    const std::vector<std::string>& filter) const 
{
    if (framework == "pytest") return "python -m pytest " + path.string() + " -v";
    if (framework == "jest") return "npx jest " + path.string();
    if (framework == "gtest") return "ctest --output-on-failure";
    return "echo 'Unknown framework'";
}

TestSuiteResult QAAgent::parse_test_output(const std::string& output, const std::string&) const {
    TestSuiteResult result;
    result.name = "Test Suite";
    
    std::regex passed_regex(R"((\d+) passed)");
    std::regex failed_regex(R"((\d+) failed)");
    std::smatch match;
    
    if (std::regex_search(output, match, passed_regex)) result.passed = std::stoi(match[1].str());
    if (std::regex_search(output, match, failed_regex)) result.failed = std::stoi(match[1].str());
    
    return result;
}

std::vector<AnalysisIssue> QAAgent::parse_linter_output(const std::string& output, const std::string&) const {
    std::vector<AnalysisIssue> issues;
    std::regex issue_regex(R"(([^:]+):(\d+):(\d+):\s*(\w+):\s*(.+))");
    std::istringstream stream(output);
    std::string line;
    
    while (std::getline(stream, line)) {
        std::smatch match;
        if (std::regex_match(line, match, issue_regex)) {
            AnalysisIssue issue;
            issue.file_path = match[1].str();
            issue.line = std::stoi(match[2].str());
            issue.column = std::stoi(match[3].str());
            issue.severity = match[4].str();
            issue.message = match[5].str();
            issues.push_back(issue);
        }
    }
    return issues;
}

// ============================================================================
// Action Handlers
// ============================================================================

Result<Response, Error> QAAgent::handle_generate_tests(const Request& req) {
    std::string path = req.parameters.value("path", "");
    std::string framework = req.parameters.value("framework", "");
    auto result = generate_tests(path, framework, 0.8);
    if (result.is_ok())
        return Result<Response, Error>::ok(Response::ok(req.id, {{"tests", result.unwrap()}}));
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> QAAgent::handle_run_tests(const Request& req) {
    std::string path = req.parameters.value("path", ".");
    std::string framework = req.parameters.value("framework", "");
    auto result = run_tests(path, framework, {});
    if (result.is_ok())
        return Result<Response, Error>::ok(Response::ok(req.id, result.unwrap().to_json()));
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> QAAgent::handle_lint(const Request& req) {
    std::string path = req.parameters.value("path", ".");
    auto result = lint(path, "");
    if (result.is_ok()) {
        nlohmann::json issues = nlohmann::json::array();
        for (const auto& issue : result.unwrap()) issues.push_back(issue.to_json());
        return Result<Response, Error>::ok(Response::ok(req.id, {{"issues", issues}}));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> QAAgent::handle_validate(const Request& req) {
    std::string path = req.parameters.value("path", ".");
    auto result = validate(path);
    if (result.is_ok())
        return Result<Response, Error>::ok(Response::ok(req.id, result.unwrap()));
    return Result<Response, Error>::err(result.error());
}

}  // namespace coding_agent
