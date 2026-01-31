/**
 * @file main.cpp
 * @brief CLI entry point for the Coding Agent
 * 
 * Command-line interface for interacting with the multi-agent system.
 */

#include <iostream>
#include <string>
#include <filesystem>

#include <CLI/CLI.hpp>
#include <spdlog/spdlog.h>

#include "coding_agent/core/config.hpp"
#include "coding_agent/core/logger.hpp"
#include "coding_agent/core/types.hpp"
#include "coding_agent/agents/manager_agent.hpp"
#include "coding_agent/agents/codegen_agent.hpp"
#include "coding_agent/agents/research_agent.hpp"
#include "coding_agent/agents/qa_agent.hpp"
#include "coding_agent/llm/generic_provider.hpp"
#include "coding_agent/tools/tool_registry.hpp"
#include "coding_agent/state/state_manager.hpp"
#include "coding_agent/guardrails/policy_engine.hpp"

namespace fs = std::filesystem;

using namespace coding_agent;

// ============================================================================
// CLI Application
// ============================================================================

class CodingAgentCLI {
public:
    CodingAgentCLI() = default;

    int run(int argc, char* argv[]) {
        CLI::App app{"Coding Agent - Multi-LLM Coding Assistant"};
        app.set_version_flag("--version", "1.0.0");

        // ====================================================================
        // Global Options
        // ====================================================================

        std::string config_path = "config/default.yaml";
        app.add_option("-c,--config", config_path, "Configuration file path")
            ->check(CLI::ExistingFile);

        std::string provider_url;
        app.add_option("--provider-url", provider_url, 
            "LLM provider URL (e.g., https://api.openai.com/v1)");

        std::string api_key;
        app.add_option("--api-key", api_key, "LLM API key");

        std::string model;
        app.add_option("-m,--model", model, "Model to use");

        bool verbose = false;
        app.add_flag("-v,--verbose", verbose, "Enable verbose logging");

        bool dry_run = false;
        app.add_flag("--dry-run", dry_run, "Show what would be done without executing");

        bool audit = false;
        app.add_flag("--audit", audit, "Enable full audit logging");

        // ====================================================================
        // Subcommands
        // ====================================================================

        // --- run ---
        auto run_cmd = app.add_subcommand("run", "Execute a coding task");
        std::string goal;
        run_cmd->add_option("goal", goal, "Goal to accomplish")->required();
        
        std::string context_file;
        run_cmd->add_option("--context", context_file, "Context file (JSON)");

        run_cmd->callback([&]() {
            execute_run(goal, context_file, dry_run);
        });

        // --- plan ---
        auto plan_cmd = app.add_subcommand("plan", "Generate execution plan");
        std::string plan_goal;
        plan_cmd->add_option("goal", plan_goal, "Goal to plan")->required();

        std::string plan_output;
        plan_cmd->add_option("-o,--output", plan_output, "Output file for plan");

        plan_cmd->callback([&]() {
            execute_plan(plan_goal, plan_output);
        });

        // --- validate ---
        auto validate_cmd = app.add_subcommand("validate", "Run validation on code");
        std::string validate_path = ".";
        validate_cmd->add_option("path", validate_path, "Path to validate");

        validate_cmd->callback([&]() {
            execute_validate(validate_path);
        });

        // --- commit ---
        auto commit_cmd = app.add_subcommand("commit", "AI-assisted commit");
        bool commit_all = false;
        commit_cmd->add_flag("-a,--all", commit_all, "Stage all changes");

        std::string commit_msg;
        commit_cmd->add_option("-m,--message", commit_msg, 
            "Custom message (AI generates if not provided)");

        commit_cmd->callback([&]() {
            execute_commit(commit_all, commit_msg);
        });

        // --- generate ---
        auto gen_cmd = app.add_subcommand("generate", "Generate code");
        std::string gen_desc;
        gen_cmd->add_option("description", gen_desc, "Code description")->required();

        std::string gen_output;
        gen_cmd->add_option("-o,--output", gen_output, "Output file");

        std::string gen_lang;
        gen_cmd->add_option("-l,--language", gen_lang, "Programming language");

        gen_cmd->callback([&]() {
            execute_generate(gen_desc, gen_output, gen_lang);
        });

        // --- research ---
        auto research_cmd = app.add_subcommand("research", "Research documentation");
        std::string query;
        research_cmd->add_option("query", query, "Search query")->required();

        research_cmd->callback([&]() {
            execute_research(query);
        });

        // --- test ---
        auto test_cmd = app.add_subcommand("test", "Generate or run tests");
        std::string test_path = ".";
        test_cmd->add_option("path", test_path, "Path to test");

        bool test_generate = false;
        test_cmd->add_flag("-g,--generate", test_generate, "Generate tests");

        test_cmd->callback([&]() {
            execute_test(test_path, test_generate);
        });

        // --- config ---
        auto config_cmd = app.add_subcommand("config", "Manage configuration");
        auto config_show = config_cmd->add_subcommand("show", "Show current config");
        config_show->callback([&]() {
            show_config();
        });

        auto config_init = config_cmd->add_subcommand("init", "Initialize config");
        config_init->callback([&]() {
            init_config();
        });

        // --- status ---
        auto status_cmd = app.add_subcommand("status", "Show agent status");
        status_cmd->callback([&]() {
            show_status();
        });

        // ====================================================================
        // Parse and Run
        // ====================================================================

        app.require_subcommand(1);

        try {
            app.parse(argc, argv);
        } catch (const CLI::ParseError& e) {
            return app.exit(e);
        }

        // Initialize based on global options
        if (!initialize(config_path, provider_url, api_key, model, verbose, audit)) {
            return 1;
        }

        return 0;
    }

private:
    Config config_;
    std::shared_ptr<LLMProvider> llm_provider_;
    std::shared_ptr<ManagerAgent> manager_;
    std::shared_ptr<StateManager> state_manager_;
    bool initialized_ = false;

