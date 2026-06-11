// Natska_Rule++ HFT Engine — Lock-Free SPSC Ring Buffer
// Domain: Ultra-low latency, deterministic performance
// Standard: C++20, x86-64, Linux
// Rule: No malloc, no modulo, no atomic battle, cache-line isolation

#ifndef NATSKA_RING_BUFFER_HPP
#define NATSKA_RING_BUFFER_HPP

#include <cstdint>
#include <cstddef>
#include <atomic>
#include <new>
#include <type_traits>

namespace natska {

constexpr std::size_t RING_SIZE = 4096;
constexpr std::size_t RING_MASK = RING_SIZE - 1;
constexpr std::size_t CACHE_LINE = 64;

// ============================================================================
// Producer Control Structure — Cache-Line Isolated (2 cache lines = 128 bytes)
// ============================================================================
struct alignas(128) ProducerCtrl {
    uint8_t pad_pre[60];
    alignas(4) uint32_t tail;
    uint8_t pad_post[64];
};
static_assert(sizeof(ProducerCtrl) == 128, "ProducerCtrl must be 128 bytes");

// ============================================================================
// Consumer Control Structure — Cache-Line Isolated (2 cache lines = 128 bytes)
// ============================================================================
struct alignas(128) ConsumerCtrl {
    uint8_t pad_pre[60];
    alignas(4) uint32_t head;
    uint8_t pad_post[64];
};
static_assert(sizeof(ConsumerCtrl) == 128, "ConsumerCtrl must be 128 bytes");

// ============================================================================
// Packet Structure — Fixed 64 bytes for cache-friendly access
// ============================================================================
struct alignas(64) Packet {
    uint64_t timestamp_ns;
    uint64_t sequence;
    uint32_t symbol_id;
    uint32_t msg_type;
    double   price;
    uint32_t quantity;
    uint32_t flags;
    uint8_t  pad[24];
};
static_assert(sizeof(Packet) == 64, "Packet must be 64 bytes");

// ============================================================================
// Ring Buffer — Static Allocation, Lock-Free SPSC
// Aligned to 128 bytes to ensure producer/consumer controls never share
// cache lines with each other or with external data
// ============================================================================
class alignas(128) RingBuffer {
public:
    [[nodiscard]] bool try_push(const Packet& pkt) noexcept {
        const uint32_t current_tail = producer_.tail;
        const uint32_t next_tail = (current_tail + 1) & static_cast<uint32_t>(RING_MASK);

        if (next_tail == consumer_.head) {
            return false;
        }

        buffer_[current_tail] = pkt;
        std::atomic_thread_fence(std::memory_order_release);
        producer_.tail = next_tail;

        return true;
    }

    [[nodiscard]] uint32_t try_push_batch(const Packet* pkts, uint32_t count) noexcept {
        const uint32_t current_tail = producer_.tail;
        const uint32_t head = consumer_.head;

        uint32_t available = (head - current_tail - 1) & static_cast<uint32_t>(RING_MASK);
        uint32_t to_write = (count < available) ? count : available;

        for (uint32_t i = 0; i < to_write; ++i) {
            uint32_t idx = (current_tail + i) & static_cast<uint32_t>(RING_MASK);
            buffer_[idx] = pkts[i];
        }

        std::atomic_thread_fence(std::memory_order_release);
        producer_.tail = (current_tail + to_write) & static_cast<uint32_t>(RING_MASK);

        return to_write;
    }

    [[nodiscard]] bool try_pop(Packet& out) noexcept {
        const uint32_t current_head = consumer_.head;

        if (current_head == producer_.tail) {
            return false;
        }

        out = buffer_[current_head];
        std::atomic_thread_fence(std::memory_order_acquire);
        consumer_.head = (current_head + 1) & static_cast<uint32_t>(RING_MASK);

        return true;
    }

    [[nodiscard]] uint32_t try_pop_batch(Packet* out, uint32_t max_count) noexcept {
        const uint32_t current_head = consumer_.head;
        const uint32_t tail = producer_.tail;

        uint32_t available = (tail - current_head) & static_cast<uint32_t>(RING_MASK);
        uint32_t to_read = (max_count < available) ? max_count : available;

        for (uint32_t i = 0; i < to_read; ++i) {
            uint32_t idx = (current_head + i) & static_cast<uint32_t>(RING_MASK);
            out[i] = buffer_[idx];
        }

        std::atomic_thread_fence(std::memory_order_acquire);
        consumer_.head = (current_head + to_read) & static_cast<uint32_t>(RING_MASK);

        return to_read;
    }

    [[nodiscard]] uint32_t size_approx() const noexcept {
        return (producer_.tail - consumer_.head) & static_cast<uint32_t>(RING_MASK);
    }

    [[nodiscard]] static constexpr std::size_t capacity() noexcept {
        return RING_SIZE;
    }

    [[nodiscard]] volatile Packet* buffer_for_prefault() noexcept {
        return buffer_;
    }

private:
    ProducerCtrl producer_;
    ConsumerCtrl consumer_;
    alignas(CACHE_LINE) Packet buffer_[RING_SIZE];

    static_assert(sizeof(buffer_) == RING_SIZE * 64, "Buffer size check");
};

static_assert(sizeof(RingBuffer) == 128 + 128 + (RING_SIZE * 64), 
              "RingBuffer layout verification");
static_assert(alignof(RingBuffer) >= 128, "RingBuffer must be 128-byte aligned");

} // namespace natska

#endif // NATSKA_RING_BUFFER_HPP
