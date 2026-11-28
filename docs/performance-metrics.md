---
layout: default
---

[< Previous: Advanced Usage](./advanced-usage.html) | [🏠 Home](./) | [Next: Architecture & Examples >](./architecture-and-examples.html)
<hr>

# Performance Metrics

Both `UdpListener` and `UdpSender` maintain atomic counters for tracking network throughput and active peers. This allows you to monitor the performance of your application in real-time without introducing significant overhead.

## Fetching Stats

You can fetch the current metrics by calling `GetStats()`, which returns a structure containing cumulative totals.

For `UdpListener`:
```cpp
cppudpnet::ListenerStats stats = server.GetStats();
std::cout << "Packets Received: " << stats.packets_received << "\n"
          << "Bytes Received: " << stats.bytes_received << "\n"
          << "Packets Sent: " << stats.packets_sent << "\n"
          << "Bytes Sent: " << stats.bytes_sent << "\n"
          << "Active Peers: " << stats.active_peers << "\n"
          << "Total Historical Peers: " << stats.total_peers << "\n"
          << "Packets Dropped: " << stats.packets_dropped << "\n"
          << "Packets Truncated: " << stats.packets_truncated << std::endl;
```

| `ListenerStats` field | Meaning |
|---|---|
| `bytes_received` / `packets_received` | Datagrams read from the socket (counted before queueing, so queue-dropped datagrams are included) |
| `bytes_sent` / `packets_sent` | Datagrams successfully passed to `sendto()` via `Send()` |
| `active_peers` | Peers currently tracked (not yet timed out) |
| `total_peers` | Distinct peer sessions seen since construction |
| `packets_dropped` | Datagrams discarded because a worker queue reached `SetMaxQueueSize()` |
| `packets_truncated` | Datagrams discarded because they exceeded `SetMaxDatagramSize()` (not included in `packets_received`/`bytes_received`) |

For `UdpSender`:
```cpp
cppudpnet::SenderStats stats = client.GetStats();
std::cout << "Packets Sent: " << stats.packets_sent << "\n"
          << "Bytes Sent: " << stats.bytes_sent << "\n"
          << "Packets Received: " << stats.packets_received << "\n"
          << "Bytes Received: " << stats.bytes_received << "\n"
          << "Packets Truncated: " << stats.packets_truncated << std::endl;
```

The receive counters of `SenderStats` only advance when the sender was bound with `Bind()` before `Start()`.

To calculate real-time throughput (e.g., Mbps or packets/sec), you can sample `GetStats()` at regular intervals (e.g., every second) and calculate the delta between the current and previous sample.

The byte and packet counters are relaxed atomics, so calling `GetStats()` is safe from any thread and does not block the event loop or the worker pool. (`UdpListener::GetStats()` briefly takes the peer-table lock to read `active_peers`.) Counters are cumulative for the lifetime of the object and are not reset by `Stop()`/`Start()`.

## Sliding-Window Throughput Tracking

`cpp-udpnet` includes a built-in `ThroughputTracker` template helper class to measure sliding-window send and receive throughput asynchronously:

```cpp
#include "cppudpnet.hpp"

// Create a tracker for a UdpSender or UdpListener (polls stats in the background).
// The optional second argument sets the sliding window (default: 1 second).
cppudpnet::ThroughputTracker<cppudpnet::UdpSender> tracker(client);
cppudpnet::ThroughputTracker<cppudpnet::UdpListener> server_tracker(
    server, std::chrono::seconds(5));

// Query real-time send/recv throughput (bytes/second) over the sliding window
double send_speed = tracker.GetSendThroughputBytesPerSec();
double recv_speed = tracker.GetRecvThroughputBytesPerSec();
```

The tracker samples `GetStats()` every 100 ms on its own thread, which starts in the constructor and is joined in the destructor. It holds a reference to the node, so the `UdpSender`/`UdpListener` must outlive the tracker. Because it uses low-frequency polling of atomic stats rather than per-packet notifications, `ThroughputTracker` adds virtually no overhead on the hot send and receive paths.

## Formatting Helpers

`ScaleBytes()` and `ScaleBits()` convert raw numbers into human-readable values. Both return a `ScaledUnit { double value; const char* unit; }`:

- `ScaleBytes(uint64_t bytes)` — binary units (`B`, `KB`, `MB`, `GB`, `TB`; divides by 1024).
- `ScaleBits(double bits_per_sec)` — decimal rate units (`bps`, `Kbps`, `Mbps`, `Gbps`, `Tbps`; divides by 1000).

```cpp
#include <cstdio>

auto total = cppudpnet::ScaleBytes(server.GetStats().bytes_received);
auto rate  = cppudpnet::ScaleBits(tracker.GetRecvThroughputBytesPerSec() * 8.0);
std::printf("Received %.2f %s at %.2f %s\n", total.value, total.unit, rate.value, rate.unit);
```

The `throughput` example (`examples/throughput.cpp`) shows these helpers together with `ThroughputTracker` in a complete benchmark.

<hr>
[< Previous: Advanced Usage](./advanced-usage.html) | [🏠 Home](./) | [Next: Architecture & Examples >](./architecture-and-examples.html)
