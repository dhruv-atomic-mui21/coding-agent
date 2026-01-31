/**
 * @file codegen_agent.cpp
 * @brief Code Generation Agent implementation
 */

#include "coding_agent/agents/codegen_agent.hpp"
#include "coding_agent/core/logger.hpp"

#include <fstream>
#include <sstream>
#include <regex>

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// CodeChange
// ============================================================================

nlohmann::json CodeChange::to_json() const {
    nlohmann::json j;
    j["type"] = static_cast<int>(type);
    j["path"] = path;
    if (original_path) j["original_path"] = *original_path;
    if (content) j["content"] = *content;
    if (original_content) j["original_content"] = *original_content;
    j["description"] = description;
    j["start_line"] = start_line;
    j["end_line"] = end_line;
    return j;
}

CodeChange CodeChange::from_json(const nlohmann::json& j) {
    CodeChange change;
    change.type = static_cast<ChangeType>(j.value("type", 0));
    change.path = j.value("path", "");
    if (j.contains("original_path")) change.original_path = j["original_path"];
    if (j.contains("content")) change.content = j["content"];
    if (j.contains("original_content")) change.original_content = j["original_content"];
    change.description = j.value("description", "");
    change.start_line = j.value("start_line", 0);
    change.end_line = j.value("end_line", 0);
    return change;
}

// ============================================================================
// ChangeSet
// ============================================================================

nlohmann::json ChangeSet::to_json() const {
    nlohmann::json j;
    j["id"] = id;
    j["description"] = description;
    j["changes"] = nlohmann::json::array();
    for (const auto& change : changes) {
        j["changes"].push_back(change.to_json());
    }
    return j;
}

ChangeSet ChangeSet::from_json(const nlohmann::json& j) {
    ChangeSet cs;
    cs.id = j.value("id", "");
    cs.description = j.value("description", "");
    if (j.contains("changes")) {
        for (const auto& c : j["changes"]) {
            cs.changes.push_back(CodeChange::from_json(c));
        }
    }
    return cs;
}

std::string ChangeSet::to_diff() const {
    std::ostringstream ss;
    for (const auto& change : changes) {
        ss << "diff --git a/" << change.path << " b/" << change.path << "\n";
        
        if (change.type == ChangeType::kCreate) {
            ss << "new file mode 100644\n";
            ss << "--- /dev/null\n";
            ss << "+++ b/" << change.path << "\n";
        } else if (change.type == ChangeType::kDelete) {
            ss << "deleted file mode 100644\n";
            ss << "--- a/" << change.path << "\n";
            ss << "+++ /dev/null\n";
        } else {
            ss << "--- a/" << change.path << "\n";
            ss << "+++ b/" << change.path << "\n";
        }
        
        if (change.content) {
            // Add line-by-line diff
            std::istringstream content_stream(*change.content);
            std::string line;
            int line_num = 1;
            while (std::getline(content_stream, line)) {
                ss << "+" << line << "\n";
                line_num++;
            }
        }
        ss << "\n";
    }
    return ss.str();
}

// ============================================================================
// CodeGenAgent Implementation
// ============================================================================

CodeGenAgent::CodeGenAgent(CodeGenAgentConfig config)
    : config_(std::move(config)) {}

void CodeGenAgent::initialize(const Config& config) {
    LOG_INFO("Initializing Code Generation Agent");
    mark_initialized();
}

Result<Response, Error> CodeGenAgent::execute(const Request& request) {
    if (!is_initialized()) {
        return Result<Response, Error>::err(Error{
            ErrorType::kInvalidState,
            "Agent not initialized"
        });
    }
    
    stats_.requests_handled++;
    
    if (request.action == "generate") {
        return handle_generate(request);
    } else if (request.action == "modify") {
        return handle_modify(request);
    } else if (request.action == "refactor") {
        return handle_refactor(request);
    } else if (request.action == "fix") {
        return handle_fix(request);
    } else if (request.action == "complete") {
        return handle_complete(request);
    } else if (request.action == "explain") {
        return handle_explain(request);
    }
    
    return Result<Response, Error>::err(Error{
        ErrorType::kInvalidRequest,
        "Unknown action: " + request.action
    });
}

