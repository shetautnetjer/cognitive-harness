cmake_minimum_required(VERSION 3.20)
project(adi_harness VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ADI_HARNESS_ENABLE_SANITIZERS "Enable ASan and UBSan for host verification" OFF)
if(ADI_HARNESS_ENABLE_SANITIZERS)
    set(ADI_COG_ENABLE_SANITIZERS ON CACHE BOOL "Enable ASan and UBSan in adi_cog" FORCE)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(NOT TARGET CognitiveSDK::core AND NOT TARGET adi_cog_core)
    if(DEFINED COGNITIVE_SDK_SOURCE_DIR AND EXISTS "${COGNITIVE_SDK_SOURCE_DIR}/CMakeLists.txt")
        add_subdirectory("${COGNITIVE_SDK_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/adi_cog_sub")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../adi_cog/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../adi_cog" "${CMAKE_CURRENT_BINARY_DIR}/adi_cog_sub")
    elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/adi_cog/CMakeLists.txt")
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/adi_cog" "${CMAKE_CURRENT_BINARY_DIR}/adi_cog_sub")
    else()
        find_package(CognitiveSDK 0.1 REQUIRED)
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
add_library(CognitiveHarness::core ALIAS adi_harness_core)
set_target_properties(adi_harness_core PROPERTIES EXPORT_NAME core)

target_include_directories(adi_harness_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_link_libraries(adi_harness_core
    PUBLIC
        CognitiveSDK::core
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

install(TARGETS adi_harness_core adi-harness
    EXPORT CognitiveHarnessTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY include/
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(EXPORT CognitiveHarnessTargets
    FILE CognitiveHarnessTargets.cmake
    NAMESPACE CognitiveHarness::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CognitiveHarness
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CognitiveHarnessConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/CognitiveHarnessConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CognitiveHarness
)

write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/CognitiveHarnessConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/CognitiveHarnessConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/CognitiveHarnessConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/CognitiveHarness
)

option(ADI_HARNESS_TEST_RECEIPT_DELTA "Test the optional PTAH-33 receipt scheduler" OFF)
if(ADI_HARNESS_TEST_RECEIPT_DELTA)
    add_executable(test_receipt_schedule tests/test_receipt_schedule.cpp)
    target_link_libraries(test_receipt_schedule PRIVATE adi_harness_core)
    target_compile_options(test_receipt_schedule PRIVATE -Wall -Wextra -Werror -Wpedantic)
    if(ADI_HARNESS_ENABLE_SANITIZERS)
        target_compile_options(test_receipt_schedule PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(test_receipt_schedule PRIVATE -fsanitize=address,undefined)
    endif()
    add_test(NAME harness_receipt_schedule COMMAND test_receipt_schedule)
endif()
