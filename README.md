# Multi-LLM Coding Agent

A production-grade, multi-agent coding assistant system built in **C++20** for maximum performance and memory efficiency.

![C++20](https://img.shields.io/badge/C%2B%2B-20-blue.svg)
![License](https://img.shields.io/badge/License-MIT-green.svg)
![Platform](https://img.shields.io/badge/Platform-Windows%20%7C%20Linux%20%7C%20macOS-lightgrey.svg)

## Features

- **Multi-Agent Architecture**: Specialized agents for code generation, research, and QA
- **LLM Provider Agnostic**: Works with OpenAI, Anthropic, local models (Ollama), and any OpenAI-compatible API
- **Tool Integration**: Git, shell commands, compilers, test runners, web access
- **Production Ready**: Guardrails, audit logging, state management, checkpointing
- **High Performance**: C++20, async execution, memory-efficient design

## Architecture

```
┌───────────────────────────────────────┐
│          CLI / IDE / API Layer        │
└───────────────────────────────────────┘
                    │
                    ▼
┌────────────────────────────────────────────┐
│          Manager / Director Agent          │
│  (Goal decomposition, planning, scheduling)│
└────────────────────────────────────────────┘
          │              │             │
          ▼              ▼             ▼
┌────────────────┐  ┌────────────────┐  ┌──────────────────┐
│ Code Generation│  │ Research Agent │  │ QA & Validation  │
│   Agent        │  │                │  │   Agent          │
└────────────────┘  └────────────────┘  └──────────────────┘
          │               │                │
          ▼               ▼                ▼
┌─────────────────────────────────────────────────────┐
│                   Tooling Layer                     │
│   (Git, CLI, Compiler, Test Runners, Web Agent)     │
└─────────────────────────────────────────────────────┘
                    │
                    ▼
┌─────────────────────────────────────────────────────┐
│               Guardrail & Safety Layer              │
│  (Deterministic policies, type schemas, logging)    │
└─────────────────────────────────────────────────────┘
```

## Quick Start

### Prerequisites

- CMake 3.20+
- C++20 compatible compiler (GCC 11+, Clang 14+, MSVC 2022+)
- SQLite3 development libraries

### Building

```bash
# Clone the repository
git clone https://github.com/yourusername/coding-agent.git
cd coding-agent

# Create build directory
mkdir build && cd build

# Configure
cmake -DCMAKE_BUILD_TYPE=Release ..

# Build
cmake --build . --parallel

# Run tests (optional)
ctest --output-on-failure
```

### Configuration

1. Copy the sample configuration:
```bash
cp config/default.yaml config/local.yaml
```

2. Set your API key:
```bash
export OPENAI_API_KEY=your-api-key
# Or
export ANTHROPIC_API_KEY=your-api-key
```

3. For local models (Ollama):
```bash
# No API key needed, just ensure Ollama is running
ollama serve
```

### Usage

```bash
# Execute a coding task
coding-agent run "Add user authentication to the REST API"

# Generate code
coding-agent generate "Create a Python function to parse CSV files" -o parser.py

# Research documentation
coding-agent research "How to use pandas groupby"

# Run tests
coding-agent test ./src

# Create execution plan (dry run)
coding-agent plan "Refactor the database layer" --dry-run

# Show status
coding-agent status
```

## CLI Commands

| Command | Description |
|---------|-------------|
| `run <goal>` | Execute a coding task end-to-end |
| `plan <goal>` | Generate execution plan without running |
| `generate <desc>` | Generate code from description |
| `research <query>` | Search documentation and APIs |
| `test <path>` | Run or generate tests |
| `validate <path>` | Run linting and type checking |
| `commit` | AI-assisted git commit |
| `config show` | Display current configuration |
| `status` | Show agent status |

## Agents

### Manager Agent
- Central orchestrator
- Decomposes goals into tasks
- Schedules and coordinates other agents
- No direct side effects

### Code Generation Agent
- Produces diff-aware code patches
- Looks up documentation before generating
- Validates syntax
- Tracks changes for rollback

### Research Agent
- Documentation search
- API reference lookup
- Code example finding
- Result caching

### QA Agent
- Unit test generation
- Test execution
- Static analysis (linting)
- Code coverage

## Configuration

The agent is configured via YAML files. Key sections:

```yaml
# LLM Provider
providers:
  - name: openai
    base_url: https://api.openai.com/v1
    api_key: ${OPENAI_API_KEY}
    default_model: gpt-4

active_provider: openai

# Security
security:
  sandbox_enabled: true
  require_confirmation: true
  allowed_paths: [., src, tests]
  blocked_commands: [rm -rf /]
```

## Development

### Project Structure

```
coding-agent/
├── include/coding_agent/     # Public headers
│   ├── core/                 # Core types and utilities
│   ├── agents/               # Agent implementations
│   ├── tools/                # Tool interfaces
│   ├── llm/                  # LLM provider abstraction
│   ├── execution/            # Task graph and scheduler
│   ├── state/                # State management
│   └── guardrails/           # Security policies
├── src/                      # Implementation files
├── tests/                    # Unit and integration tests
├── config/                   # Configuration files
└── docs/                     # Documentation
```

### Adding a New Tool

```cpp
class MyTool : public Tool {
public:
    std::string name() const override { return "my_tool"; }
    std::string description() const override { return "Does something"; }
    
    nlohmann::json input_schema() const override {
        return {
            {"type", "object"},
            {"properties", {{"param", {{"type", "string"}}}}}
        };
    }
    
    ToolResult execute(const nlohmann::json& input,
                       const ExecutionContext& ctx) override {
        // Implementation
        return ToolResult::ok({{"result", "success"}});
    }
};

// Register
ToolRegistry::instance().register_tool(std::make_unique<MyTool>());
```

### Adding a New Agent

```cpp
class MyAgent : public Agent {
public:
    AgentId id() const override { return "my_agent"; }
    AgentType type() const override { return AgentType::kCustom; }
    
    void initialize(const Config& config) override { /* ... */ }
    
    Result<Response, Error> execute(const Request& request) override {
        // Implementation
    }
};

// Register with manager
manager->register_agent(std::make_shared<MyAgent>());
```

## Safety & Guardrails

The agent includes multiple safety mechanisms:

1. **Policy Engine**: Configurable rules for file access, network access, and command execution
2. **Tool Schemas**: Type-validated inputs and outputs
3. **Audit Logging**: Full trace of all actions
4. **Confirmation Prompts**: User approval for dangerous operations
5. **Sandboxing**: Restricted execution environment

## License

MIT License - see [LICENSE](LICENSE) for details.

## Contributing

Contributions are welcome! Please read [CONTRIBUTING.md](CONTRIBUTING.md) first.

## Acknowledgments

- Inspired by modern agent architectures from research (arXiv:2508.11126)
- Built with [nlohmann/json](https://github.com/nlohmann/json), [spdlog](https://github.com/gabime/spdlog), [CLI11](https://github.com/CLIUtils/CLI11)
