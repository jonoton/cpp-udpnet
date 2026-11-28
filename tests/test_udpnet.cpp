#include <gtest/gtest.h>

#include <atomic>
#include <climits>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "cppudpnet.hpp"

// Helper to wait for a condition with timeout
template <typename Pred>
bool WaitFor(Pred pred, std::chrono::milliseconds timeout) {
  auto start = std::chrono::steady_clock::now();
  while (!pred()) {
    if (std::chrono::steady_clock::now() - start > timeout) {
      return false;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return true;
}

// ============================================================================
// Version Tests
// ============================================================================

TEST(VersionTest, VersionStringFormat) {
  const auto& ver = cppudpnet::version();
  EXPECT_FALSE(ver.empty());
  // Check that it contains two dots (MAJOR.MINOR.PATCH)
  int dot_count = 0;
  for (char c : ver) {
    if (c == '.') dot_count++;
  }
  EXPECT_EQ(dot_count, 2);
}

TEST(VersionTest, VersionConstants) {
  EXPECT_GE(cppudpnet::VERSION_MAJOR, 0);
  EXPECT_GE(cppudpnet::VERSION_MINOR, 0);
  EXPECT_GE(cppudpnet::VERSION_PATCH, 0);
}

// ============================================================================
// PeerAddress Tests
// ============================================================================

TEST(PeerAddressTest, Equality) {
  cppudpnet::PeerAddress a{"127.0.0.1", 8080};
  cppudpnet::PeerAddress b{"127.0.0.1", 8080};
  cppudpnet::PeerAddress c{"127.0.0.1", 8081};
  cppudpnet::PeerAddress d{"192.168.1.1", 8080};

  EXPECT_EQ(a, b);
  EXPECT_NE(a, c);
  EXPECT_NE(a, d);
}

TEST(PeerAddressTest, ToString) {
  cppudpnet::PeerAddress addr{"192.168.1.100", 9000};
  EXPECT_EQ(addr.ToString(), "192.168.1.100:9000");
}

TEST(PeerAddressTest, Hash) {
  cppudpnet::PeerAddressHash hasher;
  cppudpnet::PeerAddress a{"127.0.0.1", 8080};
  cppudpnet::PeerAddress b{"127.0.0.1", 8080};
  cppudpnet::PeerAddress c{"127.0.0.1", 8081};

  EXPECT_EQ(hasher(a), hasher(b));
  // Different addresses should (very likely) produce different hashes
  EXPECT_NE(hasher(a), hasher(c));
}

// ============================================================================
// ScaledUnit Tests
// ============================================================================

TEST(ScaledUnitTest, ScaleBytes) {
  auto result = cppudpnet::ScaleBytes(0);
  EXPECT_DOUBLE_EQ(result.value, 0.0);
  EXPECT_STREQ(result.unit, "B");

  result = cppudpnet::ScaleBytes(1024);
  EXPECT_DOUBLE_EQ(result.value, 1.0);
  EXPECT_STREQ(result.unit, "KB");

  result = cppudpnet::ScaleBytes(1048576);
  EXPECT_DOUBLE_EQ(result.value, 1.0);
  EXPECT_STREQ(result.unit, "MB");
}

TEST(ScaledUnitTest, ScaleBits) {
  auto result = cppudpnet::ScaleBits(0);
  EXPECT_DOUBLE_EQ(result.value, 0.0);
  EXPECT_STREQ(result.unit, "bps");

  result = cppudpnet::ScaleBits(1000);
  EXPECT_DOUBLE_EQ(result.value, 1.0);
  EXPECT_STREQ(result.unit, "Kbps");

  result = cppudpnet::ScaleBits(1000000);
  EXPECT_DOUBLE_EQ(result.value, 1.0);
  EXPECT_STREQ(result.unit, "Mbps");
}

// ============================================================================
// Logger Tests
// ============================================================================

TEST(LoggerTest, SetAndClearLogger) {
  bool called = false;
  cppudpnet::SetLogger([&called](cppudpnet::LogSeverity, const std::string&,
                                 const std::string&) { called = true; });

  // Trigger a log internally by starting/stopping a listener
  cppudpnet::UdpListener listener(0);
  listener.Start();
  listener.Stop();

  EXPECT_TRUE(called);

  // Clear logger
  cppudpnet::SetLogger(nullptr);
}

// ============================================================================
// UdpListener Tests
// ============================================================================

TEST(UdpListenerTest, StartAndStop) {
  cppudpnet::UdpListener listener(0);  // port 0 = OS-assigned
  EXPECT_NO_THROW(listener.Start());
  EXPECT_NO_THROW(listener.Stop());
}

TEST(UdpListenerTest, DoubleStartThrows) {
  cppudpnet::UdpListener listener(0);
  listener.Start();
  EXPECT_THROW(listener.Start(), std::runtime_error);
  listener.Stop();
}

TEST(UdpListenerTest, StopWithoutStart) {
  cppudpnet::UdpListener listener(0);
  EXPECT_NO_THROW(listener.Stop());
}

TEST(UdpListenerTest, StatsInitiallyZero) {
  cppudpnet::UdpListener listener(0);
  auto stats = listener.GetStats();
  EXPECT_EQ(stats.bytes_sent, 0u);
  EXPECT_EQ(stats.bytes_received, 0u);
  EXPECT_EQ(stats.packets_sent, 0u);
  EXPECT_EQ(stats.packets_received, 0u);
  EXPECT_EQ(stats.active_peers, 0u);
  EXPECT_EQ(stats.total_peers, 0u);
  EXPECT_EQ(stats.packets_dropped, 0u);
}

TEST(UdpListenerTest, GetLocalPort) {
  // Before starting, port should be 0
  cppudpnet::UdpListener listener(0);
  EXPECT_EQ(listener.GetLocalPort(), 0);

  // After starting with port 0, it should be > 0
  listener.Start();
  EXPECT_GT(listener.GetLocalPort(), 0);
  listener.Stop();
}

TEST(UdpSenderTest, GetLocalPort) {
  cppudpnet::UdpSender sender;

  // Before binding, port should be 0
  EXPECT_EQ(sender.GetLocalPort(), 0);

  // Bind to port 0
  sender.Bind(0);
  sender.Start();
  EXPECT_GT(sender.GetLocalPort(), 0);
  sender.Stop();
}

TEST(UdpListenerTest, SendAndReceive) {
  // Use OS-assigned ports
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> received{false};
  std::string received_text;
  std::mutex mtx;

  listener.SetDataHandler([&](uint64_t, const cppudpnet::PeerAddress&,
                              const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(mtx);
    received_text = std::string(data.begin(), data.end());
    received.store(true);
  });

  listener.Start();

  // Get the actual bound port
  uint16_t bound_port = listener.GetLocalPort();
  EXPECT_GT(bound_port, 0);

  cppudpnet::UdpSender sender;
  sender.Start();

  sender.Send("127.0.0.1", bound_port, "Hello UDP!");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  {
    std::lock_guard<std::mutex> lock(mtx);
    EXPECT_EQ(received_text, "Hello UDP!");
  }

  auto stats = listener.GetStats();
  EXPECT_GT(stats.bytes_received, 0u);
  EXPECT_GT(stats.packets_received, 0u);
  EXPECT_EQ(stats.active_peers, 1u);
  EXPECT_EQ(stats.total_peers, 1u);

  sender.Stop();
  listener.Stop();
}

TEST(UdpListenerTest, EchoBackToSender) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetDataHandler([&listener](uint64_t,
                                      const cppudpnet::PeerAddress& peer,
                                      const std::vector<uint8_t>& data) {
    std::string text(data.begin(), data.end());
    listener.Send(peer, "Echo: " + text);
  });
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Bind(0);

  std::atomic<bool> received{false};
  std::string response;
  std::mutex mtx;

  sender.SetDataHandler(
      [&](const cppudpnet::PeerAddress&, const std::vector<uint8_t>& data) {
        std::lock_guard<std::mutex> lock(mtx);
        response = std::string(data.begin(), data.end());
        received.store(true);
      });

  sender.Start();
  sender.Send("127.0.0.1", listener_port, "Test");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  {
    std::lock_guard<std::mutex> lock(mtx);
    EXPECT_EQ(response, "Echo: Test");
  }

  sender.Stop();
  listener.Stop();
}

TEST(UdpListenerTest, BindSpecificPort) {
  // Bind to a specific uncommon port to ensure that explicit port binding still
  // works.
  uint16_t specific_port = 54321;
  cppudpnet::UdpListener listener(specific_port, "127.0.0.1");
  listener.Start();

  EXPECT_EQ(listener.GetLocalPort(), specific_port);
  listener.Stop();
}

TEST(UdpListenerTest, ConnectionEvents) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetDataHandler([](uint64_t, const cppudpnet::PeerAddress&,
                             const std::vector<uint8_t>&) {});

  std::atomic<bool> connected{false};
  cpppubsub::Worker worker;
  auto sub = listener.GetEventBroker().Subscribe<cppudpnet::ConnectionEvent>(
      "state_events");
  worker.AddSubscription<cppudpnet::ConnectionEvent>(
      sub, [&connected](const cppudpnet::ConnectionEvent& event) {
        if (event.state == cppudpnet::ConnectionState::Connected) {
          connected.store(true);
        }
      });

  worker.Start();
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("127.0.0.1", listener_port, "trigger connect event");

  EXPECT_TRUE(
      WaitFor([&]() { return connected.load(); }, std::chrono::seconds(5)));

  sender.Stop();
  listener.Stop();
  worker.Stop();
}

