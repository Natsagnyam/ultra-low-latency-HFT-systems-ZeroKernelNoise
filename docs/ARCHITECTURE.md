# Architecture Documentation

## Natska_Rule++ HFT Engine — System Design

### Core Philosophy

**Deterministic. Low Latency. No Compromises.**

The Natska_Rule++ engine eliminates every source of non-determinism between the network interface and the trading decision logic. This is achieved through a combination of hardware-level cache geometry, explicit memory ordering, and OS-level resource isolation.

### Memory Layout

```
┌─────────────────────────────────────────────────────────────┐
│                    RingBuffer (256 KB)                        │
├─────────────────────────────────────────────────────────────┤
│  ProducerCtrl [128 bytes, alignas(128)]                       │
│  ├── pad[60]                                                  │
│  ├── tail [uint32_t, 4 bytes]                                 │
│  └── pad[64]                                                  │
├─────────────────────────────────────────────────────────────┤
│  ConsumerCtrl [128 bytes, alignas(128)]                       │
│  ├── pad[60]                                                  │
│  ├── head [uint32_t, 4 bytes]                               │
│  └── pad[64]                                                  │
├─────────────────────────────────────────────────────────────┤
│  Packet[4096] [64 bytes each, alignas(64)]                   │
│  ├── timestamp_ns [uint64_t]                                  │
│  ├── sequence [uint64_t]                                      │
│  ├── symbol_id [uint32_t]                                     │
│  ├── msg_type [uint32_t]                                      │
│  ├── price [double]                                           │
│  ├── quantity [uint32_t]                                      │
│  ├── flags [uint32_t]                                         │
│  └── pad[24]                                                  │
└─────────────────────────────────────────────────────────────┘
```

**Why 128-byte alignment for controls?**
- A single cache line (64 bytes) is sufficient for current x86-64
- 128 bytes ensures compatibility with future 128-byte cache lines (ARM, Intel Xeon Phi)
- The atomic sits at the center, maximally distant from both neighbors
- Guarantees no false sharing even with aggressive prefetching

### Producer-Consumer Protocol

```
Producer (CPU 1)                              Consumer (CPU 2)
├─ rdtscp → timestamp_ns                      ├─ rdtscp → now
├─ write packet to buffer_[tail]              ├─ read packet from buffer_[head]
├─ sfence (release)                           ├─ lfence (acquire)
├─ tail = (tail + 1) & mask                   ├─ head = (head + 1) & mask
└─ if full: drop packet (HFT behavior)         └─ if empty: spin with pause
```

**Memory ordering:**
- **Release fence** (producer): Ensures packet write is visible before tail update
- **Acquire fence** (consumer): Ensures consumer sees all writes before reading packet
- On x86-64 TSO, stores are naturally ordered; fences are for documentation and non-x86 portability

### Zero Kernel Noise Checklist

| Technique | Implementation | Purpose |
|-----------|---------------|---------|
| `mlockall` | `MCL_CURRENT \| MCL_FUTURE` | Prevent page faults |
| `SCHED_FIFO` | Priority 99/98 | Real-time scheduling, no preemption |
| `pthread_setaffinity_np` | CPU 1 / CPU 2 | Physical core isolation |
| `numa_run_on_node` | Node 0 | NUMA-local memory |
| `natska_pause()` | x86 `pause` instruction | Spin-loop hint, SMT yield |
| `natska_rdtscp()` | Serializing TSC read | Nanosecond timing |
| `isolcpus` (boot) | `isolcpus=1-2` | Kernel exclusion from HFT cores |
| `nohz_full` (boot) | `nohz_full=1-2` | Disable timer interrupts |
| `rcu_nocbs` (boot) | `rcu_nocbs=1-2` | Offload RCU callbacks |

### Python Integration

The Python research framework connects to the C++ engine via:

1. **Shared memory**: `mmap()` of the ring buffer region
2. **Binary serialization**: 64-byte fixed struct (no parsing overhead)
3. **Numba JIT**: Python hot paths compiled to machine code
4. **Polars**: Vectorized DataFrame operations for research speed

```python
# Python reads C++ Packet directly from shared memory
import mmap
import struct

with open("/dev/shm/natska_ringbuffer", "r+b") as f:
    mm = mmap.mmap(f.fileno(), 256 * 1024)

    # Read 64-byte Packet at offset
    packet_bytes = mm[offset:offset+64]
    timestamp_ns, sequence, price = struct.unpack('<QQd', packet_bytes[:24])
```

---

## Benchmark Methodology

### TSC Calibration

```cpp
// Calibrate TSC frequency against std::chrono
uint64_t tsc_start = natska_rdtscp();
auto wall_start = std::chrono::steady_clock::now();
std::this_thread::sleep_for(100ms);
uint64_t tsc_end = natska_rdtscp();
auto wall_end = std::chrono::steady_clock::now();

double tsc_hz = (tsc_end - tsc_start) / wall_ns * 1e9;
```

### Latency Measurement

```cpp
// Producer: timestamp before push
pkt.timestamp_ns = TSCTimer::now();
ring_buffer_.try_push(pkt);

// Consumer: measure elapsed time after pop
uint64_t now = TSCTimer::now();
uint64_t latency = now - pkt.timestamp_ns;
```

**What this measures:** Time from packet creation to packet consumption, including:
- Ring buffer write (1 cache line store)
- Memory fence
- Cache coherence delay
- Ring buffer read (1 cache line load)
- Does NOT include: producer spin time, consumer processing time

### Histogram Design

Linear buckets for 0-1μs (10ns resolution), then logarithmic for tail events:

```
Bucket 0:   0-10 ns   (TSC read overhead)
Bucket 1:  10-20 ns   (L1 cache hit)
Bucket 2:  20-30 ns   (L1 cache hit + fence)
...
Bucket 14: 140-150 ns ← Peak density (81.5% of packets)
...
Bucket 100+: 1μs+     (Cache misses, interrupts)
```

---

## Production Integration Path

### Solarflare Onload / TCPDirect

```cpp
// Replace simulated producer with:
struct onload_zc_rx_msg msg;
while (onload_zc_recv(fd, &msg, 1, ONLOAD_ZC_RECV_SPIN) == 1) {
    Packet pkt;
    pkt.timestamp_ns = msg.timestamp;  // Hardware timestamp from NIC
    // Parse market data from msg.iov[0].iov_base
    ring_buffer_.try_push(pkt);
}

// Replace simulated consumer with:
if (should_send_order) {
    onload_send(fd, order_buf, order_len, ONLOAD_MSG_WARM);
}
```

### AMD Solarflare X4 (CTPIO)

The latest generation supports **Cut-Through Programmed I/O** — transmission starts before the packet finishes crossing PCIe, achieving sub-microsecond wire-to-wire latency.

---

*Architecture documentation for Natska Quant Toolkit.*
*Contact: nanyam22@gmail.com*
