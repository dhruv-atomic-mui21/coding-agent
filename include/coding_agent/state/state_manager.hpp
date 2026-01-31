/**
 * @file state_manager.hpp
 * @brief State management system
 * 
 * Unified state management including working memory,
 * long-term memory, and checkpointing.
 */

#ifndef CODING_AGENT_STATE_STATE_MANAGER_HPP
#define CODING_AGENT_STATE_STATE_MANAGER_HPP

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "coding_agent/core/config.hpp"
#include "coding_agent/core/result.hpp"
#include "coding_agent/core/types.hpp"

namespace coding_agent {

// ============================================================================
// Working Memory
// ============================================================================

/**
 * @brief Entry in working memory
 */
struct MemoryEntry {
    std::string key;
    nlohmann::json value;
    std::chrono::system_clock::time_point created_at;
    std::chrono::system_clock::time_point accessed_at;
    int access_count = 0;
    std::optional<std::chrono::seconds> ttl;  // Time to live

    [[nodiscard]] bool is_expired() const;
    [[nodiscard]] nlohmann::json to_json() const;
    static MemoryEntry from_json(const nlohmann::json& j);
};

/**
 * @brief Working memory for current context
 * 
 * Short-term storage for:
 * - Current task context
 * - Recent conversation history
 * - Active file contents
 * - Intermediate results
 */
class WorkingMemory {
public:
    WorkingMemory() = default;

    /**
     * @brief Store a value
     */
    void set(const std::string& key, nlohmann::json value,
             std::optional<std::chrono::seconds> ttl = std::nullopt);

    /**
     * @brief Get a value
     */
    [[nodiscard]] std::optional<nlohmann::json> get(const std::string& key);

    /**
     * @brief Check if key exists
     */
    [[nodiscard]] bool has(const std::string& key) const;

    /**
     * @brief Remove a key
     */
    bool remove(const std::string& key);

    /**
     * @brief Clear all entries
     */
    void clear();

    /**
     * @brief Get all keys
     */
    [[nodiscard]] std::vector<std::string> keys() const;

    /**
     * @brief Get size
     */
    [[nodiscard]] size_t size() const { return entries_.size(); }

    /**
     * @brief Prune expired entries
     */
    int prune_expired();

    /**
     * @brief Export to JSON
     */
    [[nodiscard]] nlohmann::json to_json() const;

    /**
     * @brief Import from JSON
     */
    void from_json(const nlohmann::json& j);

private:
    std::unordered_map<std::string, MemoryEntry> entries_;
    mutable std::mutex mutex_;
};

// ============================================================================
// Long-Term Memory (SQLite + Vector)
// ============================================================================

/**
 * @brief Memory item for long-term storage
 */
struct LongTermMemoryItem {
    std::string id;
    std::string content;
    std::string type;  // code, conversation, document, etc.
    std::vector<float> embedding;
    nlohmann::json metadata;
    std::chrono::system_clock::time_point created_at;
    std::chrono::system_clock::time_point updated_at;

    [[nodiscard]] nlohmann::json to_json() const;
    static LongTermMemoryItem from_json(const nlohmann::json& j);
};

/**
 * @brief Search result from long-term memory
 */
struct MemorySearchResult {
    LongTermMemoryItem item;
    double similarity_score;
};

/**
 * @brief Long-term memory with vector search (SQLite + vector extensions)
 * 
 * Persistent storage for:
 * - Past workflow results
 * - Code snippets
 * - Conversation history
 * - Learned patterns
 */
class LongTermMemory {
public:
    explicit LongTermMemory(const std::filesystem::path& db_path);
    ~LongTermMemory();

    /**
     * @brief Initialize the database
     */
    Result<void, std::string> initialize();

    /**
     * @brief Store an item
     */
    Result<std::string, std::string> store(
        const std::string& content,
        const std::string& type,
        const nlohmann::json& metadata = {},
        const std::vector<float>& embedding = {});

    /**
     * @brief Update an item
     */
    Result<void, std::string> update(
        const std::string& id,
        const std::string& content,
        const nlohmann::json& metadata = {});

    /**
     * @brief Get item by ID
     */
    [[nodiscard]] std::optional<LongTermMemoryItem> get(const std::string& id);

    /**
     * @brief Delete an item
     */
    Result<void, std::string> remove(const std::string& id);

    /**
     * @brief Search by text
     */
    [[nodiscard]] std::vector<LongTermMemoryItem> search_text(
        const std::string& query,
        int limit = 10,
        const std::string& type_filter = "");

    /**
     * @brief Search by vector similarity
     */
    [[nodiscard]] std::vector<MemorySearchResult> search_vector(
        const std::vector<float>& query_embedding,
        int limit = 10,
        double min_similarity = 0.5);

    /**
     * @brief Get items by type
     */
    [[nodiscard]] std::vector<LongTermMemoryItem> get_by_type(
        const std::string& type,
        int limit = 100);

