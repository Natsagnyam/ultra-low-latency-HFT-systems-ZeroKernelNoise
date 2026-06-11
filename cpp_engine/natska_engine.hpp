// Natska_Rule++ HFT Engine — Main Engine Header
// Domain: Ultra-low latency, deterministic performance
// Standard: C++20, x86-64, Linux

#ifndef NATSKA_ENGINE_HPP
#define NATSKA_ENGINE_HPP

#include "natska_ring_buffer.hpp"
#include "natska_asm.hpp"

#include <thread>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstring>
#include <cmath>
#include <iostream>
#include <iomanip>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sched.h>
#include <errno.h>
#include <numa.h>
#include <numaif.h>

namespace natska {

// ============================================================================
// Engine Configuration
// ============================================================================
struct EngineConfig {
    int producer_cpu = 1;
    int consumer_cpu = 2;
    int fifo_priority = 99;
    bool use_mlockall = true;
    bool use_hugepages = true;
    int producer_numa_node = 0;
    int consumer_numa_node = 0;
    uint64_t spin_iterations = 10;
    bool kernel_bypass = false;
    const char* onload_stack = nullptr;
    uint64_t target_pps = 1000000;
};

// ============================================================================
// Signal handling
// ============================================================================
class SignalHandler {
public:
    static void install() {
        std::signal(SIGINT, handle);
        std::signal(SIGTERM, handle);
    }

    [[nodiscard]] static bool should_stop() noexcept {
        return stop_flag_.load(std::memory_order_relaxed);
    }

private:
    static inline std::atomic<bool> stop_flag_{false};

    static void handle(int) {
        stop_flag_.store(true, std::memory_order_relaxed);
    }
};

// ============================================================================
// Thread Affinity
// ============================================================================
class ThreadAffinity {
public:
    static bool pin_to_cpu(int cpu_id) {
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(static_cast<size_t>(cpu_id), &cpuset);

        pthread_t current = pthread_self();
        int ret = pthread_setaffinity_np(current, sizeof(cpuset), &cpuset);

        if (ret != 0) {
            std::cerr << "[WARN] Failed to pin thread to CPU " << cpu_id 
                      << ": " << strerror(ret) << "\n";
            return false;
        }

        CPU_ZERO(&cpuset);
        ret = pthread_getaffinity_np(current, sizeof(cpuset), &cpuset);
        if (ret != 0 || !CPU_ISSET(static_cast<size_t>(cpu_id), &cpuset)) {
            std::cerr << "[WARN] CPU pin verification failed for CPU " << cpu_id << "\n";
            return false;
        }

        std::cout << "[OK] Thread pinned to CPU " << cpu_id << "\n";
        return true;
    }

    static bool set_realtime(int priority) {
        struct sched_param param;
        param.sched_priority = priority;

        int ret = sched_setscheduler(0, SCHED_FIFO, &param);
        if (ret != 0) {
            std::cerr << "[WARN] Failed to set SCHED_FIFO priority " << priority 
                      << ": " << strerror(errno) << "\n";
            return false;
        }
        std::cout << "[OK] Set SCHED_FIFO priority " << priority << "\n";
        return true;
    }

    [[nodiscard]] static int get_current_cpu() {
        return sched_getcpu();
    }

    [[nodiscard]] static long cpu_count() {
        return sysconf(_SC_NPROCESSORS_ONLN);
    }
};

// ============================================================================
// Memory Locking
// ============================================================================
class MemoryLock {
public:
    static bool lock_all() {
        int ret = mlockall(MCL_CURRENT | MCL_FUTURE);
        if (ret != 0) {
            std::cerr << "[WARN] mlockall failed: " << strerror(errno) << "\n";
            return false;
        }
        return true;
    }

    static void unlock_all() {
        munlockall();
    }
};

// ============================================================================
// TSC Calibration
// ============================================================================
class TSCCalibrator {
public:
    [[nodiscard]] static double calibrate() {
        constexpr auto sleep_duration = std::chrono::milliseconds(100);

        uint64_t tsc_start = TSCTimer::now();
        auto wall_start = std::chrono::steady_clock::now();

        std::this_thread::sleep_for(sleep_duration);

        uint64_t tsc_end = TSCTimer::now();
        auto wall_end = std::chrono::steady_clock::now();

        uint64_t tsc_delta = tsc_end - tsc_start;
        auto wall_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
            wall_end - wall_start).count();

