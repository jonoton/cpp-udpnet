// cpp-udpnet - A fast, cross-platform, and asynchronous C++17 library for UDP networking
// https://github.com/jonoton/cpp-udpnet
// Copyright (c) 2026 cpp-udpnet
// Licensed under the MIT License. SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <atomic>
#include <climits>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <random>
#include <shared_mutex>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <windows.h>
#pragma comment(lib, "ws2_32.lib")

#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

using socket_t = SOCKET;
using pollfd_t = WSAPOLLFD;
#define POLL_FUNC WSAPoll
#define CLOSE_SOCKET closesocket
#define IN_PROGRESS_ERROR WSAEWOULDBLOCK
#define WOULD_BLOCK_ERROR WSAEWOULDBLOCK
#define GET_SOCKET_ERROR WSAGetLastError()
#if !defined(__MINGW32__) && !defined(_SSIZE_T_DEFINED)
using ssize_t = int;
#endif
using socket_buf_size_t = int;
#define SEND_FLAGS 0
#define TIMEOUT_ERROR_CODE WSAETIMEDOUT
#define INTR_ERROR WSAEINTR
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

using socket_t = int;
using socket_buf_size_t = size_t;
using pollfd_t = struct pollfd;
#define INVALID_SOCKET -1
#define POLL_FUNC poll
#define CLOSE_SOCKET close
#define IN_PROGRESS_ERROR EINPROGRESS
#define WOULD_BLOCK_ERROR EWOULDBLOCK
#define GET_SOCKET_ERROR errno
#ifdef __APPLE__
#define SEND_FLAGS 0
#else
#define SEND_FLAGS MSG_NOSIGNAL
#endif
#define TIMEOUT_ERROR_CODE ETIMEDOUT
#define INTR_ERROR EINTR
#endif

#include "cppasyncworker.hpp"
#include "cpppubsub.hpp"

namespace cppudpnet {
constexpr int VERSION_MAJOR = 1;
constexpr int VERSION_MINOR = 6;
constexpr int VERSION_PATCH = 0;

/**
 * @brief Returns the library version as a string.
 * @return A reference to the version string in "MAJOR.MINOR.PATCH" format.
 */
inline const std::string &version() {
  static const std::string version_str = []() {
    return std::to_string(VERSION_MAJOR) + "." + std::to_string(VERSION_MINOR) +
           "." + std::to_string(VERSION_PATCH);
  }();
  return version_str;
}

/**
 * @brief Retrieves the last underlying OS socket error code.
 * @return The error code.
 */
inline int GetLastSocketError() { return GET_SOCKET_ERROR; }

/**
 * @brief A structure representing a scaled numeric value and its corresponding
 * unit label.
 */
struct ScaledUnit {
  double value;
  const char *unit;
};

/**
 * @brief Scales a byte count to its most appropriate binary unit (B, KB, MB,
 * GB, TB).
 * @param bytes The raw byte count.
 * @return A ScaledUnit structure containing the scaled value and unit label.
 */
inline ScaledUnit ScaleBytes(uint64_t bytes) {
  double size = static_cast<double>(bytes);
  const char *units[] = {"B", "KB", "MB", "GB", "TB"};
  int unit_idx = 0;
  while (size >= 1024.0 && unit_idx < 4) {
    size /= 1024.0;
    unit_idx++;
  }
  return {size, units[unit_idx]};
}

/**
 * @brief Scales a bit rate (bits per second) to its most appropriate decimal
 * unit (bps, Kbps, Mbps, Gbps, Tbps).
 * @param bits_per_sec The raw bit rate.
 * @return A ScaledUnit structure containing the scaled value and unit label.
 */
inline ScaledUnit ScaleBits(double bits_per_sec) {
  double rate = bits_per_sec;
  const char *units[] = {"bps", "Kbps", "Mbps", "Gbps", "Tbps"};
  int unit_idx = 0;
  while (rate >= 1000.0 && unit_idx < 4) {
    rate /= 1000.0;
    unit_idx++;
  }
  return {rate, units[unit_idx]};
}

/**
 * @brief Represents a remote peer's address (IP and port).
 */
struct PeerAddress {
  std::string ip;
  uint16_t port = 0;

  bool operator==(const PeerAddress &other) const {
    return ip == other.ip && port == other.port;
  }

  bool operator!=(const PeerAddress &other) const { return !(*this == other); }

  /**
   * @brief Returns a string representation of the peer address.
   * @return A string in "IP:port" format.
   */
  std::string ToString() const { return ip + ":" + std::to_string(port); }
};

/**
 * @brief Hash function for PeerAddress to use in unordered containers.
 */
struct PeerAddressHash {
  size_t operator()(const PeerAddress &addr) const {
    size_t h1 = std::hash<std::string>{}(addr.ip);
    size_t h2 = std::hash<uint16_t>{}(addr.port);
    return h1 ^ (h2 << 1);
  }
};

/**
 * @brief Configuration profile for UDP socket buffers and transport options.
 */
struct UdpProfile {
  int socket_recv_buffer_size = 8 * 1024 * 1024;  // SO_RCVBUF (default 8 MB)
  int socket_send_buffer_size = 8 * 1024 * 1024;  // SO_SNDBUF (default 8 MB)
  size_t max_datagram_size = 1200;                // Max payload size

  static UdpProfile HighThroughput() {
    UdpProfile p;
    p.socket_recv_buffer_size = 32 * 1024 * 1024;
    p.socket_send_buffer_size = 32 * 1024 * 1024;
    p.max_datagram_size = 1200;
    return p;
  }

  static UdpProfile HighLatency() {
    UdpProfile p;
    p.socket_recv_buffer_size = 16 * 1024 * 1024;
    p.socket_send_buffer_size = 16 * 1024 * 1024;
    p.max_datagram_size = 1400;
    return p;
  }

  static UdpProfile LowBandwidth() {
    UdpProfile p;
    p.socket_recv_buffer_size = 512 * 1024;
    p.socket_send_buffer_size = 512 * 1024;
    p.max_datagram_size = 1200;
    return p;
  }

  static UdpProfile ReliableLAN() {
    UdpProfile p;
    p.socket_recv_buffer_size = 4 * 1024 * 1024;
    p.socket_send_buffer_size = 4 * 1024 * 1024;
    p.max_datagram_size = 1450;
    return p;
  }
};

/**
 * @brief Represents the state of a peer connection.
 */
enum class ConnectionState { Connected, Disconnected };

/**
 * @brief Represents a connection lifecycle event.
 */
struct ConnectionEvent {
  PeerAddress peer;
  uint64_t session_id = 0;
  ConnectionState state;
};

/**
 * @brief Represents an asynchronous error event.
 */
struct ErrorEvent {
  int error_code = 0;
  std::string message;
};

/**
 * @brief Represents the severity of a log message.
 */
enum class LogSeverity { Debug, Info, Warn, Error };

/**
 * @brief Callback type for custom logging.
 * @param severity The severity of the log message.
 * @param className The name of the class originating the log.
 * @param message The log message.
 */
using LogCallback =
    std::function<void(LogSeverity severity, const std::string &className,
                       const std::string &message)>;

/**
 * @brief Listener stats.
 */
struct ListenerStats {
  uint64_t bytes_sent = 0;
  uint64_t bytes_received = 0;
  uint64_t packets_sent = 0;
  uint64_t packets_received = 0;
  uint64_t active_peers = 0;
  uint64_t total_peers = 0;
  uint64_t packets_dropped = 0;
  uint64_t packets_truncated = 0;  // Larger than max datagram size; discarded
};

/**
 * @brief Sender stats.
 */
struct SenderStats {
  uint64_t bytes_sent = 0;
  uint64_t bytes_received = 0;
  uint64_t packets_sent = 0;
  uint64_t packets_received = 0;
  uint64_t packets_truncated = 0;  // Larger than max datagram size; discarded
};

namespace internal {

inline PeerAddress SockAddrToPeerAddress(const sockaddr *addr) {
  PeerAddress peer;
  if (addr->sa_family == AF_INET) {
    const auto *addr_in = reinterpret_cast<const sockaddr_in *>(addr);
    char ip_str[INET_ADDRSTRLEN] = {0};
    if (inet_ntop(AF_INET, &(addr_in->sin_addr), ip_str, sizeof(ip_str))) {
      peer.ip = ip_str;
    }
    peer.port = ntohs(addr_in->sin_port);
  } else if (addr->sa_family == AF_INET6) {
    const auto *addr_in6 = reinterpret_cast<const sockaddr_in6 *>(addr);
    char ip_str[INET6_ADDRSTRLEN] = {0};
    if (inet_ntop(AF_INET6, &(addr_in6->sin6_addr), ip_str, sizeof(ip_str))) {
      peer.ip = ip_str;
      // Strip IPv4-mapped IPv6 prefix if present
      if (peer.ip.rfind("::ffff:", 0) == 0) {
        peer.ip = peer.ip.substr(7);
      }
    }
    peer.port = ntohs(addr_in6->sin6_port);
  }
  return peer;
}

inline uint64_t GenerateRandomSessionId() {
  static std::mutex mtx;
  static std::random_device rd;
  static std::mt19937_64 gen(rd());
  std::lock_guard<std::mutex> lock(mtx);
  uint64_t id = 0;
  while (id == 0) {
    id = gen();
  }
  return id;
}

inline std::mutex &GetLoggerMutex() {
  static std::mutex mtx;
  return mtx;
}

inline LogCallback &GetLogger() {
  static LogCallback logger = nullptr;
  return logger;
}

inline void Log(LogSeverity severity, const std::string &className,
                const std::string &message) {
  std::lock_guard<std::mutex> lock(GetLoggerMutex());
  auto &logger = GetLogger();
  if (logger) {
    logger(severity, className, message);
  }
}

class WakeUpChannel {
 public:
  WakeUpChannel() : read_fd_(INVALID_SOCKET), write_fd_(INVALID_SOCKET) {}
  ~WakeUpChannel() { Close(); }

  WakeUpChannel(const WakeUpChannel &) = delete;
  WakeUpChannel &operator=(const WakeUpChannel &) = delete;
  WakeUpChannel(WakeUpChannel &&) = delete;
  WakeUpChannel &operator=(WakeUpChannel &&) = delete;

  bool Initialize() {
#ifdef _WIN32
    socket_t listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == INVALID_SOCKET) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;

