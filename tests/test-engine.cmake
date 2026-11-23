#
# Copyright (c) 2014-2026, NVIDIA CORPORATION. All rights reserved.
#
# Permission is hereby granted, free of charge, to any person obtaining a
# copy of this software and associated documentation files (the "Software"),
# to deal in the Software without restriction, including without limitation
# the rights to use, copy, modify, merge, publish, distribute, sublicense,
# and/or sell copies of the Software, and to permit persons to whom the
# Software is furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
# THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
# FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
# DEALINGS IN THE SOFTWARE.


add_library(donut_console_tests_utils STATIC src/engine/ConsoleTestUtils.cpp)
target_link_libraries(donut_console_tests_utils PUBLIC donut_engine donut_tests_utils)
set_property(TARGET donut_console_tests_utils PROPERTY FOLDER "Donut/donut_tests")

file(GLOB donut_engine_tests src/engine/test_*.cpp)
list(APPEND donut_engine_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleCommand.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleCommandResults.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleDeclarationFailures.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleExecuteFile.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleExecutionModeConfiguration.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleExecutionModes.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleInput.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleLegacyCompatibility.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleLegacyRegistration.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleManager.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleParsing.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleProcessingThread.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleStartup.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleStartupExecute.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleUnsignedInteger.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleVariableRanges.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestConsoleVectors.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/engine/TestDeferredConsoleCallbacks.cpp"
)

foreach(test_src ${donut_engine_tests})

    get_filename_component(test_name "${test_src}" NAME_WE)
    if (test_name STREQUAL "TestConsoleCommand")
        set(test_name test_console_command)
    elseif (test_name STREQUAL "TestConsoleCommandResults")
        set(test_name test_console_command_results)
    elseif (test_name STREQUAL "TestConsoleDeclarationFailures")
        set(test_name test_console_declaration_failures)
    elseif (test_name STREQUAL "TestConsoleExecuteFile")
        set(test_name test_console_execute_file)
    elseif (test_name STREQUAL "TestConsoleExecutionModeConfiguration")
        set(test_name test_console_execution_mode_configuration)
    elseif (test_name STREQUAL "TestConsoleExecutionModes")
        set(test_name test_console_execution_modes)
    elseif (test_name STREQUAL "TestConsoleInput")
        set(test_name test_console_input)
    elseif (test_name STREQUAL "TestConsoleLegacyCompatibility")
        set(test_name test_console_legacy_compatibility)
    elseif (test_name STREQUAL "TestConsoleLegacyRegistration")
        set(test_name test_console_legacy_registration)
    elseif (test_name STREQUAL "TestConsoleManager")
        set(test_name test_console_manager)
    elseif (test_name STREQUAL "TestConsoleParsing")
        set(test_name test_console_parsing)
    elseif (test_name STREQUAL "TestConsoleProcessingThread")
        set(test_name test_console_processing_thread)
    elseif (test_name STREQUAL "TestConsoleStartup")
        set(test_name test_console_startup)
    elseif (test_name STREQUAL "TestConsoleStartupExecute")
        set(test_name test_console_startup_execute)
    elseif (test_name STREQUAL "TestConsoleUnsignedInteger")
        set(test_name test_console_unsigned_integer)
    elseif (test_name STREQUAL "TestConsoleVariableRanges")
        set(test_name test_console_variable_ranges)
    elseif (test_name STREQUAL "TestConsoleVectors")
        set(test_name test_console_vectors)
    elseif (test_name STREQUAL "TestDeferredConsoleCallbacks")
        set(test_name test_deferred_console_callbacks)
    endif()

    add_executable("${test_name}" "${test_src}")
    target_link_libraries("${test_name}" donut_app donut_engine donut_core donut_console_tests_utils)
    # These targets intentionally exercise deprecated APIs alongside their replacements.
    if (test_name MATCHES "^test_console_|^test_deferred_console_"
        AND NOT test_name STREQUAL "test_console_processing_thread"
        AND NOT test_name STREQUAL "test_console_unsigned_integer"
        AND NOT test_name STREQUAL "test_console_vectors")
        target_compile_options("${test_name}" PRIVATE
            "$<$<CXX_COMPILER_ID:MSVC>:/wd4996>"
            "$<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wno-deprecated-declarations>")
    endif()

    add_dependencies(donut_all_tests "${test_name}")

    add_test(NAME "${test_name}" COMMAND "${test_name}")

    set_property(TARGET "${test_name}" PROPERTY FOLDER "Donut/donut_tests/donut_engine_tests")

