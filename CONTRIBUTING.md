# Contributing to Multi-LLM Coding Agent

Thank you for your interest in contributing! This document provides guidelines and information for contributors.

## Getting Started

1. Fork the repository
2. Clone your fork locally
3. Create a feature branch: `git checkout -b feature/my-feature`
4. Make your changes
5. Run tests: `ctest --output-on-failure`
6. Commit your changes: `git commit -m "Add my feature"`
7. Push to your fork: `git push origin feature/my-feature`
8. Create a Pull Request

## Code Style

We follow the [Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html) with these conventions:

- **Functions and variables**: `snake_case`
- **Classes and types**: `PascalCase`
- **Constants and enums**: `kPascalCase`
- **Private members**: Trailing underscore (e.g., `member_`)

### Formatting

- Use 4-space indentation
- Maximum line length: 100 characters
- Use `clang-format` with the provided `.clang-format` file

## Architecture Guidelines

### Adding a New Tool

1. Create header in `include/coding_agent/tools/my_tool.hpp`
2. Inherit from `Tool` base class
3. Implement required virtual methods:
   - `name()` - Unique tool identifier
   - `description()` - Human-readable description
   - `input_schema()` - JSON Schema for inputs
   - `execute()` - Tool logic
4. Register in `ToolRegistry::register_builtin_tools()`

### Adding a New Agent

1. Create header in `include/coding_agent/agents/my_agent.hpp`
2. Inherit from `Agent` base class
3. Implement required virtual methods:
   - `id()` - Unique agent identifier
   - `type()` - Agent type enum
   - `initialize()` - Setup logic
   - `execute()` - Request handling
4. Register with the Manager agent

### Adding a New LLM Provider

1. Inherit from `LLMProvider` base class
2. Implement completion methods
3. Add configuration parsing in `Config::load_from_file()`

## Testing

- Write unit tests for new functionality
- Place tests in the `tests/` directory
- Use Google Test framework
- Aim for 80%+ code coverage

### Running Tests

```bash
cd build
cmake .. -DBUILD_TESTING=ON
cmake --build .
ctest --output-on-failure
```

## Pull Request Guidelines

- Keep PRs focused on a single feature or fix
- Update documentation as needed
- Add tests for new functionality
- Ensure CI passes
- Request review from maintainers

## Reporting Issues

When reporting bugs, please include:

- OS and compiler version
- Steps to reproduce
- Expected vs actual behavior
- Relevant logs or error messages

## Questions?

Open a GitHub Discussion for questions or feature ideas.
