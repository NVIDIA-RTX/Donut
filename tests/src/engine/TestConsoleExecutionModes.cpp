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

#include <donut/engine/ConsoleInterpreter.h>
#include <donut/core/log.h>
#include <donut/tests/ConsoleTestUtils.h>
#include <donut/tests/utils.h>

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

using namespace donut::engine::console;

namespace
{
void CheckResult(const Command::Result& result, bool enabled)
{
    CHECK(result.status == enabled);
    if (!enabled)
    {
        CHECK(!result.output.empty());
    }
}

void TestModePolicy(ConsoleExecutionMode mode)
{
    auto& manager = ConsoleManager::Get();
    const bool legacyEnabled = mode != ConsoleExecutionMode::Queued;
    const bool queuedEnabled = mode != ConsoleExecutionMode::Legacy;
    ConsoleVariable initialization("testModeInitialization", "0",
        ConsoleVariableFlags::Integer | ConsoleVariableFlags::InitializationOnly);
    size_t startupCallbacks = 0;
    initialization.SetOnChangeCallback([&](Variable&)
    {
        ++startupCallbacks;
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(!manager.IsExecutionModeLocked());
        CHECK(manager.GetExecutionMode() == mode);
    });
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", std::to_string(static_cast<int>(mode)),
        "+testModeInitialization", "7" }, &diagnostic));
    CHECK(diagnostic.empty());
    CHECK(startupCallbacks == 1 && initialization.GetInteger() == 7);
    CHECK(initialization.WasSetFromCommandLine());
    CHECK(manager.IsExecutionModeLocked());
    CHECK(!manager.SetExecutionModeDefault(mode));

    ConsoleVariable value("testModeValue", "0", ConsoleVariableFlags::Integer);
    std::vector<int> values;
    value.SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(&changed == &value);
        values.push_back(changed.GetInt());
    });
    std::vector<std::string> commands;
    ScopedCommandRegistration record("testModeRecord", "Record the selected execution route.",
        [&](const Command::Args& arguments)
        {
            CHECK(arguments.size() == 2);
            commands.push_back(arguments[1]);
            return Command::Result{ true, arguments[1] };
        });
    auto* directCommand = manager.FindCommand("testModeRecord");
    CHECK(directCommand != nullptr);
    Interpreter interpreter;
    const auto immediate = interpreter.Execute("testModeValue 2");
    CheckResult({ immediate.status, immediate.output }, legacyEnabled);
    CHECK(value.GetInteger() == (legacyEnabled ? 2 : 0));
    CHECK(values.size() == (legacyEnabled ? 1 : 0));
    CheckResult(directCommand->Execute({ "testModeRecord", "direct" }), legacyEnabled);
    CheckResult(manager.ExecuteArguments({ "testModeRecord", "arguments" }), legacyEnabled);
    CHECK(commands == (legacyEnabled ? std::vector<std::string>{ "direct", "arguments" }
        : std::vector<std::string>{}));
    std::vector<Command::Args> directArguments;
    ScopedCommandRegistration raw("testModeRaw", "Preserve direct callback arguments.",
        [&](const Command::Args& arguments)
        {
            directArguments.push_back(arguments);
            return Command::Result{ true, "raw" };
        });
    auto* rawCommand = manager.FindCommand("testModeRaw");
    CHECK(rawCommand != nullptr);
    CheckResult(rawCommand->Execute({}), legacyEnabled);
    CheckResult(rawCommand->Execute({ "testModeRecord", "mismatched" }), legacyEnabled);
    CHECK(directArguments.size() == (legacyEnabled ? 2 : 0));
    if (legacyEnabled)
    {
        CHECK(directArguments.front().empty());
        CHECK(directArguments.back() == Command::Args({ "testModeRecord", "mismatched" }));
    }
    CHECK(commands == (legacyEnabled ? std::vector<std::string>{ "direct", "arguments" }
        : std::vector<std::string>{}));

    const auto valueBeforeSubmission = value.GetInteger();
    const auto commandsBeforeSubmission = commands;
    const auto valuesBeforeSubmission = values;
    CHECK(manager.Submit("testModeValue 3; testModeRecord queued", &diagnostic) == queuedEnabled);
    CHECK(value.GetInteger() == valueBeforeSubmission);
    CHECK(commands == commandsBeforeSubmission && values == valuesBeforeSubmission);
    CHECK(manager.GetQueuedCommandCount() == (queuedEnabled ? 2 : 0));
    if (!queuedEnabled)
    {
        CHECK(!diagnostic.empty());
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 1);
        CheckResult(results.front(), false);
        CHECK(manager.GetQueuedCommandCount() == 0);
        CHECK(commands == commandsBeforeSubmission && values == valuesBeforeSubmission);
        CHECK(value.GetInteger() == valueBeforeSubmission);
        return;
    }
    CHECK(diagnostic.empty());
    if (mode == ConsoleExecutionMode::Compatibility)
    {
        CHECK(interpreter.Execute("testModeValue 8").status);
        CHECK(interpreter.Execute("testModeRecord interleaved").status);
        CHECK(value.GetInteger() == 8);
        CHECK(manager.GetQueuedCommandCount() == 2);
    }
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 2 && results[0].status && results[1].status);
    CHECK(results[1].output == "queued");
    CHECK(value.GetInteger() == 3 && value.GetState().setby == VariableState::DonutConsole);
    CHECK(!value.WasSetFromCommandLine());
    CHECK(manager.FindVariable("testModeValue") == &value);
    CHECK(manager.GetQueuedCommandCount() == 0);
    if (mode == ConsoleExecutionMode::Compatibility)
    {
        CHECK(values == std::vector<int>({ 2, 8, 3 }));
        CHECK(commands == std::vector<std::string>({ "direct", "arguments", "interleaved", "queued" }));
        const auto query = interpreter.Execute("testModeValue");
        CHECK(query.status && query.output == "3");
    }
    else
    {
        CHECK(values == std::vector<int>({ 3 }));
        CHECK(commands == std::vector<std::string>({ "queued" }));
    }

    ScopedCommandRegistration schedule("testModeSchedule", "Submit work for the next processing call.",
        [&](const Command::Args&)
        {
            const auto previousDirectCalls = directArguments.size();
            CheckResult(rawCommand->Execute({ "nestedRaw" }), legacyEnabled);
            CHECK(directArguments.size() == previousDirectCalls + (legacyEnabled ? 1 : 0));
            CHECK(manager.Submit("testModeRecord later"));
            return Command::Result{ true, "scheduled" };
        });
    const auto snapshot = donut::tests::ExecuteQueued("testModeSchedule; testModeRecord snapshot");
    CHECK(snapshot.status && snapshot.output == "scheduled\nsnapshot");
    CHECK(commands.back() == "snapshot");
    CHECK(manager.GetQueuedCommandCount() == 1);
    const auto deferred = manager.ProcessQueuedCommands();
    CHECK(deferred.size() == 1 && deferred.front().status && deferred.front().output == "later");
    CHECK(commands.back() == "later" && manager.GetQueuedCommandCount() == 0);
}

