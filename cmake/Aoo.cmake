# AoO (Audio over OSC), the same commit as the JamZero client (third_party/VERSIONS.txt there): the relay runs AoO's own
# server relay, so its packet format is the client's by construction. JAMZERO_RELAY_AOO_SOURCE_DIR builds from a local copy
# (offline, e.g. ../jamzero/third_party/aoo); otherwise the commit is fetched from upstream.
set(JAMZERO_RELAY_AOO_COMMIT 61015861311176bb3aa443a997096307fec86832)  # develop, 2026-07-04
set(JAMZERO_RELAY_AOO_SOURCE_DIR "" CACHE PATH "Local AoO source tree (empty: fetch the pinned commit)")

set(AOO_NET ON CACHE BOOL "" FORCE)  # the server and its relay
set(AOO_USE_OPUS OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_DOCUMENTATION OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_PD_EXTERNAL OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_SC_EXTENSION OFF CACHE BOOL "" FORCE)
set(AOO_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(AOO_INSTALL_LIBRARY OFF CACHE BOOL "" FORCE)
set(AOO_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(AOO_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(AOO_LOG_LEVEL "Warning" CACHE STRING "" FORCE)
set(BUILD_SHARED_LIBS OFF)

if(JAMZERO_RELAY_AOO_SOURCE_DIR)
    add_subdirectory(${JAMZERO_RELAY_AOO_SOURCE_DIR} ${CMAKE_BINARY_DIR}/aoo EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(aoo
        GIT_REPOSITORY https://git.iem.at/cm/aoo.git
        GIT_TAG ${JAMZERO_RELAY_AOO_COMMIT})
    FetchContent_GetProperties(aoo)
    if(NOT aoo_POPULATED)
        FetchContent_Populate(aoo)
        add_subdirectory(${aoo_SOURCE_DIR} ${aoo_BINARY_DIR} EXCLUDE_FROM_ALL)
    endif()
endif()
