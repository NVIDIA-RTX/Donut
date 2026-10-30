#
# Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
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


file(GLOB donut_core_tests src/core/test_*.cpp)
list(APPEND donut_core_tests
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/TestLogObservers.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/TestDeferredCallbacks.cpp"
)

foreach(test_src ${donut_core_tests})

    get_filename_component(test_name "${test_src}" NAME_WE)
    if (test_name STREQUAL "TestLogObservers")
        set(test_name test_log_observers)
    elseif (test_name STREQUAL "TestDeferredCallbacks")
        set(test_name test_deferred_callbacks)
    endif()
    #message(STATUS "Added test ${test_name}")

    add_executable("${test_name}" "${test_src}")
    target_link_libraries("${test_name}" donut_core donut_tests_utils)
    # This target verifies the deprecated synchronous observer contract.
    if (test_name STREQUAL "test_log_observers")
        target_compile_options("${test_name}" PRIVATE
            "$<$<CXX_COMPILER_ID:MSVC>:/wd4996>"
            "$<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wno-deprecated-declarations>")
    endif()

    add_dependencies(donut_all_tests "${test_name}")

    add_test(NAME "${test_name}" COMMAND "${test_name}")
    if (test_name STREQUAL "test_deferred_callbacks")
        set_tests_properties("${test_name}" PROPERTIES TIMEOUT 60)
    endif()

    set_property(TARGET "${test_name}" PROPERTY FOLDER "Donut/donut_tests/donut_core_tests")

endforeach()