endforeach()

# Vector startup assignments and execution modes use independent manager instances.
set_tests_properties(test_console_vectors PROPERTIES TIMEOUT 30)
foreach(vector_scenario compatibility startup startup-compatibility)
    add_test(NAME "test_console_vectors_${vector_scenario}"
        COMMAND test_console_vectors "${vector_scenario}")
    set_tests_properties("test_console_vectors_${vector_scenario}" PROPERTIES TIMEOUT 30)
endforeach()

# Unsigned startup assignments and execution modes use independent manager instances.
set_tests_properties(test_console_unsigned_integer PROPERTIES TIMEOUT 30)
foreach(unsigned_scenario compatibility startup startup-compatibility)
    add_test(NAME "test_console_unsigned_integer_${unsigned_scenario}"
        COMMAND test_console_unsigned_integer "${unsigned_scenario}")
    set_tests_properties("test_console_unsigned_integer_${unsigned_scenario}" PROPERTIES TIMEOUT 30)
endforeach()

# Thread ownership and mode locking require fresh processes for each startup scenario.
set_tests_properties(test_console_processing_thread PROPERTIES TIMEOUT 30)
foreach(processing_scenario compatibility queued-unlocked compatibility-unlocked)
    add_test(NAME "test_console_processing_thread_${processing_scenario}"
        COMMAND test_console_processing_thread "${processing_scenario}")
    set_tests_properties("test_console_processing_thread_${processing_scenario}" PROPERTIES TIMEOUT 30)
endforeach()

add_test(NAME test_deferred_console_callbacks_compatibility COMMAND test_deferred_console_callbacks compatibility)
set_tests_properties(test_deferred_console_callbacks test_deferred_console_callbacks_compatibility PROPERTIES TIMEOUT 45)

foreach(registration_mode 1 2)
    add_test(NAME "test_console_legacy_registration_mode_${registration_mode}"
        COMMAND test_console_legacy_registration "${registration_mode}")
    set_tests_properties("test_console_legacy_registration_mode_${registration_mode}" PROPERTIES TIMEOUT 30)
endforeach()
set_tests_properties(test_console_legacy_registration PROPERTIES TIMEOUT 30)

# Fatal declaration checks run in child processes so they can verify errors before main.
set_tests_properties(test_console_declaration_failures PROPERTIES
    ENVIRONMENT "DONUT_CONSOLE_DECLARATION_CASE=valid" TIMEOUT 20)
function(add_console_declaration_failure scenario expected_name expected_reason)
    string(REPLACE "-" "_" suffix "${scenario}")
    add_test(NAME "test_console_declaration_${suffix}"
        COMMAND "${CMAKE_COMMAND}"
            "-DTEST_EXECUTABLE=$<TARGET_FILE:test_console_declaration_failures>"
            "-DTEST_SCENARIO=${scenario}"
            "-DEXPECTED_NAME=${expected_name}"
            "-DEXPECTED_REASON=${expected_reason}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/CheckConsoleDeclarationFailure.cmake")
    set_tests_properties("test_console_declaration_${suffix}" PROPERTIES TIMEOUT 20)
endfunction()