bool CodeGenAgent::can_handle(const std::string& action) const {
    static const std::unordered_set<std::string> actions = {
        "generate", "modify", "refactor", "fix", "complete", "explain"
    };
    return actions.count(action) > 0;
}

void CodeGenAgent::save_state(Checkpoint& checkpoint) const {
    nlohmann::json history = nlohmann::json::array();
    for (const auto& cs : change_history_) {
        history.push_back(cs.to_json());
    }
    checkpoint.set("change_history", history);
}

void CodeGenAgent::restore_state(const Checkpoint& checkpoint) {
    if (auto history = checkpoint.get("change_history")) {
        change_history_.clear();
        for (const auto& cs : *history) {
            change_history_.push_back(ChangeSet::from_json(cs));
        }
    }
}

// ============================================================================
// Code Generation
// ============================================================================

Result<ChangeSet, Error> CodeGenAgent::generate_code(
    const std::string& description,
    const std::string& language,
    const std::filesystem::path& output_path,
    const nlohmann::json& context) 
{
    LOG_INFO("Generating code: {} -> {}", description, output_path.string());
    report_progress("Generating code", 0.0);
    
    // Build prompt
    std::string prompt = build_generation_prompt(description, language, context);
    
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = config_.temperature;
    request.max_tokens = config_.max_tokens;
    request.messages = {
        ChatMessage{MessageRole::kSystem, 
            "You are an expert programmer. Generate clean, well-documented code."},
        ChatMessage{MessageRole::kUser, prompt}
    };
    
    report_progress("Calling LLM", 0.3);
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<ChangeSet, Error>::err(Error{
            ErrorType::kExternalService,
            "LLM call failed: " + result.error().message
        });
    }
    
    report_progress("Parsing response", 0.7);
    auto code_result = extract_code_from_response(result.unwrap().content, language);
    if (code_result.is_err()) {
        return Result<ChangeSet, Error>::err(Error{
            ErrorType::kInvalidResponse,
            code_result.error()
        });
    }
    
    std::string code = code_result.unwrap();
    
    // Validate syntax if enabled
    if (config_.validate_syntax) {
        auto validation = validate_syntax(code, language);
        if (validation.is_err()) {
            LOG_WARN("Syntax validation failed: {}", validation.error());
        }
    }
    
    // Create change set
    ChangeSet cs;
    cs.id = "cs_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    cs.description = description;
    cs.created_at = std::chrono::system_clock::now();
    
    CodeChange change;
    change.type = ChangeType::kCreate;
    change.path = output_path.string();
    change.content = code;
    change.description = description;
    cs.changes.push_back(change);
    
    change_history_.push_back(cs);
    
    report_progress("Complete", 1.0);
    return Result<ChangeSet, Error>::ok(std::move(cs));
}

Result<ChangeSet, Error> CodeGenAgent::modify_code(
    const std::filesystem::path& file_path,
    const std::string& instructions,
    const nlohmann::json& context) 
{
    LOG_INFO("Modifying code: {}", file_path.string());
    
    // Read current file
    auto read_result = read_file(file_path);
    if (read_result.is_err()) {
        return Result<ChangeSet, Error>::err(read_result.error());
    }
    
    std::string current_code = read_result.unwrap();
    std::string language = detect_language(file_path);
    
    std::string prompt = build_modification_prompt(current_code, instructions, language);
    
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = config_.temperature;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "You are an expert programmer. Modify the code according to instructions. "
            "Output only the complete modified code, no explanations."},
        ChatMessage{MessageRole::kUser, prompt}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<ChangeSet, Error>::err(Error{
            ErrorType::kExternalService,
            "LLM call failed: " + result.error().message
        });
    }
    
    auto code_result = extract_code_from_response(result.unwrap().content, language);
    if (code_result.is_err()) {
        return Result<ChangeSet, Error>::err(Error{
            ErrorType::kInvalidResponse,
            code_result.error()
        });
    }
    
    std::string new_code = code_result.unwrap();
    
    ChangeSet cs;
    cs.id = "cs_" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    cs.description = instructions;
    cs.created_at = std::chrono::system_clock::now();
    
    CodeChange change;
    change.type = ChangeType::kModify;
    change.path = file_path.string();
    change.content = new_code;
    change.original_content = current_code;
    change.description = instructions;
    cs.changes.push_back(change);
    
    change_history_.push_back(cs);
    
    return Result<ChangeSet, Error>::ok(std::move(cs));
}

