cmake_minimum_required(VERSION 3.20)
project(adi_harness VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ADI_HARNESS_ENABLE_SANITIZERS "Enable ASan and UBSan for host verification" OFF)
if(ADI_HARNESS_ENABLE_SANITIZERS)
    set(ADI_COG_ENABLE_SANITIZERS ON CACHE BOOL "Enable ASan and UBSan in adi_cog" FORCE)
endif()

if(NOT TARGET adi_cog_core)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../adi_cog/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../adi_cog" "${CMAKE_CURRENT_BINARY_DIR}/adi_cog_sub")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/adi_cog/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/adi_cog" "${CMAKE_CURRENT_BINARY_DIR}/adi_cog_sub")
    else()
        message(FATAL_ERROR "Could not locate adi_cog sibling or staged subdirectory")
    endif()
endif()

add_library(adi_harness_core STATIC
    src/stimulus.cpp
    src/state.cpp
    src/context.cpp
    src/authority.cpp
    src/provider.cpp
    src/identity.cpp
    src/acp_client.cpp
    src/harness.cpp
)

target_include_directories(adi_harness_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(adi_harness_core
    PUBLIC
        adi_cog_core
)

target_compile_options(adi_harness_core
    PRIVATE
        -Wall
        -Wextra
        -Werror
        -Wpedantic
)

add_executable(adi-harness
    src/adi_harness_cli.cpp
)

target_link_libraries(adi-harness
    PRIVATE
        adi_harness_core
)

target_compile_options(adi-harness
    PRIVATE
        -Wall
        -Wextra
        -Werror
        -Wpedantic
)

enable_testing()

add_executable(test_adi_harness
    tests/test_adi_harness.cpp
)

target_link_libraries(test_adi_harness
    PRIVATE
        adi_harness_core
)

target_compile_options(test_adi_harness
    PRIVATE
        -Wall
        -Wextra
        -Werror
        -Wpedantic
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "14.0")
    foreach(tgt adi_harness_core adi-harness test_adi_harness)
        target_compile_options(${tgt} PRIVATE -Wno-maybe-uninitialized)
    endforeach()
endif()

if(ADI_HARNESS_ENABLE_SANITIZERS)
    foreach(tgt adi_harness_core adi-harness test_adi_harness)
        target_compile_options(${tgt} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(${tgt} PRIVATE -fsanitize=address,undefined)
    endforeach()
endif()

add_test(NAME adi_harness_unit_and_adversarial COMMAND test_adi_harness)
add_test(NAME adi_harness_cli_self_test COMMAND adi-harness self-test)
