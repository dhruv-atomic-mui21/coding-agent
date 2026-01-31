/**
 * @file state_manager.cpp
 * @brief Unified state management implementation
 */

#include "coding_agent/state/state_manager.hpp"
#include <spdlog/spdlog.h>
#include <fstream>
#include <sstream>

namespace coding_agent {

// ============================================================================
// WorkingMemory Implementation
// ============================================================================

void WorkingMemory::set(const std::string& key, const nlohmann::json& value) {
    std::lock_guard<std::shared_mutex> lock(mutex_);
    data_[key] = value;
}

std::optional<nlohmann::json> WorkingMemory::get(const std::string& key) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    auto it = data_.find(key);
    return it != data_.end() ? std::optional(it->second) : std::nullopt;
}

bool WorkingMemory::has(const std::string& key) const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return data_.count(key) > 0;
}

void WorkingMemory::remove(const std::string& key) {
    std::lock_guard<std::shared_mutex> lock(mutex_);
    data_.erase(key);
}

void WorkingMemory::clear() {
    std::lock_guard<std::shared_mutex> lock(mutex_);
    data_.clear();
}

std::vector<std::string> WorkingMemory::keys() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    std::vector<std::string> result;
    result.reserve(data_.size());
    for (const auto& [key, _] : data_) result.push_back(key);
    return result;
}

size_t WorkingMemory::size() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return data_.size();
}

nlohmann::json WorkingMemory::to_json() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return data_;
}

void WorkingMemory::from_json(const nlohmann::json& j) {
    std::lock_guard<std::shared_mutex> lock(mutex_);
    data_ = j.get<std::unordered_map<std::string, nlohmann::json>>();
}

// ============================================================================
// Checkpoint Implementation
// ============================================================================

void Checkpoint::set(const std::string& key, const nlohmann::json& value) {
    data_[key] = value;
}

std::optional<nlohmann::json> Checkpoint::get(const std::string& key) const {
    auto it = data_.find(key);
    return it != data_.end() ? std::optional(it->second) : std::nullopt;
}

bool Checkpoint::has(const std::string& key) const {
    return data_.count(key) > 0;
}

nlohmann::json Checkpoint::to_json() const {
    return {
        {"id", id},
        {"name", name},
        {"timestamp", std::chrono::system_clock::to_time_t(timestamp)},
        {"data", data_},
        {"metadata", metadata}
    };
}

Checkpoint Checkpoint::from_json(const nlohmann::json& j) {
    Checkpoint cp;
    cp.id = j.value("id", "");
    cp.name = j.value("name", "");
    cp.timestamp = std::chrono::system_clock::from_time_t(j.value("timestamp", 0));
    if (j.contains("data")) cp.data_ = j["data"].get<std::unordered_map<std::string, nlohmann::json>>();
    if (j.contains("metadata")) cp.metadata = j["metadata"];
    return cp;
}

// ============================================================================
// LongTermMemory Implementation
// ============================================================================

LongTermMemory::LongTermMemory(const std::filesystem::path& db_path) 
    : db_path_(db_path) {}

LongTermMemory::~LongTermMemory() {
    close();
}

Result<void, std::string> LongTermMemory::initialize() {
    spdlog::info("Initializing long-term memory: {}", db_path_.string());
    
    // Create directory if needed
    if (db_path_.has_parent_path()) {
        std::filesystem::create_directories(db_path_.parent_path());
    }
    
    // Open SQLite database
    int rc = sqlite3_open(db_path_.string().c_str(), &db_);
    if (rc != SQLITE_OK) {
        return Result<void, std::string>::err(
            "Failed to open database: " + std::string(sqlite3_errmsg(db_)));
    }
    
    // Create tables
    const char* create_sql = R"(
        CREATE TABLE IF NOT EXISTS memories (
            id TEXT PRIMARY KEY,
            key TEXT NOT NULL,
            value TEXT NOT NULL,
            embedding BLOB,
            created_at INTEGER NOT NULL,
            accessed_at INTEGER NOT NULL,
            access_count INTEGER DEFAULT 0,
            metadata TEXT
        );
        CREATE INDEX IF NOT EXISTS idx_memories_key ON memories(key);
        CREATE INDEX IF NOT EXISTS idx_memories_accessed ON memories(accessed_at);
    )";
    
    char* err_msg = nullptr;
    rc = sqlite3_exec(db_, create_sql, nullptr, nullptr, &err_msg);
    if (rc != SQLITE_OK) {
        std::string error = err_msg ? err_msg : "Unknown error";
        sqlite3_free(err_msg);
        return Result<void, std::string>::err("Failed to create tables: " + error);
    }
    
    initialized_ = true;
    return Result<void, std::string>::ok();
}

