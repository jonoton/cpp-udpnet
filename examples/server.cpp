#include <iostream>
#include <string>

#include "cppudpnet.hpp"

int main() {
  cppudpnet::UdpListener server(8080);

  server.SetDataHandler([&server](uint64_t session_id,
                                  const cppudpnet::PeerAddress& peer,
                                  const std::vector<uint8_t>& data) {
    std::string text(data.begin(), data.end());
    std::cout << "Server received from " << peer.ToString() << " (session "
              << session_id << "): " << text << std::endl;
    server.Send(peer, "Echo: " + text);
  });

  cpppubsub::Worker worker;
  auto sub = server.GetEventBroker().Subscribe<cppudpnet::ConnectionEvent>(
      "state_events");
  worker.AddSubscription<cppudpnet::ConnectionEvent>(
      sub, [](const cppudpnet::ConnectionEvent& event) {
        if (event.state == cppudpnet::ConnectionState::Connected) {
          std::cout << "New peer: " << event.peer.ToString() << std::endl;
        } else {
          std::cout << "Peer disconnected: " << event.peer.ToString()
                    << std::endl;
        }
      });

  worker.Start();

  try {
    server.Start();
    std::cout << "UDP Server running on port 8080. Press Enter to stop."
              << std::endl;
    std::cin.get();
    server.Stop();
  } catch (const std::exception& e) {
    std::cerr << "Failed to start server: " << e.what() << std::endl;
  }

  worker.Stop();
  return 0;
}
