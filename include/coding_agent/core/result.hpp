/**
 * @file result.hpp
 * @brief Rust-inspired Result type for explicit error handling
 * 
 * Provides a Result<T, E> type that forces explicit error handling,
 * avoiding exceptions while maintaining type safety and composability.
 */

#ifndef CODING_AGENT_CORE_RESULT_HPP
#define CODING_AGENT_CORE_RESULT_HPP

#include <functional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace coding_agent {

/**
 * @brief Exception thrown when accessing wrong variant of Result
 */
class BadResultAccess : public std::logic_error {
public:
    explicit BadResultAccess(const std::string& msg) 
        : std::logic_error(msg) {}
};

/**
 * @brief Result type for explicit error handling
 * 
 * @tparam T The success value type
 * @tparam E The error type (defaults to std::string)
 * 
 * Example usage:
 * @code
 * Result<int, std::string> divide(int a, int b) {
 *     if (b == 0) {
 *         return Result<int, std::string>::err("Division by zero");
 *     }
 *     return Result<int, std::string>::ok(a / b);
 * }
 * 
 * auto result = divide(10, 2);
 * if (result.is_ok()) {
 *     std::cout << result.unwrap() << std::endl;
 * } else {
 *     std::cerr << result.error() << std::endl;
 * }
 * @endcode
 */
template<typename T, typename E = std::string>
class Result {
public:
    // ========================================================================
    // Constructors
    // ========================================================================

    /**
     * @brief Construct a successful result
     */
    static Result ok(T value) {
        Result r;
        r.data_ = std::move(value);
        return r;
    }

    /**
     * @brief Construct an error result
     */
    static Result err(E error) {
        Result r;
        r.data_ = std::move(error);
        return r;
    }

    // Default constructors
    Result() = default;
    Result(const Result&) = default;
    Result(Result&&) noexcept = default;
    Result& operator=(const Result&) = default;
    Result& operator=(Result&&) noexcept = default;
    ~Result() = default;

    // ========================================================================
    // State Queries
    // ========================================================================

    /**
     * @brief Check if result contains a success value
     */
    [[nodiscard]] bool is_ok() const noexcept {
        return std::holds_alternative<T>(data_);
    }

    /**
     * @brief Check if result contains an error
     */
    [[nodiscard]] bool is_err() const noexcept {
        return std::holds_alternative<E>(data_);
    }

    /**
     * @brief Explicit bool conversion (true if ok)
     */
    [[nodiscard]] explicit operator bool() const noexcept {
        return is_ok();
    }

    // ========================================================================
    // Value Access
    // ========================================================================

    /**
     * @brief Get the success value, throws if error
     */
    [[nodiscard]] T& unwrap() & {
        if (is_err()) {
            throw BadResultAccess("Called unwrap() on an Err value");
        }
        return std::get<T>(data_);
    }

    [[nodiscard]] const T& unwrap() const& {
        if (is_err()) {
            throw BadResultAccess("Called unwrap() on an Err value");
        }
        return std::get<T>(data_);
    }

    [[nodiscard]] T&& unwrap() && {
        if (is_err()) {
            throw BadResultAccess("Called unwrap() on an Err value");
        }
        return std::get<T>(std::move(data_));
    }

    /**
     * @brief Get the success value or a default
     */
    [[nodiscard]] T unwrap_or(T default_value) const& {
        if (is_ok()) {
            return std::get<T>(data_);
        }
        return default_value;
    }

    [[nodiscard]] T unwrap_or(T default_value) && {
        if (is_ok()) {
            return std::get<T>(std::move(data_));
        }
        return default_value;
    }

    /**
     * @brief Get the success value or compute from error
     */
    template<typename F>
    [[nodiscard]] T unwrap_or_else(F&& f) const& {
        if (is_ok()) {
            return std::get<T>(data_);
        }
        return std::invoke(std::forward<F>(f), std::get<E>(data_));
    }

    /**
     * @brief Get the error value, throws if ok
     */
    [[nodiscard]] E& error() & {
        if (is_ok()) {
            throw BadResultAccess("Called error() on an Ok value");
        }
        return std::get<E>(data_);
    }

    [[nodiscard]] const E& error() const& {
        if (is_ok()) {
            throw BadResultAccess("Called error() on an Ok value");
        }
        return std::get<E>(data_);
    }

    [[nodiscard]] E&& error() && {
        if (is_ok()) {
            throw BadResultAccess("Called error() on an Ok value");
        }
        return std::get<E>(std::move(data_));
    }

    // ========================================================================
    // Pointer-like Access
    // ========================================================================

    /**
     * @brief Get pointer to success value, nullptr if error
     */
    [[nodiscard]] T* ok_ptr() noexcept {
        return is_ok() ? &std::get<T>(data_) : nullptr;
    }

    [[nodiscard]] const T* ok_ptr() const noexcept {
        return is_ok() ? &std::get<T>(data_) : nullptr;
    }

    /**
     * @brief Get pointer to error value, nullptr if ok
     */
    [[nodiscard]] E* err_ptr() noexcept {
        return is_err() ? &std::get<E>(data_) : nullptr;
    }

