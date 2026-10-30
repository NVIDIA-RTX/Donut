/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#include <donut/tests/ConsoleTestUtils.h>
#include <donut/tests/utils.h>
#include <donut/engine/ConsoleManager.h>

#include <string>

namespace donut::tests
{
engine::console::Command::Result ExecuteQueued(std::string_view text)
{
    auto& manager = engine::console::ConsoleManager::Get();
    CHECK(manager.GetQueuedCommandCount() == 0);
    std::string diagnostic;
    if (!manager.Submit(std::string(text), &diagnostic))
    {
        return { false, diagnostic };
    }
    const size_t submittedCount = manager.GetQueuedCommandCount();
    const auto results = manager.ProcessQueuedCommands(submittedCount);
    CHECK(results.size() == submittedCount);
    engine::console::Command::Result combined{ true, {} };
    for (const auto& result : results)
    {
        combined.status = combined.status && result.status;
        if (!result.output.empty())
        {
            if (!combined.output.empty() && combined.output.back() != '\n')
            {
                combined.output += '\n';
            }
            combined.output += result.output;
        }
    }
    return combined;
}
}