add_console_declaration_failure(duplicate-variable testDeclarationVariable "already registered")
add_console_declaration_failure(no-type testInvalidDeclaration "exactly one declared type")
add_console_declaration_failure(multiple-types testInvalidDeclaration "exactly one declared type")
add_console_declaration_failure(unsupported-flags testInvalidDeclaration "Unsupported console variable flags")
add_console_declaration_failure(invalid-default testInvalidDeclaration "Invalid default")
add_console_declaration_failure(null-default testInvalidDeclaration "Invalid default")
add_console_declaration_failure(invalid-name "name with spaces" "Invalid console variable name")
add_console_declaration_failure(empty-name "<unnamed>" "Invalid console variable name")
add_console_declaration_failure(null-name "<unnamed>" "Invalid console variable name")
add_console_declaration_failure(built-in-name help "already registered")
add_console_declaration_failure(legacy-type testDeclarationVariable "conflicting declared type")
add_console_declaration_failure(legacy-command testDeclarationCommand "conflicting declared type")
add_console_declaration_failure(legacy-invalid-name "name with spaces" "Invalid console variable name")
add_console_declaration_failure(legacy-empty-name "<unnamed>" "Invalid console variable name")
add_console_declaration_failure(legacy-null-name "<unnamed>" "Invalid console variable name")
add_console_declaration_failure(duplicate-command testDeclarationCommand "already registered")
add_console_declaration_failure(invalid-command "name with spaces" "Invalid console command declaration")
add_console_declaration_failure(missing-callback testInvalidDeclaration "Invalid console command declaration")
add_console_declaration_failure(adopt-conflict help "already registered")

foreach(scenario uint-negative-min uint-negative-max uint-fractional-min uint-fractional-max
    uint-overflow-min uint-overflow-max)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "representable unsigned integers")
endforeach()
foreach(scenario uint-infinite-min uint-infinite-max uint-nan-min uint-nan-max)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "bounds must be finite")
endforeach()
foreach(scenario uint-negative-value uint-overflow-value uint-fractional-value)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "Invalid default")
endforeach()
foreach(vector_type int2 int3 int4 uint2 uint3 uint4 float2 float3 float4)
    add_console_declaration_failure("range-${vector_type}-invalid-value" testInvalidRangeDeclaration "Invalid default")
endforeach()
foreach(vector_scenario int2-fractional-min int4-overflow-max)
    add_console_declaration_failure("range-${vector_scenario}" testInvalidRangeDeclaration "representable integers")
endforeach()
foreach(vector_scenario uint2-negative-min uint4-fractional-max)
    add_console_declaration_failure("range-${vector_scenario}" testInvalidRangeDeclaration "representable unsigned integers")
endforeach()
add_console_declaration_failure(range-float2-overflow-min testInvalidRangeDeclaration "within float range")
add_console_declaration_failure(range-float4-underflow-max testInvalidRangeDeclaration "must not underflow")
add_console_declaration_failure(range-uint-reversed testInvalidRangeDeclaration "minimum must not exceed")

foreach(scenario
    integer-infinite-min
    integer-infinite-max
    integer-nan-min
    integer-nan-max
    float-infinite-min
    float-infinite-max
    float-nan-min
    float-nan-max
    integer-only-min-negative-infinity
    integer-only-max-negative-infinity
    integer-only-min-infinity
    integer-only-max-infinity
    integer-only-min-nan
    integer-only-max-nan
    float-only-min-negative-infinity
    float-only-max-negative-infinity
    float-only-min-infinity
    float-only-max-infinity
    float-only-min-nan
    float-only-max-nan
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "bounds must be finite")
endforeach()

foreach(scenario
    integer-invalid-value
    float-invalid-value
    integer-overflow-value
    float-overflow-value
    integer-one-bound-overflow-value
    float-one-bound-overflow-value
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "Invalid default")
endforeach()

foreach(scenario
    integer-reversed
    float-reversed
    float-reversed-rounded
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "minimum must not exceed")
endforeach()