    // ========================================================================
    // Initialization
    // ========================================================================

    bool initialize(
        const std::string& config_path,
        const std::string& provider_url,
        const std::string& api_key,
        const std::string& model,
        bool verbose,
        bool audit) 
    {
        // Load configuration
        if (fs::exists(config_path)) {
            auto result = Config::load_from_file(config_path);
            if (result.is_ok()) {
                config_ = result.unwrap();
            } else {
                std::cerr << "Warning: Failed to load config: " 
                          << result.error() << std::endl;
                config_ = Config::load_defaults();
            }
        } else {
            config_ = Config::load_defaults();
        }

        // Override with CLI options
        if (!provider_url.empty()) {
            LLMProviderConfig provider_config;
            provider_config.name = "cli";
            provider_config.base_url = provider_url;
            provider_config.api_key = api_key.empty() 
                ? Config::get_env("LLM_API_KEY") 
                : api_key;
            provider_config.default_model = model;
            config_.providers.push_back(provider_config);
            config_.active_provider = "cli";
        }

        // Initialize logging
        if (verbose) {
            config_.logging.level = "debug";
        }
        if (audit) {
            config_.security.audit_logging = true;
        }
        Logger::initialize(config_.logging);

        // Initialize state manager
        state_manager_ = std::make_shared<StateManager>(config_.storage);
        auto state_result = state_manager_->initialize();
        if (state_result.is_err()) {
            LOG_ERROR("Failed to initialize state manager: {}", 
                      state_result.error());
            return false;
        }

        // Initialize LLM provider
        if (auto provider = config_.get_active_provider()) {
            auto resolved_key = Config::resolve_env_vars(provider->api_key);
            llm_provider_ = GenericLLMProvider::create(
                provider->base_url,
                resolved_key
            );
            LOG_INFO("Using LLM provider: {} ({})", 
                     provider->name, provider->base_url);
        } else {
            LOG_WARN("No LLM provider configured");
        }

        // Register tools
        ToolRegistry::instance().register_builtin_tools();

        // Load policies
        global_policy_engine().load_from_config(config_.security);

        // Initialize manager agent
        manager_ = std::make_shared<ManagerAgent>();
        manager_->set_llm_provider(llm_provider_);
        manager_->set_state_manager(state_manager_);
        manager_->initialize(config_);

        // Register specialized agents
        auto codegen = std::make_shared<CodeGenAgent>();
        codegen->set_llm_provider(llm_provider_);
        codegen->initialize(config_);
        manager_->register_agent(codegen);

        auto research = std::make_shared<ResearchAgent>();
        research->set_llm_provider(llm_provider_);
        research->initialize(config_);
        manager_->register_agent(research);

        auto qa = std::make_shared<QAAgent>();
        qa->set_llm_provider(llm_provider_);
        qa->initialize(config_);
        manager_->register_agent(qa);

        initialized_ = true;
        return true;
    }

    // ========================================================================
    // Command Handlers
    // ========================================================================

    void execute_run(
        const std::string& goal,
        const std::string& context_file,
        bool dry_run) 
    {
        LOG_INFO("Executing goal: {}", goal);

        nlohmann::json context = {};
        if (!context_file.empty() && fs::exists(context_file)) {
            std::ifstream f(context_file);
            context = nlohmann::json::parse(f);
        }

        // Add working directory context
        context["working_dir"] = fs::current_path().string();

        if (dry_run) {
            auto plan_result = manager_->create_plan(goal, context);
            if (plan_result.is_ok()) {
                auto plan = plan_result.unwrap();
                std::cout << "\n=== Execution Plan (Dry Run) ===" << std::endl;
                std::cout << plan.to_json().dump(2) << std::endl;
            } else {
                std::cerr << "Failed to create plan: " 
                          << plan_result.error().message << std::endl;
            }
        } else {
            auto result = manager_->run(goal, context);
            if (result.is_ok()) {
                std::cout << "\n=== Result ===" << std::endl;
                std::cout << result.unwrap().dump(2) << std::endl;
            } else {
                std::cerr << "Execution failed: " 
                          << result.error().message << std::endl;
            }
        }
    }