TEST(UdpListenerTest, BrokerPublishDoesNotHoldPeersMutex) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetDataHandler([](uint64_t, const cppudpnet::PeerAddress&,
                             const std::vector<uint8_t>&) {});

  std::atomic<bool> accessed_peer{false};
  cpppubsub::Worker worker;
  auto sub = listener.GetEventBroker().Subscribe<cppudpnet::ConnectionEvent>(
      "state_events");
  worker.AddSubscription<cppudpnet::ConnectionEvent>(
      sub, [&listener, &accessed_peer](const cppudpnet::ConnectionEvent& event) {
        if (event.state == cppudpnet::ConnectionState::Connected) {
          auto addr = listener.GetPeerAddress(event.session_id);
          EXPECT_EQ(addr.ip, event.peer.ip);
          auto stats = listener.GetStats();
          EXPECT_GE(stats.active_peers, 1);
          accessed_peer.store(true);
        }
      });

  worker.Start();
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("127.0.0.1", listener_port, "check deadlock");

  EXPECT_TRUE(
      WaitFor([&]() { return accessed_peer.load(); }, std::chrono::seconds(5)));

  sender.Stop();
  listener.Stop();
  worker.Stop();
}

TEST(UdpListenerTest, ErrorHandler) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> error_called{false};

  listener.SetErrorHandler(
      [&error_called](int, const std::string&) { error_called = true; });

  listener.Start();

  // Trigger an error by sending an oversized payload
  std::vector<uint8_t> huge_data(listener.GetLocalPort() ? 100000 : 0);
  cppudpnet::PeerAddress dummy{"127.0.0.1", 1};
  listener.Send(dummy, huge_data);

  EXPECT_TRUE(
      WaitFor([&]() { return error_called.load(); }, std::chrono::seconds(2)));

  listener.Stop();
}

