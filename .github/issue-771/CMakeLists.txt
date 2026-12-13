cmake_minimum_required(VERSION 3.16)
project(issue_771_libdatachannel LANGUAGES C CXX)

if(NOT DEFINED LIBDATACHANNEL_SOURCE_DIR)
    message(FATAL_ERROR "LIBDATACHANNEL_SOURCE_DIR must point to a libdatachannel checkout")
endif()

set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(NO_MEDIA ON CACHE BOOL "" FORCE)
set(NO_WEBSOCKET ON CACHE BOOL "" FORCE)
set(NO_EXAMPLES ON CACHE BOOL "" FORCE)
set(NO_TESTS ON CACHE BOOL "" FORCE)
set(USE_NICE OFF CACHE BOOL "" FORCE)
set(WARNINGS_AS_ERRORS OFF CACHE BOOL "" FORCE)

add_subdirectory("${LIBDATACHANNEL_SOURCE_DIR}" libdatachannel)

find_package(Threads REQUIRED)
add_executable(issue_771_libdatachannel libdatachannel_issue_771.cpp)
target_link_libraries(issue_771_libdatachannel PRIVATE LibDataChannel::LibDataChannelStatic Threads::Threads)
