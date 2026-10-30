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
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/tests/utils.h>
#include <donut/tests/ConsoleTestUtils.h>

#include <cstdio>

int GetAutomaticConsoleCommandFixtureExecutionCount();

namespace
{
int g_executionCount = 0;
}

DONUT_CONSOLE_COMMAND(testAutomaticMainCommand, "A command declared beside the test entry point.")
{
    ++g_executionCount;
    return { commandArguments.size() == 1, commandArguments[0] + ":first" };
}

DONUT_CONSOLE_COMMAND(testAutomaticMainSecondCommand, "A second command declared beside the test entry point.")
{
    ++g_executionCount;
    return { true, "second command output" };
}

namespace
{
namespace console = donut::engine::console;

void TestAutomaticRegistration()
{
    auto& manager = console::ConsoleManager::Get();
    // No fixture function is referenced until its commands have been found in the registry.
    for (const char* name : { "testAutomaticFixtureArguments", "testAutomaticFixtureFailure",
        "testAutomaticFixtureNamed", "testAutomaticFixtureAnonymous", "testAutomaticMainCommand",
        "testAutomaticMainSecondCommand" })
    {
        const auto* command = manager.FindCommand(name);
        CHECK(command != nullptr);
        CHECK(command->GetName() == name);
        CHECK(!command->GetDescription().empty());
    }
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == 0);
    CHECK(g_executionCount == 0);
    CHECK(manager.FindCommand("consolecommandfixture::testAutomaticFixtureNamed") == nullptr);
}

void TestExecution()
{
    const auto arguments = donut::tests::ExecuteQueued(R"(testAutomaticFixtureArguments "two words" "" "quoted\"word")");
    CHECK(arguments.status);
    CHECK(arguments.output == "testAutomaticFixtureArguments|two words||quoted\"word");
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == 1);

    const auto failure = donut::tests::ExecuteQueued("testAutomaticFixtureFailure denied");
    CHECK(!failure.status && failure.output == "rejected: denied");
    const auto usage = donut::tests::ExecuteQueued("testAutomaticFixtureArguments missing");
    CHECK(!usage.status && usage.output == "Usage: testAutomaticFixtureArguments first second third");
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == 3);

    const auto named = donut::tests::ExecuteQueued("testAutomaticFixtureNamed");
    CHECK(named.status && named.output == "testAutomaticFixtureNamed:named");
    const auto anonymous = donut::tests::ExecuteQueued("testAutomaticFixtureAnonymous");
    CHECK(anonymous.status && anonymous.output == "testAutomaticFixtureAnonymous:anonymous");
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == 5);

    const auto first = donut::tests::ExecuteQueued("testAutomaticMainCommand");
    CHECK(first.status && first.output == "testAutomaticMainCommand:first");
    const auto second = donut::tests::ExecuteQueued("testAutomaticMainSecondCommand");
    CHECK(second.status && second.output == "second command output");
    CHECK(g_executionCount == 2);
}

void TestQueuedExecution()
{
    auto& manager = console::ConsoleManager::Get();
    const int beforeSubmission = GetAutomaticConsoleCommandFixtureExecutionCount();
    CHECK(manager.Submit("testAutomaticFixtureArguments one two three; testAutomaticFixtureNamed"));
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == beforeSubmission);
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 2);
    CHECK(results[0].status && results[0].output == "testAutomaticFixtureArguments|one|two|three");
    CHECK(results[1].status && results[1].output == "testAutomaticFixtureNamed:named");
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == beforeSubmission + 2);
    CHECK(manager.GetQueuedCommandCount() == 0);
}

void TestDiscovery()
{
    console::Interpreter interpreter;
    const int beforeDiscovery = GetAutomaticConsoleCommandFixtureExecutionCount();
    const auto help = donut::tests::ExecuteQueued("help testAutomaticFixtureArguments");
    CHECK(help.status && help.output == "Return parsed arguments from another translation unit.");
    const auto listing = donut::tests::ExecuteQueued("listConsoleCommands testAutomaticFixture");
    CHECK(listing.status);
    CHECK(listing.output.find("testAutomaticFixtureArguments - " + help.output) != std::string::npos);
    CHECK(listing.output.find("testAutomaticFixtureNamed - A command declared in a named namespace.") != std::string::npos);
    CHECK(listing.output.find("testAutomaticFixtureAnonymous - A command declared in an anonymous namespace.") != std::string::npos);

    const std::string prefix = "TeStAuToMaTiCfIxTuReArG";
    const auto completion = interpreter.Complete(prefix, prefix.size());
    CHECK(completion.candidates.size() == 1);
    CHECK(completion.replacementBegin == 0 && completion.replacementEnd == prefix.size());
    const auto& candidate = completion.candidates.front();
    CHECK(candidate.text == "testAutomaticFixtureArguments");
    CHECK(candidate.replacement == "testAutomaticFixtureArguments");
    CHECK(candidate.description == help.output && !candidate.variableCandidate);
    const auto wrongCase = donut::tests::ExecuteQueued("TESTAUTOMATICFIXTURENAMED");
    CHECK(!wrongCase.status);
    CHECK(GetAutomaticConsoleCommandFixtureExecutionCount() == beforeDiscovery);
    CHECK(g_executionCount == 2);
}
}

int main()
{
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        CHECK(donut::engine::console::ConsoleManager::Get().SetExecutionModeDefault(
            donut::engine::console::ConsoleExecutionMode::Queued));
        TestAutomaticRegistration();
        TestExecution();
        TestQueuedExecution();
        TestDiscovery();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