TEST(UdpListenerTest, BoundedQueueDropsPackets) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetWorkerThreads(1);
  listener.SetMaxQueueSize(2);
  EXPECT_EQ(listener.GetMaxQueueSize(), 2u);

  std::atomic<bool> hold_worker{true};
  std::atomic<int> processed{0};

  listener.SetDataHandler([&](uint64_t, const cppudpnet::PeerAddress&,
                              const std::vector<uint8_t>&) {
    while (hold_worker.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    processed.fetch_add(1);
  });

  listener.Start();
  uint16_t port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();

  // Send 10 packets rapidly while worker is held
  for (int i = 0; i < 10; ++i) {
    sender.Send("127.0.0.1", port, "flood");
  }

  // Give poll loop time to process socket and hit queue cap
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  hold_worker.store(false);

  // Wait for queued tasks to finish
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  auto stats = listener.GetStats();
  EXPECT_GT(stats.packets_dropped, 0u);

  sender.Stop();
  listener.Stop();
}

TEST(UdpListenerTest, ConfigurationMethods) {
  cppudpnet::UdpListener listener(0);

  EXPECT_NO_THROW(listener.SetMaxDatagramSize(1500));
  EXPECT_NO_THROW(listener.SetIdleTimeout(std::chrono::seconds(30)));
  EXPECT_NO_THROW(listener.SetRecvBufferSize(65536));
  EXPECT_NO_THROW(listener.SetSendBufferSize(65536));
  EXPECT_NO_THROW(listener.SetBroadcast(true));
  EXPECT_NO_THROW(listener.SetWorkerThreads(2));
}

// ============================================================================
// UdpSender Tests
// ============================================================================

TEST(UdpSenderTest, StartAndStop) {
  cppudpnet::UdpSender sender;
  EXPECT_NO_THROW(sender.Start());
  EXPECT_NO_THROW(sender.Stop());
}

TEST(UdpSenderTest, StartBoundPort) {
  cppudpnet::UdpSender sender;
  sender.Bind(0);
  EXPECT_NO_THROW(sender.Start());
  EXPECT_GT(sender.GetLocalPort(), 0);
  EXPECT_NO_THROW(sender.Stop());
}

TEST(UdpSenderTest, DoubleStartThrows) {
  cppudpnet::UdpSender sender;
  sender.Start();
  EXPECT_THROW(sender.Start(), std::runtime_error);
  sender.Stop();
}

TEST(UdpSenderTest, StopWithoutStart) {
  cppudpnet::UdpSender sender;
  EXPECT_NO_THROW(sender.Stop());
}

TEST(UdpSenderTest, StatsInitiallyZero) {
  cppudpnet::UdpSender sender;
  auto stats = sender.GetStats();
  EXPECT_EQ(stats.bytes_sent, 0u);
  EXPECT_EQ(stats.bytes_received, 0u);
  EXPECT_EQ(stats.packets_sent, 0u);
  EXPECT_EQ(stats.packets_received, 0u);
}

TEST(UdpSenderTest, SendUpdatesStats) {
  // Send to a listener
  cppudpnet::UdpSender sender;
  sender.Start();

  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetDataHandler([](uint64_t, const cppudpnet::PeerAddress&,
                             const std::vector<uint8_t>&) {});
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  sender.Send("127.0.0.1", listener_port, "Stats test");

  EXPECT_TRUE(WaitFor([&]() { return sender.GetStats().packets_sent > 0; },
                      std::chrono::seconds(2)));

  auto stats = sender.GetStats();
  EXPECT_GT(stats.bytes_sent, 0u);
  EXPECT_GT(stats.packets_sent, 0u);

  listener.Stop();
  sender.Stop();
}

TEST(UdpSenderTest, SendWithPeerAddress) {
  cppudpnet::UdpSender sender;
  sender.Start();

  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> received{false};
  listener.SetDataHandler(
      [&received](uint64_t, const cppudpnet::PeerAddress&,
                  const std::vector<uint8_t>&) { received.store(true); });
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::PeerAddress target{"127.0.0.1", listener_port};
  sender.Send(target, "PeerAddress send test");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  listener.Stop();
  sender.Stop();
}

