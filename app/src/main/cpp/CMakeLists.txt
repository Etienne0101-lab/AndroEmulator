cmake_minimum_required(VERSION 3.22)
project(androemulator CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Platform-independent emulator core: ELF loader front-end, HLE registry,
# PM4 decoder, x86-64 scanner, boot pipeline. Host-testable (see tests/).
add_library(androcore STATIC
    core/elf_loader.cpp
    core/hle_registry.cpp
    core/pm4.cpp
    core/x86_scan.cpp
    core/boot_pipeline.cpp)
target_include_directories(androcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(androcore PRIVATE -Wall -Wextra)

if(ANDROID)
    add_library(androemulator SHARED jni_bridge.cpp)
    target_link_libraries(androemulator PRIVATE androcore log dl)
else()
    enable_testing()
    add_executable(host_tests ${CMAKE_CURRENT_SOURCE_DIR}/../../../../tests/host_tests.cpp)
    target_link_libraries(host_tests PRIVATE androcore)
    add_test(NAME host_tests COMMAND host_tests)
endif()
