/**
 * @file prompt_template.hpp
 * @brief Prompt template system for LLM interactions
 * 
 * Provides structured prompt templates with variable substitution,
 * schema validation, and few-shot example support.
 */

#ifndef CODING_AGENT_LLM_PROMPT_TEMPLATE_HPP
#define CODING_AGENT_LLM_PROMPT_TEMPLATE_HPP

#include <optional>
#include <regex>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/core/result.hpp"
#include "coding_agent/llm/provider.hpp"

namespace coding_agent {

/**
 * @brief Variable in a prompt template
 */
struct TemplateVariable {
    std::string name;
    std::string description;
    std::string type = "string";  // string, number, boolean, array, object
    bool required = true;
    std::optional<nlohmann::json> default_value;
    std::optional<nlohmann::json> schema;  // JSON Schema for validation

    [[nodiscard]] nlohmann::json to_json() const;
    static TemplateVariable from_json(const nlohmann::json& j);
};

/**
 * @brief Few-shot example for prompts
 */
struct FewShotExample {
    std::string input;
    std::string output;
    std::optional<std::string> explanation;

    [[nodiscard]] nlohmann::json to_json() const;
    static FewShotExample from_json(const nlohmann::json& j);
};

/**
 * @brief Prompt template with variable substitution
 * 
 * Supports:
 * - Variable substitution using {{variable_name}} syntax
 * - Default values
 * - Type validation
 * - Few-shot examples
 * - System/user message generation
 * 
 * Example usage:
 * @code
 * PromptTemplate tmpl;
 * tmpl.set_system("You are a helpful coding assistant.");
 * tmpl.set_user(R"(
 *     Analyze the following code and identify potential bugs:
 *     
 *     ```{{language}}
 *     {{code}}
 *     ```
 *     
 *     Provide your analysis in JSON format.
 * )");
 * 
 * tmpl.add_variable({"language", "Programming language", "string", true});
 * tmpl.add_variable({"code", "Code to analyze", "string", true});
 * 
 * auto messages = tmpl.render({
 *     {"language", "python"},
 *     {"code", "def foo():\n    return bar"}
 * });
 * @endcode
 */
class PromptTemplate {
public:
    PromptTemplate() = default;
    explicit PromptTemplate(const std::string& name);

    // ========================================================================
    // Template Definition
    // ========================================================================

    /**
     * @brief Set template name
     */
    void set_name(const std::string& name) { name_ = name; }

    /**
     * @brief Set description
     */
    void set_description(const std::string& description) { 
        description_ = description; 
    }

    /**
     * @brief Set system message template
     */
    void set_system(const std::string& system_template) {
        system_template_ = system_template;
    }

    /**
     * @brief Set user message template
     */
    void set_user(const std::string& user_template) {
        user_template_ = user_template;
    }

    /**
     * @brief Set assistant message template (for priming)
     */
    void set_assistant(const std::string& assistant_template) {
        assistant_template_ = assistant_template;
    }

    // ========================================================================
    // Variables
    // ========================================================================

    /**
     * @brief Add a template variable
     */
    void add_variable(const TemplateVariable& var);

    /**
     * @brief Get all variables
     */
    [[nodiscard]] const std::vector<TemplateVariable>& variables() const {
        return variables_;
    }

    /**
     * @brief Check if variable exists
     */
    [[nodiscard]] bool has_variable(const std::string& name) const;

    /**
     * @brief Get variable schema
     */
    [[nodiscard]] nlohmann::json get_variables_schema() const;

    // ========================================================================
    // Few-Shot Examples
    // ========================================================================

    /**
     * @brief Add a few-shot example
     */
    void add_example(const FewShotExample& example);

    /**
     * @brief Add examples from JSON array
     */
    void add_examples(const nlohmann::json& examples);

    /**
     * @brief Get all examples
     */
    [[nodiscard]] const std::vector<FewShotExample>& examples() const {
        return examples_;
    }

    /**
     * @brief Clear all examples
     */
    void clear_examples() { examples_.clear(); }

    // ========================================================================
    // Rendering
    // ========================================================================