TEST(UdpSenderTest, SendVectorData) {
  cppudpnet::UdpSender sender;
  sender.Start();

  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> received{false};
  std::vector<uint8_t> received_data;
  std::mutex mtx;

  listener.SetDataHandler([&](uint64_t, const cppudpnet::PeerAddress&,
                              const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(mtx);
    received_data = data;
    received.store(true);
  });
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  std::vector<uint8_t> payload = {0x01, 0x02, 0x03, 0x04};
  sender.Send("127.0.0.1", listener_port, payload);

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  {
    std::lock_guard<std::mutex> lock(mtx);
    EXPECT_EQ(received_data, payload);
  }

  listener.Stop();
  sender.Stop();
}

TEST(UdpSenderTest, ConfigurationMethods) {
  cppudpnet::UdpSender sender;

  EXPECT_NO_THROW(sender.SetMaxDatagramSize(1500));
  EXPECT_NO_THROW(sender.SetRecvBufferSize(65536));
  EXPECT_NO_THROW(sender.SetSendBufferSize(65536));
  EXPECT_NO_THROW(sender.SetBroadcast(true));
}

// ============================================================================
// Multiple Messages Test
// ============================================================================

TEST(IntegrationTest, MultipleMessages) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<int> msg_count{0};

  listener.SetDataHandler(
      [&msg_count](uint64_t, const cppudpnet::PeerAddress&,
                   const std::vector<uint8_t>&) { msg_count.fetch_add(1); });
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();

  const int total_messages = 10;
  for (int i = 0; i < total_messages; ++i) {
    sender.Send("127.0.0.1", listener_port, "Message " + std::to_string(i));
  }

  EXPECT_TRUE(WaitFor([&]() { return msg_count.load() >= total_messages; },
                      std::chrono::seconds(10)));

  EXPECT_EQ(msg_count.load(), total_messages);

  sender.Stop();
  listener.Stop();
}

// ============================================================================
// Idle Timeout Test
// ============================================================================

TEST(UdpListenerTest, IdleTimeout) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetIdleTimeout(std::chrono::milliseconds(500));
  listener.SetDataHandler([](uint64_t, const cppudpnet::PeerAddress&,
                             const std::vector<uint8_t>&) {});

  std::atomic<bool> disconnected{false};
  cpppubsub::Worker worker;
  auto sub = listener.GetEventBroker().Subscribe<cppudpnet::ConnectionEvent>(
      "state_events");
  worker.AddSubscription<cppudpnet::ConnectionEvent>(
      sub, [&disconnected](const cppudpnet::ConnectionEvent& event) {
        if (event.state == cppudpnet::ConnectionState::Disconnected) {
          disconnected.store(true);
        }
      });

  worker.Start();
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  // Send one message to create a peer
  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("127.0.0.1", listener_port, "trigger");
  sender.Stop();

  // Wait for idle timeout to fire
  EXPECT_TRUE(
      WaitFor([&]() { return disconnected.load(); }, std::chrono::seconds(5)));

  listener.Stop();
  worker.Stop();
}

// ============================================================================
// Error Handler Test for UdpSender
// ============================================================================

TEST(UdpSenderTest, ResolveAddressFailureDoesNotThrow) {
  cppudpnet::UdpSender sender;
  std::atomic<bool> error_called{false};
  sender.SetErrorHandler(
      [&error_called](int, const std::string&) { error_called = true; });
  sender.Start();

  EXPECT_NO_THROW({
    bool sent = sender.Send("this.hostname.should.never.exist.invalid.domain", 8080, "test");
    EXPECT_FALSE(sent);
  });
  EXPECT_TRUE(error_called.load());

  sender.Stop();
}

TEST(UdpListenerTest, ResolveAddressFailureDoesNotThrow) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> error_called{false};
  listener.SetErrorHandler(
      [&error_called](int, const std::string&) { error_called = true; });
  listener.Start();

  EXPECT_NO_THROW({
    bool sent = listener.Send("this.hostname.should.never.exist.invalid.domain", 8080, "test");
    EXPECT_FALSE(sent);
  });
  EXPECT_TRUE(error_called.load());

  listener.Stop();
}

TEST(UdpSenderTest, ErrorHandler) {
  cppudpnet::UdpSender sender;
  std::atomic<bool> error_called{false};

  sender.SetErrorHandler(
      [&error_called](int, const std::string&) { error_called = true; });

  sender.Start();

  // Trigger an error by sending an oversized payload
  std::vector<uint8_t> huge_data(100000);
  cppudpnet::PeerAddress dummy{"127.0.0.1", 1};
  sender.Send(dummy, huge_data);

  EXPECT_TRUE(
      WaitFor([&]() { return error_called.load(); }, std::chrono::seconds(2)));

  sender.Stop();
}

// ============================================================================
// IPv6 Tests
// ============================================================================