    /**
     * @brief Get recent items
     */
    [[nodiscard]] std::vector<LongTermMemoryItem> get_recent(
        int limit = 100);

    /**
     * @brief Count items
     */
    [[nodiscard]] int count(const std::string& type_filter = "") const;

    /**
     * @brief Clear all items
     */
    void clear();

    /**
     * @brief Compact database
     */
    void compact();

private:
    std::filesystem::path db_path_;
    class Impl;
    std::unique_ptr<Impl> impl_;
};

// ============================================================================
// Checkpoint
// ============================================================================

/**
 * @brief Checkpoint for state serialization
 */
class Checkpoint {
public:
    Checkpoint() = default;
    explicit Checkpoint(const std::string& name);

    /**
     * @brief Set a value
     */
    void set(const std::string& key, nlohmann::json value);

    /**
     * @brief Get a value
     */
    [[nodiscard]] std::optional<nlohmann::json> get(const std::string& key) const;

    /**
     * @brief Check if key exists
     */
    [[nodiscard]] bool has(const std::string& key) const;

    /**
     * @brief Get all keys
     */
    [[nodiscard]] std::vector<std::string> keys() const;

    /**
     * @brief Get checkpoint name
     */
    [[nodiscard]] const std::string& name() const { return name_; }

    /**
     * @brief Get creation time
     */
    [[nodiscard]] std::chrono::system_clock::time_point created_at() const {
        return created_at_;
    }

    /**
     * @brief Convert to JSON
     */
    [[nodiscard]] nlohmann::json to_json() const;

    /**
     * @brief Load from JSON
     */
    static Checkpoint from_json(const nlohmann::json& j);

    /**
     * @brief Save to file
     */
    Result<void, std::string> save(const std::filesystem::path& path) const;

    /**
     * @brief Load from file
     */
    static Result<Checkpoint, std::string> load(
        const std::filesystem::path& path);

private:
    std::string name_;
    std::chrono::system_clock::time_point created_at_;
    std::unordered_map<std::string, nlohmann::json> data_;
};

// ============================================================================
// State Manager
// ============================================================================

/**
 * @brief Unified state management
 * 
 * Manages all state for the agent system:
 * - Working memory (current context)
 * - Long-term memory (persistent storage)
 * - Checkpoints (state snapshots)
 * 
 * Example usage:
 * @code
 * StateManager state(StorageConfig{.database_path = "data/memory.db"});
 * state.initialize();
 * 
 * // Working memory
 * state.working().set("current_task", task_json);
 * auto task = state.working().get("current_task");
 * 
 * // Long-term memory
 * state.long_term().store("Code for auth", "code", {{"lang", "python"}});
 * auto results = state.long_term().search_text("authentication");
 * 
 * // Checkpointing
 * auto cp = state.create_checkpoint("before_refactor");
 * state.restore_checkpoint(cp);
 * @endcode
 */
class StateManager {
public:
    explicit StateManager(const StorageConfig& config);
    ~StateManager();

    /**
     * @brief Initialize state manager
     */
    Result<void, std::string> initialize();

    /**
     * @brief Shutdown and cleanup
     */
    void shutdown();

    // ========================================================================
    // Memory Access
    // ========================================================================

    /**
     * @brief Get working memory
     */
    WorkingMemory& working() { return working_memory_; }
    [[nodiscard]] const WorkingMemory& working() const { return working_memory_; }

    /**
     * @brief Get long-term memory
     */
    LongTermMemory& long_term() { return *long_term_memory_; }
    [[nodiscard]] const LongTermMemory& long_term() const { return *long_term_memory_; }

    // ========================================================================
    // Checkpointing
    // ========================================================================

    /**
     * @brief Create a checkpoint
     */
    Checkpoint create_checkpoint(const std::string& name);

    /**
     * @brief Restore from checkpoint
     */
    Result<void, std::string> restore_checkpoint(const Checkpoint& checkpoint);

    /**
     * @brief Save checkpoint to file
     */
    Result<void, std::string> save_checkpoint(
        const Checkpoint& checkpoint,
        const std::filesystem::path& path);

    /**
     * @brief Load checkpoint from file
     */
    Result<Checkpoint, std::string> load_checkpoint(
        const std::filesystem::path& path);

    /**
     * @brief List available checkpoints
     */
    [[nodiscard]] std::vector<std::filesystem::path> list_checkpoints() const;

    /**
     * @brief Delete old checkpoints
     */
    int prune_checkpoints(int keep_count = 10);

    // ========================================================================
    // Convenience
    // ========================================================================

    /**
     * @brief Clear all state
     */
    void clear_all();

    /**
     * @brief Get storage statistics
     */
    [[nodiscard]] nlohmann::json get_stats() const;

private:
    StorageConfig config_;
    WorkingMemory working_memory_;
    std::unique_ptr<LongTermMemory> long_term_memory_;
    std::filesystem::path checkpoint_dir_;
    bool initialized_ = false;
};

}  // namespace coding_agent

#endif  // CODING_AGENT_STATE_STATE_MANAGER_HPP