    /**
     * @brief Render template with variables
     * 
     * @param variables Map of variable name to value
     * @return Vector of chat messages ready for LLM
     */
    [[nodiscard]] Result<std::vector<ChatMessage>, std::string> render(
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    /**
     * @brief Render template with JSON object
     */
    [[nodiscard]] Result<std::vector<ChatMessage>, std::string> render(
        const nlohmann::json& variables) const;

    /**
     * @brief Render just the system message
     */
    [[nodiscard]] Result<std::string, std::string> render_system(
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    /**
     * @brief Render just the user message  
     */
    [[nodiscard]] Result<std::string, std::string> render_user(
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    // ========================================================================
    // Validation
    // ========================================================================

    /**
     * @brief Validate variables against schema
     */
    [[nodiscard]] Result<void, std::string> validate(
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    /**
     * @brief Get missing required variables
     */
    [[nodiscard]] std::vector<std::string> get_missing_variables(
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    // ========================================================================
    // Serialization
    // ========================================================================

    /**
     * @brief Convert to JSON
     */
    [[nodiscard]] nlohmann::json to_json() const;

    /**
     * @brief Load from JSON
     */
    static PromptTemplate from_json(const nlohmann::json& j);

    /**
     * @brief Load from YAML file
     */
    static Result<PromptTemplate, std::string> load_from_file(
        const std::filesystem::path& path);

    /**
     * @brief Save to file
     */
    Result<void, std::string> save_to_file(
        const std::filesystem::path& path) const;

    // ========================================================================
    // Accessors
    // ========================================================================

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const std::string& description() const { return description_; }
    [[nodiscard]] const std::string& system_template() const { return system_template_; }
    [[nodiscard]] const std::string& user_template() const { return user_template_; }

private:
    std::string name_;
    std::string description_;
    std::string system_template_;
    std::string user_template_;
    std::string assistant_template_;
    std::vector<TemplateVariable> variables_;
    std::vector<FewShotExample> examples_;

    /**
     * @brief Substitute variables in template string
     */
    [[nodiscard]] Result<std::string, std::string> substitute(
        const std::string& template_str,
        const std::unordered_map<std::string, nlohmann::json>& variables) const;

    /**
     * @brief Convert JSON value to string
     */
    [[nodiscard]] static std::string json_to_string(const nlohmann::json& value);

    /**
     * @brief Extract variable names from template
     */
    [[nodiscard]] static std::vector<std::string> extract_variables(
        const std::string& template_str);
};

// ============================================================================
// Prompt Template Registry
// ============================================================================

/**
 * @brief Registry for prompt templates
 */
class PromptRegistry {
public:
    /**
     * @brief Get singleton instance
     */
    static PromptRegistry& instance();

    /**
     * @brief Register a template
     */
    void register_template(const std::string& name, PromptTemplate tmpl);

    /**
     * @brief Get a template by name
     */
    [[nodiscard]] std::optional<PromptTemplate> get(const std::string& name) const;

    /**
     * @brief Check if template exists
     */
    [[nodiscard]] bool has(const std::string& name) const;

    /**
     * @brief Get all template names
     */
    [[nodiscard]] std::vector<std::string> list() const;

    /**
     * @brief Load templates from directory
     */
    Result<int, std::string> load_from_directory(
        const std::filesystem::path& dir);

private:
    PromptRegistry() = default;
    std::unordered_map<std::string, PromptTemplate> templates_;
};

// ============================================================================
// Built-in Templates
// ============================================================================

namespace prompts {

/**
 * @brief Code generation prompt template
 */
PromptTemplate code_generation();

/**
 * @brief Code review prompt template
 */
PromptTemplate code_review();

/**
 * @brief Bug fixing prompt template
 */
PromptTemplate bug_fix();

/**
 * @brief Documentation generation prompt template
 */
PromptTemplate documentation();

/**
 * @brief Test generation prompt template
 */
PromptTemplate test_generation();

/**
 * @brief Task planning prompt template
 */
PromptTemplate task_planning();

}  // namespace prompts

}  // namespace coding_agent

#endif  // CODING_AGENT_LLM_PROMPT_TEMPLATE_HPP
