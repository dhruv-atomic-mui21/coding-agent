# Source directory CMakeLists.txt

# Core library
add_library(coding_agent_core
    core/config.cpp
)

target_include_directories(coding_agent_core PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_core PUBLIC
    nlohmann_json::nlohmann_json
    yaml-cpp::yaml-cpp
    spdlog::spdlog
)

# Tools library
add_library(coding_agent_tools
    tools/tool_registry.cpp
    tools/shell_tool.cpp
    tools/git_tool.cpp
    tools/web_tool.cpp
)

target_include_directories(coding_agent_tools PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_tools PUBLIC
    coding_agent_core
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    CURL::libcurl
)

# LLM library
add_library(coding_agent_llm
    llm/generic_provider.cpp
)

target_include_directories(coding_agent_llm PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_llm PUBLIC
    coding_agent_core
    nlohmann_json::nlohmann_json
    spdlog::spdlog
    CURL::libcurl
)

# Agents library
add_library(coding_agent_agents
    agents/agent.cpp
    agents/manager_agent.cpp
    agents/codegen_agent.cpp
    agents/research_agent.cpp
    agents/qa_agent.cpp
)

target_include_directories(coding_agent_agents PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_agents PUBLIC
    coding_agent_core
    coding_agent_tools
    coding_agent_llm
    spdlog::spdlog
)

# Execution library
add_library(coding_agent_execution
    execution/task_graph.cpp
    execution/scheduler.cpp
)

target_include_directories(coding_agent_execution PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_execution PUBLIC
    coding_agent_core
    spdlog::spdlog
)

# State library
add_library(coding_agent_state
    state/state_manager.cpp
)

target_include_directories(coding_agent_state PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_state PUBLIC
    coding_agent_core
    SQLite::SQLite3
    spdlog::spdlog
)

# Guardrails library
add_library(coding_agent_guardrails
    guardrails/policy_engine.cpp
)

target_include_directories(coding_agent_guardrails PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)

target_link_libraries(coding_agent_guardrails PUBLIC
    coding_agent_core
    spdlog::spdlog
)

# Main executable
add_executable(coding-agent
    main.cpp
)

target_link_libraries(coding-agent PRIVATE
    coding_agent_core
    coding_agent_tools
    coding_agent_llm
    coding_agent_agents
    coding_agent_execution
    coding_agent_state
    coding_agent_guardrails
    CLI11::CLI11
    spdlog::spdlog
)

# Install targets
install(TARGETS coding-agent
    RUNTIME DESTINATION bin
)

install(DIRECTORY ${PROJECT_SOURCE_DIR}/include/
    DESTINATION include
)

install(FILES ${PROJECT_SOURCE_DIR}/config/default.yaml
    DESTINATION share/coding-agent/config
)
