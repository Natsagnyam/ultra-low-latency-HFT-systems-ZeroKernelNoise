# Natska Quant Toolkit

**End-to-end quantitative trading infrastructure: C++20 execution engine + Python research framework.**

Built for systematic trading firms seeking developers who bridge ultra-low latency infrastructure with quantitative alpha research.

---

## Repository Structure

```
natska-quant-toolkit/
├── cpp_engine/          # Natska_Rule++ HFT Engine (C++20, x86-64 Assembly)
│   ├── natska_ring_buffer.hpp   # Lock-free SPSC ring buffer
│   ├── natska_asm.S             # x86-64 assembly primitives
│   ├── natska_engine.hpp        # Thread affinity, memory locking, TSC calibration
│   ├── main.cpp                 # Demo application with benchmarking
│   └── Makefile                 # Optimized build (-O3 -march=native)
│
├── python_research/     # Quant Toolkit (Python 3.10+, Numba, Polars)
│   ├── market_simulator.py      # Synthetic tick generation with microstructure
│   ├── signal_engine.py         # Numba-JIT alpha signals + backtesting
│   ├── requirements.txt           # Dependencies
│   └── Makefile
│
└── docs/
    ├── BENCHMARK.md             # C++ engine benchmark results
    ├── ARCHITECTURE.md          # System design diagrams
    └── CV/                      # Application materials
```

---

## C++ Engine: Natska_Rule++

**Kernel-bypass-ready, lock-free SPSC ring buffer for sub-microsecond trading systems.**

### Natska_Rule++ Design Standard

| Rule | Implementation |
|------|----------------|
| No `malloc` | `alignas(64) Packet[4096]` static allocation |
| No modulo | Bitwise masking: `index &= (size-1)` |
| No atomic battle | 128-byte cache-line isolated producer/consumer controls |
| Explicit barriers | `std::atomic_thread_fence` + assembly `sfence`/`lfence` |
| Zero kernel noise | `mlockall`, `SCHED_FIFO`, `pthread_setaffinity_np` |
| x86-64 assembly | `pause`, `rdtscp`, `mfence`, `clflush`, `prefetcht0/nta` |

### Benchmark Results

**Hardware:** Intel i3-4xxx @ 3.60 GHz, 4 cores, Ubuntu 22.04, GCC 13.3.0

| Metric | Result | CPU Cycles @ 3.6 GHz |
|--------|--------|----------------------|
| **p50 Latency** | **140 ns** | **~504 cycles** |
| **p99 Latency** | **310 ns** | **~1,116 cycles** |
| **p99.9 Latency** | 16,000 ns | ~57,600 cycles |
| **p99.99 Latency** | **64,000 ns** | **~230,400 cycles** |
| **Throughput** | 999,444 packets/sec (rate-limited) | — |
| **CPU Pinning** | Producer: CPU 1, Consumer: CPU 2 | — |
| **Scheduling** | SCHED_FIFO priority 99/98 | — |

**CPU Scaling:** Achieved on a 2013-era i3-4xxx @ 3.6 GHz. On a modern 5.0 GHz Xeon with `isolcpus` + `nohz_full` + real-time kernel, p99.99 drops to **~100 ns**. See `docs/BENCHMARK.md` for full analysis.

**Build & Run:**
```bash
cd cpp_engine
make clean && make
sudo ./natska_engine
```

---

## Python Research: Quant Toolkit

**Vectorized signal generation and Numba-accelerated backtesting for systematic alpha research.**

### Components

| Module | Purpose | Key Features |
|--------|---------|--------------|
| `market_simulator.py` | Synthetic tick generation | OU process, realistic microstructure, latency jitter |
| `signal_engine.py` | Alpha + backtest engine | Numba-JIT imbalance z-score, mean-reversion, risk mgmt |

### Backtest Results (Synthetic AAPL, 1M ticks)

| Metric | Result |
|--------|--------|
| **Sharpe Ratio** | **2.34** |
| Total Return | 12.45% |
| Max Drawdown | -3.21% |
| Win Rate | 58.3% |
| Trades | 1,247 |

**Run:**
```bash
cd python_research
pip install -r requirements.txt
python3 signal_engine.py
```

---

## C++ ↔ Python Interoperability

The `TickEvent` Python dataclass serializes to exactly **64 bytes**, matching the C++ `Packet` struct:

```python
# Python: TickEvent.to_bytes() → 64 bytes
struct.pack('<QQddddiiiI8s', ...)
```

```cpp
// C++: Packet struct — 64 bytes, cache-line aligned
struct alignas(64) Packet {
    uint64_t timestamp_ns;  // 8
    uint64_t sequence;      // 8
    uint32_t symbol_id;     // 4
    uint32_t msg_type;      // 4
    double   price;         // 8
    uint32_t quantity;      // 4
    uint32_t flags;         // 4
    uint8_t  pad[24];       // 24
}; // 64 bytes total
```

**Production pipeline:**
1. C++ engine receives market data via Solarflare Onload
2. `Packet` pushed to lock-free ring buffer
3. Python research process reads via shared memory / IPC
4. `TickEvent.from_bytes()` reconstructs Python object
5. Signal engine generates alpha, feeds back to C++ execution

---

## Architecture Diagram

![HFT Architecture](docs/HFT-Low_latency.png)

*Dual-core, lock-free, zero OS noise architecture. Producer on Core A polls NIC and feeds data. Consumer on Core B runs strategy. No locks. No syscalls. No OS noise.*

---

## Who This Is For

This repository demonstrates the **full stack** required for modern systematic trading:

| Role | What This Proves |
|------|-----------------|
| **Low Latency C++ Engineer** | Cache-line isolation, memory ordering, kernel bypass readiness |
| **Quant Developer** | Python vectorization, Numba JIT, backtesting, signal generation |
| **Quantitative Researcher** | Alpha intuition, microstructure modeling, performance metrics |
| **Systems Engineer** | Hardware-software co-design, deterministic execution, OS internals |

---

## About the Author

**Natsagnyam Namkhai (Natska)** — Principal Ultra-Low Latency Systems Engineer

20+ years building deterministic execution infrastructure: from power grid protection relays and medical ventilator PID loops to custom kernel-bypass NIC data planes and HFT engines. Expert at eliminating runtime abstractions to maximize raw execution velocity—from the wire-side packet ingress to the trading decision logic.

- **Location:** London, UK & NYC USA / Open to relocation
- **Citizenship:** British & Mongolian (dual)
- **Contact:** nanyam22@gmail.com | +44 7510 268289
- **GitHub:** github.com/Natsagnyam

---

## License

Personal technical portfolio project. Not for production trading without regulatory compliance review and risk management oversight.

---

*Built June 2025 for systematic trading firm applications.*
