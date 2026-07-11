#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "cppudpnet.hpp"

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