TEST(IPv6Test, SendAndReceive) {
  cppudpnet::UdpListener listener(0, "::1");
  std::atomic<bool> received{false};

  listener.SetDataHandler(
      [&received](uint64_t, const cppudpnet::PeerAddress&,
                  const std::vector<uint8_t>&) { received.store(true); });
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("::1", listener_port, "IPv6 Test");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  listener.Stop();
  sender.Stop();
}

// ============================================================================
// Multicast Tests
// ============================================================================

TEST(MulticastTest, IPv4) {
  cppudpnet::UdpListener listener(0, "0.0.0.0");
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  listener.JoinMulticast("239.255.0.1");

  std::atomic<bool> received{false};
  listener.SetDataHandler(
      [&received](uint64_t, const cppudpnet::PeerAddress&,
                  const std::vector<uint8_t>&) { received.store(true); });

  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("239.255.0.1", listener_port, "Multicast Test");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  listener.LeaveMulticast("239.255.0.1");
  listener.Stop();
  sender.Stop();
}

// ============================================================================
// Broadcast Tests
// ============================================================================

TEST(UdpSenderTest, Broadcast) {
  cppudpnet::UdpSender sender;
  sender.SetBroadcast(true);
  sender.Start();

  cppudpnet::UdpListener listener(0, "0.0.0.0");
  listener.SetBroadcast(true);
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  std::atomic<bool> received{false};
  listener.SetDataHandler(
      [&received](uint64_t, const cppudpnet::PeerAddress&,
                  const std::vector<uint8_t>&) { received.store(true); });

  sender.Send("255.255.255.255", listener_port, "Broadcast Test");

  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  listener.Stop();
  sender.Stop();
}

// ============================================================================
// AddressResolverCache Tests
// ============================================================================

TEST(AddressResolverCacheTest, SizeCapAndLruEviction) {
  cppudpnet::internal::AddressResolverCache cache(2, std::chrono::seconds(60));
  EXPECT_EQ(cache.Size(), 0);
  EXPECT_EQ(cache.GetMaxSize(), 2);

  cache.Resolve("127.0.0.1", 8001);
  EXPECT_EQ(cache.Size(), 1);

  cache.Resolve("127.0.0.1", 8002);
  EXPECT_EQ(cache.Size(), 2);

  // Resolving third entry should evict oldest (8001) keeping size <= 2
  cache.Resolve("127.0.0.1", 8003);
  EXPECT_EQ(cache.Size(), 2);

  cache.Clear();
  EXPECT_EQ(cache.Size(), 0);
}

TEST(AddressResolverCacheTest, TtlExpiry) {
  cppudpnet::internal::AddressResolverCache cache(2, std::chrono::milliseconds(50));
  cache.Resolve("127.0.0.1", 9001);
  EXPECT_EQ(cache.Size(), 1);

  std::this_thread::sleep_for(std::chrono::milliseconds(70));
  // Expired entry should be cleaned on next eviction/insert
  cache.Resolve("127.0.0.1", 9002);
  cache.Resolve("127.0.0.1", 9003);
  EXPECT_LE(cache.Size(), 2);
}

// ============================================================================
// Concurrency / Thread-Safety Tests
// ============================================================================

TEST(ConcurrencyTest, ConcurrentSendsAndResolves) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<int> received_count{0};
  listener.SetDataHandler([&received_count](uint64_t,
                                            const cppudpnet::PeerAddress&,
                                            const std::vector<uint8_t>&) {
    received_count.fetch_add(1, std::memory_order_relaxed);
  });
  listener.SetRecvBufferSize(262144);
  listener.Start();
  uint16_t port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();

  const int num_threads = 8;
  const int messages_per_thread = 100;
  std::vector<std::thread> threads;

  for (int t = 0; t < num_threads; ++t) {
    threads.emplace_back([&sender, port, messages_per_thread]() {
      for (int i = 0; i < messages_per_thread; ++i) {
        sender.Send("127.0.0.1", port, "Msg");
        if ((i + 1) % 2 == 0) {
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      }
    });
  }

  for (auto& th : threads) {
    th.join();
  }

  // On loopback, all packets should arrive, but to be robust to drops/OS buffer
  // limits: We check if at least a significant portion of packets arrive
  // (usually 100%). Let's expect at least 80% to arrive, but typically 100% on
  // loopback.
  EXPECT_TRUE(WaitFor(
      [&]() {
        return received_count.load() >=
               (num_threads * messages_per_thread * 80) / 100;
      },
      std::chrono::seconds(5)));

  listener.Stop();
  sender.Stop();
}

// ============================================================================
// New Feature Tests (ThroughputTracker, Don't Fragment, Pacing)
// ============================================================================

TEST(NewFeaturesTest, ConfigurationMethods) {
  cppudpnet::UdpListener listener(0);
  EXPECT_NO_THROW(listener.SetDontFragment(true));
  EXPECT_NO_THROW(listener.SetMaxPacingRate(1000000));

  cppudpnet::UdpSender sender;
  EXPECT_NO_THROW(sender.SetDontFragment(true));
  EXPECT_NO_THROW(sender.SetMaxPacingRate(1000000));
}

