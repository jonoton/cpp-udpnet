---
layout: default
---

[🏠 Home](./) | [Next: Basic Usage >](./basic-usage.html)
<hr>

# Getting Started

To use `cpp-udpnet`, include the `cppudpnet.hpp` header in your project. It also depends on `cpp-pubsub` and `cpp-asyncworker`. Everything lives in the `cppudpnet` namespace; the library version is available at runtime via `cppudpnet::version()` (currently `1.6.0`).

## Integration

### 1. CMake: `FetchContent` (Recommended)

You can have CMake automatically download and integrate `cpp-udpnet` and its dependencies.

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

When `cpp-udpnet` is consumed as a subproject, its examples and tests are **not** built. The following CMake cache variables are available:

| Option | Default | Description |
|---|---|---|
| `CPPUDPNET_BUILD_EXAMPLES` | `ON` when top-level, otherwise `OFF` | Build the programs in `examples/` |
| `CPPUDPNET_BUILD_TESTS` | `ON` when top-level, otherwise `OFF` | Build the GoogleTest suite in `tests/` |
| `CPPUDPNET_PUBSUB_TAG` | `main` | Git tag/branch of `cpp-pubsub` to fetch |
| `CPPUDPNET_ASYNCWORKER_TAG` | `main` | Git tag/branch of `cpp-asyncworker` to fetch |

For reproducible builds, pin `GIT_TAG` (and the dependency tags) to a specific commit or release instead of `main`.

### 2. Manual Include

Since `cpp-udpnet` is a header-only library, you can simply copy `cppudpnet.hpp` into your project. You will also need `cpppubsub.hpp` and `cppasyncworker.hpp` from their respective repositories on your include path, and on Windows you must link `ws2_32`.

## Prerequisites

- **C++17** or later
- **CMake 3.10+** (for CMake-based integration)
- **Platform:** Windows, Linux, or macOS

### Platform-Specific Notes

- **Windows (MSVC and MinGW-w64):** The CMake target links `ws2_32` (MSVC also picks it up via `#pragma comment(lib, ...)`), and Winsock2 is initialized automatically on first use. `WSAECONNRESET` reporting on UDP sockets is disabled (`SIO_UDP_CONNRESET`) to match POSIX behavior. `NOMINMAX` and `WIN32_LEAN_AND_MEAN` are defined before including `<winsock2.h>`.
- **Linux/macOS:** Standard POSIX socket APIs are used. No additional libraries are required (`Threads::Threads` is linked transitively through `cpp-asyncworker`).

## Dependencies

| Dependency | Purpose |
|-----------|---------|
| [cpp-pubsub](https://github.com/jonoton/cpp-pubsub) | Event-driven publish/subscribe messaging |
| [cpp-asyncworker](https://github.com/jonoton/cpp-asyncworker) | Thread pool and asynchronous worker management |

Both dependencies are automatically fetched by CMake's `FetchContent` when using the recommended integration method.

<hr>
[🏠 Home](./) | [Next: Basic Usage >](./basic-usage.html)