Result<ChangeSet, Error> CodeGenAgent::refactor(
    const std::filesystem::path& file_path,
    const std::string& refactor_type,
    const nlohmann::json& parameters) 
{
    std::string instructions = "Refactor (" + refactor_type + "): ";
    if (parameters.contains("description")) {
        instructions += parameters["description"].get<std::string>();
    }
    
    return modify_code(file_path, instructions, parameters);
}

Result<ChangeSet, Error> CodeGenAgent::apply_fix(
    const std::filesystem::path& file_path,
    const std::string& issue_description,
    const std::optional<std::string>& suggested_fix) 
{
    std::string instructions = "Fix: " + issue_description;
    if (suggested_fix) {
        instructions += "\nSuggested fix: " + *suggested_fix;
    }
    
    return modify_code(file_path, instructions, {});
}

Result<std::string, Error> CodeGenAgent::complete_code(
    const std::string& partial_code,
    const std::string& language,
    const std::string& context) 
{
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = config_.temperature;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "Complete the following " + language + " code. Output only the completed code."},
        ChatMessage{MessageRole::kUser, partial_code + "\n\n" + context}
    };
    
    auto result = call_llm(request);
    if (result.is_err()) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kExternalService,
            result.error().message
        });
    }
    
    return extract_code_from_response(result.unwrap().content, language)
        .map_err([](const std::string& e) {
            return Error{ErrorType::kInvalidResponse, e};
        });
}

