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

foreach(required_variable TEST_EXECUTABLE TEST_SCENARIO EXPECTED_NAME EXPECTED_REASON)
    if(NOT DEFINED ${required_variable})
        message(FATAL_ERROR "Missing ${required_variable}")
    endif()
endforeach()

set(ENV{DONUT_CONSOLE_DECLARATION_CASE} "${TEST_SCENARIO}")
execute_process(COMMAND "${TEST_EXECUTABLE}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 10)

if(result STREQUAL "0" OR result MATCHES "[Tt]imeout|[Tt]imed out")
    message(FATAL_ERROR "Expected prompt declaration failure, got '${result}'.\n${output}\n${error}")
endif()
string(FIND "${output}" "declaration fixture reached main" main_marker)
string(FIND "${error}" "FATAL ERROR: console declaration '${EXPECTED_NAME}': " prefix)
string(FIND "${error}" "${EXPECTED_REASON}" reason)
if(NOT main_marker EQUAL -1 OR prefix EQUAL -1 OR reason EQUAL -1)
    message(FATAL_ERROR "Missing pre-main declaration diagnostic. Result: '${result}'.\n${output}\n${error}")
endif()