foreach(scenario
    string-bounds
    boolean-bounds
    string-only-min
    string-only-max
    boolean-only-min
    boolean-only-max
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "ranges require")
endforeach()

foreach(scenario
    integer-fractional-min
    integer-fractional-max
    integer-overflow-min
    integer-overflow-max
    integer-only-min-negative-fraction
    integer-only-max-negative-fraction
    integer-only-min-fraction
    integer-only-max-fraction
    integer-only-min-underflow
    integer-only-max-underflow
    integer-only-min-overflow
    integer-only-max-overflow
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "representable integers")
endforeach()

foreach(scenario
    float-underflow-min
    float-underflow-max
    float-only-min-negative-underflow
    float-only-max-negative-underflow
    float-only-min-underflow
    float-only-max-underflow
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "underflow to zero")
endforeach()

foreach(scenario
    float-overflow-min
    float-overflow-max
    float-only-min-negative-overflow
    float-only-max-negative-overflow
    float-only-min-overflow
    float-only-max-overflow
)
    add_console_declaration_failure("range-${scenario}" testInvalidRangeDeclaration "within float range")
endforeach()

add_test(NAME test_console_command_results_legacy COMMAND test_console_command_results legacy)
set_tests_properties(test_console_command_results test_console_command_results_legacy PROPERTIES TIMEOUT 30)

add_test(NAME test_console_manager_registry_reset COMMAND test_console_manager registry-reset)
set_tests_properties(test_console_manager test_console_manager_registry_reset PROPERTIES TIMEOUT 30)

# Execution mode selection is process-scoped and cannot be reset between lifecycle scenarios.
foreach(execution_mode mode-0 mode-1 mode-2 invalid no-op execute-lock arguments-lock submit-lock process-lock
    explicit-lock worker-lock callback-lock exception)
    add_test(NAME "test_console_execution_mode_configuration_${execution_mode}"
        COMMAND test_console_execution_mode_configuration "${execution_mode}")
    set_tests_properties("test_console_execution_mode_configuration_${execution_mode}" PROPERTIES TIMEOUT 30)
endforeach()
set_tests_properties(test_console_execution_mode_configuration PROPERTIES TIMEOUT 30)

foreach(execution_mode queued compatibility direct-lock)
    add_test(NAME "test_console_execution_modes_${execution_mode}"
        COMMAND test_console_execution_modes "${execution_mode}")
    set_tests_properties("test_console_execution_modes_${execution_mode}" PROPERTIES TIMEOUT 30)
endforeach()
set_tests_properties(test_console_execution_modes PROPERTIES TIMEOUT 30)

foreach(display_mode legacy-display queued-display compatibility-display deferred-display deferred-display-compatibility)
    add_test(NAME "test_console_input_${display_mode}" COMMAND test_console_input "${display_mode}")
    set_tests_properties("test_console_input_${display_mode}" PROPERTIES TIMEOUT 30)
endforeach()

# Startup assignment is process-scoped, so every lifecycle scenario needs a fresh manager.
foreach(startup_mode no-op mixed-warnings unknown plain double-sign mixed-sign bare-sign missing-value invalid-value overflow
    command read-only legacy-read-only exception unknown-exception reentrancy empty self-removal)
    add_test(NAME "test_console_startup_${startup_mode}" COMMAND test_console_startup "${startup_mode}")
endforeach()

foreach(startup_execute_mode no-op scope missing-file missing-filename empty-filename malformed command-error
    exception unknown-exception recursion depth command-budget length protected)
    add_test(NAME "test_console_startup_execute_${startup_execute_mode}"
        COMMAND test_console_startup_execute "${startup_execute_mode}")
endforeach()

target_sources(test_console_command PRIVATE src/engine/ConsoleCommandFixture.cpp)

