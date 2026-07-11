add_executable(udp_server server.cpp)
target_link_libraries(udp_server PRIVATE cppudpnet::cppudpnet)

add_executable(udp_client client.cpp)
target_link_libraries(udp_client PRIVATE cppudpnet::cppudpnet)

add_executable(multicast_receiver multicast_receiver.cpp)
target_link_libraries(multicast_receiver PRIVATE cppudpnet::cppudpnet)

add_executable(multicast_sender multicast_sender.cpp)
target_link_libraries(multicast_sender PRIVATE cppudpnet::cppudpnet)

add_executable(udp_throughput throughput.cpp)
target_link_libraries(udp_throughput PRIVATE cppudpnet::cppudpnet)

