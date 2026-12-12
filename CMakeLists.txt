cmake_minimum_required(VERSION 3.20)
project(jamzero_server VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(cmake/Aoo.cmake)

# UDP rules: which datagrams reach AoO's server and which replies leave (no AoO, no sockets; unit-tested)
add_library(udp_policy STATIC src/udp_policy.cpp)
target_include_directories(udp_policy PUBLIC src)
target_compile_options(udp_policy PRIVATE -Wall -Wextra)

# The server: AoO's server with its relay off, our filtered UDP socket in front of it
add_library(discovery_core STATIC src/discovery_server.cpp src/address_echo.cpp)
target_include_directories(discovery_core PUBLIC src)
target_link_libraries(discovery_core PUBLIC udp_policy aoo)
target_compile_options(discovery_core PRIVATE -Wall -Wextra)

find_package(Threads REQUIRED)
add_executable(jamzero-server src/main.cpp)
target_link_libraries(jamzero-server PRIVATE discovery_core Threads::Threads)
install(TARGETS jamzero-server)

include(CTest)
if(BUILD_TESTING)
    add_executable(test_udp_policy tests/test_udp_policy.cpp)
    target_link_libraries(test_udp_policy PRIVATE discovery_core)
    add_test(NAME test_udp_policy COMMAND test_udp_policy)

    add_executable(test_discovery tests/test_discovery.cpp)
    target_link_libraries(test_discovery PRIVATE discovery_core Threads::Threads)
    add_test(NAME test_discovery COMMAND test_discovery)
    set_tests_properties(test_discovery PROPERTIES TIMEOUT 60)

    add_executable(test_address_echo tests/test_address_echo.cpp)
    target_link_libraries(test_address_echo PRIVATE discovery_core Threads::Threads)
    add_test(NAME test_address_echo COMMAND test_address_echo)
    set_tests_properties(test_address_echo PROPERTIES TIMEOUT 30)
endif()