void TestDirectCommandLocksMode()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Queued));
    size_t callbacks = 0;
    ScopedCommandRegistration command("testDirectModeLock", "A direct call also fixes execution policy.",
        [&](const Command::Args&)
        {
            ++callbacks;
            return Command::Result{ true, {} };
        });
    CHECK(!manager.IsExecutionModeLocked());
    auto* directCommand = manager.FindCommand("testDirectModeLock");
    CHECK(directCommand != nullptr);
    CheckResult(directCommand->Execute({ "testDirectModeLock" }), false);
    CHECK(callbacks == 0);
    CHECK(manager.IsExecutionModeLocked());
    CHECK(!manager.SetExecutionModeDefault(ConsoleExecutionMode::Compatibility));
    CHECK(donut::tests::ExecuteQueued("testDirectModeLock").status);
    CHECK(callbacks == 1);
}
}

int main(int argumentCount, char** arguments)
{
    std::vector<std::string> logs;
    donut::log::SetCallback([&](donut::log::Severity, const char* message)
    {
        logs.push_back(message);
    });
    int exitCode = 0;
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        const std::string scenario = argumentCount > 1 ? arguments[1] : "legacy";
        if (scenario == "direct-lock")
        {
            TestDirectCommandLocksMode();
        }
        else if (scenario == "legacy" || scenario == "queued" || scenario == "compatibility")
        {
            TestModePolicy(scenario == "legacy" ? ConsoleExecutionMode::Legacy
                : scenario == "queued" ? ConsoleExecutionMode::Queued : ConsoleExecutionMode::Compatibility);
        }
        else
        {
            throw std::runtime_error("Unrecognized console execution-mode scenario.");
        }
        CHECK(logs.empty());
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
