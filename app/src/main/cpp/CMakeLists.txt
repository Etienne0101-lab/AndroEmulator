cmake_minimum_required(VERSION 3.22)
project(androemulator CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Platform-independent emulator core: ELF loader front-end, HLE registry,
# PM4 decoder, x86-64 scanner, boot pipeline, guest loader, syscall HLE.
# Host-testable (see tests/).
add_library(androcore STATIC
    core/elf_loader.cpp
    core/hle_registry.cpp
    core/pm4.cpp
    core/x86_scan.cpp
    core/boot_pipeline.cpp
    core/guest_loader.cpp
    core/hle_syscalls.cpp)
target_include_directories(androcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(androcore PRIVATE -Wall -Wextra)

# Phase 2: FEXCore CPU translation engine, vendored at a pinned commit
# (tools/fetch_fex.sh) with third_party/fex-android.patch. Core-only build:
# no FEX frontend tools, thunks, config GUI, or telemetry.
option(ANDRO_WITH_FEX "Build the FEXCore execution engine" OFF)
if(ANDRO_WITH_FEX)
    if(NOT FEX_SOURCE_DIR)
        message(FATAL_ERROR
            "ANDRO_WITH_FEX requires -DFEX_SOURCE_DIR=<fetched FEX tree> "
            "(run tools/fetch_fex.sh first)")
    endif()
    set(ANDRO_FEX_CORE_ONLY ON CACHE BOOL "" FORCE)
    set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
    set(BUILD_THUNKS OFF CACHE BOOL "" FORCE)
    set(BUILD_FEXCONFIG OFF CACHE BOOL "" FORCE)
    set(ENABLE_LTO OFF CACHE BOOL "" FORCE)
    set(ENABLE_CCACHE OFF CACHE BOOL "" FORCE)
    set(ENABLE_OFFLINE_TELEMETRY OFF CACHE BOOL "" FORCE)
    set(ENABLE_JEMALLOC_GLIBC_ALLOC OFF CACHE BOOL "" FORCE)
    set(ENABLE_FEX_ALLOCATOR OFF CACHE BOOL "" FORCE)
    set(ENABLE_GDB_SYMBOLS OFF CACHE BOOL "" FORCE)
    if(ANDROID)
        # Generic armv8-a+crc tuning; never -mcpu=native for a shipped APK.
        set(TUNE_CPU "none" CACHE STRING "" FORCE)
    else()
        # x86-64 host proof build: ARM64 JIT under the VIXL simulator.
        set(ENABLE_X86_HOST_DEBUG ON CACHE BOOL "" FORCE)
        set(ENABLE_VIXL_SIMULATOR ON CACHE BOOL "" FORCE)
    endif()
    add_subdirectory(${FEX_SOURCE_DIR} ${CMAKE_BINARY_DIR}/fex EXCLUDE_FROM_ALL)

    if(ANDROID)
        # NDK 27 libc++ has no std::atomic_ref (FEXCore uses it widely);
        # force-include our compat shim into the FEX targets and ours.
        # Apply to every target in the FEX subtree (names vary:
        # FEXCore/FEXCore_object/fexcore/...).
        function(_andro_shim_all_targets dir)
            get_property(_targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
            foreach(_t ${_targets})
                get_target_property(_type ${_t} TYPE)
                if(_type MATCHES "^(STATIC_LIBRARY|SHARED_LIBRARY|MODULE_LIBRARY|OBJECT_LIBRARY|EXECUTABLE)$")
                    target_compile_options(${_t} PRIVATE
                        "$<$<COMPILE_LANGUAGE:CXX>:-include${CMAKE_CURRENT_SOURCE_DIR}/fex/atomic_ref_compat.h>")
                endif()
            endforeach()
            get_property(_subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
            foreach(_d ${_subdirs})
                _andro_shim_all_targets(${_d})
            endforeach()
        endfunction()
        _andro_shim_all_targets(${FEX_SOURCE_DIR})
    endif()

    add_library(androfex STATIC fex/fex_runner.cpp)
    if(ANDROID)
        target_compile_options(androfex PRIVATE
            "$<$<COMPILE_LANGUAGE:CXX>:-include${CMAKE_CURRENT_SOURCE_DIR}/fex/atomic_ref_compat.h>")
    endif()
    target_include_directories(androfex PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
        PRIVATE ${FEX_SOURCE_DIR}/FEXCore/include ${CMAKE_BINARY_DIR}/fex/generated
                ${CMAKE_BINARY_DIR}/generated)
    target_link_libraries(androfex PUBLIC androcore
        PRIVATE FEXCore FEXCore_Base JemallocDummy)
    if(NOT ANDROID)
        target_compile_definitions(androfex PRIVATE VIXL_SIMULATOR=1)
    endif()
endif()

if(ANDROID)
    add_library(androemulator SHARED jni_bridge.cpp)
    if(ANDRO_WITH_FEX)
        target_compile_definitions(androemulator PRIVATE ANDRO_WITH_FEX=1)
        target_link_libraries(androemulator PRIVATE androcore androfex log dl atomic)
    else()
        target_link_libraries(androemulator PRIVATE androcore log dl)
    endif()
else()
    enable_testing()
    add_executable(host_tests ${CMAKE_CURRENT_SOURCE_DIR}/../../../../tests/host_tests.cpp)
    target_link_libraries(host_tests PRIVATE androcore)
    add_test(NAME host_tests COMMAND host_tests)
    if(ANDRO_WITH_FEX)
        add_executable(fex_homebrew_test
            ${CMAKE_CURRENT_SOURCE_DIR}/../../../../tests/fex_homebrew_main.cpp)
        target_link_libraries(fex_homebrew_test PRIVATE androfex)
        add_test(NAME fex_homebrew_test COMMAND fex_homebrew_test)
    endif()
endif()
