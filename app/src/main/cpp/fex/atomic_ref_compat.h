// std::atomic_ref compat for NDK 27 libc++, which does not provide it
// (FEXCore uses it widely). Force-included into FEXCore/androfex targets
// on Android only; no-op where libc++ provides atomic_ref.
//
// Implements the subset FEXCore uses: load, store,
// compare_exchange_weak/strong, fetch_add/sub/and/or/xor, via __atomic
// builtins. std::memory_order values match the __ATOMIC_* constants in
// libc++ (relaxed=0 .. seq_cst=5).
#pragma once

#include <atomic>
#include <cstdint>
#include <type_traits>

#if defined(ANDRO_FORCE_ATOMIC_REF_SHIM) || (defined(__ANDROID__) && !defined(__cpp_lib_atomic_ref))
namespace std {
template<typename T>
class atomic_ref {
public:
    using value_type = T;
    static constexpr size_t required_alignment = alignof(T);
    static constexpr bool is_always_lock_free = true;

    explicit atomic_ref(T& obj) noexcept : ptr_(&obj) {}
    atomic_ref(const atomic_ref&) noexcept = default;
    atomic_ref& operator=(const atomic_ref&) = delete;

    T load(memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_load_n(ptr_, static_cast<int>(order));
    }
    void store(T desired, memory_order order = memory_order_seq_cst) const noexcept {
        __atomic_store_n(ptr_, desired, static_cast<int>(order));
    }
    T exchange(T desired, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_exchange_n(ptr_, desired, static_cast<int>(order));
    }
    bool compare_exchange_weak(T& expected, T desired, memory_order success,
                               memory_order failure) const noexcept {
        return __atomic_compare_exchange_n(ptr_, &expected, desired, true,
                                           static_cast<int>(success),
                                           static_cast<int>(failure));
    }
    bool compare_exchange_weak(T& expected, T desired,
                               memory_order order = memory_order_seq_cst) const noexcept {
        return compare_exchange_weak(expected, desired, order, order);
    }
    bool compare_exchange_strong(T& expected, T desired, memory_order success,
                                 memory_order failure) const noexcept {
        return __atomic_compare_exchange_n(ptr_, &expected, desired, false,
                                           static_cast<int>(success),
                                           static_cast<int>(failure));
    }
    bool compare_exchange_strong(T& expected, T desired,
                                 memory_order order = memory_order_seq_cst) const noexcept {
        return compare_exchange_strong(expected, desired, order, order);
    }
    T fetch_add(T arg, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_add(ptr_, arg, static_cast<int>(order));
    }
    T fetch_sub(T arg, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_sub(ptr_, arg, static_cast<int>(order));
    }
    T fetch_and(T arg, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_and(ptr_, arg, static_cast<int>(order));
    }
    T fetch_or(T arg, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_or(ptr_, arg, static_cast<int>(order));
    }
    T fetch_xor(T arg, memory_order order = memory_order_seq_cst) const noexcept {
        return __atomic_fetch_xor(ptr_, arg, static_cast<int>(order));
    }
    operator T() const noexcept { return load(); }
    T operator=(T desired) const noexcept { store(desired); return desired; }

private:
    T* ptr_;
};
}  // namespace std
#endif
