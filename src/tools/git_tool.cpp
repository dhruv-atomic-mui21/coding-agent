/**
 * @file git_tool.cpp
 * @brief Git version control tool implementation
 */

#include "coding_agent/tools/git_tool.hpp"
#include <spdlog/spdlog.h>
#include <sstream>
#include <regex>

namespace coding_agent {

// ============================================================================
// GitTool Implementation
// ============================================================================

nlohmann::json GitTool::input_schema() const {
    return {
        {"type", "object"},
        {"properties", {
            {"action", {
                {"type", "string"},
                {"enum", {"status", "diff", "add", "commit", "push", "pull", 
                          "log", "branch", "checkout", "stash", "reset"}},
                {"description", "Git action to perform"}
            }},
            {"files", {
                {"type", "array"},
                {"items", {{"type", "string"}}},
                {"description", "Files to operate on (for add, diff, etc.)"}
            }},
            {"message", {
                {"type", "string"},
                {"description", "Commit message (for commit action)"}
            }},
            {"branch", {
                {"type", "string"},
                {"description", "Branch name (for checkout, branch actions)"}
            }},
            {"count", {
                {"type", "integer"},
                {"description", "Number of log entries (for log action)"},
                {"default", 10}
            }},
            {"working_dir", {
                {"type", "string"},
                {"description", "Working directory for git operations"}
            }}
        }},
        {"required", {"action"}}
    };
}

ToolResult GitTool::execute(const nlohmann::json& input, const ExecutionContext& ctx) {
    ToolResult result;
    
    std::string action = input.value("action", "");
    std::string working_dir = input.value("working_dir", ".");
    
    spdlog::debug("Git action: {} in {}", action, working_dir);
    
    if (action == "status") {
        return execute_status(working_dir);
    } else if (action == "diff") {
        std::vector<std::string> files;
        if (input.contains("files")) {
            for (const auto& f : input["files"]) {
                files.push_back(f.get<std::string>());
            }
        }
        return execute_diff(working_dir, files);
    } else if (action == "add") {
        std::vector<std::string> files;
        if (input.contains("files")) {
            for (const auto& f : input["files"]) {
                files.push_back(f.get<std::string>());
            }
        }
        return execute_add(working_dir, files);
    } else if (action == "commit") {
        std::string message = input.value("message", "");
        return execute_commit(working_dir, message);
    } else if (action == "push") {
        return execute_push(working_dir);
    } else if (action == "pull") {
        return execute_pull(working_dir);
    } else if (action == "log") {
        int count = input.value("count", 10);
        return execute_log(working_dir, count);
    } else if (action == "branch") {
        std::string branch = input.value("branch", "");
        return execute_branch(working_dir, branch);
    } else if (action == "checkout") {
        std::string branch = input.value("branch", "");
        return execute_checkout(working_dir, branch);
    }
    
    result.success = false;
    result.error = "Unknown git action: " + action;
    return result;
}

// ============================================================================
// Git Command Helpers
// ============================================================================

ToolResult GitTool::run_git_command(const std::string& working_dir, 
                                     const std::string& args) {
    ToolResult result;
    
    std::string command = "git " + args;
    
    // Use shell tool to execute
    nlohmann::json shell_input = {
        {"command", command},
        {"working_dir", working_dir},
        {"timeout", 60}
    };
    
    // Simple execution using popen
    std::string full_cmd = "cd " + working_dir + " && " + command;
    
#ifdef _WIN32
    FILE* pipe = _popen(full_cmd.c_str(), "r");
#else
    FILE* pipe = popen(full_cmd.c_str(), "r");
#endif

    if (!pipe) {
        result.success = false;
        result.error = "Failed to execute git command";
        return result;
    }
    
    std::string output;
    char buffer[4096];
    while (fgets(buffer, sizeof(buffer), pipe) != nullptr) {
        output += buffer;
    }
    
#ifdef _WIN32
    int exit_code = _pclose(pipe);
#else
    int exit_code = pclose(pipe);
#endif
    
    result.success = (exit_code == 0);
    result.output = {
        {"stdout", output},
        {"exit_code", exit_code}
    };
    
    if (!result.success) {
        result.error = "Git command failed with exit code: " + std::to_string(exit_code);
    }
    
    return result;
}

// ============================================================================
// Git Actions
// ============================================================================

ToolResult GitTool::execute_status(const std::string& working_dir) {
    auto result = run_git_command(working_dir, "status --porcelain");
    
    if (result.success) {
        std::string output = result.output["stdout"].get<std::string>();
        
        // Parse status output
        std::vector<nlohmann::json> files;
        std::istringstream stream(output);
        std::string line;
        
        while (std::getline(stream, line)) {
            if (line.length() < 4) continue;
            
            std::string status = line.substr(0, 2);
            std::string file = line.substr(3);
            
            files.push_back({
                {"status", status},
                {"file", file},
                {"staged", status[0] != ' ' && status[0] != '?'},
                {"modified", status[1] == 'M'},
                {"added", status[0] == 'A' || status[1] == 'A'},
                {"deleted", status[0] == 'D' || status[1] == 'D'},
                {"untracked", status[0] == '?'}
            });
        }
        
        result.output["files"] = files;
        result.output["clean"] = files.empty();
    }
    
    return result;
}

ToolResult GitTool::execute_diff(const std::string& working_dir,
                                  const std::vector<std::string>& files) {
    std::string args = "diff";
    if (staged_) args += " --staged";
    
    for (const auto& file : files) {
        args += " " + file;
    }
    
    return run_git_command(working_dir, args);
}

ToolResult GitTool::execute_add(const std::string& working_dir,
                                 const std::vector<std::string>& files) {
    std::string args = "add";
    
    if (files.empty()) {
        args += " .";
    } else {
        for (const auto& file : files) {
            args += " " + file;
        }
    }
    
    return run_git_command(working_dir, args);
}

ToolResult GitTool::execute_commit(const std::string& working_dir,
                                    const std::string& message) {
    if (message.empty()) {
        ToolResult result;
        result.success = false;
        result.error = "Commit message is required";
        return result;
    }
    
    // Escape message for shell
    std::string escaped_message = message;
    size_t pos = 0;
    while ((pos = escaped_message.find('"', pos)) != std::string::npos) {
        escaped_message.replace(pos, 1, "\\\"");
        pos += 2;
    }
    
    return run_git_command(working_dir, "commit -m \"" + escaped_message + "\"");
}

ToolResult GitTool::execute_push(const std::string& working_dir) {
    return run_git_command(working_dir, "push");
}

ToolResult GitTool::execute_pull(const std::string& working_dir) {
    return run_git_command(working_dir, "pull");
}

ToolResult GitTool::execute_log(const std::string& working_dir, int count) {
    std::string args = "log --oneline -n " + std::to_string(count);
    auto result = run_git_command(working_dir, args);
    
    if (result.success) {
        std::string output = result.output["stdout"].get<std::string>();
        
        // Parse log output
        std::vector<nlohmann::json> commits;
        std::istringstream stream(output);
        std::string line;
        
        while (std::getline(stream, line)) {
            if (line.length() < 8) continue;
            
            size_t space_pos = line.find(' ');
            if (space_pos != std::string::npos) {
                commits.push_back({
                    {"hash", line.substr(0, space_pos)},
                    {"message", line.substr(space_pos + 1)}
                });
            }
        }
        
        result.output["commits"] = commits;
    }
    
    return result;
}

ToolResult GitTool::execute_branch(const std::string& working_dir,
                                    const std::string& branch) {
    std::string args = "branch";
    if (!branch.empty()) {
        args += " " + branch;
    }
    
    auto result = run_git_command(working_dir, args);
    
    if (result.success && branch.empty()) {
        std::string output = result.output["stdout"].get<std::string>();
        
        // Parse branch list
        std::vector<std::string> branches;
        std::string current_branch;
        std::istringstream stream(output);
        std::string line;
        
        while (std::getline(stream, line)) {
            if (line.length() < 2) continue;
            
            bool is_current = (line[0] == '*');
            std::string branch_name = line.substr(2);
            
            // Trim whitespace
            size_t start = branch_name.find_first_not_of(" \t");
            size_t end = branch_name.find_last_not_of(" \t");
            if (start != std::string::npos) {
                branch_name = branch_name.substr(start, end - start + 1);
            }
            
            branches.push_back(branch_name);
            if (is_current) current_branch = branch_name;
        }
        
        result.output["branches"] = branches;
        result.output["current"] = current_branch;
    }
    
    return result;
}

ToolResult GitTool::execute_checkout(const std::string& working_dir,
                                      const std::string& branch) {
    if (branch.empty()) {
        ToolResult result;
        result.success = false;
        result.error = "Branch name is required for checkout";
        return result;
    }
    
    return run_git_command(working_dir, "checkout " + branch);
}

void GitTool::configure(const nlohmann::json& config) {
    if (config.contains("staged")) {
        staged_ = config["staged"].get<bool>();
    }
}

}  // namespace coding_agent
