---
layout: default
---

# cpp-udpnet

`cpp-udpnet` is a robust, cross-platform, header-only C++17 library for UDP networking. It uses `cpp-pubsub` for event dispatching and `cpp-asyncworker` for concurrent datagram processing, providing easy-to-use, non-blocking UDP capabilities.

### Key Features
- **Cross-Platform:** Works natively on Windows (`Winsock2`/`WSAPoll`, MSVC and MinGW-w64) and Linux/macOS (POSIX `poll`).
- **DNS Resolution & IPv6:** Resolve hostnames dynamically. Fully supports both IPv4 and IPv6 (`AF_INET6`), including dual-stack wildcard binding.
- **Asynchronous & Non-Blocking:** High-performance background event loop ensures the main thread is never stalled by network IO.
- **Built-in Thread Pool with Peer Affinity:** `UdpListener` automatically dispatches incoming datagrams to a background worker pool, guaranteeing that callbacks for any single peer are executed serially (in-order), while different peers are processed concurrently.
- **Backpressure:** Per-worker queues are bounded (`SetMaxQueueSize`, default 10000); excess datagrams are dropped and counted instead of growing memory without limit.
- **Event-Driven:** Uses the `cpp-pubsub` broker to publish events whenever peers connect or time out.
- **Peer Address API:** Retrieve the remote peer's IP address and port from any datagram, or look it up by session ID with `GetPeerAddress()`.
- **Dynamic Port Discovery:** Bind to port `0` and use `GetLocalPort()` to safely discover OS-assigned ephemeral ports.
- **DNS Caching:** A bounded internal resolution cache (LRU eviction, 1024 entries, 60s TTL) minimizes `getaddrinfo()` calls during high-volume sending.
- **Multicast Support:** Join and leave IPv4/IPv6 multicast groups with a single API call.
- **Broadcast Support:** Enable `SO_BROADCAST` for subnet-level datagram delivery.
- **Peer Session Tracking:** Automatic peer lifecycle tracking with configurable idle timeouts.
- **Highly Configurable:** Fine-tune socket options (receive/send buffer sizes, broadcast, Don't Fragment, pacing rate), worker thread count, queue limits, maximum datagram sizes, and idle timeouts.
- **Configuration Profiles:** Apply pre-tuned transport profiles (`HighThroughput`, `HighLatency`, `LowBandwidth`, `ReliableLAN`) or custom `UdpProfile` instances for fast socket optimization.
- **Performance Metrics:** Monitor cumulative bytes/packets sent and received, dropped packets and active peer counts, track sliding-window throughput with `ThroughputTracker`, and format results with `ScaleBytes`/`ScaleBits`.
- **Robust Error Handling:** Synchronous setup methods use exceptions (`std::system_error`), while asynchronous background errors are reported via callbacks and PubSub events.

### Documentation

| Page | Description |
|------|-------------|
| [Getting Started](./getting-started.html) | Installation, integration & CMake options |
| [Basic Usage](./basic-usage.html) | `UdpListener` — receiving datagrams, events, configuration |
| [Advanced Usage](./advanced-usage.html) | `UdpSender` — sending datagrams, multicast, socket options |
| [Performance Metrics](./performance-metrics.html) | Stats, throughput tracking & formatting helpers |
| [Architecture & Examples](./architecture-and-examples.html) | Threading model, example programs & tests |
