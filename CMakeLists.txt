cmake_minimum_required(VERSION 3.20)

project(CodingAgent
    VERSION 1.0.0
    DESCRIPTION "Multi-LLM Coding Agent for Production Use"
    LANGUAGES CXX
)

# ============================================================================
# Build Configuration
# ============================================================================

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Build type defaults to Release
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Options
option(CODING_AGENT_BUILD_TESTS "Build unit and integration tests" ON)
option(CODING_AGENT_BUILD_EXAMPLES "Build example programs" ON)
option(CODING_AGENT_ENABLE_SANITIZERS "Enable address and undefined behavior sanitizers" OFF)

# Compiler warnings
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic -Werror=return-type)
    if(CODING_AGENT_ENABLE_SANITIZERS)
        add_compile_options(-fsanitize=address,undefined)
        add_link_options(-fsanitize=address,undefined)
    endif()
elseif(MSVC)
    add_compile_options(/W4 /permissive-)
    add_definitions(-D_CRT_SECURE_NO_WARNINGS -DNOMINMAX)
endif()

# ============================================================================
# Dependencies via FetchContent
# ============================================================================

include(FetchContent)

# nlohmann/json - Fast, header-only JSON library
FetchContent_Declare(
    json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
)

# spdlog - Fast C++ logging library
FetchContent_Declare(
    spdlog
    GIT_REPOSITORY https://github.com/gabime/spdlog.git
    GIT_TAG v1.13.0
)

# CLI11 - Command line parser
FetchContent_Declare(
    CLI11
    GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
    GIT_TAG v2.4.1
)

# yaml-cpp - YAML parser
FetchContent_Declare(
    yaml-cpp
    GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
    GIT_TAG 0.8.0
)

# cpp-httplib - Header-only HTTP library
FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.15.3
)

# SQLite3 wrapper (sqlite_modern_cpp)
FetchContent_Declare(
    sqlite_modern_cpp
    GIT_REPOSITORY https://github.com/SqliteModernCpp/sqlite_modern_cpp.git
    GIT_TAG v3.2
)

# Google Test for testing
if(CODING_AGENT_BUILD_TESTS)
    FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.14.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif()

# Fetch all dependencies
FetchContent_MakeAvailable(json spdlog CLI11 yaml-cpp httplib)

if(CODING_AGENT_BUILD_TESTS)
    FetchContent_MakeAvailable(googletest)
    enable_testing()
endif()

# Find SQLite3 (system dependency)
find_package(SQLite3 REQUIRED)

# ============================================================================
# Core Library
# ============================================================================

set(CORE_SOURCES
    src/core/config.cpp
    src/core/logger.cpp
    src/core/result.cpp
)

set(AGENT_SOURCES
    src/agents/agent.cpp
    src/agents/manager_agent.cpp
    src/agents/codegen_agent.cpp
    src/agents/research_agent.cpp
    src/agents/qa_agent.cpp
)

set(TOOL_SOURCES
    src/tools/tool.cpp
    src/tools/tool_registry.cpp
    src/tools/git_tool.cpp
    src/tools/shell_tool.cpp
    src/tools/compiler_tool.cpp
    src/tools/test_runner_tool.cpp
    src/tools/web_tool.cpp
)

set(LLM_SOURCES
    src/llm/provider.cpp
    src/llm/generic_provider.cpp
    src/llm/prompt_template.cpp
)

set(EXECUTION_SOURCES
    src/execution/task_graph.cpp
    src/execution/scheduler.cpp
    src/execution/workflow.cpp
)

set(STATE_SOURCES
    src/state/state_manager.cpp
    src/state/working_memory.cpp
    src/state/long_term_memory.cpp
    src/state/checkpoint.cpp
)

set(GUARDRAIL_SOURCES
    src/guardrails/policy_engine.cpp
    src/guardrails/error_handler.cpp
    src/guardrails/audit_logger.cpp
)

add_library(coding_agent_lib STATIC
    ${CORE_SOURCES}
    ${AGENT_SOURCES}
    ${TOOL_SOURCES}
    ${LLM_SOURCES}
    ${EXECUTION_SOURCES}
    ${STATE_SOURCES}
    ${GUARDRAIL_SOURCES}
)

target_include_directories(coding_agent_lib
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(coding_agent_lib
    PUBLIC
        nlohmann_json::nlohmann_json
        spdlog::spdlog
        yaml-cpp::yaml-cpp
        SQLite::SQLite3
    PRIVATE
        httplib::httplib
)

# Platform-specific threading
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(coding_agent_lib PUBLIC pthread)
endif()

# ============================================================================
# CLI Executable
# ============================================================================

add_executable(coding-agent src/main.cpp)

target_link_libraries(coding-agent
    PRIVATE
        coding_agent_lib
        CLI11::CLI11
)

# ============================================================================
# Tests
# ============================================================================

if(CODING_AGENT_BUILD_TESTS)
    add_subdirectory(tests)
endif()

# ============================================================================
# Examples
# ============================================================================

if(CODING_AGENT_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ============================================================================
# Installation
# ============================================================================

include(GNUInstallDirs)

install(TARGETS coding-agent coding_agent_lib
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(DIRECTORY config/
    DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/coding-agent
)

# ============================================================================
# Package Configuration
# ============================================================================

message(STATUS "")
message(STATUS "CodingAgent Configuration:")
message(STATUS "  Version:        ${PROJECT_VERSION}")
message(STATUS "  Build type:     ${CMAKE_BUILD_TYPE}")
message(STATUS "  C++ Standard:   ${CMAKE_CXX_STANDARD}")
message(STATUS "  Compiler:       ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Build tests:    ${CODING_AGENT_BUILD_TESTS}")
message(STATUS "  Build examples: ${CODING_AGENT_BUILD_EXAMPLES}")
message(STATUS "  Sanitizers:     ${CODING_AGENT_ENABLE_SANITIZERS}")
message(STATUS "")