Result<std::string, Error> CodeGenAgent::explain_code(
    const std::string& code,
    const std::string& language,
    const std::string& detail_level) 
{
    CompletionRequest request;
    request.model = config_.default_model;
    request.temperature = 0.5;
    request.messages = {
        ChatMessage{MessageRole::kSystem,
            "You are a code explainer. Explain the following code at " + 
            detail_level + " detail level."},
        ChatMessage{MessageRole::kUser, 
            "Language: " + language + "\n\n```\n" + code + "\n```"}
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
// Change Management
// ============================================================================

Result<void, Error> CodeGenAgent::apply_changes(
    const ChangeSet& changes,
    bool create_backup) 
{
    LOG_INFO("Applying {} changes", changes.changes.size());
    
    for (const auto& change : changes.changes) {
        std::filesystem::path path(change.path);
        
        // Create backup if needed
        if (create_backup && std::filesystem::exists(path)) {
            std::ifstream src(path);
            std::stringstream buffer;
            buffer << src.rdbuf();
            file_backups_[change.path] = buffer.str();
        }
        
        if (change.type == ChangeType::kDelete) {
            if (std::filesystem::exists(path)) {
                std::filesystem::remove(path);
            }
        } else if (change.content) {
            // Create parent directories if needed
            if (path.has_parent_path()) {
                std::filesystem::create_directories(path.parent_path());
            }
            
            std::ofstream out(path);
            out << *change.content;
        }
    }
    
    return Result<void, Error>::ok();
}

std::string CodeGenAgent::preview_changes(const ChangeSet& changes) const {
    return changes.to_diff();
}

Result<void, Error> CodeGenAgent::rollback(const std::string& changeset_id) {
    // Find the changeset
    for (auto it = change_history_.rbegin(); it != change_history_.rend(); ++it) {
        if (it->id == changeset_id) {
            // Restore from backups
            for (const auto& change : it->changes) {
                if (file_backups_.count(change.path) > 0) {
                    std::ofstream out(change.path);
                    out << file_backups_[change.path];
                }
            }
            return Result<void, Error>::ok();
        }
    }
    
    return Result<void, Error>::err(Error{
        ErrorType::kNotFound,
        "Changeset not found: " + changeset_id
    });
}

std::vector<ChangeSet> CodeGenAgent::get_change_history() const {
    return change_history_;
}

// ============================================================================
// Utilities
// ============================================================================

Result<std::string, Error> CodeGenAgent::read_file(
    const std::filesystem::path& path) const 
{
    if (!std::filesystem::exists(path)) {
        return Result<std::string, Error>::err(Error{
            ErrorType::kNotFound,
            "File not found: " + path.string()
        });
    }
    
    std::ifstream file(path);
    std::stringstream buffer;
    buffer << file.rdbuf();
    return Result<std::string, Error>::ok(buffer.str());
}

std::string CodeGenAgent::detect_language(const std::filesystem::path& path) {
    static const std::unordered_map<std::string, std::string> ext_to_lang = {
        {".cpp", "cpp"}, {".cc", "cpp"}, {".cxx", "cpp"}, {".hpp", "cpp"}, {".h", "cpp"},
        {".py", "python"},
        {".js", "javascript"}, {".jsx", "javascript"},
        {".ts", "typescript"}, {".tsx", "typescript"},
        {".java", "java"},
        {".go", "go"},
        {".rs", "rust"},
        {".rb", "ruby"},
        {".php", "php"},
        {".cs", "csharp"},
        {".swift", "swift"},
        {".kt", "kotlin"},
        {".scala", "scala"},
        {".sh", "bash"},
        {".sql", "sql"},
        {".html", "html"},
        {".css", "css"},
        {".json", "json"},
        {".yaml", "yaml"}, {".yml", "yaml"},
        {".md", "markdown"},
        {".xml", "xml"}
    };
    
    std::string ext = path.extension().string();
    auto it = ext_to_lang.find(ext);
    return it != ext_to_lang.end() ? it->second : "text";
}

Result<void, std::string> CodeGenAgent::validate_syntax(
    const std::string& code,
    const std::string& language) const 
{
    // Basic validation - could be extended with language-specific parsers
    if (code.empty()) {
        return Result<void, std::string>::err("Empty code");
    }
    
    // Check for balanced braces/brackets
    int braces = 0, brackets = 0, parens = 0;
    for (char c : code) {
        switch (c) {
            case '{': braces++; break;
            case '}': braces--; break;
            case '[': brackets++; break;
            case ']': brackets--; break;
            case '(': parens++; break;
            case ')': parens--; break;
        }
    }
    
    if (braces != 0) return Result<void, std::string>::err("Unbalanced braces");
    if (brackets != 0) return Result<void, std::string>::err("Unbalanced brackets");
    if (parens != 0) return Result<void, std::string>::err("Unbalanced parentheses");
    
    return Result<void, std::string>::ok();
}

// ============================================================================
// Internal Methods
// ============================================================================

std::string CodeGenAgent::build_generation_prompt(
    const std::string& description,
    const std::string& language,
    const nlohmann::json& context) const 
{
    std::ostringstream ss;
    ss << "Generate " << language << " code for the following:\n\n";
    ss << description << "\n\n";
    
    if (!context.empty()) {
        ss << "Context:\n" << context.dump(2) << "\n\n";
    }
    
    ss << "Requirements:\n";
    ss << "- Follow best practices and coding standards\n";
    ss << "- Include appropriate error handling\n";
    ss << "- Add clear comments and documentation\n";
    ss << "- Make the code maintainable and readable\n";
    
    return ss.str();
}

std::string CodeGenAgent::build_modification_prompt(
    const std::string& current_code,
    const std::string& instructions,
    const std::string& language) const 
{
    std::ostringstream ss;
    ss << "Current " << language << " code:\n\n```\n";
    ss << current_code << "\n```\n\n";
    ss << "Instructions: " << instructions << "\n\n";
    ss << "Output the complete modified code.";
    return ss.str();
}

Result<std::string, std::string> CodeGenAgent::extract_code_from_response(
    const std::string& response,
    const std::string& language) const 
{
    // Try to extract code from markdown code blocks
    std::regex code_block(R"(```(?:\w+)?\s*\n([\s\S]*?)\n```)");
    std::smatch match;
    
    if (std::regex_search(response, match, code_block)) {
        return Result<std::string, std::string>::ok(match[1].str());
    }
    
    // If no code block, assume the entire response is code
    return Result<std::string, std::string>::ok(response);
}

std::string CodeGenAgent::generate_diff(
    const std::string& old_content,
    const std::string& new_content,
    const std::string& path) const 
{
    // Simple line-by-line diff
    std::ostringstream ss;
    ss << "--- a/" << path << "\n";
    ss << "+++ b/" << path << "\n";
    
    // Split into lines
    std::vector<std::string> old_lines, new_lines;
    std::istringstream old_stream(old_content), new_stream(new_content);
    std::string line;
    
    while (std::getline(old_stream, line)) old_lines.push_back(line);
    while (std::getline(new_stream, line)) new_lines.push_back(line);
    
    // Simple diff output
    size_t max_lines = std::max(old_lines.size(), new_lines.size());
    for (size_t i = 0; i < max_lines; ++i) {
        if (i >= old_lines.size()) {
            ss << "+" << new_lines[i] << "\n";
        } else if (i >= new_lines.size()) {
            ss << "-" << old_lines[i] << "\n";
        } else if (old_lines[i] != new_lines[i]) {
            ss << "-" << old_lines[i] << "\n";
            ss << "+" << new_lines[i] << "\n";
        } else {
            ss << " " << old_lines[i] << "\n";
        }
    }
    
    return ss.str();
}

Result<std::string, Error> CodeGenAgent::lookup_documentation(
    const std::string& query,
    const std::string& language) const 
{
    // Would use web tool to fetch documentation
    // For now, return empty
    return Result<std::string, Error>::ok("");
}

// ============================================================================
// Action Handlers
// ============================================================================

Result<Response, Error> CodeGenAgent::handle_generate(const Request& req) {
    std::string description = req.parameters.value("description", "");
    std::string language = req.parameters.value("language", "python");
    std::string output_path = req.parameters.value("output_path", "generated_code.txt");
    
    auto result = generate_code(description, language, output_path, req.context);
    if (result.is_ok()) {
        auto cs = result.unwrap();
        auto response = Response::ok(req.id, cs.to_json());
        
        // Include the code in the response
        if (!cs.changes.empty() && cs.changes[0].content) {
            response.data()["code"] = *cs.changes[0].content;
        }
        
        return Result<Response, Error>::ok(std::move(response));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> CodeGenAgent::handle_modify(const Request& req) {
    std::string file_path = req.parameters.value("file_path", "");
    std::string instructions = req.parameters.value("instructions", "");
    
    auto result = modify_code(file_path, instructions, req.context);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, result.unwrap().to_json()));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> CodeGenAgent::handle_refactor(const Request& req) {
    std::string file_path = req.parameters.value("file_path", "");
    std::string refactor_type = req.parameters.value("refactor_type", "");
    
    auto result = refactor(file_path, refactor_type, req.parameters);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, result.unwrap().to_json()));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> CodeGenAgent::handle_fix(const Request& req) {
    std::string file_path = req.parameters.value("file_path", "");
    std::string issue = req.parameters.value("issue", "");
    
    std::optional<std::string> suggested_fix;
    if (req.parameters.contains("suggested_fix")) {
        suggested_fix = req.parameters["suggested_fix"].get<std::string>();
    }
    
    auto result = apply_fix(file_path, issue, suggested_fix);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, result.unwrap().to_json()));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> CodeGenAgent::handle_complete(const Request& req) {
    std::string code = req.parameters.value("code", "");
    std::string language = req.parameters.value("language", "");
    std::string context = req.parameters.value("context", "");
    
    auto result = complete_code(code, language, context);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, {{"completed_code", result.unwrap()}}));
    }
    return Result<Response, Error>::err(result.error());
}

Result<Response, Error> CodeGenAgent::handle_explain(const Request& req) {
    std::string code = req.parameters.value("code", "");
    std::string language = req.parameters.value("language", "");
    std::string detail_level = req.parameters.value("detail_level", "medium");
    
    auto result = explain_code(code, language, detail_level);
    if (result.is_ok()) {
        return Result<Response, Error>::ok(
            Response::ok(req.id, {{"explanation", result.unwrap()}}));
    }
    return Result<Response, Error>::err(result.error());
}

}  // namespace coding_agent