    [[nodiscard]] const E* err_ptr() const noexcept {
        return is_err() ? &std::get<E>(data_) : nullptr;
    }

    // ========================================================================
    // Monadic Operations
    // ========================================================================

    /**
     * @brief Transform the success value
     * 
     * @tparam F Function type: T -> U
     * @return Result<U, E>
     */
    template<typename F>
    [[nodiscard]] auto map(F&& f) const& -> Result<std::invoke_result_t<F, const T&>, E> {
        using U = std::invoke_result_t<F, const T&>;
        if (is_ok()) {
            return Result<U, E>::ok(std::invoke(std::forward<F>(f), std::get<T>(data_)));
        }
        return Result<U, E>::err(std::get<E>(data_));
    }

    template<typename F>
    [[nodiscard]] auto map(F&& f) && -> Result<std::invoke_result_t<F, T&&>, E> {
        using U = std::invoke_result_t<F, T&&>;
        if (is_ok()) {
            return Result<U, E>::ok(std::invoke(std::forward<F>(f), std::get<T>(std::move(data_))));
        }
        return Result<U, E>::err(std::get<E>(std::move(data_)));
    }

    /**
     * @brief Transform the error value
     * 
     * @tparam F Function type: E -> E2
     * @return Result<T, E2>
     */
    template<typename F>
    [[nodiscard]] auto map_err(F&& f) const& -> Result<T, std::invoke_result_t<F, const E&>> {
        using E2 = std::invoke_result_t<F, const E&>;
        if (is_err()) {
            return Result<T, E2>::err(std::invoke(std::forward<F>(f), std::get<E>(data_)));
        }
        return Result<T, E2>::ok(std::get<T>(data_));
    }

    /**
     * @brief Chain operations that may fail
     * 
     * @tparam F Function type: T -> Result<U, E>
     * @return Result<U, E>
     */
    template<typename F>
    [[nodiscard]] auto and_then(F&& f) const& -> std::invoke_result_t<F, const T&> {
        using ResultU = std::invoke_result_t<F, const T&>;
        if (is_ok()) {
            return std::invoke(std::forward<F>(f), std::get<T>(data_));
        }
        return ResultU::err(std::get<E>(data_));
    }

    template<typename F>
    [[nodiscard]] auto and_then(F&& f) && -> std::invoke_result_t<F, T&&> {
        using ResultU = std::invoke_result_t<F, T&&>;
        if (is_ok()) {
            return std::invoke(std::forward<F>(f), std::get<T>(std::move(data_)));
        }
        return ResultU::err(std::get<E>(std::move(data_)));
    }

    /**
     * @brief Provide alternative if error
     * 
     * @tparam F Function type: E -> Result<T, E>
     * @return Result<T, E>
     */
    template<typename F>
    [[nodiscard]] auto or_else(F&& f) const& -> std::invoke_result_t<F, const E&> {
        if (is_err()) {
            return std::invoke(std::forward<F>(f), std::get<E>(data_));
        }
        return *this;
    }

    // ========================================================================
    // Inspection
    // ========================================================================

    /**
     * @brief Execute function if ok, return self unchanged
     */
    template<typename F>
    Result& inspect(F&& f) & {
        if (is_ok()) {
            std::invoke(std::forward<F>(f), std::get<T>(data_));
        }
        return *this;
    }

    /**
     * @brief Execute function if error, return self unchanged
     */
    template<typename F>
    Result& inspect_err(F&& f) & {
        if (is_err()) {
            std::invoke(std::forward<F>(f), std::get<E>(data_));
        }
        return *this;
    }

private:
    std::variant<T, E> data_;
};

// ============================================================================
// Convenience Aliases
// ============================================================================

/**
 * @brief Result with string error
 */
template<typename T>
using StringResult = Result<T, std::string>;

/**
 * @brief Unit result (success with no value)
 */
using VoidResult = Result<std::monostate, std::string>;

// ============================================================================
// Helper Functions
// ============================================================================

/**
 * @brief Create a successful void result
 */
inline VoidResult ok() {
    return VoidResult::ok(std::monostate{});
}

/**
 * @brief Create an error void result
 */
inline VoidResult err(std::string message) {
    return VoidResult::err(std::move(message));
}

/**
 * @brief Try to execute and wrap exceptions into Result
 */
template<typename F, typename... Args>
auto try_catch(F&& f, Args&&... args) 
    -> Result<std::invoke_result_t<F, Args...>, std::string> 
{
    using T = std::invoke_result_t<F, Args...>;
    try {
        if constexpr (std::is_void_v<T>) {
            std::invoke(std::forward<F>(f), std::forward<Args>(args)...);
            return Result<std::monostate, std::string>::ok(std::monostate{});
        } else {
            return Result<T, std::string>::ok(
                std::invoke(std::forward<F>(f), std::forward<Args>(args)...)
            );
        }
    } catch (const std::exception& e) {
        return Result<T, std::string>::err(e.what());
    } catch (...) {
        return Result<T, std::string>::err("Unknown exception");
    }
}

}  // namespace coding_agent

#endif  // CODING_AGENT_CORE_RESULT_HPP
