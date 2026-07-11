#include <atomic>
#include <chrono>
#include <deque>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "cppudpnet.hpp"

using namespace cppudpnet;

std::atomic<uint64_t> bytes_received(0);
std::atomic<uint64_t> client_bytes_received(0);

const size_t PACKET_SIZE = 1400;
const size_t TOTAL_PACKETS = 35000;  // ~49 MB
const uint64_t TOTAL_BYTES = TOTAL_PACKETS * PACKET_SIZE;
const int PACING_DELAY_US = 10;  // Pacing delay in microseconds between packets

void RunServer() {
  UdpListener server(8085);
  server.SetRecvBufferSize(8 * 1024 * 1024);
  server.SetSendBufferSize(8 * 1024 * 1024);
  server.SetIdleTimeout(std::chrono::milliseconds(2000));
  server.SetDontFragment(true);
  server.SetMaxPacingRate(100 * 1024 * 1024);

  cpppubsub::Worker worker;
  auto sub = server.GetEventBroker().Subscribe<ConnectionEvent>("state_events");
  worker.AddSubscription<ConnectionEvent>(sub, [](const ConnectionEvent& e) {
    if (e.state == ConnectionState::Connected) {
      std::cout << "[Server] Peer session started: " << e.peer.ToString()
                << " (Session ID: " << e.session_id << ")" << std::endl;
    } else {
      std::cout << "[Server] Peer session timed out/disconnected: "
                << e.peer.ToString() << " (Session ID: " << e.session_id << ")"
                << std::endl;
    }
  });
  worker.Start();

  server.SetDataHandler([&server](uint64_t session_id, const PeerAddress& peer,
                                  const std::vector<uint8_t>& data) {
    bytes_received += data.size();
    // Echo the packet back to the client
    server.Send(peer, data);
  });

  server.SetErrorHandler([](int code, const std::string& msg) {
    std::cerr << "[Server Error] " << msg << " (Code: " << code << ")"
              << std::endl;
  });

  try {
    server.Start();
    std::cout << "[Server] Listening on port 8085..." << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "[Server] Start failed: " << e.what() << std::endl;
    worker.Stop();
    return;
  }

  auto server_start = std::chrono::steady_clock::now();
  uint64_t last_received = 0;
  auto last_recv_time = std::chrono::steady_clock::now();

  // Wait until we receive all expected data, or timeout, or idle for 3 seconds
  while (bytes_received < TOTAL_BYTES) {
    auto now = std::chrono::steady_clock::now();
    if (now - server_start > std::chrono::seconds(15)) {
      std::cerr << "[Server] Wait timeout reached." << std::endl;
      break;
    }
    if (bytes_received > 0 && bytes_received == last_received) {
      if (now - last_recv_time > std::chrono::seconds(3)) {
        std::cout << "[Server] No data received for 3 seconds. Stopping wait."
                  << std::endl;
        break;
      }
    } else if (bytes_received > last_received) {
      last_received = bytes_received;
      last_recv_time = now;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }

  server.Stop();
  worker.Stop();
  std::cout << "[Server] Stopped." << std::endl;
}

void RunClient() {
  UdpSender client;
  client.SetSendBufferSize(8 * 1024 * 1024);
  client.SetRecvBufferSize(8 * 1024 * 1024);
  client.SetDontFragment(true);
  client.SetMaxPacingRate(100 * 1024 * 1024);

  // Bind to an ephemeral port to receive responses
  try {
    client.Bind(0);
    client.Start();
    std::cout << "[Client] Bound to port " << client.GetLocalPort()
              << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "[Client] Bind or start failed: " << e.what() << std::endl;
    return;
  }

  client.SetDataHandler(
      [](const PeerAddress& peer, const std::vector<uint8_t>& data) {
        client_bytes_received += data.size();
      });

  client.SetErrorHandler([](int code, const std::string& msg) {
    std::cerr << "[Client Error] " << msg << " (Code: " << code << ")"
              << std::endl;
  });

  std::cout << "[Client] Ready to send " << TOTAL_PACKETS << " packets of "
            << PACKET_SIZE << " bytes each (" << (TOTAL_BYTES / (1024 * 1024))
            << " MB total) to 127.0.0.1:8085..." << std::endl;

  std::vector<uint8_t> payload(PACKET_SIZE, 'A');
  PeerAddress server_address{"127.0.0.1", 8085};

  ThroughputTracker<UdpSender> tracker(client);

  auto transfer_start = std::chrono::steady_clock::now();

  double peak_send = 0.0;
  double peak_recv = 0.0;

  for (size_t i = 0; i < TOTAL_PACKETS; ++i) {
    client.Send(server_address, payload);

    // Read throughput periodically to capture peak
    double current_send = tracker.GetSendThroughputBytesPerSec();
    double current_recv = tracker.GetRecvThroughputBytesPerSec();
    if (current_send > peak_send) peak_send = current_send;
    if (current_recv > peak_recv) peak_recv = current_recv;

    if (PACING_DELAY_US > 0) {
      auto start = std::chrono::steady_clock::now();
      while (std::chrono::duration_cast<std::chrono::microseconds>(
                 std::chrono::steady_clock::now() - start)
                 .count() < PACING_DELAY_US) {
        // Spin-wait for high-resolution pacing
      }
    }
  }

  std::cout << "[Client] All packets sent. Waiting for echoed responses..."
            << std::endl;

  auto wait_start = std::chrono::steady_clock::now();
  uint64_t last_client_received = 0;
  auto last_client_recv_time = std::chrono::steady_clock::now();

  while (client_bytes_received < TOTAL_BYTES) {
    auto now = std::chrono::steady_clock::now();
    if (now - wait_start > std::chrono::seconds(15)) {
      std::cerr << "[Client] Timed out waiting for echoes!" << std::endl;
      break;
    }
    if (client_bytes_received > 0 &&
        client_bytes_received == last_client_received) {
      if (now - last_client_recv_time > std::chrono::seconds(3)) {
        std::cout << "[Client] No echoes received for 3 seconds. Stopping wait."
                  << std::endl;
        break;
      }
    } else if (client_bytes_received > last_client_received) {
      last_client_received = client_bytes_received;
      last_client_recv_time = now;
    }

    double current_send = tracker.GetSendThroughputBytesPerSec();
    double current_recv = tracker.GetRecvThroughputBytesPerSec();
    if (current_send > peak_send) peak_send = current_send;
    if (current_recv > peak_recv) peak_recv = current_recv;

    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }

  auto transfer_end = std::chrono::steady_clock::now();
  std::chrono::duration<double> duration = transfer_end - transfer_start;
  double elapsed = duration.count();

  auto client_stats = client.GetStats();

  client.Stop();
  std::cout << "[Client] Stopped." << std::endl;

  double avg_send = elapsed > 0 ? (client_stats.bytes_sent / elapsed) : 0.0;
  double avg_recv =
      elapsed > 0 ? (client_bytes_received.load() / elapsed) : 0.0;

  auto format_bytes = [](uint64_t bytes) {
    auto scaled = ScaleBytes(bytes);
    char buf[128];
    snprintf(buf, sizeof(buf), "%.2f %s", scaled.value, scaled.unit);
    return std::string(buf);
  };

  auto format_tp = [](double bytes_per_sec) {
    auto scaled_bytes = ScaleBytes(static_cast<uint64_t>(bytes_per_sec));
    auto scaled_bits = ScaleBits(bytes_per_sec * 8.0);
    char buf[128];
    snprintf(buf, sizeof(buf), "%.2f %s/s (%.2f %s)", scaled_bytes.value,
             scaled_bytes.unit, scaled_bits.value, scaled_bits.unit);
    return std::string(buf);
  };

  double loss_percent = 0.0;
  if (client_stats.packets_sent > 0) {
    uint64_t packets_lost =
        client_stats.packets_sent > client_stats.packets_received
            ? (client_stats.packets_sent - client_stats.packets_received)
            : 0;
    loss_percent =
        (static_cast<double>(packets_lost) / client_stats.packets_sent) * 100.0;
  }

  std::cout << "\n========================================" << std::endl;
  std::cout << "        CLIENT THROUGHPUT METRICS       " << std::endl;
  std::cout << "========================================" << std::endl;
  std::cout << "Transfer Duration: " << elapsed << " seconds" << std::endl;
  std::cout << "Total Packets Sent: " << client_stats.packets_sent << std::endl;
  std::cout << "Total Packets Echoed: " << client_stats.packets_received
            << std::endl;
  std::cout << "Packet Loss Rate: " << loss_percent << " %" << std::endl;
  std::cout << "Total Bytes Sent: " << client_stats.bytes_sent << " ("
            << format_bytes(client_stats.bytes_sent) << ")" << std::endl;
  std::cout << "Total Bytes Received (Echo): " << client_bytes_received.load()
            << " (" << format_bytes(client_bytes_received.load()) << ")"
            << std::endl;
  std::cout << "Average Send Throughput: " << format_tp(avg_send) << std::endl;
  std::cout << "Average Recv Throughput: " << format_tp(avg_recv) << std::endl;
  std::cout << "Peak Send Throughput (sliding): " << format_tp(peak_send)
            << std::endl;
  std::cout << "Peak Recv Throughput (sliding): " << format_tp(peak_recv)
            << std::endl;
  std::cout << "========================================\n" << std::endl;
}

int main() {
  SetLogger(
      [](LogSeverity severity, const std::string& cls, const std::string& msg) {
        // Output verbose logs for library events
        std::cout << "[" << cls << "] " << msg << std::endl;
      });

  std::thread server_thread(RunServer);
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  std::thread client_thread(RunClient);

  client_thread.join();
  server_thread.join();

  auto scaled_srv = ScaleBytes(bytes_received.load());
  char buf_srv[128];
  snprintf(buf_srv, sizeof(buf_srv), "%.2f %s", scaled_srv.value,
           scaled_srv.unit);

  auto scaled_cli = ScaleBytes(client_bytes_received.load());
  char buf_cli[128];
  snprintf(buf_cli, sizeof(buf_cli), "%.2f %s", scaled_cli.value,
           scaled_cli.unit);

  std::cout << "Test completed." << std::endl;
  std::cout << "Total bytes received by Server: " << bytes_received.load()
            << " (" << buf_srv << ")" << std::endl;
  std::cout << "Total bytes received by Client: "
            << client_bytes_received.load() << " (" << buf_cli << ")"
            << std::endl;
  return 0;
}