    if (bind(listener, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
      CLOSE_SOCKET(listener);
      return false;
    }

    if (listen(listener, 1) < 0) {
      CLOSE_SOCKET(listener);
      return false;
    }

    socklen_t addr_len = sizeof(addr);
    if (getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &addr_len) <
        0) {
      CLOSE_SOCKET(listener);
      return false;
    }

    write_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (write_fd_ == INVALID_SOCKET) {
      CLOSE_SOCKET(listener);
      return false;
    }

    u_long mode = 1;
    if (ioctlsocket(write_fd_, FIONBIO, &mode) < 0) {
      CLOSE_SOCKET(write_fd_);
      CLOSE_SOCKET(listener);
      return false;
    }

    if (ioctlsocket(listener, FIONBIO, &mode) < 0) {
      CLOSE_SOCKET(write_fd_);
      CLOSE_SOCKET(listener);
      return false;
    }

    int res =
        connect(write_fd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
    if (res < 0) {
      int err = GetLastSocketError();
      if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
        CLOSE_SOCKET(write_fd_);
        CLOSE_SOCKET(listener);
        return false;
      }
    }

    sockaddr_in local_write_addr{};
    socklen_t local_write_len = sizeof(local_write_addr);
    if (getsockname(write_fd_, reinterpret_cast<sockaddr *>(&local_write_addr),
                    &local_write_len) < 0) {
      CLOSE_SOCKET(write_fd_);
      CLOSE_SOCKET(listener);
      return false;
    }

    socket_t accepted_fd = INVALID_SOCKET;
    auto start_time = std::chrono::steady_clock::now();
    while (true) {
      if (std::chrono::steady_clock::now() - start_time >
          std::chrono::seconds(2)) {
        break;
      }

      fd_set read_fds;
      FD_ZERO(&read_fds);
      FD_SET(listener, &read_fds);
      timeval tv{0, 100000};
      int select_res = select(0, &read_fds, nullptr, nullptr, &tv);
      if (select_res > 0) {
        sockaddr_in peer_addr{};
        socklen_t peer_len = sizeof(peer_addr);
        socket_t client = accept(
            listener, reinterpret_cast<sockaddr *>(&peer_addr), &peer_len);
        if (client != INVALID_SOCKET) {
          if (peer_addr.sin_port == local_write_addr.sin_port &&
              peer_addr.sin_addr.s_addr == local_write_addr.sin_addr.s_addr) {
            accepted_fd = client;
            break;
          } else {
            CLOSE_SOCKET(client);
          }
        }
      } else if (select_res < 0) {
        break;
      }
    }

    if (accepted_fd == INVALID_SOCKET) {
      CLOSE_SOCKET(write_fd_);
      CLOSE_SOCKET(listener);
      return false;
    }

    read_fd_ = accepted_fd;

    if (ioctlsocket(read_fd_, FIONBIO, &mode) < 0) {
      CLOSE_SOCKET(read_fd_);
      CLOSE_SOCKET(write_fd_);
      CLOSE_SOCKET(listener);
      return false;
    }

    CLOSE_SOCKET(listener);
    return true;
#else
    int fds[2];
#if defined(__linux__) && defined(O_CLOEXEC)
    if (pipe2(fds, O_CLOEXEC | O_NONBLOCK) < 0) {
      return false;
    }
#else
    if (pipe(fds) < 0) {
      return false;
    }
    int flags1 = fcntl(fds[0], F_GETFL, 0);
    fcntl(fds[0], F_SETFL, flags1 | O_NONBLOCK);
    int flags2 = fcntl(fds[1], F_GETFL, 0);
    fcntl(fds[1], F_SETFL, flags2 | O_NONBLOCK);
#endif
    read_fd_ = fds[0];
    write_fd_ = fds[1];
    return true;
#endif
  }

  void Trigger() {
    if (write_fd_ != INVALID_SOCKET) {
      char val = 1;
#ifdef _WIN32
      send(write_fd_, &val, 1, 0);
#else
      ssize_t res = write(write_fd_, &val, 1);
      (void)res;
#endif
    }
  }

  void Clear() {
    if (read_fd_ != INVALID_SOCKET) {
      char buf[128];
      ssize_t n;
      do {
#ifdef _WIN32
        n = recv(read_fd_, buf, sizeof(buf), 0);
#else
        n = read(read_fd_, buf, sizeof(buf));
#endif
      } while (n > 0);
    }
  }

  socket_t ReadFd() const { return read_fd_; }

  void Close() {
    if (read_fd_ != INVALID_SOCKET) {
      CLOSE_SOCKET(read_fd_);
      read_fd_ = INVALID_SOCKET;
    }
    if (write_fd_ != INVALID_SOCKET) {
      CLOSE_SOCKET(write_fd_);
      write_fd_ = INVALID_SOCKET;
    }
  }

 private:
  socket_t read_fd_;
  socket_t write_fd_;
};

#ifdef _WIN32
class WinsockInit {
 public:
  WinsockInit() {
    WSADATA wsa_data;
    int result = WSAStartup(MAKEWORD(2, 2), &wsa_data);
    if (result != 0) {
      throw std::system_error(result, std::system_category(),
                              "WSAStartup failed");
    }
    initialized_ = true;
  }
  ~WinsockInit() {
    if (initialized_) {
      WSACleanup();
    }
  }
  WinsockInit(const WinsockInit &) = delete;
  WinsockInit &operator=(const WinsockInit &) = delete;

 private:
  bool initialized_ = false;
};

inline void EnsureWinsockInitialized() { static WinsockInit init; }
#endif

inline void SetSocketNonBlocking(socket_t fd) {
#ifdef _WIN32
  u_long mode = 1;
  if (ioctlsocket(fd, FIONBIO, &mode) < 0) {
    int err = GetLastSocketError();
    throw std::system_error(err, std::system_category(),
                            "Failed to set socket non-blocking");
  }
#else
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) {
    int err = GetLastSocketError();
    throw std::system_error(err, std::system_category(),
                            "Failed to get socket flags");
  }
  if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
    int err = GetLastSocketError();
    throw std::system_error(err, std::system_category(),
                            "Failed to set socket non-blocking");
  }
#endif
}

inline socket_t CreateUdpSocket(int family) {
  socket_t fd = socket(family, SOCK_DGRAM, IPPROTO_UDP);
  if (fd == INVALID_SOCKET) {
    int err = GetLastSocketError();
    throw std::system_error(err, std::system_category(),
                            "Failed to create UDP socket");
  }
#ifdef _WIN32
  // Disable WSAECONNRESET on Windows UDP sockets to match Linux/POSIX behavior
  BOOL bNewBehavior = FALSE;
  DWORD dwBytesReturned = 0;
  WSAIoctl(fd, SIO_UDP_CONNRESET, &bNewBehavior, sizeof(bNewBehavior), NULL, 0,
           &dwBytesReturned, NULL, NULL);
#endif
  return fd;
}

inline void SetReuseAddr(socket_t fd) {
  int opt = 1;
  setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char *>(&opt),
             sizeof(opt));
}

struct ResolvedAddress {
  sockaddr_storage addr{};
  socklen_t addr_len = 0;
  int family = AF_INET;
};

/**
 * @brief Resolves host:port to a socket address.
 * @param family AF_INET to only accept IPv4 results (for IPv4-only sockets),
 * or AF_UNSPEC to accept the first result of any family.
 * @throws std::runtime_error If resolution fails.
 */
inline ResolvedAddress ResolveAddress(const std::string &host, uint16_t port,
                                      int family = AF_UNSPEC) {
#ifdef _WIN32
  EnsureWinsockInitialized();
#endif
  ResolvedAddress result;
  addrinfo hints{};
  hints.ai_family = family;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;

  std::string port_str = std::to_string(port);
  addrinfo *res = nullptr;
  int rc = getaddrinfo(host.c_str(), port_str.c_str(), &hints, &res);
  if (rc != 0 || res == nullptr) {
    std::string err_msg = "Failed to resolve address " + host + ": ";
#ifdef _WIN32
    err_msg += gai_strerrorA(rc);
#else
    err_msg += gai_strerror(rc);
#endif
    throw std::runtime_error(err_msg);
  }

  std::memcpy(&result.addr, res->ai_addr, res->ai_addrlen);
  result.addr_len = static_cast<socklen_t>(res->ai_addrlen);
  result.family = res->ai_family;
  freeaddrinfo(res);
  return result;
}

inline ssize_t PerformSendTo(socket_t fd, int socket_family,
                             const ResolvedAddress &resolved,
                             const uint8_t *data, size_t len) {
  const sockaddr *to_addr = reinterpret_cast<const sockaddr *>(&resolved.addr);
  socklen_t to_len = resolved.addr_len;
  sockaddr_in6 mapped_addr6{};

  if (socket_family == AF_INET6 && resolved.family == AF_INET) {
    mapped_addr6.sin6_family = AF_INET6;
    mapped_addr6.sin6_port =
        reinterpret_cast<const sockaddr_in *>(&resolved.addr)->sin_port;
    mapped_addr6.sin6_addr.s6_addr[10] = 0xff;
    mapped_addr6.sin6_addr.s6_addr[11] = 0xff;
    const auto *addr_in = reinterpret_cast<const sockaddr_in *>(&resolved.addr);
    std::memcpy(&mapped_addr6.sin6_addr.s6_addr[12], &addr_in->sin_addr.s_addr,
                4);

    to_addr = reinterpret_cast<const sockaddr *>(&mapped_addr6);
    to_len = sizeof(sockaddr_in6);
  }

  return sendto(fd, reinterpret_cast<const char *>(data),
                static_cast<socket_buf_size_t>(len), SEND_FLAGS, to_addr,
                to_len);
}

class AddressResolverCache {
 public:
  explicit AddressResolverCache(
      size_t max_size = 1024,
      std::chrono::milliseconds ttl = std::chrono::seconds(60))
      : max_size_(max_size), ttl_(ttl) {}

