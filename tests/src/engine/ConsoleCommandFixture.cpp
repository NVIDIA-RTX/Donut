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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#include <donut/engine/ConsoleCommand.h>

#include <cstdio>
#include <cstdlib>

namespace
{
int g_executionCount = 0;

class ShutdownProbe
{
public:
    ~ShutdownProbe()
    {
        for (const char* name : { "testAutomaticFixtureArguments", "testAutomaticFixtureFailure",
            "testAutomaticFixtureNamed", "testAutomaticFixtureAnonymous" })
        {
            if (donut::engine::console::ConsoleManager::Get().FindCommand(name))
            {
                std::fprintf(stderr, "Automatic console command still registered at shutdown: %s\n", name);
                std::abort();
            }
        }
    }
} g_shutdownProbe;
}

DONUT_CONSOLE_COMMAND(testAutomaticFixtureArguments, "Return parsed arguments from another translation unit.")
{
    ++g_executionCount;
    if (commandArguments.size() != 4)
    {
        return { false, "Usage: testAutomaticFixtureArguments first second third" };
    }
    return { true, commandArguments[0] + "|" + commandArguments[1] + "|" + commandArguments[2] + "|" + commandArguments[3] };
}

DONUT_CONSOLE_COMMAND(testAutomaticFixtureFailure, "Return a command failure from another translation unit.")
{
    ++g_executionCount;
    if (commandArguments.size() != 2)
    {
        return { false, "Usage: testAutomaticFixtureFailure reason" };
    }
    return { false, "rejected: " + commandArguments[1] };
}

namespace consolecommandfixture
{
DONUT_CONSOLE_COMMAND(testAutomaticFixtureNamed, "A command declared in a named namespace.")
{
    ++g_executionCount;
    return { commandArguments.size() == 1, commandArguments[0] + ":named" };
}
}

namespace
{
DONUT_CONSOLE_COMMAND(testAutomaticFixtureAnonymous, "A command declared in an anonymous namespace.")
{
    ++g_executionCount;
    return { commandArguments.size() == 1, commandArguments[0] + ":anonymous" };
}
}

int GetAutomaticConsoleCommandFixtureExecutionCount()
{
    return g_executionCount;
}
