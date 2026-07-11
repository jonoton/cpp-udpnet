add_executable(test_udpnet test_udpnet.cpp)
target_link_libraries(test_udpnet PRIVATE cppudpnet::cppudpnet GTest::gtest_main)
target_include_directories(test_udpnet PRIVATE ${CMAKE_CURRENT_BINARY_DIR})

include(GoogleTest)
gtest_discover_tests(test_udpnet)
