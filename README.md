# cpp-udpnet

`cpp-udpnet` is a fast, cross-platform, and asynchronous C++17 library for UDP networking. It provides robust receiver (`UdpListener`) and sender (`UdpSender`) abstractions powered by a non-blocking event loop and background thread pools.

## Features
- **Header-Only:** Include `cppudpnet.hpp` in your project.
- **Cross-Platform:** Native support for Windows (`Winsock2`) and POSIX (`poll`).
- **DNS Resolution & IPv6:** Resolve hostnames dynamically. Fully supports both IPv4 and IPv6 (`AF_INET6`), including dual-stack wildcard binding.
- **Asynchronous & Non-Blocking:** High-performance background event loop ensures the main thread is never stalled by network IO.
- **Built-in Thread Pool with Peer Affinity:** Automatically dispatches incoming datagrams to a background worker pool, guaranteeing that callbacks for any single peer are executed serially (in-order), while different peers are processed concurrently.
- **Event-Driven:** Uses the `cpp-pubsub` broker to publish events whenever peers connect or time out.
- **Peer Address API:** Retrieve the remote peer's IP address and port from any datagram event.
- **Dynamic Port Discovery:** Bind to port `0` and use `GetLocalPort()` to safely discover OS-assigned ephemeral ports.
- **DNS Caching:** Internal resolution caching minimizes system calls and DNS lookups during high-volume datagram dispatching.
- **Multicast Support:** Join and leave multicast groups with a single API call. Supports both IPv4 and IPv6 multicast.
- **Broadcast Support:** Enable `SO_BROADCAST` for subnet-level datagram delivery.
- **Peer Session Tracking:** Automatic peer tracking with configurable idle timeouts and disconnect events.
- **Highly Configurable:** Fine-tune socket options (receive/send buffer sizes, broadcast), thread pool bounds, maximum datagram sizes, and idle timeouts.
- **Configuration Profiles:** Apply pre-tuned transport profiles (`HighThroughput`, `HighLatency`, `LowBandwidth`, `ReliableLAN`) or custom `UdpProfile` instances for fast socket optimization.
- **Performance Metrics:** Monitor cumulative bytes/packets sent and received, active peer counts, and calculate real-time throughput using formatting helpers.
- **Robust Error Handling:** Synchronous setup methods use exceptions (`std::system_error`), while asynchronous background errors are reported via callbacks and PubSub events.

## Integration

```cmake
include(FetchContent)

FetchContent_Declare(
  cppudpnet
  GIT_REPOSITORY https://github.com/jonoton/cpp-udpnet.git
  GIT_TAG main
)
FetchContent_MakeAvailable(cppudpnet)

target_link_libraries(your_target PRIVATE cppudpnet::cppudpnet)
```

## Quick Start (Server)

```cpp
#include "cppudpnet.hpp"
#include <iostream>

int main() {
    cppudpnet::UdpListener server(8080);

    server.SetDataHandler([&server](uint64_t session_id,
                                     const cppudpnet::PeerAddress& peer,
                                     const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Received from " << peer.ToString() << ": " << text << std::endl;
        server.Send(peer, "Echo: " + text);
    });

    server.Start();
    std::cout << "UDP Server running. Press Enter to stop." << std::endl;
    std::cin.get();
    server.Stop();
    return 0;
}
```

## Quick Start (Client)

```cpp
#include "cppudpnet.hpp"
#include <iostream>

int main() {
    cppudpnet::UdpSender client;
    client.Bind(8081);  // Bind to receive responses

    client.SetDataHandler([](const cppudpnet::PeerAddress& peer,
                             const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Response from " << peer.ToString() << ": " << text << std::endl;
    });

    client.Start();
    client.Send("127.0.0.1", 8080, "Hello UDP!");
    std::cin.get();
    client.Stop();
    return 0;
}
```

## Documentation

Full documentation is available at [https://jonoton.github.io/cpp-udpnet/](https://jonoton.github.io/cpp-udpnet/)

## License

MIT License - see [LICENSE](LICENSE) for details.