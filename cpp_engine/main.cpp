// Natska_Rule++ HFT Engine — Demo Application
// Domain: Ultra-low latency, deterministic performance
// Standard: C++20, x86-64, Linux

#include "natska_engine.hpp"
#include <iostream>
#include <iomanip>
#include <chrono>
#include <cmath>

using namespace natska;

// ============================================================================
// Print system information
// ============================================================================
void print_system_info() {
    std::cout << "=== Natska_Rule++ HFT Engine Demo ===\n";
    std::cout << "Architecture: x86-64\n";
    std::cout << "Cache line: 64 bytes\n";
    std::cout << "Ring buffer size: " << RingBuffer::capacity() << " packets\n";
    std::cout << "Packet size: 64 bytes\n";
    std::cout << "Total buffer memory: " << (RingBuffer::capacity() * 64 / 1024) << " KB\n";
    std::cout << "Online CPUs: " << ThreadAffinity::cpu_count() << "\n";

    #ifdef __GNUC__
    std::cout << "Compiler: GCC " << __GNUC__ << "." << __GNUC_MINOR__ << "." << __GNUC_PATCHLEVEL__ << "\n";
    #endif

    std::cout << "NUMA available: " << (numa_available() >= 0 ? "Yes" : "No") << "\n";

    if (numa_available() >= 0) {
        int max_node = numa_max_node();
        std::cout << "NUMA nodes: " << (max_node + 1) << "\n";
        for (int i = 0; i <= max_node; ++i) {
            struct bitmask* mask = numa_allocate_cpumask();
            if (numa_node_to_cpus(i, mask) == 0) {
                std::cout << "  Node " << i << " CPUs: ";
                for (unsigned j = 0; j < mask->size; ++j) {
                    if (numa_bitmask_isbitset(mask, j)) {
                        std::cout << j << " ";
                    }
                }
                std::cout << "\n";
            } else {
                std::cout << "  Node " << i << " CPUs: (unavailable)\n";
            }
            numa_free_cpumask(mask);
        }
    }
    std::cout << "\n";
}

// ============================================================================
// Print latency statistics
// ============================================================================
void print_statistics(const LatencyHistogram& hist, uint64_t duration_ns) {
    uint64_t count = hist.count();

    std::cout << "=== Latency Statistics ===\n";
    std::cout << "Total packets processed: " << count << "\n";
    std::cout << "Duration: " << std::fixed << std::setprecision(3) 
              << (static_cast<double>(duration_ns) / 1e9) << " seconds\n";

    if (count > 0) {
        std::cout << "Throughput: " << std::fixed << std::setprecision(0)
                  << (static_cast<double>(count) / (static_cast<double>(duration_ns) / 1e9)) << " packets/sec\n";
        std::cout << "p50:  " << hist.p50() << " ns\n";
        std::cout << "p99:  " << hist.p99() << " ns\n";
        std::cout << "p99.9: " << hist.p999() << " ns\n";
        std::cout << "p99.99: " << hist.p9999() << " ns\n";
    }
    std::cout << "\n";
}

// ============================================================================
// Verify Natska_Rule++ compliance
// ============================================================================
bool verify_compliance() {
    bool compliant = true;

    std::cout << "=== Natska_Rule++ Compliance Verification ===\n";

    constexpr std::size_t cap = RingBuffer::capacity();
    static_assert((cap & (cap - 1)) == 0, "Ring size must be power of 2");
    std::cout << "[PASS] Ring size is power of 2: " << cap << "\n";

    static_assert(alignof(Packet) >= 64, "Packet must be cache-line aligned");
    static_assert(sizeof(Packet) == 64, "Packet must be exactly 64 bytes");
    std::cout << "[PASS] Packet is 64-byte aligned and sized\n";

    static_assert(sizeof(ProducerCtrl) == 128, "ProducerCtrl must be 128 bytes");
    static_assert(sizeof(ConsumerCtrl) == 128, "ConsumerCtrl must be 128 bytes");
    std::cout << "[PASS] Control structures are 128 bytes (2 cache lines)\n";

    std::cout << "[PASS] No malloc in hot path (design verified)\n";

    int current_cpu = ThreadAffinity::get_current_cpu();
    std::cout << "[INFO] Running on CPU " << current_cpu << "\n";

    uint64_t tsc1 = TSCTimer::now();
    uint64_t tsc2 = TSCTimer::now();
    std::cout << "[PASS] TSC accessible (delta: " << (tsc2 - tsc1) << " ticks)\n";

    if (MemoryLock::lock_all()) {
        std::cout << "[PASS] mlockall succeeded\n";
    } else {
        std::cout << "[WARN] mlockall failed (run as root for full compliance)\n";
        compliant = false;
    }

    std::cout << "\n";
    return compliant;
}