        return static_cast<double>(tsc_delta) / static_cast<double>(wall_ns) * 1e9;
    }
};

// ============================================================================
// Latency Statistics — Linear buckets for HFT (finer resolution at low end)
// ============================================================================
class LatencyHistogram {
public:
    static constexpr int NUM_BUCKETS = 200;
    static constexpr uint64_t BUCKET_SIZE = 10;  // 10ns per bucket for first 100

    void record(uint64_t ns) noexcept {
        int bucket = ns_to_bucket(ns);
        if (bucket >= 0 && bucket < NUM_BUCKETS) {
            buckets_[bucket].fetch_add(1, std::memory_order_relaxed);
        }
        total_.fetch_add(1, std::memory_order_relaxed);
    }

    [[nodiscard]] uint64_t percentile(double p) const noexcept {
        uint64_t total = total_.load(std::memory_order_relaxed);
        if (total == 0) return 0;

        uint64_t target = static_cast<uint64_t>(static_cast<double>(total) * p);
        uint64_t cumulative = 0;

        for (int i = 0; i < NUM_BUCKETS; ++i) {
            cumulative += buckets_[i].load(std::memory_order_relaxed);
            if (cumulative >= target) {
                return bucket_to_ns(i);
            }
        }
        return bucket_to_ns(NUM_BUCKETS - 1);
    }

    [[nodiscard]] uint64_t p50() const noexcept { return percentile(0.50); }
    [[nodiscard]] uint64_t p99() const noexcept { return percentile(0.99); }
    [[nodiscard]] uint64_t p999() const noexcept { return percentile(0.999); }
    [[nodiscard]] uint64_t p9999() const noexcept { return percentile(0.9999); }

    [[nodiscard]] uint64_t count() const noexcept {
        return total_.load(std::memory_order_relaxed);
    }

    // Print histogram distribution for debugging
    void print_distribution() const {
        std::cout << "\n=== Latency Distribution (first 30 buckets) ===\n";
        for (int i = 0; i < 30 && i < NUM_BUCKETS; ++i) {
            uint64_t count = buckets_[i].load(std::memory_order_relaxed);
            if (count > 0) {
                std::cout << "[" << std::setw(4) << bucket_to_ns(i) << "-" 
                          << std::setw(4) << bucket_to_ns(i+1) << "ns]: " 
                          << std::setw(10) << count << "\n";
            }
        }

        // Print tail buckets
        std::cout << "\n=== Tail Distribution ===\n";
        for (int i = 100; i < NUM_BUCKETS; i += 10) {
            uint64_t count = buckets_[i].load(std::memory_order_relaxed);
            if (count > 0) {
                std::cout << "[" << std::setw(6) << bucket_to_ns(i) << "-" 
                          << std::setw(6) << bucket_to_ns(i+10) << "ns]: " 
                          << std::setw(10) << count << "\n";
            }
        }
    }

private:
    alignas(CACHE_LINE) std::atomic<uint64_t> buckets_[NUM_BUCKETS];
    alignas(CACHE_LINE) std::atomic<uint64_t> total_{0};

    [[nodiscard]] static int ns_to_bucket(uint64_t ns) noexcept {
        if (ns < 1000) {
            return static_cast<int>(ns / BUCKET_SIZE);
        }
        return 100 + static_cast<int>(std::log2(static_cast<double>(ns) / 1000.0));
    }

    [[nodiscard]] static uint64_t bucket_to_ns(int bucket) noexcept {
        if (bucket < 100) {
            return static_cast<uint64_t>(bucket) * BUCKET_SIZE;
        }
        return static_cast<uint64_t>(1000.0 * std::pow(2.0, static_cast<double>(bucket - 100)));
    }
};

// ============================================================================
// HFT Engine
// ============================================================================
class HFTEngine {
public:
    explicit HFTEngine(const EngineConfig& config = EngineConfig{}) 
        : config_(config) {}

