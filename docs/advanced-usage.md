---
layout: default
---

[< Previous: Basic Usage](./basic-usage.html) | [🏠 Home](./) | [Next: Performance Metrics >](./performance-metrics.html)
<hr>

# Advanced Usage (Client & Multicast)

`cpp-udpnet` provides the `UdpSender` class for scenarios where you need to actively send datagrams (e.g., as a client) or participate in multicast groups.

## Using UdpSender (Client)

A typical client binds to a local port to receive responses and uses `Send` to transmit data to a server.

```cpp
#include "cppudpnet.hpp"
#include <iostream>
#include <string>

int main() {
    cppudpnet::UdpSender client;

    // Bind to a local port to receive responses (optional, but needed if you expect replies).
    // Binding to `0` allows the OS to assign an ephemeral port dynamically.
    // Bind() only records the port; the socket is bound when Start() is called.
    client.Bind(0);

    client.SetDataHandler([](const cppudpnet::PeerAddress& peer,
                             const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Response from " << peer.ToString() << ": " << text << std::endl;
    });

    try {
        client.Start();
        std::cout << "Client bound to port: " << client.GetLocalPort() << std::endl;

        if (!client.Send("127.0.0.1", 8080, "Hello UDP Server!")) {
            std::cerr << "Send failed" << std::endl;
        }
        std::cout << "Sent message. Press Enter to exit." << std::endl;
        std::cin.get();

        client.Stop();
    } catch (const std::exception& e) {
        std::cerr << "Failed: " << e.what() << std::endl;
    }

    return 0;
}
```

### How `UdpSender` Works

- `Start()` creates a dual-stack IPv6 socket (with `IPV6_V6ONLY` disabled) and falls back to IPv4 if IPv6 is unavailable, so the same sender can reach both IPv4 and IPv6 destinations.
- If `Bind()` was **not** called, the sender is send-only: no receive thread is started and the data handler is never invoked.
- If `Bind()` was called, a background poll loop receives responses. Unlike `UdpListener`, the `UdpSender` data handler is invoked **directly on the poll thread**, so keep it short or hand work off to your own queue. An exception thrown by the handler is caught and reported through the error handler (error code `0`); calling `Stop()` from the handler throws `std::logic_error`.
- Responses larger than `SetMaxDatagramSize()` are dropped and counted in `SenderStats::packets_truncated`.
- `Send()` returns `false` if the sender is not running, the destination cannot be resolved, or `sendto()` fails. Failures are also reported through `SetErrorHandler` and the `"error_events"` topic of `GetEventBroker()`.
- `UdpSender` supports the same socket options as `UdpListener`: `SetMaxDatagramSize`, `SetRecvBufferSize`, `SetSendBufferSize`, `SetBroadcast`, `SetDontFragment`, `SetMaxPacingRate`, and `ApplyProfile`/`GetProfile`. Configure them before calling `Start()`.

## Multicast Support

`cpp-udpnet` makes it trivial to join and leave multicast groups. Multicast allows a single datagram to be received by multiple hosts.

### Multicast Sender

To send multicast datagrams, you simply send to the multicast group address (e.g., `239.255.0.1`).

```cpp
#include "cppudpnet.hpp"
#include <iostream>
#include <string>
#include <thread>
#include <chrono>

int main() {
    cppudpnet::UdpSender sender;

    try {
        sender.Start();

        for (int i = 0; i < 10; ++i) {
            std::string message = "Multicast message #" + std::to_string(i + 1);
            sender.Send("239.255.0.1", 9000, message);
            std::cout << "Sent: " << message << std::endl;
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }

        sender.Stop();
    } catch (const std::exception& e) {
        std::cerr << "Failed: " << e.what() << std::endl;
    }

    return 0;
}
```

### Multicast Receiver

To receive multicast datagrams, bind to the multicast port and join the group using `JoinMulticast()` after `Start()` (the socket must be open). Use `LeaveMulticast()` to leave a group; any groups still joined are left automatically on `Stop()`.

```cpp
#include "cppudpnet.hpp"
#include <iostream>
#include <string>

int main() {
    // Bind to the port we expect multicast traffic on
    cppudpnet::UdpListener receiver(9000, "0.0.0.0");

    receiver.SetDataHandler([](uint64_t session_id, const cppudpnet::PeerAddress& peer,
                               const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Multicast received from " << peer.ToString() << ": " << text << std::endl;
    });

    try {
        receiver.Start();
        
        // Join the multicast group
        receiver.JoinMulticast("239.255.0.1");
        std::cout << "Joined multicast group 239.255.0.1. Waiting for data..." << std::endl;

        std::cin.get();
        receiver.LeaveMulticast("239.255.0.1");
        receiver.Stop();
    } catch (const std::exception& e) {
        std::cerr << "Failed: " << e.what() << std::endl;
    }

    return 0;
}
```

Both `UdpListener` and `UdpSender` provide `JoinMulticast()` / `LeaveMulticast()`. IPv4 groups (e.g. `239.255.0.1`) use `IP_ADD_MEMBERSHIP`, IPv6 groups (e.g. `ff02::1`) use `IPV6_JOIN_GROUP`; both join on the default interface. `JoinMulticast()` throws `std::runtime_error` if the socket is not open or the address is not a valid IP, and `std::system_error` if the OS rejects the join.

## Address Resolution Cache

`Send()` accepts hostnames as well as literal IPs. On an IPv4-only socket (e.g. a listener bound to `"127.0.0.1"`), only IPv4 addresses are considered, so names like `localhost` that also resolve to `::1` still work; dual-stack sockets use the first address returned. Resolved addresses are cached internally per `(host, port)` so that high-rate sending does not call `getaddrinfo()` for every datagram. The cache is keyed by host, port and address family, holds up to 1024 entries with a 60-second TTL; expired entries are purged first, then the least-recently-resolved entries are evicted when the cache is full.

## Advanced Socket Options

`cpp-udpnet` exposes additional socket tuning options for performance and path optimization:

### Don't Fragment (DF) & PMTUD
By default, large UDP datagrams are fragmented by the IP layer. To enforce Path MTU Discovery or prevent IP-level fragmentation, enable Don't Fragment:
```cpp
// Set on UdpListener or UdpSender before Start()
client.SetDontFragment(true);  // Default: false
```
On Windows, this configures `IP_DONTFRAGMENT` / `IPV6_DONTFRAG`. On Linux, this configures `IP_MTU_DISCOVER` / `IPV6_MTU_DISCOVER` (sets `IP_PMTUDISC_DO` / `IPV6_PMTUDISC_DO`).

### Max Pacing Rate
On supported Linux systems, you can enforce kernel-level packet pacing to reduce buffer overflows and packet drops at the network driver interface:
```cpp
// Set pacing rate in bytes per second (e.g., 100 MB/s)
client.SetMaxPacingRate(100 * 1024 * 1024);
```
This configures the `SO_MAX_PACING_RATE` socket option. It is a no-op on platforms that do not define `SO_MAX_PACING_RATE` (e.g. Windows, macOS). The default `0` leaves pacing disabled.

### Socket Profiles (`UdpProfile`)
`UdpSender` supports the `ApplyProfile()` and `GetProfile()` methods, allowing client applications to configure receive/send socket buffers and datagram size limits in one call:

```cpp
// Apply pre-configured profile
client.ApplyProfile(cppudpnet::UdpProfile::ReliableLAN());

// Query current settings
cppudpnet::UdpProfile prof = client.GetProfile();
```

<hr>
[< Previous: Basic Usage](./basic-usage.html) | [🏠 Home](./) | [Next: Performance Metrics >](./performance-metrics.html)
