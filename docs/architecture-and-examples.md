---
layout: default
---

[< Previous: Performance Metrics](./performance-metrics.html) | [🏠 Home](./)
<hr>

# Architecture & Examples

`cpp-udpnet` is designed for high performance and low latency. It achieves this by decoupling the OS-level socket polling from the user-level data processing.

## Threading Model

The library employs a producer-consumer architecture:

1. **Event Loop Thread (Producer):** A single background thread polls the non-blocking UDP socket using native system calls (`poll` on POSIX, `WSAPoll` on Windows) together with an internal wake-up channel (a pipe on POSIX, a loopback socket pair on Windows) so `Stop()` can interrupt it immediately. When the socket is readable, the loop drains all pending datagrams with `recvfrom()`, updates peer tracking, and hands each datagram off. The poll uses a 1-second timeout so idle-peer checks run even when no traffic arrives.
2. **Worker Pool (Consumers):** Each datagram is dispatched to one of `SetWorkerThreads()` single-threaded `cppasyncworker::WorkerPool` instances, where your data handler runs.

### Peer Affinity

To ensure correct ordering, `cpp-udpnet` guarantees **Peer Affinity**. The worker for a datagram is chosen by hashing the peer's session ID, so all datagrams from a specific `PeerAddress` (IP + Port) are executed serially, in arrival order, by the same worker thread. This prevents race conditions in your per-peer application logic, while still allowing data from *different* peers to be processed concurrently.

### Backpressure

Each worker queue is bounded by `SetMaxQueueSize()` (default 10000). If a slow handler lets a queue fill up, the event loop drops new datagrams for that worker rather than buffering without limit; drops are counted in `ListenerStats::packets_dropped`.

### UdpSender

`UdpSender` uses a simpler model: sends happen synchronously on the calling thread, and, if `Bind()` was called, a single poll thread receives responses and invokes the data handler directly on that thread (no worker pool).

### Events

Connection (`"state_events"`) and error (`"error_events"`) events are published through a `cpppubsub::PubSub` broker owned by each listener/sender (`GetEventBroker()`). Events are published after internal locks are released, so subscribers can safely call back into the object.

### Shutdown

`Stop()` clears the running flag first, so new `Send()` / `GetLocalPort()` / `JoinMulticast()` calls return immediately, then waits for calls already in flight before leaving multicast groups and closing the socket. Because it joins the poll thread and worker threads, `Stop()` throws `std::logic_error` if called from one of those threads (i.e. from inside a handler).

## Included Examples

The `examples/` directory contains several complete, buildable programs demonstrating how to use `cpp-udpnet` in various scenarios:

| Source | Executable | Description |
|---|---|---|
| `server.cpp` | `udp_server` | `UdpListener` echo server on port 8080 that also logs peer connect/disconnect events via the PubSub broker. |
| `client.cpp` | `udp_client` | `UdpSender` bound to an ephemeral port; sends a message to the server and prints the reply. |
| `multicast_sender.cpp` | `multicast_sender` | Sends a datagram to the multicast group `239.255.0.1:9000` once per second. |
| `multicast_receiver.cpp` | `multicast_receiver` | Joins `239.255.0.1` on port 9000 and prints the datagrams sent by the multicast sender. |
| `throughput.cpp` | `udp_throughput` | Local echo benchmark that measures throughput, packets echoed and loss rate, and reports peak/average throughput using `ThroughputTracker`, `ScaleBytes` and `ScaleBits`. |

Examples and tests are built by default when `cpp-udpnet` is the top-level CMake project:

```bash
cmake -S . -B build
cmake --build build
```

Run the echo demo with `./build/examples/udp_server` in one terminal and `./build/examples/udp_client` in another.

## Running the Tests

The unit tests (`tests/test_udpnet.cpp`) use GoogleTest (v1.18.0, fetched automatically) and are registered with CTest:

```bash
cmake --build build
ctest --test-dir build --output-on-failure
```

Set `-DCPPUDPNET_BUILD_EXAMPLES=OFF` or `-DCPPUDPNET_BUILD_TESTS=OFF` to skip either.

<hr>
[< Previous: Performance Metrics](./performance-metrics.html) | [🏠 Home](./)
