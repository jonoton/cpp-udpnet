#include <iostream>
#include <string>

#include "cppudpnet.hpp"

int main() {
  // Bind to a port and join a multicast group
  cppudpnet::UdpListener receiver(9000, "0.0.0.0");

  receiver.SetDataHandler([](uint64_t session_id,
                             const cppudpnet::PeerAddress& peer,
                             const std::vector<uint8_t>& data) {
    (void)session_id;
    std::string text(data.begin(), data.end());
    std::cout << "Multicast received from " << peer.ToString() << ": " << text
              << std::endl;
  });

  try {
    receiver.Start();
    receiver.JoinMulticast("239.255.0.1");

    std::cout << "Multicast receiver listening on 239.255.0.1:9000. "
              << "Press Enter to stop." << std::endl;
    std::cin.get();

    receiver.LeaveMulticast("239.255.0.1");
    receiver.Stop();
  } catch (const std::exception& e) {
    std::cerr << "Failed: " << e.what() << std::endl;
  }

  return 0;
}
