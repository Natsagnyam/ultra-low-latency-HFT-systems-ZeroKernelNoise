// Natska_Rule++ HFT Engine — Assembly Primitives C++ Interface
// Domain: Ultra-low latency, deterministic performance
// Standard: C++20, x86-64, Linux

#ifndef NATSKA_ASM_HPP
#define NATSKA_ASM_HPP

#include <cstdint>
#include <cstddef>

// ============================================================================
// Extern declarations for assembly functions
// ============================================================================
extern "C" {

// Spin-loop hint — yields execution resources, prevents speculative thrashing
void natska_pause(void);

// Time-Stamp Counter — high-resolution timing for latency measurement
uint64_t natska_rdtsc(void);

// Serializing TSC read — prevents instruction reordering, returns CPU ID
uint64_t natska_rdtscp(void);

// Memory fences — prevent CPU/compiler reordering
void natska_mfence(void);
void natska_lfence(void);
void natska_sfence(void);

// Natska_Rule++: Explicit release/acquire barriers for ring buffer
void natska_memory_barrier_release(void);
void natska_memory_barrier_acquire(void);

// Cache control
void natska_clflush(const void* addr);

// Prefetch hints — T0 (L1), T1 (L2), T2 (L3), NTA (non-temporal)
void natska_prefetcht0(const void* addr);
void natska_prefetcht1(const void* addr);
void natska_prefetcht2(const void* addr);
void natska_prefetchnta(const void* addr);

// Spin wait with PAUSE backoff
void natska_spin_wait(uint64_t iterations);

// Get current CPU/core ID (APIC ID)
uint32_t natska_cpu_id(void);

} // extern "C"

namespace natska {

// ============================================================================
// C++20 Concepts and type-safe wrappers
// ============================================================================

// Concept: Cache-line-sized type for ring buffer elements
template<typename T>
concept CacheLineSized = (sizeof(T) == 64) && (alignof(T) >= 64);

// Concept: Trivially copyable for lock-free operations
template<typename T>
concept TriviallyCopyable = std::is_trivially_copyable_v<T>;

// ============================================================================
// High-resolution timer using TSC
// ============================================================================
class TSCTimer {
public:
    [[nodiscard]] static inline uint64_t now() noexcept {
        return natska_rdtscp();  // Serializing read for accuracy
    }

    // Calculate nanoseconds from TSC delta (requires calibration)
    [[nodiscard]] static inline uint64_t to_nanoseconds(uint64_t tsc_delta, 
                                                         double tsc_hz) noexcept {
        return static_cast<uint64_t>(static_cast<double>(tsc_delta) * 1e9 / tsc_hz);
    }
};

// ============================================================================
// Cache warming — prefetch data into L1 before access
// ============================================================================
inline void prefetch_l1(const void* addr) noexcept {
    natska_prefetcht0(addr);
}

inline void prefetch_l2(const void* addr) noexcept {
    natska_prefetcht1(addr);
}

inline void prefetch_l3(const void* addr) noexcept {
    natska_prefetcht2(addr);
}

inline void prefetch_streaming(const void* addr) noexcept {
    natska_prefetchnta(addr);
}

// ============================================================================
// Memory barriers — Natska_Rule++ explicit ordering
// ============================================================================
inline void release_fence() noexcept {
    natska_memory_barrier_release();
}

inline void acquire_fence() noexcept {
    natska_memory_barrier_acquire();
}

inline void full_fence() noexcept {
    natska_mfence();
}

// ============================================================================
// Spin wait with exponential backoff using PAUSE
// ============================================================================
inline void spin_wait(uint64_t iterations) noexcept {
    natska_spin_wait(iterations);
}

// ============================================================================
// CPU affinity helpers
// ============================================================================
[[nodiscard]] inline uint32_t current_cpu() noexcept {
    return natska_cpu_id();
}

} // namespace natska

#endif // NATSKA_ASM_HPP