TEST(ThroughputTrackerTest, MeasureThroughput) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetDataHandler([](uint64_t, const cppudpnet::PeerAddress&,
                             const std::vector<uint8_t>&) {});
  listener.Start();
  uint16_t listener_port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();

  cppudpnet::ThroughputTracker<cppudpnet::UdpSender> tracker(sender);

  // Send some packets to generate throughput
  std::vector<uint8_t> data(1000, 'A');
  for (int i = 0; i < 50; ++i) {
    sender.Send("127.0.0.1", listener_port, data);
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }

  // We should see non-zero throughput
  EXPECT_TRUE(
      WaitFor([&]() { return tracker.GetSendThroughputBytesPerSec() > 0.0; },
              std::chrono::seconds(5)));

  EXPECT_GE(tracker.GetSendThroughputBytesPerSec(), 0.0);
  EXPECT_EQ(tracker.GetRecvThroughputBytesPerSec(),
            0.0);  // no data received by client

  sender.Stop();
  listener.Stop();
}

// ============================================================================
// UdpProfile Tests
// ============================================================================

TEST(UdpProfileTest, DefaultValues) {
  cppudpnet::UdpProfile profile;
  EXPECT_EQ(profile.socket_recv_buffer_size, 8 * 1024 * 1024);
  EXPECT_EQ(profile.socket_send_buffer_size, 8 * 1024 * 1024);
  EXPECT_EQ(profile.max_datagram_size, 1200u);
}

TEST(UdpProfileTest, FactoryPresets) {
  auto high_tp = cppudpnet::UdpProfile::HighThroughput();
  EXPECT_EQ(high_tp.socket_recv_buffer_size, 32 * 1024 * 1024);
  EXPECT_EQ(high_tp.socket_send_buffer_size, 32 * 1024 * 1024);
  EXPECT_EQ(high_tp.max_datagram_size, 1200u);

  auto high_lat = cppudpnet::UdpProfile::HighLatency();
  EXPECT_EQ(high_lat.socket_recv_buffer_size, 16 * 1024 * 1024);
  EXPECT_EQ(high_lat.socket_send_buffer_size, 16 * 1024 * 1024);
  EXPECT_EQ(high_lat.max_datagram_size, 1400u);

  auto low_bw = cppudpnet::UdpProfile::LowBandwidth();
  EXPECT_EQ(low_bw.socket_recv_buffer_size, 512 * 1024);
  EXPECT_EQ(low_bw.socket_send_buffer_size, 512 * 1024);
  EXPECT_EQ(low_bw.max_datagram_size, 1200u);

  auto reliable_lan = cppudpnet::UdpProfile::ReliableLAN();
  EXPECT_EQ(reliable_lan.socket_recv_buffer_size, 4 * 1024 * 1024);
  EXPECT_EQ(reliable_lan.socket_send_buffer_size, 4 * 1024 * 1024);
  EXPECT_EQ(reliable_lan.max_datagram_size, 1450u);
}

TEST(UdpListenerTest, ProfileMethods) {
  cppudpnet::UdpListener listener(0);

  // Initial GetProfile match (unconfigured defaults: 0 for buffers, 65507 for max datagram)
  auto profile = listener.GetProfile();
  EXPECT_EQ(profile.socket_recv_buffer_size, 0);
  EXPECT_EQ(profile.socket_send_buffer_size, 0);
  EXPECT_EQ(profile.max_datagram_size, 65507u);

  // Apply preset profile
  listener.ApplyProfile(cppudpnet::UdpProfile::HighThroughput());
  auto applied = listener.GetProfile();
  EXPECT_EQ(applied.socket_recv_buffer_size, 32 * 1024 * 1024);
  EXPECT_EQ(applied.socket_send_buffer_size, 32 * 1024 * 1024);
  EXPECT_EQ(applied.max_datagram_size, 1200u);

  // Partial application (0/negative fields ignored)
  cppudpnet::UdpProfile custom;
  custom.socket_recv_buffer_size = 0;  // retain 32MB
  custom.socket_send_buffer_size = 2 * 1024 * 1024;
  custom.max_datagram_size = 500;
  listener.ApplyProfile(custom);

  auto partial = listener.GetProfile();
  EXPECT_EQ(partial.socket_recv_buffer_size, 32 * 1024 * 1024);
  EXPECT_EQ(partial.socket_send_buffer_size, 2 * 1024 * 1024);
  EXPECT_EQ(partial.max_datagram_size, 500u);
}

TEST(UdpSenderTest, ProfileMethods) {
  cppudpnet::UdpSender sender;

  // Initial GetProfile match (unconfigured defaults: 0 for buffers, 65507 for max datagram)
  auto profile = sender.GetProfile();
  EXPECT_EQ(profile.socket_recv_buffer_size, 0);
  EXPECT_EQ(profile.socket_send_buffer_size, 0);
  EXPECT_EQ(profile.max_datagram_size, 65507u);

  // Apply preset profile
  sender.ApplyProfile(cppudpnet::UdpProfile::ReliableLAN());
  auto applied = sender.GetProfile();
  EXPECT_EQ(applied.socket_recv_buffer_size, 4 * 1024 * 1024);
  EXPECT_EQ(applied.socket_send_buffer_size, 4 * 1024 * 1024);
  EXPECT_EQ(applied.max_datagram_size, 1450u);

  // Partial application
  cppudpnet::UdpProfile custom;
  custom.socket_recv_buffer_size = 1 * 1024 * 1024;
  custom.socket_send_buffer_size = -1;  // retain 4MB
  custom.max_datagram_size = 0;          // retain 1450
  sender.ApplyProfile(custom);

  auto partial = sender.GetProfile();
  EXPECT_EQ(partial.socket_recv_buffer_size, 1 * 1024 * 1024);
  EXPECT_EQ(partial.socket_send_buffer_size, 4 * 1024 * 1024);
  EXPECT_EQ(partial.max_datagram_size, 1450u);
}