add_library(donut_console_registration_fixture STATIC src/engine/ConsoleRegistrationFixture.cpp)
target_link_libraries(donut_console_registration_fixture PRIVATE donut_engine)
# This fixture verifies unchanged legacy static registration across translation units.
target_compile_options(donut_console_registration_fixture PRIVATE
    "$<$<CXX_COMPILER_ID:MSVC>:/wd4996>"
    "$<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wno-deprecated-declarations>")
target_link_libraries(test_console_manager donut_console_registration_fixture)
set_property(TARGET donut_console_registration_fixture PROPERTY FOLDER "Donut/donut_tests/donut_engine_tests")

# Functions are globally visible, but the Vulkan register-offset defaults are
# directory-scoped. Initialize them here as well as in the production shaders target.
include(${CMAKE_CURRENT_LIST_DIR}/../compileshaders.cmake)

donut_compile_shaders_all_platforms(
    TARGET donut_test_texcoord_shaders
    CONFIG ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/Texcoords.cfg
    FOLDER Donut/donut_tests
    OUTPUT_BASE ${CMAKE_CURRENT_BINARY_DIR}/shaders
    OUTPUT_FORMAT BINARY
    SHADERMAKE_OPTIONS_DXIL "--hlsl2021"
    SHADERMAKE_OPTIONS_SPIRV "--hlsl2021"
    SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/texcoords_cs.hlsl
        ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/shaders/texcoord_raster.hlsl)
add_dependencies(test_texcoords donut_test_texcoord_shaders)
target_compile_definitions(test_texcoords PRIVATE DONUT_TEST_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders")
add_dependencies(test_texcoord_raster donut_test_texcoord_shaders)
target_link_libraries(test_texcoord_raster donut_render)
set_tests_properties(test_texcoord_raster PROPERTIES SKIP_RETURN_CODE 77)

# Native headless coverage, using WARP so no physical GPU or desktop is required.
if (WIN32 AND DONUT_WITH_DX12)
    add_executable(test_memory_stats src/memory_stats.cpp)
    target_link_libraries(test_memory_stats PRIVATE donut_engine d3d12 dxgi dxguid)
    if (NOT NVRHI_BUILD_SHARED)
        target_link_libraries(test_memory_stats PRIVATE nvrhi_d3d12)
    endif()
    target_compile_definitions(test_memory_stats PRIVATE TEST_VALIDATION=$<BOOL:${NVRHI_WITH_VALIDATION}>)
    add_dependencies(donut_all_tests test_memory_stats)
    set_property(TARGET test_memory_stats PROPERTY FOLDER "Donut/donut_tests/donut_engine_tests")

    set(memory_stats_shader_dir "${donut_BINARY_DIR}/shaders/compiled_shaders")
    if (DONUT_SHADERS_OUTPUT_DIR AND NOT DONUT_WITH_STATIC_SHADERS)
        set(memory_stats_shader_dir "${DONUT_SHADERS_OUTPUT_DIR}")
    endif()
    add_test(NAME test_memory_stats_d3d12 COMMAND test_memory_stats d3d12 "${memory_stats_shader_dir}/dxil")
    set_tests_properties(test_memory_stats_d3d12 PROPERTIES TIMEOUT 60)

    add_executable(test_scene_instance_buffer src/scene_instance_buffer.cpp)
    target_link_libraries(test_scene_instance_buffer PRIVATE donut_engine d3d12 dxgi dxguid)
    if (NOT NVRHI_BUILD_SHARED)
        target_link_libraries(test_scene_instance_buffer PRIVATE nvrhi_d3d12)
    endif()
    add_dependencies(donut_all_tests test_scene_instance_buffer)
    set_property(TARGET test_scene_instance_buffer PROPERTY FOLDER "Donut/donut_tests/donut_engine_tests")
    add_test(NAME test_scene_instance_buffer_d3d12 COMMAND test_scene_instance_buffer d3d12 "${memory_stats_shader_dir}/dxil")
    set_tests_properties(test_scene_instance_buffer_d3d12 PROPERTIES TIMEOUT 60)
endif()