    bool initialize() {
        SignalHandler::install();

        if (config_.use_mlockall) {
            MemoryLock::lock_all();
        }

        tsc_hz_ = TSCCalibrator::calibrate();

        volatile Packet* buf = ring_buffer_.buffer_for_prefault();
        for (std::size_t i = 0; i < RingBuffer::capacity(); i += 16) {
            buf[i].sequence = 0;
        }

        prefetch_l1(&producer_ctrl_);
        prefetch_l1(&consumer_ctrl_);

        return true;
    }

    void start() {
        producer_thread_ = std::thread(&HFTEngine::producer_loop, this);
        consumer_thread_ = std::thread(&HFTEngine::consumer_loop, this);
    }

    void join() {
        if (producer_thread_.joinable()) producer_thread_.join();
        if (consumer_thread_.joinable()) consumer_thread_.join();
    }

    void stop() {
        std::raise(SIGTERM);
    }

    [[nodiscard]] LatencyHistogram& histogram() noexcept { return histogram_; }
    [[nodiscard]] const LatencyHistogram& histogram() const noexcept { return histogram_; }

    [[nodiscard]] double tsc_hz() const noexcept { return tsc_hz_; }

private:
    EngineConfig config_;
    RingBuffer ring_buffer_;
    LatencyHistogram histogram_;
    double tsc_hz_ = 0.0;

    std::thread producer_thread_;
    std::thread consumer_thread_;

    alignas(128) struct ProducerCtrl producer_ctrl_;
    alignas(128) struct ConsumerCtrl consumer_ctrl_;

    void producer_loop() {
        std::cout << "[Producer] Starting on CPU " << config_.producer_cpu << "\n";

        ThreadAffinity::pin_to_cpu(config_.producer_cpu);
        ThreadAffinity::set_realtime(config_.fifo_priority);

        if (numa_available() >= 0) {
            numa_run_on_node(config_.producer_numa_node);
        }

        uint64_t sequence = 0;
        Packet pkt{};

        uint64_t tsc_per_packet = 0;
        if (config_.target_pps > 0) {
            tsc_per_packet = static_cast<uint64_t>(tsc_hz_ / static_cast<double>(config_.target_pps));
        }
        uint64_t next_tsc = TSCTimer::now();

        while (!SignalHandler::should_stop()) {
            uint64_t now = TSCTimer::now();

            if (tsc_per_packet > 0) {
                while (now < next_tsc) {
                    natska_pause();
                    now = TSCTimer::now();
                }
                next_tsc += tsc_per_packet;
            }

            pkt.timestamp_ns = now;
            pkt.sequence = sequence++;
            pkt.symbol_id = static_cast<uint32_t>(sequence % 1024);
            pkt.msg_type = 1;
            pkt.price = 100.0 + static_cast<double>(sequence % 100) / 100.0;
            pkt.quantity = static_cast<uint32_t>(100 + (sequence % 900));

            if (!ring_buffer_.try_push(pkt)) {
                for (uint64_t i = 0; i < config_.spin_iterations; ++i) {
                    natska_pause();
                }
                continue;
            }
        }
    }

    void consumer_loop() {
        std::cout << "[Consumer] Starting on CPU " << config_.consumer_cpu << "\n";

        ThreadAffinity::pin_to_cpu(config_.consumer_cpu);
        ThreadAffinity::set_realtime(config_.fifo_priority - 1);

        if (numa_available() >= 0) {
            numa_run_on_node(config_.consumer_numa_node);
        }

        Packet pkt;

        while (!SignalHandler::should_stop()) {
            if (!ring_buffer_.try_pop(pkt)) {
                for (uint64_t i = 0; i < config_.spin_iterations; ++i) {
                    natska_pause();
                }
                continue;
            }

            uint64_t now = TSCTimer::now();
            uint64_t latency = now - pkt.timestamp_ns;
            uint64_t latency_ns = TSCTimer::to_nanoseconds(latency, tsc_hz_);

            histogram_.record(latency_ns);

            if (pkt.price > 150.0) {
                // Would send order via Solarflare Onload here
            }
        }
    }
};

} // namespace natska

#endif // NATSKA_ENGINE_HPP
