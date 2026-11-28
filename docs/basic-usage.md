---
layout: default
---

[< Previous: Getting Started](./getting-started.html) | [🏠 Home](./) | [Next: Advanced Usage >](./advanced-usage.html)
<hr>

# Basic Usage (Server)

The `UdpListener` class allows you to create a high-performance UDP receiver that automatically dispatches incoming datagrams to a background worker pool.

## Starting the Server

```cpp
#include "cppudpnet.hpp"
#include <iostream>

int main() {
    // Construct UdpListener. Can bind to IPv4 (e.g., "0.0.0.0"), IPv6 (e.g., "::"), or a hostname.
    // The default "0.0.0.0" first tries a dual-stack IPv6 socket (IPv4 + IPv6),
    // falling back to IPv4-only if IPv6 is unavailable.
    cppudpnet::UdpListener server(8080, "0.0.0.0");

    // Set a handler to process incoming datagrams
    server.SetDataHandler([](uint64_t session_id, const cppudpnet::PeerAddress& peer,
                             const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Received from " << peer.ToString() << ": " << text << std::endl;
    });

    try {
        server.Start();
        std::cout << "Server running. Press Enter to stop." << std::endl;
        std::cin.get();
        server.Stop();
    } catch (const std::exception& e) {
        std::cerr << "Failed to start server: " << e.what() << std::endl;
    }

    return 0;
}
```

The `session_id` passed to the data handler is a random, non-zero 64-bit identifier assigned when a peer address is first seen. It stays the same until the peer times out (or the listener stops). You can look up the address of a live session with `GetPeerAddress(session_id)`, which throws `std::runtime_error` if the session is unknown.

IPv4 peers that arrive on a dual-stack socket are reported with their plain IPv4 address (the `::ffff:` prefix is stripped), so `PeerAddress::ToString()` yields e.g. `127.0.0.1:50000`.

## Dynamic Port Discovery

If you want the operating system to dynamically assign an available port for you (e.g., to avoid port conflicts), you can bind to port `0`. After starting the server, you can discover which port was assigned using `GetLocalPort()`:

```cpp
cppudpnet::UdpListener server(0, "0.0.0.0");
server.Start();

uint16_t assigned_port = server.GetLocalPort();
std::cout << "Server dynamically bound to port: " << assigned_port << std::endl;
```

## Error Handling

`cpp-udpnet` splits error handling into two categories: synchronous and asynchronous.

1. **Synchronous Errors**: Methods like `Start()` and `JoinMulticast()` are called directly by your application. If they fail (e.g., port in use, invalid IP, already running), they throw a `std::system_error` or `std::runtime_error`.
2. **Asynchronous Errors**: Failures in the background poll thread (`poll()` / `recvfrom()`), failed sends (address resolution or `sendto()` errors), and exceptions thrown by your data handler on a worker thread (reported with error code `0`) are published on the internal PubSub broker to the `"error_events"` topic as a `cppudpnet::ErrorEvent`. You can also use `server.SetErrorHandler` for a direct callback.

`Send()` never throws: it returns `true` on success and `false` if the listener is not running or the send failed. `Send()`, `GetLocalPort()` and `JoinMulticast()` are safe to call from any thread, including concurrently with `Stop()`: `Stop()` waits for in-flight calls before closing the socket, and later calls return `false` / `0`.

Exceptions thrown by your error handler are caught and logged rather than propagated.

> **Note:** `Stop()` must not be called from the listener's own data handler, error handler or worker threads; doing so throws `std::logic_error`. Signal another thread to stop the listener instead.

Here is an example of subscribing to background error events via the PubSub broker:
```cpp
cpppubsub::Worker worker;
auto err_sub = server.GetEventBroker().Subscribe<cppudpnet::ErrorEvent>("error_events");
worker.AddSubscription<cppudpnet::ErrorEvent>(err_sub, [](const cppudpnet::ErrorEvent& event) {
    std::cerr << "Background error [" << event.error_code << "]: " << event.message << std::endl;
});
worker.Start();
```

And here is an example of setting a direct error handler callback on the server:
```cpp
server.SetErrorHandler([](int error_code, const std::string& message) {
    std::cerr << "Direct callback error [" << error_code << "]: " << message << std::endl;
});
```

## Connection State Events

Since UDP is connectionless, `cpp-udpnet` provides virtual peer session tracking. When a new peer address is seen for the first time, a `Connected` event is published on the `"state_events"` topic. When a peer's idle timeout expires, a `Disconnected` event is published. Calling `Stop()` also publishes a `Disconnected` event for every peer that is still tracked. Each `ConnectionEvent` carries the `peer`, its `session_id`, and the `state`.

Events are published after internal locks are released, so subscribers may safely call back into the listener (e.g. `GetStats()` or `Send()`).

```cpp
cpppubsub::Worker worker;
auto sub = server.GetEventBroker().Subscribe<cppudpnet::ConnectionEvent>("state_events");

worker.AddSubscription<cppudpnet::ConnectionEvent>(sub, [](const cppudpnet::ConnectionEvent& event) {
    if (event.state == cppudpnet::ConnectionState::Connected) {
        std::cout << "New peer: " << event.peer.ToString() << std::endl;
    } else {
        std::cout << "Peer timed out: " << event.peer.ToString() << std::endl;
    }
});

// Start the worker thread
worker.Start();
```

## Logging

You can configure a global logger callback to capture internal logs from the `cpp-udpnet` library.