void LongTermMemory::close() {
    if (db_) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
    initialized_ = false;
}

Result<void, std::string> LongTermMemory::store(
    const std::string& key,
    const nlohmann::json& value,
    const std::optional<std::vector<float>>& embedding,
    const nlohmann::json& metadata) 
{
    if (!initialized_) return Result<void, std::string>::err("Not initialized");
    
    std::lock_guard<std::mutex> lock(write_mutex_);
    
    std::string id = key + "_" + std::to_string(
        std::chrono::system_clock::now().time_since_epoch().count());
    std::string value_str = value.dump();
    std::string metadata_str = metadata.dump();
    auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    
    const char* sql = R"(
        INSERT OR REPLACE INTO memories (id, key, value, embedding, created_at, accessed_at, metadata)
        VALUES (?, ?, ?, ?, ?, ?, ?)
    )";
    
    sqlite3_stmt* stmt;
    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        return Result<void, std::string>::err("Failed to prepare statement");
    }
    
    sqlite3_bind_text(stmt, 1, id.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, value_str.c_str(), -1, SQLITE_TRANSIENT);
    
    if (embedding) {
        sqlite3_bind_blob(stmt, 4, embedding->data(), 
            embedding->size() * sizeof(float), SQLITE_TRANSIENT);
    } else {
        sqlite3_bind_null(stmt, 4);
    }
    
    sqlite3_bind_int64(stmt, 5, now);
    sqlite3_bind_int64(stmt, 6, now);
    sqlite3_bind_text(stmt, 7, metadata_str.c_str(), -1, SQLITE_TRANSIENT);
    
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    
    if (rc != SQLITE_DONE) {
        return Result<void, std::string>::err("Failed to insert memory");
    }
    
    return Result<void, std::string>::ok();
}

Result<nlohmann::json, std::string> LongTermMemory::retrieve(const std::string& key) {
    if (!initialized_) return Result<nlohmann::json, std::string>::err("Not initialized");
    
    const char* sql = "SELECT value FROM memories WHERE key = ? ORDER BY accessed_at DESC LIMIT 1";
    
    sqlite3_stmt* stmt;
    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        return Result<nlohmann::json, std::string>::err("Failed to prepare statement");
    }
    
    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        const char* value_str = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        auto result = nlohmann::json::parse(value_str);
        sqlite3_finalize(stmt);
        
        // Update access time
        const char* update_sql = "UPDATE memories SET accessed_at = ?, access_count = access_count + 1 WHERE key = ?";
        sqlite3_stmt* update_stmt;
        sqlite3_prepare_v2(db_, update_sql, -1, &update_stmt, nullptr);
        sqlite3_bind_int64(update_stmt, 1, std::chrono::system_clock::to_time_t(std::chrono::system_clock::now()));
        sqlite3_bind_text(update_stmt, 2, key.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(update_stmt);
        sqlite3_finalize(update_stmt);
        
        return Result<nlohmann::json, std::string>::ok(std::move(result));
    }
    
    sqlite3_finalize(stmt);
    return Result<nlohmann::json, std::string>::err("Key not found: " + key);
}

Result<std::vector<nlohmann::json>, std::string> LongTermMemory::search(
    const std::string& query,
    int limit) 
{
    if (!initialized_) return Result<std::vector<nlohmann::json>, std::string>::err("Not initialized");
    
    // Simple LIKE search
    const char* sql = "SELECT value FROM memories WHERE key LIKE ? ORDER BY accessed_at DESC LIMIT ?";
    
    sqlite3_stmt* stmt;
    int rc = sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        return Result<std::vector<nlohmann::json>, std::string>::err("Failed to prepare statement");
    }
    
    std::string pattern = "%" + query + "%";
    sqlite3_bind_text(stmt, 1, pattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, limit);
    
    std::vector<nlohmann::json> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* value_str = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        results.push_back(nlohmann::json::parse(value_str));
    }
    
    sqlite3_finalize(stmt);
    return Result<std::vector<nlohmann::json>, std::string>::ok(std::move(results));
}

