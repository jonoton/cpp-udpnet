cmake_minimum_required(VERSION 3.10)
project(cppudpnet LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

# Force dependencies in this directory scope and below to build as static libraries
set(BUILD_SHARED_LIBS OFF)

set(CPPUDPNET_PUBSUB_TAG "main" CACHE STRING "Git tag/branch to use for cpp-pubsub dependency")
FetchContent_Declare(
  cpppubsub
  GIT_REPOSITORY https://github.com/jonoton/cpp-pubsub.git
  GIT_TAG ${CPPUDPNET_PUBSUB_TAG}
)
FetchContent_MakeAvailable(cpppubsub)

set(CPPUDPNET_ASYNCWORKER_TAG "main" CACHE STRING "Git tag/branch to use for cpp-asyncworker dependency")
FetchContent_Declare(
  cppasyncworker
  GIT_REPOSITORY https://github.com/jonoton/cpp-asyncworker.git
  GIT_TAG ${CPPUDPNET_ASYNCWORKER_TAG}
)
FetchContent_MakeAvailable(cppasyncworker)

# Header-only library target
add_library(cppudpnet INTERFACE)
add_library(cppudpnet::cppudpnet ALIAS cppudpnet)

target_include_directories(cppudpnet INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(cppudpnet INTERFACE
    cpppubsub::cpppubsub
    cppasyncworker::cppasyncworker
)

# Platform-specific link libraries
if(WIN32)
    target_link_libraries(cppudpnet INTERFACE ws2_32)
endif()

# Determine if this is the top-level project
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CPPUDPNET_IS_TOP_LEVEL ON)
else()
    set(CPPUDPNET_IS_TOP_LEVEL OFF)
endif()

if(CPPUDPNET_IS_TOP_LEVEL)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

option(CPPUDPNET_BUILD_EXAMPLES "Build example programs" ${CPPUDPNET_IS_TOP_LEVEL})
option(CPPUDPNET_BUILD_TESTS "Build tests" ${CPPUDPNET_IS_TOP_LEVEL})

if(CPPUDPNET_BUILD_TESTS)
    # Fetch GoogleTest for tests
    FetchContent_Declare(
      googletest
      GIT_REPOSITORY https://github.com/google/googletest.git
      GIT_TAG v1.18.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    add_subdirectory(tests)
endif()

if(CPPUDPNET_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
