/*
* Copyright (c) 2014-2026, NVIDIA CORPORATION. All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included in
* all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#pragma once

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace donut::engine::console::detail
{
// Declaration failures must not depend on application callbacks or logging initialization.
[[noreturn]] inline void FailDeclaration(std::string_view name, std::string_view diagnostic) noexcept
{
    if (name.empty())
    {
        name = "<unnamed>";
    }
    std::fputs("FATAL ERROR: console declaration '", stderr);
    std::fwrite(name.data(), 1, name.size(), stderr);
    std::fputs("': ", stderr);
    std::fwrite(diagnostic.data(), 1, diagnostic.size(), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
    std::abort();
}
}