  void SetMaxSize(size_t max_size) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    max_size_ = max_size;
    EvictLocked();
  }

  size_t GetMaxSize() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return max_size_;
  }

  void SetTtl(std::chrono::milliseconds ttl) {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    ttl_ = ttl;
  }

  std::chrono::milliseconds GetTtl() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return ttl_;
  }

  void Clear() {
    std::unique_lock<std::shared_mutex> lock(mutex_);
    cache_.clear();
    order_.clear();
  }

  size_t Size() const {
    std::shared_lock<std::shared_mutex> lock(mutex_);
    return cache_.size();
  }

  ResolvedAddress Resolve(const std::string &host, uint16_t port,
                          int family = AF_UNSPEC) {
    CacheKey addr{host, port, family};
    auto now = std::chrono::steady_clock::now();
    {
      std::shared_lock<std::shared_mutex> lock(mutex_);
      auto it = cache_.find(addr);
      if (it != cache_.end() && now < it->second.expiry) {
        return it->second.resolved;
      }
    }

    ResolvedAddress resolved = ResolveAddress(host, port, family);

    std::unique_lock<std::shared_mutex> lock(mutex_);
    now = std::chrono::steady_clock::now();
    auto it = cache_.find(addr);
    if (it != cache_.end()) {
      it->second.resolved = resolved;
      it->second.expiry = now + ttl_;
      order_.splice(order_.end(), order_, it->second.order_it);
      return resolved;
    }

    if (max_size_ > 0 && cache_.size() >= max_size_) {
      EvictLocked();
    }

    order_.push_back(addr);
    auto list_it = std::prev(order_.end());
    cache_[addr] = CacheEntry{resolved, now + ttl_, list_it};
    return resolved;
  }

 private:
  struct CacheKey {
    std::string host;
    uint16_t port = 0;
    int family = AF_UNSPEC;
    bool operator==(const CacheKey &other) const {
      return port == other.port && family == other.family &&
             host == other.host;
    }
  };

  struct CacheKeyHash {
    size_t operator()(const CacheKey &key) const {
      size_t h = std::hash<std::string>{}(key.host);
      h ^= std::hash<uint16_t>{}(key.port) + 0x9e3779b9 + (h << 6) + (h >> 2);
      h ^= std::hash<int>{}(key.family) + 0x9e3779b9 + (h << 6) + (h >> 2);
      return h;
    }
  };

  struct CacheEntry {
    ResolvedAddress resolved;
    std::chrono::steady_clock::time_point expiry;
    std::list<CacheKey>::iterator order_it;
  };

  void EvictLocked() {
    auto now = std::chrono::steady_clock::now();
    for (auto it = cache_.begin(); it != cache_.end();) {
      if (now >= it->second.expiry) {
        order_.erase(it->second.order_it);
        it = cache_.erase(it);
      } else {
        ++it;
      }
    }
    while (max_size_ > 0 && cache_.size() >= max_size_ && !order_.empty()) {
      auto oldest = order_.front();
      order_.pop_front();
      cache_.erase(oldest);
    }
  }

  mutable std::shared_mutex mutex_;
  size_t max_size_;
  std::chrono::milliseconds ttl_;
  std::list<CacheKey> order_;
  std::unordered_map<CacheKey, CacheEntry, CacheKeyHash> cache_;
};

/**
 * @brief Clamps a buffer size to the int range expected by setsockopt().
 */
inline int ClampToInt(size_t value) {
  return value > static_cast<size_t>(INT_MAX) ? INT_MAX
                                              : static_cast<int>(value);
}

/**
 * @brief Receives one datagram, reporting whether it was truncated because it
 * did not fit in the buffer.
 * @return Bytes read (the buffer size when truncated), or -1 on error with the
 * socket error left for GetLastSocketError().
 */
inline ssize_t RecvDatagram(socket_t fd, uint8_t *buf, size_t len,
                            sockaddr_storage *src, bool *truncated) {
  *truncated = false;
#ifdef _WIN32
  int src_len = static_cast<int>(sizeof(*src));
  int n = recvfrom(fd, reinterpret_cast<char *>(buf), static_cast<int>(len), 0,
                   reinterpret_cast<sockaddr *>(src), &src_len);
  if (n < 0 && WSAGetLastError() == WSAEMSGSIZE) {
    *truncated = true;
    return static_cast<ssize_t>(len);
  }
  return static_cast<ssize_t>(n);
#else
  iovec iov{};
  iov.iov_base = buf;
  iov.iov_len = len;
  msghdr msg{};
  msg.msg_name = src;
  msg.msg_namelen = sizeof(*src);
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  ssize_t n = recvmsg(fd, &msg, 0);
  if (n >= 0 && (msg.msg_flags & MSG_TRUNC)) {
    *truncated = true;
  }
  return n;
#endif
}

/**
 * @brief Identifies the UdpListener/UdpSender whose internal thread (worker or
 * poll loop) is the current thread, so Stop() can refuse to join itself.
 */
inline const void *&CallbackThreadOwner() {
  thread_local const void *owner = nullptr;
  return owner;
}

/**
 * @brief Tracks calls that are using a socket so Stop() can wait for them to
 * finish before closing it.
 *
 * A caller enters only while the owner's running flag is set. Stop() clears
 * the flag first, so new callers back out immediately and WaitIdle() only
 * waits for calls already in flight (no writer starvation, unlike a
 * reader/writer lock).
 */
class SocketUseGate {
 public:
  bool Enter(const std::atomic<bool> &running) {
    if (!running.load()) return false;
    in_flight_.fetch_add(1);
    if (!running.load()) {  // Stop() began between the check and increment
      Leave(running);
      return false;
    }
    return true;
  }

  void Leave(const std::atomic<bool> &running) {
    // Only notify once Stop() has begun: if running is still observed true
    // here, Stop()'s later WaitIdle() is guaranteed to see the decrement.
    if (in_flight_.fetch_sub(1) == 1 && !running.load()) {
      std::lock_guard<std::mutex> lock(mutex_);
      idle_cv_.notify_all();
    }
  }

  /// Must be called after the running flag has been cleared.
  void WaitIdle() {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_cv_.wait(lock, [this]() { return in_flight_.load() == 0; });
  }

 private:
  std::atomic<int> in_flight_{0};
  std::mutex mutex_;
  std::condition_variable idle_cv_;
};

/**
 * @brief RAII guard for SocketUseGate.
 */
class SocketUse {
 public:
  SocketUse(SocketUseGate &gate, const std::atomic<bool> &running)
      : gate_(gate), running_(running), entered_(gate.Enter(running)) {}
  ~SocketUse() {
    if (entered_) gate_.Leave(running_);
  }
  SocketUse(const SocketUse &) = delete;
  SocketUse &operator=(const SocketUse &) = delete;
  explicit operator bool() const { return entered_; }

 private:
  SocketUseGate &gate_;
  const std::atomic<bool> &running_;
  bool entered_;
};

}  // namespace internal

/**
 * @brief Sets the global logger callback for the library.
 * @param callback The logging callback function.
 */
inline void SetLogger(LogCallback callback) {
  std::lock_guard<std::mutex> lock(internal::GetLoggerMutex());
  internal::GetLogger() = std::move(callback);
}

// ============================================================================
// UdpListener — UDP Server / Receiver
// ============================================================================

/**
 * @brief A high-performance, asynchronous UDP listener (server).
 *
 * Binds to a local port and receives datagrams from any source. Incoming
 * data is dispatched to a background worker pool with affinity based on
 * the source peer address, ensuring that callbacks for any single peer
 * are executed serially while different peers are processed concurrently.
 *
 * Events (peer connect/disconnect, errors) are published via the internal
 * cpp-pubsub broker.
 */
class UdpListener {
 public:
  using DataHandler =
      std::function<void(uint64_t session_id, const PeerAddress &peer,
                         const std::vector<uint8_t> &data)>;
  using ErrorHandler =
      std::function<void(int error_code, const std::string &message)>;

  /**
   * @brief Constructs a UdpListener bound to the specified port and address.
   * @param port The port number to listen on.
   * @param bind_address The address to bind to (default "0.0.0.0").
   */
  explicit UdpListener(uint16_t port,
                       const std::string &bind_address = "0.0.0.0")
      : port_(port),
        bind_address_(bind_address),
        socket_(INVALID_SOCKET),
        running_(false),
        max_datagram_size_(65507),
        idle_timeout_(std::chrono::seconds(60)),
        recv_buf_size_(0),
        send_buf_size_(0),
        broadcast_enabled_(false),
        dont_fragment_(false),
        max_pacing_rate_(0) {}

  ~UdpListener() { Stop(); }

  UdpListener(const UdpListener &) = delete;
  UdpListener &operator=(const UdpListener &) = delete;
  UdpListener(UdpListener &&) = delete;
  UdpListener &operator=(UdpListener &&) = delete;

  /**
   * @brief Starts the listener.
   *
   * Creates the UDP socket, binds to the configured address and port,
   * and spawns the background poll loop thread.
   *
   * @throws std::system_error If socket creation or binding fails.
   * @throws std::runtime_error If the listener is already running.
   */
  void Start() {
    if (running_.load()) {
      throw std::runtime_error("UdpListener is already running");
    }

#ifdef _WIN32
    internal::EnsureWinsockInitialized();
#endif

    bool bound = false;
    int err = 0;
    internal::ResolvedAddress resolved;

    if (bind_address_ == "0.0.0.0" || bind_address_.empty()) {
      try {
        resolved = internal::ResolveAddress("::", port_);
        socket_ = internal::CreateUdpSocket(resolved.family);
        socket_family_ = resolved.family;
        internal::SetReuseAddr(socket_);

        int opt = 0;  // Allow dual-stack (IPv4 + IPv6)
        setsockopt(socket_, IPPROTO_IPV6, IPV6_V6ONLY,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));

        if (broadcast_enabled_) {
          int broadcast_opt = 1;
          setsockopt(socket_, SOL_SOCKET, SO_BROADCAST,
                     reinterpret_cast<const char *>(&broadcast_opt),
                     sizeof(broadcast_opt));
        }

        if (recv_buf_size_ > 0) {
          int size = internal::ClampToInt(recv_buf_size_);
          setsockopt(socket_, SOL_SOCKET, SO_RCVBUF,
                     reinterpret_cast<const char *>(&size), sizeof(size));
        }

        if (send_buf_size_ > 0) {
          int size = internal::ClampToInt(send_buf_size_);
          setsockopt(socket_, SOL_SOCKET, SO_SNDBUF,
                     reinterpret_cast<const char *>(&size), sizeof(size));
        }

        if (dont_fragment_) {
#ifdef _WIN32
          DWORD dont_frag_opt = 1;
          setsockopt(socket_, IPPROTO_IPV6, IPV6_DONTFRAG,
                     reinterpret_cast<const char *>(&dont_frag_opt),
                     sizeof(dont_frag_opt));
#else
#ifdef IPV6_MTU_DISCOVER
          int dont_frag_opt = IPV6_PMTUDISC_DO;
          setsockopt(socket_, IPPROTO_IPV6, IPV6_MTU_DISCOVER,
                     reinterpret_cast<const char *>(&dont_frag_opt),
                     sizeof(dont_frag_opt));
#endif
#endif
        }

#ifdef SO_MAX_PACING_RATE
        if (max_pacing_rate_ > 0) {
          uint32_t pacing_opt = max_pacing_rate_;
          setsockopt(socket_, SOL_SOCKET, SO_MAX_PACING_RATE,
                     reinterpret_cast<const char *>(&pacing_opt),
                     sizeof(pacing_opt));
        }
#endif

        if (bind(socket_, reinterpret_cast<const sockaddr *>(&resolved.addr),
                 resolved.addr_len) == 0) {
          bound = true;
        } else {
          err = GetLastSocketError();
          CLOSE_SOCKET(socket_);
          socket_ = INVALID_SOCKET;
        }
      } catch (...) {
        // Fall back to IPv4
      }
    }