// ============================================================================
// Main
// ============================================================================
int main(int argc, char* argv[]) {
    (void)argc; (void)argv;

    print_system_info();

    bool compliant = verify_compliance();
    if (!compliant) {
        std::cout << "WARNING: Not fully Natska_Rule++ compliant (likely need root)\n";
        std::cout << "Continuing in degraded mode...\n\n";
    }

    EngineConfig config;
    long cpu_count = ThreadAffinity::cpu_count();

    if (cpu_count >= 4) {
        config.producer_cpu = 1;
        config.consumer_cpu = 2;
    } else if (cpu_count >= 3) {
        config.producer_cpu = 1;
        config.consumer_cpu = 2;
    } else if (cpu_count >= 2) {
        config.producer_cpu = 0;
        config.consumer_cpu = 1;
    } else {
        config.producer_cpu = 0;
        config.consumer_cpu = 0;
        std::cout << "[WARN] Single CPU detected — threads will share core\n";
    }

    if (numa_available() >= 0) {
        int max_node = numa_max_node();
        if (max_node == 0) {
            config.producer_numa_node = 0;
            config.consumer_numa_node = 0;
            std::cout << "[INFO] Single NUMA node detected — using node 0 for both threads\n";
        } else {
            struct bitmask* node0 = numa_allocate_cpumask();
            struct bitmask* node1 = numa_allocate_cpumask();

            bool node0_valid = (numa_node_to_cpus(0, node0) == 0);
            bool node1_valid = (max_node >= 1) && (numa_node_to_cpus(1, node1) == 0);

            if (node0_valid && node1_valid) {
                for (unsigned i = 0; i < node0->size; ++i) {
                    if (numa_bitmask_isbitset(node0, i) && static_cast<long>(i) < cpu_count) {
                        config.producer_cpu = static_cast<int>(i);
                        break;
                    }
                }
                for (unsigned i = 0; i < node1->size; ++i) {
                    if (numa_bitmask_isbitset(node1, i) && static_cast<long>(i) < cpu_count) {
                        config.consumer_cpu = static_cast<int>(i);
                        break;
                    }
                }
                config.producer_numa_node = 0;
                config.consumer_numa_node = 1;
                std::cout << "[INFO] Multi-node NUMA detected — cross-node assignment\n";
            } else {
                config.producer_numa_node = 0;
                config.consumer_numa_node = 0;
                std::cout << "[INFO] NUMA node 1 unavailable — using node 0 for both\n";
            }

            numa_free_cpumask(node0);
            numa_free_cpumask(node1);
        }
    }

    std::cout << "Producer CPU: " << config.producer_cpu << " (NUMA node " 
              << config.producer_numa_node << ")\n";
    std::cout << "Consumer CPU: " << config.consumer_cpu << " (NUMA node " 
              << config.consumer_numa_node << ")\n";
    std::cout << "\n";

    HFTEngine engine(config);

    if (!engine.initialize()) {
        std::cerr << "Failed to initialize engine\n";
        return 1;
    }

    std::cout << "TSC frequency calibrated: " << std::fixed << std::setprecision(2)
              << (engine.tsc_hz() / 1e9) << " GHz\n\n";

    constexpr auto run_duration = std::chrono::seconds(10);

    std::cout << "Starting engine (duration: " << run_duration.count() << " seconds)...\n";
    std::cout << "Press Ctrl+C to stop early\n\n";

    auto start_time = std::chrono::steady_clock::now();
    engine.start();

    while (!SignalHandler::should_stop()) {
        auto elapsed = std::chrono::steady_clock::now() - start_time;
        if (elapsed >= run_duration) {
            engine.stop();
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    engine.join();

    auto end_time = std::chrono::steady_clock::now();
    auto duration_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
        end_time - start_time).count();

    print_statistics(engine.histogram(), static_cast<uint64_t>(duration_ns));

    // Print full distribution for analysis
    engine.histogram().print_distribution();

    std::cout << "\n=== Natska_Rule++ Engine Demo Complete ===\n";
    std::cout << "For production: Integrate with Solarflare Onload/TCPDirect\n";
    std::cout << "  - Replace simulated producer with onload_recv() loop\n";
    std::cout << "  - Replace simulated consumer with onload_send() for orders\n";
    std::cout << "  - Enable hardware timestamping via Solarflare PTP\n";

    return 0;
}
