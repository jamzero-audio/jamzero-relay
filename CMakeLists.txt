cmake_minimum_required(VERSION 3.20)
project(jamzero_relay VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(cmake/Aoo.cmake)

# Policy: which packets are relayed (no AoO, no sockets; unit-tested)
add_library(relay_policy STATIC src/relay_policy.cpp)
target_include_directories(relay_policy PUBLIC src)
target_compile_options(relay_policy PRIVATE -Wall -Wextra)

# The relay: a UDP socket of its own in front of AoO's server relay
add_library(relay_core STATIC src/relay_server.cpp)
target_include_directories(relay_core PUBLIC src)
target_link_libraries(relay_core PUBLIC relay_policy aoo)
target_compile_options(relay_core PRIVATE -Wall -Wextra)

add_executable(jamzero-relay src/main.cpp)
target_link_libraries(jamzero-relay PRIVATE relay_core)
install(TARGETS jamzero-relay)

include(CTest)
if(BUILD_TESTING)
    add_executable(test_relay_policy tests/test_relay_policy.cpp)
    target_link_libraries(test_relay_policy PRIVATE relay_policy)
    add_test(NAME test_relay_policy COMMAND test_relay_policy)

    add_executable(test_relay_forward tests/test_relay_forward.cpp)
    target_link_libraries(test_relay_forward PRIVATE relay_core)
    add_test(NAME test_relay_forward COMMAND test_relay_forward)
endif()
