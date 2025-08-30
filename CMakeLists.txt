cmake_minimum_required(VERSION 3.10.0)
project(miner VERSION 0.1.0 LANGUAGES C CXX)

# Tambahkan flags instruksi CPU
set(OPT_FLAGS "-maes -mpclmul -msse4.1 -msse4.2 -march=native")

set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${OPT_FLAGS}")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${OPT_FLAGS}")

find_package(Threads REQUIRED)
find_package(simdjson REQUIRED)

# Jika pakai libasio-dev (header-only), include direct saja
find_path(ASIO_INCLUDE_DIR asio.hpp)
if(NOT ASIO_INCLUDE_DIR)
  message(FATAL_ERROR "asio.hpp not found. Install libasio-dev or provide include path.")
endif()

include_directories(${ASIO_INCLUDE_DIR})

add_executable(miner main.cpp
                    miner_data.cpp
                    verus/verusscan.cpp
                    verus/verus_clhash.cpp
                    verus/utilstrencodings.cpp
                    verus/uint256.cpp
                    verus/haraka.c
                    verus/haraka_portable.c
                    pool_data.cpp)

set(CPACK_PROJECT_NAME ${PROJECT_NAME})
set(CPACK_PROJECT_VERSION ${PROJECT_VERSION})

target_include_directories(miner PRIVATE
    ${CMAKE_SOURCE_DIR}
)

target_link_libraries(miner
  Threads::Threads
  simdjson::simdjson
)

include(CPack)