Result<void, std::string> LongTermMemory::remove(const std::string& key) {
    if (!initialized_) return Result<void, std::string>::err("Not initialized");
    
    std::lock_guard<std::mutex> lock(write_mutex_);
    
    const char* sql = "DELETE FROM memories WHERE key = ?";
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, key.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    
    return Result<void, std::string>::ok();
}

// ============================================================================
// StateManager Implementation
// ============================================================================

StateManager::StateManager(StateManagerConfig config)
    : config_(std::move(config)),
      long_term_memory_(config_.database_path) {}

Result<void, std::string> StateManager::initialize() {
    spdlog::info("Initializing state manager");
    
    // Initialize long-term memory
    auto result = long_term_memory_.initialize();
    if (result.is_err()) return result;
    
    // Create checkpoint directory
    std::filesystem::create_directories(config_.checkpoint_dir);
    
    initialized_ = true;
    return Result<void, std::string>::ok();
}

void StateManager::shutdown() {
    long_term_memory_.close();
    initialized_ = false;
}

// ============================================================================
// Checkpoint Management
// ============================================================================

Result<Checkpoint, std::string> StateManager::create_checkpoint(
    const std::string& name,
    const nlohmann::json& metadata) 
{
    Checkpoint cp;
    cp.id = "cp_" + std::to_string(
        std::chrono::system_clock::now().time_since_epoch().count());
    cp.name = name;
    cp.timestamp = std::chrono::system_clock::now();
    cp.metadata = metadata;
    
    // Save working memory to checkpoint
    cp.set("working_memory", working_memory_.to_json());
    
    // Save to file
    auto path = config_.checkpoint_dir / (cp.id + ".json");
    std::ofstream file(path);
    file << cp.to_json().dump(2);
    
    spdlog::info("Created checkpoint: {} at {}", name, path.string());
    
    return Result<Checkpoint, std::string>::ok(std::move(cp));
}

Result<void, std::string> StateManager::restore_checkpoint(const Checkpoint& checkpoint) {
    spdlog::info("Restoring checkpoint: {}", checkpoint.name);
    
    // Restore working memory
    if (auto wm = checkpoint.get("working_memory")) {
        working_memory_.from_json(*wm);
    }
    
    return Result<void, std::string>::ok();
}

Result<Checkpoint, std::string> StateManager::load_checkpoint(const std::string& checkpoint_id) {
    auto path = config_.checkpoint_dir / (checkpoint_id + ".json");
    
    if (!std::filesystem::exists(path)) {
        return Result<Checkpoint, std::string>::err("Checkpoint not found: " + checkpoint_id);
    }
    
    std::ifstream file(path);
    std::stringstream buffer;
    buffer << file.rdbuf();
    
    auto j = nlohmann::json::parse(buffer.str());
    return Result<Checkpoint, std::string>::ok(Checkpoint::from_json(j));
}

std::vector<Checkpoint> StateManager::list_checkpoints() const {
    std::vector<Checkpoint> checkpoints;
    
    for (const auto& entry : std::filesystem::directory_iterator(config_.checkpoint_dir)) {
        if (entry.path().extension() == ".json") {
            std::ifstream file(entry.path());
            std::stringstream buffer;
            buffer << file.rdbuf();
            
            try {
                auto j = nlohmann::json::parse(buffer.str());
                checkpoints.push_back(Checkpoint::from_json(j));
            } catch (...) {}
        }
    }
    
    return checkpoints;
}

Result<void, std::string> StateManager::delete_checkpoint(const std::string& checkpoint_id) {
    auto path = config_.checkpoint_dir / (checkpoint_id + ".json");
    
    if (std::filesystem::exists(path)) {
        std::filesystem::remove(path);
    }
    
    return Result<void, std::string>::ok();
}

// ============================================================================
// Statistics
// ============================================================================

nlohmann::json StateManager::get_stats() const {
    return {
        {"working_memory_size", working_memory_.size()},
        {"initialized", initialized_}
    };
}

}  // namespace coding_agent
