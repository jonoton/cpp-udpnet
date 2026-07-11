#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "cppudpnet.hpp"

int main() {
  cppudpnet::UdpSender client;

  // Bind to a local port to receive responses
  client.Bind(0);

  client.SetDataHandler(
      [](const cppudpnet::PeerAddress& peer, const std::vector<uint8_t>& data) {
        std::string text(data.begin(), data.end());
        std::cout << "Client received from " << peer.ToString() << ": " << text
                  << std::endl;
      });

  try {
    client.Start();
    std::cout << "Client bound to port: " << client.GetLocalPort() << std::endl;

    client.Send("127.0.0.1", 8080, "Hello UDP Server!");
    std::cout << "Sent message. Press Enter to exit." << std::endl;
    std::cin.get();

    client.Stop();
  } catch (const std::exception& e) {
    std::cerr << "Failed: " << e.what() << std::endl;
  }

  return 0;
}