    if (!bound) {
      resolved = internal::ResolveAddress(
          bind_address_.empty() ? "0.0.0.0" : bind_address_, port_);
      socket_ = internal::CreateUdpSocket(resolved.family);
      socket_family_ = resolved.family;
      internal::SetReuseAddr(socket_);

      if (broadcast_enabled_) {
        int opt = 1;
        setsockopt(socket_, SOL_SOCKET, SO_BROADCAST,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
      }

      if (recv_buf_size_ > 0) {
        int size = internal::ClampToInt(recv_buf_size_);
        setsockopt(socket_, SOL_SOCKET, SO_RCVBUF,
                   reinterpret_cast<const char *>(&size), sizeof(size));
      }

      if (send_buf_size_ > 0) {
        int size = internal::ClampToInt(send_buf_size_);
        setsockopt(socket_, SOL_SOCKET, SO_SNDBUF,
                   reinterpret_cast<const char *>(&size), sizeof(size));
      }

      if (resolved.family == AF_INET6) {
        int opt = 0;  // Allow dual-stack (IPv4 + IPv6)
        setsockopt(socket_, IPPROTO_IPV6, IPV6_V6ONLY,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
      }

      if (dont_fragment_) {
#ifdef _WIN32
        if (socket_family_ == AF_INET) {
          DWORD opt = 1;
          setsockopt(socket_, IPPROTO_IP, IP_DONTFRAGMENT,
                     reinterpret_cast<const char *>(&opt), sizeof(opt));
        } else if (socket_family_ == AF_INET6) {
          DWORD opt = 1;
          setsockopt(socket_, IPPROTO_IPV6, IPV6_DONTFRAG,
                     reinterpret_cast<const char *>(&opt), sizeof(opt));
        }
#else
        if (socket_family_ == AF_INET) {
#ifdef IP_MTU_DISCOVER
          int opt = IP_PMTUDISC_DO;
          setsockopt(socket_, IPPROTO_IP, IP_MTU_DISCOVER,
                     reinterpret_cast<const char *>(&opt), sizeof(opt));
#endif
        } else if (socket_family_ == AF_INET6) {
#ifdef IPV6_MTU_DISCOVER
          int opt = IPV6_PMTUDISC_DO;
          setsockopt(socket_, IPPROTO_IPV6, IPV6_MTU_DISCOVER,
                     reinterpret_cast<const char *>(&opt), sizeof(opt));
#endif
        }
#endif
      }

#ifdef SO_MAX_PACING_RATE
      if (max_pacing_rate_ > 0) {
        uint32_t opt = max_pacing_rate_;
        setsockopt(socket_, SOL_SOCKET, SO_MAX_PACING_RATE,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
      }
#endif

      if (bind(socket_, reinterpret_cast<const sockaddr *>(&resolved.addr),
               resolved.addr_len) < 0) {
        err = GetLastSocketError();
        CLOSE_SOCKET(socket_);
        socket_ = INVALID_SOCKET;
        throw std::system_error(
            err, std::system_category(),
            "Failed to bind UDP socket on port " + std::to_string(port_));
      }
    }

    try {
      internal::SetSocketNonBlocking(socket_);
    } catch (...) {
      CLOSE_SOCKET(socket_);
      socket_ = INVALID_SOCKET;
      throw;
    }

    if (!wakeup_.Initialize()) {
      CLOSE_SOCKET(socket_);
      socket_ = INVALID_SOCKET;
      throw std::runtime_error("Failed to initialize wakeup channel");
    }

    running_.store(true);

    // Initialize session-affinity worker pools
    size_t num_pools = std::max<size_t>(1, worker_threads_);
    worker_pools_.reserve(num_pools);
    for (size_t i = 0; i < num_pools; ++i) {
      worker_pools_.push_back(std::make_unique<cppasyncworker::WorkerPool>(
          1, 0, [this](const std::exception_ptr &ex) {
            try {
              if (ex) {
                std::rethrow_exception(ex);
              }
            } catch (const std::exception &std_ex) {
              ReportError(0, std_ex.what());
            } catch (...) {
              ReportError(0, "Unknown exception in worker thread");
            }
          }));
    }

    poll_thread_ = std::thread([this]() { PollLoop(); });

    internal::Log(LogSeverity::Info, "UdpListener",
                  "Started on " + bind_address_ + ":" + std::to_string(port_));
  }

  /**
   * @brief Stops the listener.
   *
   * Signals the poll loop to exit, joins the background thread, and
   * cleans up all resources.
   */
  void Stop() {
    if (internal::CallbackThreadOwner() == this) {
      throw std::logic_error(
          "UdpListener::Stop() cannot be called from its own handler threads");
    }
    if (!running_.exchange(false)) {
      return;
    }

    wakeup_.Trigger();

    if (poll_thread_.joinable()) {
      poll_thread_.join();
    }

    worker_pools_.clear();

    // Publish disconnect events for all tracked peers
    std::vector<ConnectionEvent> disconnect_events;
    {
      std::lock_guard<std::mutex> lock(peers_mutex_);
      disconnect_events.reserve(peers_.size());
      for (auto &[addr, info] : peers_) {
        ConnectionEvent event;
        event.peer = addr;
        event.session_id = info.session_id;
        event.state = ConnectionState::Disconnected;
        disconnect_events.push_back(event);
      }
      peers_.clear();
    }
    for (const auto &event : disconnect_events) {
      broker_.Publish("state_events", event);
    }

    {
      // running_ is already false: wait for in-flight Send()/JoinMulticast()/
      // GetLocalPort() calls so the socket is never closed (and its descriptor
      // reused) underneath them.
      socket_gate_.WaitIdle();

      // Leave all multicast groups
      {
        std::lock_guard<std::mutex> lock(multicast_mutex_);
        for (const auto &group : multicast_groups_) {
          LeaveMulticastInternal(group);
        }
        multicast_groups_.clear();
      }

      if (socket_ != INVALID_SOCKET) {
        CLOSE_SOCKET(socket_);
        socket_ = INVALID_SOCKET;
      }
    }

    wakeup_.Close();

    internal::Log(LogSeverity::Info, "UdpListener", "Stopped");
  }

  /**
   * @brief Sends a datagram to the specified peer.
   * @param peer The destination peer address.
   * @param data The raw byte data to send.
   */
  bool Send(const PeerAddress &peer, const std::vector<uint8_t> &data) {
    return SendInternal(peer, data.data(), data.size());
  }

  /**
   * @brief Sends a string as a datagram to the specified peer.
   * @param peer The destination peer address.
   * @param text The string data to send.
   */
  bool Send(const PeerAddress &peer, const std::string &text) {
    return SendInternal(peer, reinterpret_cast<const uint8_t *>(text.data()),
                        text.size());
  }

  /**
   * @brief Sends a datagram to a host:port.
   * @param host The destination hostname or IP address.
   * @param port The destination port.
   * @param data The raw byte data to send.
   */
  bool Send(const std::string &host, uint16_t port,
            const std::vector<uint8_t> &data) {
    return Send(PeerAddress{host, port}, data);
  }

  /**
   * @brief Sends a string as a datagram to a host:port.
   * @param host The destination hostname or IP address.
   * @param port The destination port.
   * @param text The string data to send.
   */
  bool Send(const std::string &host, uint16_t port, const std::string &text) {
    return Send(PeerAddress{host, port}, text);
  }

  /**
   * @brief Joins a multicast group.
   * @param group_address The multicast group IP address.
   */
  void JoinMulticast(const std::string &group_address) {
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) {
        throw std::runtime_error("Cannot join multicast: socket not open");
      }
      JoinMulticastInternal(group_address);
      std::lock_guard<std::mutex> lock(multicast_mutex_);
      multicast_groups_.insert(group_address);
    }
    // Log outside the socket gate so a logger may safely call Stop().
    internal::Log(LogSeverity::Info, "UdpListener",
                  "Joined multicast group " + group_address);
  }