    void execute_plan(const std::string& goal, const std::string& output) {
        LOG_INFO("Creating plan for: {}", goal);

        auto result = manager_->create_plan(goal);
        if (result.is_ok()) {
            auto plan = result.unwrap();
            auto json = plan.to_json();

            if (!output.empty()) {
                std::ofstream f(output);
                f << json.dump(2);
                std::cout << "Plan saved to: " << output << std::endl;
            } else {
                std::cout << json.dump(2) << std::endl;
            }
        } else {
            std::cerr << "Failed to create plan: " 
                      << result.error().message << std::endl;
        }
    }

    void execute_validate(const std::string& path) {
        LOG_INFO("Validating: {}", path);

        Request req = Request::create("validate");
        req.parameters = {
            {"path", path}
        };

        auto qa_agent = manager_->get_agent("qa");
        if (qa_agent) {
            auto result = qa_agent->execute(req);
            if (result.is_ok()) {
                auto response = result.unwrap();
                std::cout << response.to_json().dump(2) << std::endl;
            } else {
                std::cerr << "Validation failed: " 
                          << result.error().message << std::endl;
            }
        } else {
            std::cerr << "QA agent not available" << std::endl;
        }
    }

    void execute_commit(bool all, const std::string& message) {
        LOG_INFO("Creating commit...");
        // Implementation would use git tool and LLM for message generation
        std::cout << "Commit functionality coming soon!" << std::endl;
    }

    void execute_generate(
        const std::string& description,
        const std::string& output,
        const std::string& language) 
    {
        LOG_INFO("Generating code: {}", description);

        Request req = Request::create("generate");
        req.parameters = {
            {"description", description},
            {"language", language.empty() ? "python" : language}
        };
        if (!output.empty()) {
            req.parameters["output_path"] = output;
        }

        auto codegen_agent = manager_->get_agent("codegen");
        if (codegen_agent) {
            auto result = codegen_agent->execute(req);
            if (result.is_ok()) {
                auto response = result.unwrap();
                if (output.empty()) {
                    // Print to stdout
                    std::cout << response.data()["code"].get<std::string>() 
                              << std::endl;
                } else {
                    std::cout << "Code generated and saved to: " 
                              << output << std::endl;
                }
            } else {
                std::cerr << "Generation failed: " 
                          << result.error().message << std::endl;
            }
        } else {
            std::cerr << "CodeGen agent not available" << std::endl;
        }
    }

    void execute_research(const std::string& query) {
        LOG_INFO("Researching: {}", query);

        Request req = Request::create("search");
        req.parameters = {{"query", query}};

        auto research_agent = manager_->get_agent("research");
        if (research_agent) {
            auto result = research_agent->execute(req);
            if (result.is_ok()) {
                auto response = result.unwrap();
                std::cout << response.data()["summary"].get<std::string>() 
                          << std::endl;
            } else {
                std::cerr << "Research failed: " 
                          << result.error().message << std::endl;
            }
        } else {
            std::cerr << "Research agent not available" << std::endl;
        }
    }

    void execute_test(const std::string& path, bool generate) {
        LOG_INFO("Testing: {}", path);

        Request req = Request::create(generate ? "generate_tests" : "run_tests");
        req.parameters = {{"path", path}};

        auto qa_agent = manager_->get_agent("qa");
        if (qa_agent) {
            auto result = qa_agent->execute(req);
            if (result.is_ok()) {
                auto response = result.unwrap();
                std::cout << response.to_json().dump(2) << std::endl;
            } else {
                std::cerr << "Test operation failed: " 
                          << result.error().message << std::endl;
            }
        } else {
            std::cerr << "QA agent not available" << std::endl;
        }
    }

    void show_config() {
        std::cout << config_.to_json().dump(2) << std::endl;
    }

    void init_config() {
        fs::create_directories("config");
        auto default_config = Config::load_defaults();
        auto result = default_config.save_to_file("config/default.yaml");
        if (result.is_ok()) {
            std::cout << "Configuration initialized at config/default.yaml" 
                      << std::endl;
        } else {
            std::cerr << "Failed to create config: " 
                      << result.error() << std::endl;
        }
    }

    void show_status() {
        std::cout << "\n=== Coding Agent Status ===" << std::endl;
        std::cout << "Initialized: " << (initialized_ ? "Yes" : "No") << std::endl;
        std::cout << "LLM Provider: " 
                  << (llm_provider_ ? llm_provider_->name() : "None") << std::endl;
        
        if (manager_) {
            auto agents = manager_->get_agents();
            std::cout << "Registered Agents: " << agents.size() << std::endl;
            for (const auto& agent : agents) {
                std::cout << "  - " << agent->name() << " (" 
                          << agent->id() << ")" << std::endl;
            }
        }

        auto& registry = ToolRegistry::instance();
        auto tools = registry.get_tool_names();
        std::cout << "Available Tools: " << tools.size() << std::endl;
        for (const auto& tool : tools) {
            std::cout << "  - " << tool << std::endl;
        }

        std::cout << std::endl;
    }
};

// ============================================================================
// Main Entry Point
// ============================================================================

int main(int argc, char* argv[]) {
    try {
        CodingAgentCLI cli;
        return cli.run(argc, argv);
    } catch (const std::exception& e) {
        std::cerr << "Fatal error: " << e.what() << std::endl;
        return 1;
    }
}