// ============================================================================
// Robustness Tests
// ============================================================================

TEST(UdpSenderTest, DataHandlerExceptionIsReportedNotFatal) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.Start();

  cppudpnet::UdpSender sender;
  sender.Bind(0);
  std::atomic<int> calls{0};
  std::atomic<bool> error_reported{false};
  sender.SetDataHandler(
      [&](const cppudpnet::PeerAddress&, const std::vector<uint8_t>&) {
        if (calls.fetch_add(1) == 0) throw std::runtime_error("boom");
      });
  sender.SetErrorHandler([&](int code, const std::string& msg) {
    if (code == 0 && msg.find("boom") != std::string::npos) {
      error_reported = true;
    }
  });
  sender.Start();
  uint16_t sender_port = sender.GetLocalPort();

  ASSERT_TRUE(listener.Send("127.0.0.1", sender_port, "first"));
  EXPECT_TRUE(WaitFor([&]() { return error_reported.load(); },
                      std::chrono::seconds(5)));

  // The poll thread must survive the exception and keep delivering.
  ASSERT_TRUE(listener.Send("127.0.0.1", sender_port, "second"));
  EXPECT_TRUE(
      WaitFor([&]() { return calls.load() >= 2; }, std::chrono::seconds(5)));

  sender.Stop();
  listener.Stop();
}

TEST(UdpSenderTest, ErrorHandlerExceptionIsContained) {
  cppudpnet::UdpSender sender;
  sender.SetErrorHandler(
      [](int, const std::string&) { throw std::runtime_error("handler"); });
  sender.Start();
  EXPECT_NO_THROW({
    EXPECT_FALSE(sender.Send("this.hostname.should.never.exist.invalid.domain",
                             8080, "test"));
  });
  sender.Stop();
}

TEST(UdpListenerTest, OversizedDatagramIsDroppedNotTruncated) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetMaxDatagramSize(16);
  std::mutex mtx;
  std::vector<std::vector<uint8_t>> received;
  listener.SetDataHandler([&](uint64_t, const cppudpnet::PeerAddress&,
                              const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(mtx);
    received.push_back(data);
  });
  listener.Start();
  uint16_t port = listener.GetLocalPort();

  cppudpnet::UdpSender sender;
  sender.Start();
  ASSERT_TRUE(sender.Send("127.0.0.1", port, std::string(100, 'x')));
  ASSERT_TRUE(sender.Send("127.0.0.1", port, std::string(16, 'y')));

  ASSERT_TRUE(WaitFor(
      [&]() {
        std::lock_guard<std::mutex> lock(mtx);
        return !received.empty();
      },
      std::chrono::seconds(5)));
  EXPECT_TRUE(WaitFor([&]() { return listener.GetStats().packets_truncated == 1; },
                      std::chrono::seconds(5)));

  {
    std::lock_guard<std::mutex> lock(mtx);
    ASSERT_EQ(received.size(), 1u);
    EXPECT_EQ(std::string(received[0].begin(), received[0].end()),
              std::string(16, 'y'));
  }
  auto stats = listener.GetStats();
  EXPECT_EQ(stats.packets_received, 1u);
  EXPECT_EQ(stats.packets_truncated, 1u);

  sender.Stop();
  listener.Stop();
}

TEST(UdpSenderTest, OversizedDatagramIsDroppedNotTruncated) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.Start();

  cppudpnet::UdpSender sender;
  sender.Bind(0);
  sender.SetMaxDatagramSize(16);
  std::atomic<int> calls{0};
  std::atomic<size_t> last_size{0};
  sender.SetDataHandler(
      [&](const cppudpnet::PeerAddress&, const std::vector<uint8_t>& data) {
        last_size = data.size();
        calls++;
      });
  sender.Start();
  uint16_t sender_port = sender.GetLocalPort();

  ASSERT_TRUE(listener.Send("127.0.0.1", sender_port, std::string(100, 'x')));
  ASSERT_TRUE(listener.Send("127.0.0.1", sender_port, std::string(8, 'y')));

  ASSERT_TRUE(
      WaitFor([&]() { return calls.load() >= 1; }, std::chrono::seconds(5)));
  EXPECT_TRUE(WaitFor([&]() { return sender.GetStats().packets_truncated == 1; },
                      std::chrono::seconds(5)));
  EXPECT_EQ(calls.load(), 1);
  EXPECT_EQ(last_size.load(), 8u);

  sender.Stop();
  listener.Stop();
}