  /**
   * @brief Leaves a multicast group.
   * @param group_address The multicast group IP address.
   */
  void LeaveMulticast(const std::string &group_address) {
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return;
      LeaveMulticastInternal(group_address);
      std::lock_guard<std::mutex> lock(multicast_mutex_);
      multicast_groups_.erase(group_address);
    }
    internal::Log(LogSeverity::Info, "UdpListener",
                  "Left multicast group " + group_address);
  }

  /**
   * @brief Sets the handler callback for incoming datagrams.
   * @param handler The data handler callback.
   */
  void SetDataHandler(DataHandler handler) {
    std::unique_lock<std::shared_mutex> lock(handler_mutex_);
    data_handler_ = std::move(handler);
  }

  /**
   * @brief Sets the handler callback for asynchronous errors.
   * @param handler The error handler callback.
   */
  void SetErrorHandler(ErrorHandler handler) {
    std::unique_lock<std::shared_mutex> lock(handler_mutex_);
    error_handler_ = std::move(handler);
  }

  /**
   * @brief Returns the internal PubSub event broker.
   * @return A reference to the event broker.
   */
  cpppubsub::PubSub &GetEventBroker() { return broker_; }

  /**
   * @brief Returns performance statistics.
   * @return A ListenerStats struct with cumulative counters.
   */
  ListenerStats GetStats() const {
    ListenerStats stats;
    stats.bytes_sent = stats_bytes_sent_.load(std::memory_order_relaxed);
    stats.bytes_received =
        stats_bytes_received_.load(std::memory_order_relaxed);
    stats.packets_sent = stats_packets_sent_.load(std::memory_order_relaxed);
    stats.packets_received =
        stats_packets_received_.load(std::memory_order_relaxed);
    stats.packets_truncated =
        stats_packets_truncated_.load(std::memory_order_relaxed);
    {
      std::lock_guard<std::mutex> lock(peers_mutex_);
      stats.active_peers = peers_.size();
    }
    stats.total_peers = stats_total_peers_.load(std::memory_order_relaxed);
    stats.packets_dropped =
        stats_packets_dropped_.load(std::memory_order_relaxed);
    return stats;
  }

  /**
   * @brief Retrieves the actual OS-assigned port if bound to port 0.
   * @return The bound local port, or 0 if not bound/started.
   */
  uint16_t GetLocalPort() const {
    internal::SocketUse use(socket_gate_, running_);
    if (!use || socket_ == INVALID_SOCKET) return 0;
    sockaddr_storage addr{};
    socklen_t len = sizeof(addr);
    if (getsockname(socket_, reinterpret_cast<sockaddr *>(&addr), &len) == 0) {
      if (addr.ss_family == AF_INET) {
        return ntohs(reinterpret_cast<sockaddr_in *>(&addr)->sin_port);
      } else if (addr.ss_family == AF_INET6) {
        return ntohs(reinterpret_cast<sockaddr_in6 *>(&addr)->sin6_port);
      }
    }
    return 0;
  }

  /**
   * @brief Gets the peer address for a given session ID.
   * @param session_id The session identifier.
   * @return The PeerAddress for the session.
   * @throws std::runtime_error If the session is not found.
   */
  PeerAddress GetPeerAddress(uint64_t session_id) const {
    std::lock_guard<std::mutex> lock(peers_mutex_);
    for (const auto &[addr, info] : peers_) {
      if (info.session_id == session_id) {
        return addr;
      }
    }
    throw std::runtime_error("Session not found: " +
                             std::to_string(session_id));
  }

  // ---- Configuration Methods ----

  /**
   * @brief Sets the maximum datagram size for receiving.
   * @param size The maximum datagram size in bytes (default: 65507).
   */
  void SetMaxDatagramSize(size_t size) { max_datagram_size_ = size; }

  /**
   * @brief Sets the idle timeout for peer session tracking.
   *
   * Peers that have not sent any data within this duration are considered
   * disconnected and a Disconnected event is published.
   *
   * @param timeout The idle timeout duration (default: 60 seconds).
   */
  void SetIdleTimeout(std::chrono::milliseconds timeout) {
    idle_timeout_ = timeout;
  }

  /**
   * @brief Sets the SO_RCVBUF socket option.
   * @param size The receive buffer size in bytes.
   */
  void SetRecvBufferSize(size_t size) { recv_buf_size_ = size; }

  /**
   * @brief Sets the SO_SNDBUF socket option.
   * @param size The send buffer size in bytes.
   */
  void SetSendBufferSize(size_t size) { send_buf_size_ = size; }

  /**
   * @brief Applies a UdpProfile configuration.
   * @param profile The UdpProfile to apply.
   */
  void ApplyProfile(const UdpProfile &profile) {
    if (profile.socket_recv_buffer_size > 0) {
      SetRecvBufferSize(profile.socket_recv_buffer_size);
    }
    if (profile.socket_send_buffer_size > 0) {
      SetSendBufferSize(profile.socket_send_buffer_size);
    }
    if (profile.max_datagram_size > 0) {
      SetMaxDatagramSize(profile.max_datagram_size);
    }
  }

  /**
   * @brief Retrieves current socket profile configuration.
   * @return A UdpProfile structure.
   */
  UdpProfile GetProfile() const {
    UdpProfile profile;
    profile.socket_recv_buffer_size = internal::ClampToInt(recv_buf_size_);
    profile.socket_send_buffer_size = internal::ClampToInt(send_buf_size_);
    profile.max_datagram_size = max_datagram_size_;
    return profile;
  }

  /**
   * @brief Enables or disables SO_BROADCAST on the socket.
   * @param enabled Whether to enable broadcast.
   */
  void SetBroadcast(bool enabled) { broadcast_enabled_ = enabled; }

  /**
   * @brief Sets the number of worker threads in the pool.
   * @param count Worker thread count (default:
   * std::thread::hardware_concurrency()).
   */
  void SetWorkerThreads(size_t count) { worker_threads_ = count; }

  /**
   * @brief Sets the maximum pending task queue size per worker pool.
   * When exceeded, incoming datagram tasks are dropped to prevent unbounded memory growth.
   * @param size Maximum queue size (default: 10000; 0 means unbounded).
   */
  void SetMaxQueueSize(size_t size) { max_queue_size_ = size; }

  /**
   * @brief Gets the maximum pending task queue size per worker pool.
   * @return The maximum queue size.
   */
  size_t GetMaxQueueSize() const { return max_queue_size_; }

  /**
   * @brief Enables or disables Don't Fragment (DF) on the socket.
   * @param enabled Whether to enable Don't Fragment.
   */
  void SetDontFragment(bool enabled) { dont_fragment_ = enabled; }

  /**
   * @brief Sets the maximum pacing rate for outgoing UDP packets.
   * @param bytes_per_sec Pacing rate in bytes per second.
   */
  void SetMaxPacingRate(uint32_t bytes_per_sec) {
    max_pacing_rate_ = bytes_per_sec;
  }

 private:
  struct PeerInfo {
    uint64_t session_id = 0;
    std::chrono::steady_clock::time_point last_activity;
  };

  void PollLoop() {
    internal::CallbackThreadOwner() = this;
    std::vector<uint8_t> recv_buffer(std::max<size_t>(1, max_datagram_size_));

    while (running_.load()) {
      pollfd_t fds[2];
      fds[0].fd = socket_;
      fds[0].events = POLLIN;
      fds[0].revents = 0;
      fds[1].fd = wakeup_.ReadFd();
      fds[1].events = POLLIN;
      fds[1].revents = 0;

      int poll_result = POLL_FUNC(fds, 2, 1000);  // 1s timeout for idle check
      if (poll_result < 0) {
        int err = GetLastSocketError();
        if (err == INTR_ERROR) continue;
        ReportError(err, "poll() failed");
        break;
      }

      if (fds[1].revents & POLLIN) {
        wakeup_.Clear();
        if (!running_.load()) break;
      }

      if (fds[0].revents & POLLIN) {
        while (running_.load()) {
          sockaddr_storage src_addr{};
          bool truncated = false;

          ssize_t bytes_read =
              internal::RecvDatagram(socket_, recv_buffer.data(),
                                     recv_buffer.size(), &src_addr, &truncated);

          if (bytes_read < 0) {
            int err = GetLastSocketError();
            if (err == WOULD_BLOCK_ERROR || err == INTR_ERROR) break;
            ReportError(err, "recvfrom() failed");
            break;
          }

          if (truncated) {
            stats_packets_truncated_.fetch_add(1, std::memory_order_relaxed);
            internal::Log(
                LogSeverity::Warn, "UdpListener",
                "Dropping datagram from " +
                    internal::SockAddrToPeerAddress(
                        reinterpret_cast<const sockaddr *>(&src_addr))
                        .ToString() +
                    " larger than max datagram size (" +
                    std::to_string(recv_buffer.size()) + " bytes)");
            continue;
          }

          if (bytes_read == 0) break;

          stats_bytes_received_.fetch_add(static_cast<uint64_t>(bytes_read),
                                          std::memory_order_relaxed);
          stats_packets_received_.fetch_add(1, std::memory_order_relaxed);

          // Copy data for the worker
          std::vector<uint8_t> data(recv_buffer.begin(),
                                    recv_buffer.begin() + bytes_read);

          PeerAddress peer = internal::SockAddrToPeerAddress(
              reinterpret_cast<const sockaddr *>(&src_addr));
          uint64_t session_id = TrackPeer(peer);

          size_t pool_idx =
              std::hash<uint64_t>{}(session_id) % worker_pools_.size();

          if (max_queue_size_ > 0 &&
              worker_pools_[pool_idx]->PendingTasks() >= max_queue_size_) {
            stats_packets_dropped_.fetch_add(1, std::memory_order_relaxed);
            internal::Log(LogSeverity::Warn, "UdpListener",
                          "Worker pool queue full, dropping datagram from " +
                              peer.ToString());
            continue;
          }

          (void)worker_pools_[pool_idx]->Enqueue(
              [this, session_id, peer, data = std::move(data)]() {
                // Worker threads belong exclusively to this listener.
                internal::CallbackThreadOwner() = this;
                DataHandler handler;
                {
                  std::shared_lock<std::shared_mutex> lock(handler_mutex_);
                  handler = data_handler_;
                }
                if (handler) {
                  handler(session_id, peer, data);
                }
              });
        }
      }

      // Check for idle peer timeouts
      CheckIdleTimeouts();
    }
  }

  uint64_t TrackPeer(const PeerAddress &peer) {
    ConnectionEvent event;
    bool is_new = false;
    uint64_t session_id = 0;
    {
      std::lock_guard<std::mutex> lock(peers_mutex_);
      auto it = peers_.find(peer);
      if (it != peers_.end()) {
        it->second.last_activity = std::chrono::steady_clock::now();
        return it->second.session_id;
      }

      // New peer
      PeerInfo info;
      info.session_id = internal::GenerateRandomSessionId();
      info.last_activity = std::chrono::steady_clock::now();
      peers_[peer] = info;
      stats_total_peers_.fetch_add(1, std::memory_order_relaxed);

      event.peer = peer;
      event.session_id = info.session_id;
      event.state = ConnectionState::Connected;
      is_new = true;
      session_id = info.session_id;
    }

    if (is_new) {
      broker_.Publish("state_events", event);
      internal::Log(LogSeverity::Info, "UdpListener",
                    "New peer: " + peer.ToString() + " (session " +
                        std::to_string(session_id) + ")");
    }

    return session_id;
  }

  void CheckIdleTimeouts() {
    auto now = std::chrono::steady_clock::now();
    std::vector<ConnectionEvent> timeout_events;
    {
      std::lock_guard<std::mutex> lock(peers_mutex_);

      for (auto it = peers_.begin(); it != peers_.end();) {
        if (now - it->second.last_activity > idle_timeout_) {
          ConnectionEvent event;
          event.peer = it->first;
          event.session_id = it->second.session_id;
          event.state = ConnectionState::Disconnected;
          timeout_events.push_back(event);

          it = peers_.erase(it);
        } else {
          ++it;
        }
      }
    }

    for (const auto &event : timeout_events) {
      broker_.Publish("state_events", event);
      internal::Log(LogSeverity::Info, "UdpListener",
                    "Peer timed out: " + event.peer.ToString());
    }
  }

  bool SendInternal(const PeerAddress &peer, const uint8_t *data, size_t len) {
    int family;
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return false;
      family = socket_family_;
    }

    // Resolve outside the socket gate so a slow DNS lookup never delays Stop(). An IPv4-only socket
    // can only reach IPv4 destinations, so restrict resolution accordingly.
    internal::ResolvedAddress resolved;
    std::string error;
    try {
      resolved = resolver_cache_.Resolve(
          peer.ip, peer.port, family == AF_INET ? AF_INET : AF_UNSPEC);
    } catch (const std::exception &ex) {
      error = ex.what();
    } catch (...) {
      error = "unknown error";
    }
    if (!error.empty()) {
      ReportError(0, "ResolveAddress failed for " + peer.ToString() + ": " +
                         error);
      return false;
    }

    ssize_t sent;
    int err = 0;
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return false;
      sent = internal::PerformSendTo(socket_, socket_family_, resolved, data,
                                     len);
      if (sent < 0) err = GetLastSocketError();
    }

    // Report outside the gate so an error handler may safely call Stop().
    if (sent < 0) {
      ReportError(err, "sendto() failed to " + peer.ToString());
      return false;
    }

    stats_bytes_sent_.fetch_add(static_cast<uint64_t>(sent),
                                std::memory_order_relaxed);
    stats_packets_sent_.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  void JoinMulticastInternal(const std::string &group_address) {
    // Try IPv4 multicast first
    struct ip_mreq mreq {};
    if (inet_pton(AF_INET, group_address.c_str(), &mreq.imr_multiaddr) == 1) {
      mreq.imr_interface.s_addr = htonl(INADDR_ANY);
      if (setsockopt(socket_, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                     reinterpret_cast<const char *>(&mreq), sizeof(mreq)) < 0) {
        int err = GetLastSocketError();
        throw std::system_error(
            err, std::system_category(),
            "Failed to join IPv4 multicast group: " + group_address);
      }
      return;
    }

    // Try IPv6 multicast
    struct ipv6_mreq mreq6 {};
    if (inet_pton(AF_INET6, group_address.c_str(), &mreq6.ipv6mr_multiaddr) ==
        1) {
      mreq6.ipv6mr_interface = 0;
      if (setsockopt(socket_, IPPROTO_IPV6, IPV6_JOIN_GROUP,
                     reinterpret_cast<const char *>(&mreq6),
                     sizeof(mreq6)) < 0) {
        int err = GetLastSocketError();
        throw std::system_error(
            err, std::system_category(),
            "Failed to join IPv6 multicast group: " + group_address);
      }
      return;
    }

    throw std::runtime_error("Invalid multicast group address: " +
                             group_address);
  }

  void LeaveMulticastInternal(const std::string &group_address) {
    struct ip_mreq mreq {};
    if (inet_pton(AF_INET, group_address.c_str(), &mreq.imr_multiaddr) == 1) {
      mreq.imr_interface.s_addr = htonl(INADDR_ANY);
      setsockopt(socket_, IPPROTO_IP, IP_DROP_MEMBERSHIP,
                 reinterpret_cast<const char *>(&mreq), sizeof(mreq));
      return;
    }

    struct ipv6_mreq mreq6 {};
    if (inet_pton(AF_INET6, group_address.c_str(), &mreq6.ipv6mr_multiaddr) ==
        1) {
      mreq6.ipv6mr_interface = 0;
      setsockopt(socket_, IPPROTO_IPV6, IPV6_LEAVE_GROUP,
                 reinterpret_cast<const char *>(&mreq6), sizeof(mreq6));
    }
  }

  void ReportError(int error_code, const std::string &message) {
    internal::Log(LogSeverity::Error, "UdpListener",
                  "[" + std::to_string(error_code) + "] " + message);

    ErrorEvent event;
    event.error_code = error_code;
    event.message = message;
    broker_.Publish("error_events", event);

    ErrorHandler handler;
    {
      std::shared_lock<std::shared_mutex> lock(handler_mutex_);
      handler = error_handler_;
    }
    if (handler) {
      try {
        handler(error_code, message);
      } catch (const std::exception &ex) {
        internal::Log(LogSeverity::Error, "UdpListener",
                      std::string("Exception in error handler: ") + ex.what());
      } catch (...) {
        internal::Log(LogSeverity::Error, "UdpListener",
                      "Unknown exception in error handler");
      }
    }
  }

  uint16_t port_;
  std::string bind_address_;
  socket_t socket_;
  int socket_family_ = AF_INET;
  std::atomic<bool> running_;

  size_t max_datagram_size_;
  std::chrono::milliseconds idle_timeout_;
  size_t recv_buf_size_;
  size_t send_buf_size_;
  bool broadcast_enabled_;
  bool dont_fragment_;
  uint32_t max_pacing_rate_;
  size_t worker_threads_ = std::thread::hardware_concurrency();
  size_t max_queue_size_ = 10000;
  std::atomic<uint64_t> stats_packets_dropped_{0};

  std::thread poll_thread_;
  internal::WakeUpChannel wakeup_;
  std::vector<std::unique_ptr<cppasyncworker::WorkerPool>> worker_pools_;
  cpppubsub::PubSub broker_;

  mutable std::mutex peers_mutex_;
  std::unordered_map<PeerAddress, PeerInfo, PeerAddressHash> peers_;

  std::mutex multicast_mutex_;
  std::unordered_set<std::string> multicast_groups_;

  std::shared_mutex handler_mutex_;
  DataHandler data_handler_;
  ErrorHandler error_handler_;

  internal::AddressResolverCache resolver_cache_;

  // Lets Stop() wait for Send(), JoinMulticast() or GetLocalPort() calls on
  // other threads before closing socket_.
  mutable internal::SocketUseGate socket_gate_;
  std::atomic<uint64_t> stats_packets_truncated_{0};

  // Atomic stats counters
  std::atomic<uint64_t> stats_bytes_sent_{0};
  std::atomic<uint64_t> stats_bytes_received_{0};
  std::atomic<uint64_t> stats_packets_sent_{0};
  std::atomic<uint64_t> stats_packets_received_{0};
  std::atomic<uint64_t> stats_total_peers_{0};
};