```cpp
cppudpnet::SetLogger([](cppudpnet::LogSeverity severity, const std::string& className, const std::string& message) {
    std::string sevStr;
    switch (severity) {
        case cppudpnet::LogSeverity::Debug: sevStr = "DEBUG"; break;
        case cppudpnet::LogSeverity::Info:  sevStr = "INFO"; break;
        case cppudpnet::LogSeverity::Warn:  sevStr = "WARN"; break;
        case cppudpnet::LogSeverity::Error: sevStr = "ERROR"; break;
    }
    std::cout << "[" << sevStr << "] " << className << ": " << message << std::endl;
});
```

## Server Configuration

`UdpListener` provides configuration methods to control socket-level behavior, resource bounds, and thread pooling. All of these settings are applied when `Start()` is called, so configure them **before** starting the listener (or stop and restart it to apply changes).

### Idle Timeout
Peers that have been inactive (no datagrams received) for longer than the specified duration are considered disconnected. Timeouts are checked by the poll loop at least once per second, so expiry has roughly one-second granularity.

```cpp
server.SetIdleTimeout(std::chrono::seconds(60));  // Default: 60s
```

### Maximum Datagram Size
Controls the maximum size of the receive buffer for each `recvfrom()` call.

```cpp
server.SetMaxDatagramSize(1500);  // Default: 65507 (max UDP payload)
```

### Socket Buffer Sizes
Configures the kernel socket receive and send buffer sizes (`SO_RCVBUF` / `SO_SNDBUF`). The default `0` leaves the OS default in place; values above `INT_MAX` are clamped. The kernel may clamp or round the requested values (e.g. Linux caps them at `net.core.rmem_max` / `wmem_max`).

```cpp
server.SetRecvBufferSize(262144);  // 256 KB
server.SetSendBufferSize(262144);  // 256 KB
```

### Configuration Profiles (`UdpProfile`)
Instead of tuning buffer sizes and payload parameters individually, you can apply pre-configured performance profiles using `ApplyProfile()` or inspect current parameters using `GetProfile()`. `ApplyProfile()` only overrides fields that are greater than zero. `GetProfile()` reports the values configured on the object (a buffer size of `0` means "OS default"), not the values the kernel actually granted.

```cpp
// Apply high-throughput profile
server.ApplyProfile(cppudpnet::UdpProfile::HighThroughput());

// Retrieve active profile structure
cppudpnet::UdpProfile profile = server.GetProfile();
std::cout << "Recv Buffer: " << profile.socket_recv_buffer_size << " bytes\n"
          << "Send Buffer: " << profile.socket_send_buffer_size << " bytes\n"
          << "Max Datagram: " << profile.max_datagram_size << " bytes" << std::endl;
```

#### Available Factory Presets:
- `UdpProfile::HighThroughput()` — 32 MB receive & send buffers, 1200 bytes max datagram size. Optimized for high-rate datagram streaming over local networks.
- `UdpProfile::HighLatency()` — 16 MB receive & send buffers, 1400 bytes max datagram size. Optimized for high bandwidth-delay product links.
- `UdpProfile::LowBandwidth()` — 512 KB receive & send buffers, 1200 bytes max datagram size. Low memory profile for resource-constrained environments.
- `UdpProfile::ReliableLAN()` — 4 MB receive & send buffers, 1450 bytes max datagram size. Standard profile for LAN environments.

A default-constructed `UdpProfile{}` uses 8 MB receive & send buffers and a 1200 byte max datagram size. You can also build a custom profile by setting `socket_recv_buffer_size`, `socket_send_buffer_size`, and `max_datagram_size` directly.

> **Note:** `max_datagram_size` sets the receive buffer size. Incoming datagrams larger than this are **dropped** (never delivered truncated): each one is counted in `ListenerStats::packets_truncated` and logged at `Warn` level. Lower it only if you know your peers' maximum payload; the presets' 1200–1450 byte limits suit MTU-sized traffic.


### Broadcast
Enables the `SO_BROADCAST` socket option to allow sending and receiving broadcast datagrams.

```cpp
server.SetBroadcast(true);  // Default: false
```

### Worker Pool Sizing
Controls the number of background worker threads. On `Start()`, the listener creates this many single-threaded `cppasyncworker::WorkerPool` instances; each datagram is routed to a pool by hashing its peer's session ID, which is what provides per-peer ordering. A value of `0` is treated as `1`.

```cpp
server.SetWorkerThreads(2);  // 2 worker threads (Default: std::thread::hardware_concurrency())
```

### Worker Queue Limit (Backpressure)
Bounds the number of pending datagrams queued on **each** worker. When a worker's queue is full, newly received datagrams destined for it are dropped (a `Warn` log entry is emitted and `ListenerStats::packets_dropped` is incremented) instead of letting memory grow without bound when the data handler cannot keep up.

```cpp
server.SetMaxQueueSize(5000);              // Default: 10000; 0 = unbounded
size_t limit = server.GetMaxQueueSize();
```

## Replying to Peers

The `UdpListener` can send datagrams back to any peer using their address:

```cpp
server.SetDataHandler([&server](uint64_t session_id, const cppudpnet::PeerAddress& peer,
                                 const std::vector<uint8_t>& data) {
    std::string text(data.begin(), data.end());
    // Echo back to the sender
    server.Send(peer, "Echo: " + text);
});
```

You can also send to an arbitrary host:port:

```cpp
server.Send("192.168.1.100", 9000, "Hello there!");
```

<hr>
[< Previous: Getting Started](./getting-started.html) | [🏠 Home](./) | [Next: Advanced Usage >](./advanced-usage.html)