TEST(ResolveAddressTest, FamilyRestriction) {
  auto v4 = cppudpnet::internal::ResolveAddress("localhost", 1234, AF_INET);
  EXPECT_EQ(v4.family, AF_INET);

  cppudpnet::internal::AddressResolverCache cache;
  auto a = cache.Resolve("localhost", 1234, AF_INET);
  auto b = cache.Resolve("localhost", 1234, AF_UNSPEC);
  EXPECT_EQ(a.family, AF_INET);
  // Different families are cached separately.
  EXPECT_EQ(cache.Size(), 2u);
  (void)b;
}

TEST(UdpListenerTest, IPv4SocketSendsToHostnameViaIPv4) {
  // An explicit IPv4 bind gives an AF_INET socket; "localhost" may resolve to
  // ::1 first, which an IPv4 socket cannot reach.
  cppudpnet::UdpListener receiver(0, "127.0.0.1");
  std::atomic<bool> received{false};
  receiver.SetDataHandler(
      [&](uint64_t, const cppudpnet::PeerAddress&, const std::vector<uint8_t>&) {
        received = true;
      });
  receiver.Start();

  cppudpnet::UdpListener sender(0, "127.0.0.1");
  sender.Start();
  EXPECT_TRUE(sender.Send("localhost", receiver.GetLocalPort(), "hi"));
  EXPECT_TRUE(
      WaitFor([&]() { return received.load(); }, std::chrono::seconds(5)));

  sender.Stop();
  receiver.Stop();
}

TEST(UdpListenerTest, StopFromHandlerThrowsLogicError) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  std::atomic<bool> got_logic_error{false};
  listener.SetDataHandler([&](uint64_t, const cppudpnet::PeerAddress&,
                              const std::vector<uint8_t>&) {
    try {
      listener.Stop();
    } catch (const std::logic_error&) {
      got_logic_error = true;
    }
  });
  listener.Start();

  cppudpnet::UdpSender sender;
  sender.Start();
  sender.Send("127.0.0.1", listener.GetLocalPort(), "stop");
  EXPECT_TRUE(WaitFor([&]() { return got_logic_error.load(); },
                      std::chrono::seconds(5)));

  sender.Stop();
  listener.Stop();  // Still stoppable from the owning thread.
}

TEST(UdpSenderTest, StopFromHandlerThrowsLogicError) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.Start();

  cppudpnet::UdpSender sender;
  sender.Bind(0);
  std::atomic<bool> got_logic_error{false};
  sender.SetDataHandler(
      [&](const cppudpnet::PeerAddress&, const std::vector<uint8_t>&) {
        try {
          sender.Stop();
        } catch (const std::logic_error&) {
          got_logic_error = true;
        }
      });
  sender.Start();
  listener.Send("127.0.0.1", sender.GetLocalPort(), "stop");
  EXPECT_TRUE(WaitFor([&]() { return got_logic_error.load(); },
                      std::chrono::seconds(5)));

  sender.Stop();
  listener.Stop();
}

TEST(ConcurrencyTest, SendRacingStopIsSafe) {
  for (int iter = 0; iter < 20; ++iter) {
    cppudpnet::UdpListener receiver(0, "127.0.0.1");
    receiver.Start();
    uint16_t port = receiver.GetLocalPort();

    cppudpnet::UdpSender sender;
    sender.Start();

    std::atomic<bool> go{true};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
      threads.emplace_back([&]() {
        while (go.load()) {
          sender.Send("127.0.0.1", port, "x");
          (void)sender.GetLocalPort();
        }
      });
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
    sender.Stop();
    EXPECT_FALSE(sender.Send("127.0.0.1", port, "after stop"));
    go = false;
    for (auto& th : threads) th.join();
    receiver.Stop();
  }
}

TEST(UdpListenerTest, BufferSizesClampToIntRange) {
  cppudpnet::UdpListener listener(0);
  listener.SetRecvBufferSize(static_cast<size_t>(INT_MAX) + 10);
  listener.SetSendBufferSize(static_cast<size_t>(-1));
  auto profile = listener.GetProfile();
  EXPECT_EQ(profile.socket_recv_buffer_size, INT_MAX);
  EXPECT_EQ(profile.socket_send_buffer_size, INT_MAX);
}

TEST(UdpListenerTest, ZeroMaxDatagramSizeCountsTruncated) {
  cppudpnet::UdpListener listener(0, "127.0.0.1");
  listener.SetMaxDatagramSize(0);
  std::atomic<int> calls{0};
  listener.SetDataHandler(
      [&](uint64_t, const cppudpnet::PeerAddress&, const std::vector<uint8_t>&) {
        calls++;
      });
  listener.Start();

  cppudpnet::UdpSender sender;
  sender.Start();
  ASSERT_TRUE(sender.Send("127.0.0.1", listener.GetLocalPort(), "abc"));
  EXPECT_TRUE(WaitFor([&]() { return listener.GetStats().packets_truncated == 1; },
                      std::chrono::seconds(5)));
  EXPECT_EQ(calls.load(), 0);

  sender.Stop();
  listener.Stop();
}