// ============================================================================
// UdpSender — UDP Client / Sender
// ============================================================================

/**
 * @brief A high-performance, asynchronous UDP sender (client).
 *
 * Sends datagrams to specified destinations. Optionally binds to a local
 * port for two-way communication and receives response datagrams via a
 * background poll loop.
 */
class UdpSender {
 public:
  using DataHandler = std::function<void(const PeerAddress &peer,
                                         const std::vector<uint8_t> &data)>;
  using ErrorHandler =
      std::function<void(int error_code, const std::string &message)>;

  UdpSender()
      : socket_(INVALID_SOCKET),
        running_(false),
        bound_(false),
        max_datagram_size_(65507),
        recv_buf_size_(0),
        send_buf_size_(0),
        broadcast_enabled_(false),
        dont_fragment_(false),
        max_pacing_rate_(0) {}

  ~UdpSender() { Stop(); }

  UdpSender(const UdpSender &) = delete;
  UdpSender &operator=(const UdpSender &) = delete;
  UdpSender(UdpSender &&) = delete;
  UdpSender &operator=(UdpSender &&) = delete;

  /**
   * @brief Starts the sender.
   *
   * Creates the UDP socket. If a local port has been configured via Bind(),
   * binds the socket and starts a background poll loop for receiving responses.
   *
   * @throws std::system_error If socket creation fails.
   * @throws std::runtime_error If the sender is already running.
   */
  void Start() {
    if (running_.load()) {
      throw std::runtime_error("UdpSender is already running");
    }

#ifdef _WIN32
    internal::EnsureWinsockInitialized();
#endif

    try {
      socket_ = internal::CreateUdpSocket(AF_INET6);
      socket_family_ = AF_INET6;
      int opt = 0;
      setsockopt(socket_, IPPROTO_IPV6, IPV6_V6ONLY,
                 reinterpret_cast<const char *>(&opt), sizeof(opt));
    } catch (const std::system_error &) {
      socket_ = internal::CreateUdpSocket(AF_INET);
      socket_family_ = AF_INET;
    }

    if (broadcast_enabled_) {
      int bcast = 1;
      setsockopt(socket_, SOL_SOCKET, SO_BROADCAST,
                 reinterpret_cast<const char *>(&bcast), sizeof(bcast));
    }

    if (recv_buf_size_ > 0) {
      int size = internal::ClampToInt(recv_buf_size_);
      setsockopt(socket_, SOL_SOCKET, SO_RCVBUF,
                 reinterpret_cast<const char *>(&size), sizeof(size));
    }

    if (send_buf_size_ > 0) {
      int size = internal::ClampToInt(send_buf_size_);
      setsockopt(socket_, SOL_SOCKET, SO_SNDBUF,
                 reinterpret_cast<const char *>(&size), sizeof(size));
    }

    if (dont_fragment_) {
#ifdef _WIN32
      if (socket_family_ == AF_INET) {
        DWORD opt = 1;
        setsockopt(socket_, IPPROTO_IP, IP_DONTFRAGMENT,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
      } else if (socket_family_ == AF_INET6) {
        DWORD opt = 1;
        setsockopt(socket_, IPPROTO_IPV6, IPV6_DONTFRAG,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
      }
#else
      if (socket_family_ == AF_INET) {
#ifdef IP_MTU_DISCOVER
        int opt = IP_PMTUDISC_DO;
        setsockopt(socket_, IPPROTO_IP, IP_MTU_DISCOVER,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
#endif
      } else if (socket_family_ == AF_INET6) {
#ifdef IPV6_MTU_DISCOVER
        int opt = IPV6_PMTUDISC_DO;
        setsockopt(socket_, IPPROTO_IPV6, IPV6_MTU_DISCOVER,
                   reinterpret_cast<const char *>(&opt), sizeof(opt));
#endif
      }
#endif
    }

#ifdef SO_MAX_PACING_RATE
    if (max_pacing_rate_ > 0) {
      uint32_t opt = max_pacing_rate_;
      setsockopt(socket_, SOL_SOCKET, SO_MAX_PACING_RATE,
                 reinterpret_cast<const char *>(&opt), sizeof(opt));
    }
#endif

    try {
      internal::SetSocketNonBlocking(socket_);
    } catch (...) {
      CLOSE_SOCKET(socket_);
      socket_ = INVALID_SOCKET;
      throw;
    }

    // If bound, start receive loop
    if (bound_) {
      int bind_res = -1;
      if (socket_family_ == AF_INET) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = INADDR_ANY;
        addr.sin_port = htons(bind_port_);
        bind_res = bind(socket_, reinterpret_cast<const sockaddr *>(&addr),
                        sizeof(addr));
      } else {
        sockaddr_in6 addr{};
        addr.sin6_family = AF_INET6;
        addr.sin6_addr = in6addr_any;
        addr.sin6_port = htons(bind_port_);
        bind_res = bind(socket_, reinterpret_cast<const sockaddr *>(&addr),
                        sizeof(addr));
      }

      if (bind_res < 0) {
        int err = GetLastSocketError();
        CLOSE_SOCKET(socket_);
        socket_ = INVALID_SOCKET;
        throw std::system_error(err, std::system_category(),
                                "Failed to bind UDP sender socket on port " +
                                    std::to_string(bind_port_));
      }

      if (!wakeup_.Initialize()) {
        CLOSE_SOCKET(socket_);
        socket_ = INVALID_SOCKET;
        throw std::runtime_error("Failed to initialize wakeup channel");
      }

      running_.store(true);
      poll_thread_ = std::thread([this]() { PollLoop(); });
    } else {
      // Publish running_ only after the socket is fully set up, so Send() and
      // friends never observe a socket that a failing Start() then closes.
      running_.store(true);
    }

    internal::Log(LogSeverity::Info, "UdpSender", "Started");
  }

  /**
   * @brief Stops the sender.
   */
  void Stop() {
    if (internal::CallbackThreadOwner() == this) {
      throw std::logic_error(
          "UdpSender::Stop() cannot be called from its own handler threads");
    }
    if (!running_.exchange(false)) {
      return;
    }

    wakeup_.Trigger();

    if (poll_thread_.joinable()) {
      poll_thread_.join();
    }

    {
      // running_ is already false: wait for in-flight Send()/JoinMulticast()/
      // GetLocalPort() calls so the socket is never closed (and its descriptor
      // reused) underneath them.
      socket_gate_.WaitIdle();

      // Leave all multicast groups
      {
        std::lock_guard<std::mutex> lock(multicast_mutex_);
        for (const auto &group : multicast_groups_) {
          LeaveMulticastInternal(group);
        }
        multicast_groups_.clear();
      }

      if (socket_ != INVALID_SOCKET) {
        CLOSE_SOCKET(socket_);
        socket_ = INVALID_SOCKET;
      }
    }

    wakeup_.Close();

    internal::Log(LogSeverity::Info, "UdpSender", "Stopped");
  }

  /**
   * @brief Configures a local port to bind for receiving responses.
   *
   * Must be called before Start().
   *
   * @param port The local port to bind.
   */
  void Bind(uint16_t port) {
    bind_port_ = port;
    bound_ = true;
  }

  /**
   * @brief Sends a datagram to the specified host and port.
   * @param host The destination hostname or IP address.
   * @param port The destination port.
   * @param data The raw byte data to send.
   */
  bool Send(const std::string &host, uint16_t port,
            const std::vector<uint8_t> &data) {
    return SendInternal(PeerAddress{host, port}, data.data(), data.size());
  }

  /**
   * @brief Sends a string as a datagram to the specified host and port.
   * @param host The destination hostname or IP address.
   * @param port The destination port.
   * @param text The string data to send.
   */
  bool Send(const std::string &host, uint16_t port, const std::string &text) {
    return SendInternal(PeerAddress{host, port},
                        reinterpret_cast<const uint8_t *>(text.data()),
                        text.size());
  }

  /**
   * @brief Sends a datagram to a PeerAddress.
   * @param peer The destination peer address.
   * @param data The raw byte data to send.
   */
  bool Send(const PeerAddress &peer, const std::vector<uint8_t> &data) {
    return SendInternal(peer, data.data(), data.size());
  }

  /**
   * @brief Sends a string as a datagram to a PeerAddress.
   * @param peer The destination peer address.
   * @param text The string data to send.
   */
  bool Send(const PeerAddress &peer, const std::string &text) {
    return SendInternal(peer, reinterpret_cast<const uint8_t *>(text.data()),
                        text.size());
  }

  /**
   * @brief Joins a multicast group.
   * @param group_address The multicast group IP address.
   */
  void JoinMulticast(const std::string &group_address) {
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) {
        throw std::runtime_error("Cannot join multicast: socket not open");
      }
      JoinMulticastInternal(group_address);
      std::lock_guard<std::mutex> lock(multicast_mutex_);
      multicast_groups_.insert(group_address);
    }
    // Log outside the socket gate so a logger may safely call Stop().
    internal::Log(LogSeverity::Info, "UdpSender",
                  "Joined multicast group " + group_address);
  }

