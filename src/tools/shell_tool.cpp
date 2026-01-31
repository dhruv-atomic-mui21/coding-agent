/**
 * @file shell_tool.cpp
 * @brief Shell command execution tool implementation
 */

#include "coding_agent/tools/shell_tool.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <stdexcept>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#include <signal.h>
#endif

#include <spdlog/spdlog.h>

namespace coding_agent {

// ============================================================================
// Implementation Details
// ============================================================================

namespace {

struct CommandResult {
    std::string stdout_output;
    std::string stderr_output;
    int exit_code = -1;
    bool timed_out = false;
};

#ifdef _WIN32

CommandResult execute_command_windows(
    const std::string& command,
    const std::string& working_dir,
    std::chrono::seconds timeout) 
{
    CommandResult result;
    
    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = nullptr;

    HANDLE stdout_read, stdout_write;
    HANDLE stderr_read, stderr_write;
    
    if (!CreatePipe(&stdout_read, &stdout_write, &sa, 0) ||
        !SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0)) {
        result.stderr_output = "Failed to create stdout pipe";
        return result;
    }
    
    if (!CreatePipe(&stderr_read, &stderr_write, &sa, 0) ||
        !SetHandleInformation(stderr_read, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        result.stderr_output = "Failed to create stderr pipe";
        return result;
    }

    STARTUPINFOA si = {sizeof(si)};
    si.hStdOutput = stdout_write;
    si.hStdError = stderr_write;
    si.dwFlags |= STARTF_USESTDHANDLES;

    PROCESS_INFORMATION pi;
    
    std::string cmd = "cmd /c " + command;
    
    if (!CreateProcessA(
            nullptr,
            const_cast<char*>(cmd.c_str()),
            nullptr,
            nullptr,
            TRUE,
            CREATE_NO_WINDOW,
            nullptr,
            working_dir.empty() ? nullptr : working_dir.c_str(),
            &si,
            &pi)) 
    {
        CloseHandle(stdout_read);
        CloseHandle(stdout_write);
        CloseHandle(stderr_read);
        CloseHandle(stderr_write);
        result.stderr_output = "Failed to create process";
        return result;
    }

    CloseHandle(stdout_write);
    CloseHandle(stderr_write);

    DWORD wait_result = WaitForSingleObject(
        pi.hProcess, 
        static_cast<DWORD>(timeout.count() * 1000));
    
    if (wait_result == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        result.timed_out = true;
        result.stderr_output = "Command timed out";
    } else {
        DWORD exit_code;
        GetExitCodeProcess(pi.hProcess, &exit_code);
        result.exit_code = static_cast<int>(exit_code);
    }

    // Read output
    char buffer[4096];
    DWORD bytes_read;
    
    while (ReadFile(stdout_read, buffer, sizeof(buffer) - 1, &bytes_read, nullptr) && bytes_read > 0) {
        buffer[bytes_read] = '\0';
        result.stdout_output += buffer;
    }
    
    while (ReadFile(stderr_read, buffer, sizeof(buffer) - 1, &bytes_read, nullptr) && bytes_read > 0) {
        buffer[bytes_read] = '\0';
        result.stderr_output += buffer;
    }

    CloseHandle(stdout_read);
    CloseHandle(stderr_read);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return result;
}

#else  // POSIX

CommandResult execute_command_posix(
    const std::string& command,
    const std::string& working_dir,
    std::chrono::seconds timeout) 
{
    CommandResult result;
    
    int stdout_pipe[2];
    int stderr_pipe[2];
    
    if (pipe(stdout_pipe) < 0 || pipe(stderr_pipe) < 0) {
        result.stderr_output = "Failed to create pipes";
        return result;
    }
    
    pid_t pid = fork();
    
    if (pid < 0) {
        result.stderr_output = "Fork failed";
        return result;
    }
    
    if (pid == 0) {
        // Child process
        close(stdout_pipe[0]);
        close(stderr_pipe[0]);
        
        dup2(stdout_pipe[1], STDOUT_FILENO);
        dup2(stderr_pipe[1], STDERR_FILENO);
        
        close(stdout_pipe[1]);
        close(stderr_pipe[1]);
        
        if (!working_dir.empty()) {
            chdir(working_dir.c_str());
        }
        
        execl("/bin/sh", "sh", "-c", command.c_str(), nullptr);
        _exit(127);
    }
    
    // Parent process
    close(stdout_pipe[1]);
    close(stderr_pipe[1]);
    
    auto start = std::chrono::steady_clock::now();
    
    // Read output with timeout
    fd_set read_fds;
    char buffer[4096];
    
    while (true) {
        auto elapsed = std::chrono::steady_clock::now() - start;
        if (elapsed >= timeout) {
            kill(pid, SIGKILL);
            result.timed_out = true;
            result.stderr_output = "Command timed out";
            break;
        }
        
        FD_ZERO(&read_fds);
        FD_SET(stdout_pipe[0], &read_fds);
        FD_SET(stderr_pipe[0], &read_fds);
        
        struct timeval tv;
        auto remaining = std::chrono::duration_cast<std::chrono::microseconds>(timeout - elapsed);
        tv.tv_sec = remaining.count() / 1000000;
        tv.tv_usec = remaining.count() % 1000000;
        
        int max_fd = std::max(stdout_pipe[0], stderr_pipe[0]) + 1;
        int ready = select(max_fd, &read_fds, nullptr, nullptr, &tv);
        
        if (ready <= 0) break;
        
        if (FD_ISSET(stdout_pipe[0], &read_fds)) {
            ssize_t n = read(stdout_pipe[0], buffer, sizeof(buffer) - 1);
            if (n > 0) {
                buffer[n] = '\0';
                result.stdout_output += buffer;
            }
        }
        
        if (FD_ISSET(stderr_pipe[0], &read_fds)) {
            ssize_t n = read(stderr_pipe[0], buffer, sizeof(buffer) - 1);
            if (n > 0) {
                buffer[n] = '\0';
                result.stderr_output += buffer;
            }
        }
        
        // Check if child has exited
        int status;
        if (waitpid(pid, &status, WNOHANG) != 0) {
            if (WIFEXITED(status)) {
                result.exit_code = WEXITSTATUS(status);
            }
            break;
        }
    }
    
    close(stdout_pipe[0]);
    close(stderr_pipe[0]);
    
    // Make sure child is reaped
    int status;
    waitpid(pid, &status, 0);
    if (result.exit_code < 0 && WIFEXITED(status)) {
        result.exit_code = WEXITSTATUS(status);
    }
    
    return result;
}

#endif

}  // namespace

// ============================================================================
// ShellTool Implementation
// ============================================================================

ShellTool::ShellTool() {
    // Default blocked commands
    blocked_commands_ = {
        "rm -rf /", "rm -rf ~",
        "format", "mkfs",
        "dd if=/dev/zero",
        ":(){ :|:& };:"  // Fork bomb
    };
}

nlohmann::json ShellTool::input_schema() const {
    return {
        {"type", "object"},
        {"properties", {
            {"command", {
                {"type", "string"},
                {"description", "The shell command to execute"}
            }},
            {"working_dir", {
                {"type", "string"},
                {"description", "Working directory for command execution"}
            }},
            {"timeout", {
                {"type", "integer"},
                {"description", "Timeout in seconds (default: 60)"},
                {"default", 60}
            }}
        }},
        {"required", {"command"}}
    };
}

ToolResult ShellTool::execute(
    const nlohmann::json& input,
    const ExecutionContext& ctx) 
{
    ToolResult result;
    
    if (!input.contains("command")) {
        result.success = false;
        result.error = "Missing required parameter: command";
        return result;
    }
    
    std::string command = input["command"].get<std::string>();
    std::string working_dir = input.value("working_dir", "");
    int timeout_secs = input.value("timeout", 60);
    
    spdlog::debug("Executing command: {}", command);
    
    // Check against blocked commands
    for (const auto& blocked : blocked_commands_) {
        if (command.find(blocked) != std::string::npos) {
            result.success = false;
            result.error = "Command is blocked by policy: " + blocked;
            return result;
        }
    }
    
    // Check against allowed patterns if set
    if (!allowed_patterns_.empty()) {
        bool allowed = false;
        for (const auto& pattern : allowed_patterns_) {
            if (std::regex_search(command, pattern)) {
                allowed = true;
                break;
            }
        }
        if (!allowed) {
            result.success = false;
            result.error = "Command not in allowed patterns";
            return result;
        }
    }
    
    // Execute command
    auto start = std::chrono::steady_clock::now();
    
#ifdef _WIN32
    auto cmd_result = execute_command_windows(
        command, working_dir, std::chrono::seconds(timeout_secs));
#else
    auto cmd_result = execute_command_posix(
        command, working_dir, std::chrono::seconds(timeout_secs));
#endif
    
    auto elapsed = std::chrono::steady_clock::now() - start;
    
    result.success = (cmd_result.exit_code == 0 && !cmd_result.timed_out);
    result.output = {
        {"stdout", cmd_result.stdout_output},
        {"stderr", cmd_result.stderr_output},
        {"exit_code", cmd_result.exit_code},
        {"timed_out", cmd_result.timed_out},
        {"duration_ms", std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()}
    };
    
    if (!result.success) {
        if (cmd_result.timed_out) {
            result.error = "Command timed out after " + std::to_string(timeout_secs) + " seconds";
        } else {
            result.error = "Command failed with exit code: " + std::to_string(cmd_result.exit_code);
        }
    }
    
    return result;
}

void ShellTool::configure(const nlohmann::json& config) {
    if (config.contains("blocked_commands")) {
        blocked_commands_.clear();
        for (const auto& cmd : config["blocked_commands"]) {
            blocked_commands_.push_back(cmd.get<std::string>());
        }
    }
    
    if (config.contains("allowed_patterns")) {
        allowed_patterns_.clear();
        for (const auto& pattern : config["allowed_patterns"]) {
            allowed_patterns_.emplace_back(pattern.get<std::string>());
        }
    }
    
    if (config.contains("default_timeout")) {
        default_timeout_ = std::chrono::seconds(config["default_timeout"].get<int>());
    }
}

void ShellTool::block_command(const std::string& command) {
    blocked_commands_.push_back(command);
}

void ShellTool::allow_pattern(const std::string& pattern) {
    allowed_patterns_.emplace_back(pattern);
}

}  // namespace coding_agent