  /**
   * @brief Leaves a multicast group.
   * @param group_address The multicast group IP address.
   */
  void LeaveMulticast(const std::string &group_address) {
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return;
      LeaveMulticastInternal(group_address);
      std::lock_guard<std::mutex> lock(multicast_mutex_);
      multicast_groups_.erase(group_address);
    }
    internal::Log(LogSeverity::Info, "UdpSender",
                  "Left multicast group " + group_address);
  }

  /**
   * @brief Sets the handler callback for incoming datagrams (responses).
   * @param handler The data handler callback.
   */
  void SetDataHandler(DataHandler handler) {
    std::unique_lock<std::shared_mutex> lock(handler_mutex_);
    data_handler_ = std::move(handler);
  }

  /**
   * @brief Sets the handler callback for asynchronous errors.
   * @param handler The error handler callback.
   */
  void SetErrorHandler(ErrorHandler handler) {
    std::unique_lock<std::shared_mutex> lock(handler_mutex_);
    error_handler_ = std::move(handler);
  }

  /**
   * @brief Returns the internal PubSub event broker.
   * @return A reference to the event broker.
   */
  cpppubsub::PubSub &GetEventBroker() { return broker_; }

  /**
   * @brief Returns performance statistics.
   * @return A SenderStats struct with cumulative counters.
   */
  SenderStats GetStats() const {
    SenderStats stats;
    stats.bytes_sent = stats_bytes_sent_.load(std::memory_order_relaxed);
    stats.bytes_received =
        stats_bytes_received_.load(std::memory_order_relaxed);
    stats.packets_sent = stats_packets_sent_.load(std::memory_order_relaxed);
    stats.packets_received =
        stats_packets_received_.load(std::memory_order_relaxed);
    stats.packets_truncated =
        stats_packets_truncated_.load(std::memory_order_relaxed);
    return stats;
  }

  /**
   * @brief Retrieves the actual OS-assigned port if bound to port 0.
   * @return The bound local port, or 0 if not bound/started.
   */
  uint16_t GetLocalPort() const {
    internal::SocketUse use(socket_gate_, running_);
    if (!use || socket_ == INVALID_SOCKET) return 0;
    sockaddr_storage addr{};
    socklen_t len = sizeof(addr);
    if (getsockname(socket_, reinterpret_cast<sockaddr *>(&addr), &len) == 0) {
      if (addr.ss_family == AF_INET) {
        return ntohs(reinterpret_cast<sockaddr_in *>(&addr)->sin_port);
      } else if (addr.ss_family == AF_INET6) {
        return ntohs(reinterpret_cast<sockaddr_in6 *>(&addr)->sin6_port);
      }
    }
    return 0;
  }

  // ---- Configuration Methods ----

  /**
   * @brief Sets the maximum datagram size for receiving.
   * @param size The maximum datagram size in bytes (default: 65507).
   */
  void SetMaxDatagramSize(size_t size) { max_datagram_size_ = size; }

  /**
   * @brief Sets the SO_RCVBUF socket option.
   * @param size The receive buffer size in bytes.
   */
  void SetRecvBufferSize(size_t size) { recv_buf_size_ = size; }

  /**
   * @brief Sets the SO_SNDBUF socket option.
   * @param size The send buffer size in bytes.
   */
  void SetSendBufferSize(size_t size) { send_buf_size_ = size; }

  /**
   * @brief Applies a UdpProfile configuration.
   * @param profile The UdpProfile to apply.
   */
  void ApplyProfile(const UdpProfile &profile) {
    if (profile.socket_recv_buffer_size > 0) {
      SetRecvBufferSize(profile.socket_recv_buffer_size);
    }
    if (profile.socket_send_buffer_size > 0) {
      SetSendBufferSize(profile.socket_send_buffer_size);
    }
    if (profile.max_datagram_size > 0) {
      SetMaxDatagramSize(profile.max_datagram_size);
    }
  }

  /**
   * @brief Retrieves current socket profile configuration.
   * @return A UdpProfile structure.
   */
  UdpProfile GetProfile() const {
    UdpProfile profile;
    profile.socket_recv_buffer_size = internal::ClampToInt(recv_buf_size_);
    profile.socket_send_buffer_size = internal::ClampToInt(send_buf_size_);
    profile.max_datagram_size = max_datagram_size_;
    return profile;
  }

  /**
   * @brief Enables or disables SO_BROADCAST on the socket.
   * @param enabled Whether to enable broadcast.
   */
  void SetBroadcast(bool enabled) { broadcast_enabled_ = enabled; }

  /**
   * @brief Enables or disables Don't Fragment (DF) on the socket.
   * @param enabled Whether to enable Don't Fragment.
   */
  void SetDontFragment(bool enabled) { dont_fragment_ = enabled; }

  /**
   * @brief Sets the maximum pacing rate for outgoing UDP packets.
   * @param bytes_per_sec Pacing rate in bytes per second.
   */
  void SetMaxPacingRate(uint32_t bytes_per_sec) {
    max_pacing_rate_ = bytes_per_sec;
  }

 private:
  void PollLoop() {
    internal::CallbackThreadOwner() = this;
    std::vector<uint8_t> recv_buffer(std::max<size_t>(1, max_datagram_size_));

    while (running_.load()) {
      pollfd_t fds[2];
      fds[0].fd = socket_;
      fds[0].events = POLLIN;
      fds[0].revents = 0;
      fds[1].fd = wakeup_.ReadFd();
      fds[1].events = POLLIN;
      fds[1].revents = 0;

      int poll_result = POLL_FUNC(fds, 2, 1000);
      if (poll_result < 0) {
        int err = GetLastSocketError();
        if (err == INTR_ERROR) continue;
        ReportError(err, "poll() failed");
        break;
      }

      if (fds[1].revents & POLLIN) {
        wakeup_.Clear();
        if (!running_.load()) break;
      }

      if (fds[0].revents & POLLIN) {
        while (running_.load()) {
          sockaddr_storage src_addr{};
          bool truncated = false;

          ssize_t bytes_read =
              internal::RecvDatagram(socket_, recv_buffer.data(),
                                     recv_buffer.size(), &src_addr, &truncated);

          if (bytes_read < 0) {
            int err = GetLastSocketError();
            if (err == WOULD_BLOCK_ERROR || err == INTR_ERROR) break;
            ReportError(err, "recvfrom() failed");
            break;
          }

          if (truncated) {
            stats_packets_truncated_.fetch_add(1, std::memory_order_relaxed);
            internal::Log(
                LogSeverity::Warn, "UdpSender",
                "Dropping datagram from " +
                    internal::SockAddrToPeerAddress(
                        reinterpret_cast<const sockaddr *>(&src_addr))
                        .ToString() +
                    " larger than max datagram size (" +
                    std::to_string(recv_buffer.size()) + " bytes)");
            continue;
          }

          if (bytes_read == 0) break;

          stats_bytes_received_.fetch_add(static_cast<uint64_t>(bytes_read),
                                          std::memory_order_relaxed);
          stats_packets_received_.fetch_add(1, std::memory_order_relaxed);

          PeerAddress peer = internal::SockAddrToPeerAddress(
              reinterpret_cast<const sockaddr *>(&src_addr));

          std::vector<uint8_t> data(recv_buffer.begin(),
                                    recv_buffer.begin() + bytes_read);

          // Invoke handler directly (sender has simpler threading model)
          DataHandler handler;
          {
            std::shared_lock<std::shared_mutex> lock(handler_mutex_);
            handler = data_handler_;
          }
          if (handler) {
            try {
              handler(peer, data);
            } catch (const std::exception &ex) {
              ReportError(0, std::string("Exception in data handler: ") +
                                 ex.what());
            } catch (...) {
              ReportError(0, "Unknown exception in data handler");
            }
          }
        }
      }
    }
  }

  bool SendInternal(const PeerAddress &peer, const uint8_t *data, size_t len) {
    int family;
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return false;
      family = socket_family_;
    }

    // Resolve outside the socket gate so a slow DNS lookup never delays Stop(). An IPv4-only socket
    // can only reach IPv4 destinations, so restrict resolution accordingly.
    internal::ResolvedAddress resolved;
    std::string error;
    try {
      resolved = resolver_cache_.Resolve(
          peer.ip, peer.port, family == AF_INET ? AF_INET : AF_UNSPEC);
    } catch (const std::exception &ex) {
      error = ex.what();
    } catch (...) {
      error = "unknown error";
    }
    if (!error.empty()) {
      ReportError(0, "ResolveAddress failed for " + peer.ToString() + ": " +
                         error);
      return false;
    }

    ssize_t sent;
    int err = 0;
    {
      internal::SocketUse use(socket_gate_, running_);
      if (!use || socket_ == INVALID_SOCKET) return false;
      sent = internal::PerformSendTo(socket_, socket_family_, resolved, data,
                                     len);
      if (sent < 0) err = GetLastSocketError();
    }

    // Report outside the gate so an error handler may safely call Stop().
    if (sent < 0) {
      ReportError(err, "sendto() failed to " + peer.ToString());
      return false;
    }

    stats_bytes_sent_.fetch_add(static_cast<uint64_t>(sent),
                                std::memory_order_relaxed);
    stats_packets_sent_.fetch_add(1, std::memory_order_relaxed);
    return true;
  }

  void JoinMulticastInternal(const std::string &group_address) {
    struct ip_mreq mreq {};
    if (inet_pton(AF_INET, group_address.c_str(), &mreq.imr_multiaddr) == 1) {
      mreq.imr_interface.s_addr = htonl(INADDR_ANY);
      if (setsockopt(socket_, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                     reinterpret_cast<const char *>(&mreq), sizeof(mreq)) < 0) {
        int err = GetLastSocketError();
        throw std::system_error(
            err, std::system_category(),
            "Failed to join IPv4 multicast group: " + group_address);
      }
      return;
    }

    struct ipv6_mreq mreq6 {};
    if (inet_pton(AF_INET6, group_address.c_str(), &mreq6.ipv6mr_multiaddr) ==
        1) {
      mreq6.ipv6mr_interface = 0;
      if (setsockopt(socket_, IPPROTO_IPV6, IPV6_JOIN_GROUP,
                     reinterpret_cast<const char *>(&mreq6),
                     sizeof(mreq6)) < 0) {
        int err = GetLastSocketError();
        throw std::system_error(
            err, std::system_category(),
            "Failed to join IPv6 multicast group: " + group_address);
      }
      return;
    }

    throw std::runtime_error("Invalid multicast group address: " +
                             group_address);
  }

  void LeaveMulticastInternal(const std::string &group_address) {
    struct ip_mreq mreq {};
    if (inet_pton(AF_INET, group_address.c_str(), &mreq.imr_multiaddr) == 1) {
      mreq.imr_interface.s_addr = htonl(INADDR_ANY);
      setsockopt(socket_, IPPROTO_IP, IP_DROP_MEMBERSHIP,
                 reinterpret_cast<const char *>(&mreq), sizeof(mreq));
      return;
    }

    struct ipv6_mreq mreq6 {};
    if (inet_pton(AF_INET6, group_address.c_str(), &mreq6.ipv6mr_multiaddr) ==
        1) {
      mreq6.ipv6mr_interface = 0;
      setsockopt(socket_, IPPROTO_IPV6, IPV6_LEAVE_GROUP,
                 reinterpret_cast<const char *>(&mreq6), sizeof(mreq6));
    }
  }

  void ReportError(int error_code, const std::string &message) {
    internal::Log(LogSeverity::Error, "UdpSender",
                  "[" + std::to_string(error_code) + "] " + message);

    ErrorEvent event;
    event.error_code = error_code;
    event.message = message;
    broker_.Publish("error_events", event);

    ErrorHandler handler;
    {
      std::shared_lock<std::shared_mutex> lock(handler_mutex_);
      handler = error_handler_;
    }
    if (handler) {
      try {
        handler(error_code, message);
      } catch (const std::exception &ex) {
        internal::Log(LogSeverity::Error, "UdpSender",
                      std::string("Exception in error handler: ") + ex.what());
      } catch (...) {
        internal::Log(LogSeverity::Error, "UdpSender",
                      "Unknown exception in error handler");
      }
    }
  }

  socket_t socket_;
  int socket_family_ = AF_INET;
  std::atomic<bool> running_;
  bool bound_ = false;
  uint16_t bind_port_ = 0;

  size_t max_datagram_size_;
  size_t recv_buf_size_;
  size_t send_buf_size_;
  bool broadcast_enabled_;
  bool dont_fragment_;
  uint32_t max_pacing_rate_;

  std::thread poll_thread_;
  internal::WakeUpChannel wakeup_;
  cpppubsub::PubSub broker_;

  std::mutex multicast_mutex_;
  std::unordered_set<std::string> multicast_groups_;

  std::shared_mutex handler_mutex_;
  DataHandler data_handler_;
  ErrorHandler error_handler_;

  internal::AddressResolverCache resolver_cache_;

  // Lets Stop() wait for Send(), JoinMulticast() or GetLocalPort() calls on
  // other threads before closing socket_.
  mutable internal::SocketUseGate socket_gate_;
  std::atomic<uint64_t> stats_packets_truncated_{0};

  // Atomic stats counters
  std::atomic<uint64_t> stats_bytes_sent_{0};
  std::atomic<uint64_t> stats_bytes_received_{0};
  std::atomic<uint64_t> stats_packets_sent_{0};
  std::atomic<uint64_t> stats_packets_received_{0};
};

template <typename T>
class ThroughputTracker {
 public:
  ThroughputTracker(const T &node, std::chrono::milliseconds window_duration =
                                       std::chrono::seconds(1))
      : node_(node), window_duration_(window_duration) {
    running_ = true;
    thread_ = std::thread([this]() { Run(); });
  }

  ~ThroughputTracker() {
    running_ = false;
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  // Non-copyable and non-movable
  ThroughputTracker(const ThroughputTracker &) = delete;
  ThroughputTracker &operator=(const ThroughputTracker &) = delete;
  ThroughputTracker(ThroughputTracker &&) = delete;
  ThroughputTracker &operator=(ThroughputTracker &&) = delete;

  double GetSendThroughputBytesPerSec() {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_send_tp_;
  }

  double GetRecvThroughputBytesPerSec() {
    std::lock_guard<std::mutex> lock(mutex_);
    return current_recv_tp_;
  }

 private:
  void Run() {
    struct Sample {
      std::chrono::steady_clock::time_point time;
      uint64_t bytes_sent;
      uint64_t bytes_recv;
    };
    std::deque<Sample> samples;

    while (running_) {
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      auto now = std::chrono::steady_clock::now();
      auto stats = node_.GetStats();

      samples.push_back({now, stats.bytes_sent, stats.bytes_received});

      // Remove samples outside the window
      auto limit = now - window_duration_;
      while (samples.size() > 2 && samples.front().time < limit) {
        samples.pop_front();
      }

      if (samples.size() >= 2) {
        auto duration =
            std::chrono::duration_cast<std::chrono::duration<double>>(
                samples.back().time - samples.front().time)
                .count();
        uint64_t sent_diff =
            samples.back().bytes_sent - samples.front().bytes_sent;
        uint64_t recv_diff =
            samples.back().bytes_recv - samples.front().bytes_recv;

        std::lock_guard<std::mutex> lock(mutex_);
        current_send_tp_ = duration > 0 ? (sent_diff / duration) : 0.0;
        current_recv_tp_ = duration > 0 ? (recv_diff / duration) : 0.0;
      }
    }
  }

  const T &node_;
  std::chrono::milliseconds window_duration_;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::mutex mutex_;
  double current_send_tp_ = 0.0;
  double current_recv_tp_ = 0.0;
};

}  // namespace cppudpnet
