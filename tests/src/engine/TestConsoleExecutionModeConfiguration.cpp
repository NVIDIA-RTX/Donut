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
#include <donut/tests/utils.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
Variable& GetModeVariable()
{
    auto* variable = ConsoleManager::Get().FindVariable("consoleExecutionMode");
    CHECK(variable != nullptr);
    return *variable;
}

void CheckValueViews(ConsoleExecutionMode mode)
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    const int value = static_cast<int>(mode);
    CHECK(manager.GetExecutionMode() == mode);
    CHECK(variable.GetInt() == value);
    CHECK(variable.GetFloat() == static_cast<float>(value));
    CHECK(variable.GetBool() == (value != 0));
    CHECK(variable.GetString() == std::to_string(value));
    CHECK(variable.GetValueAsString() == std::to_string(value));
    CHECK(variable.GetDefaultValueAsString() == "0");
}

void CheckRejectedWrites()
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    const auto mode = manager.GetExecutionMode();
    const auto origin = variable.GetState().setby;
    const bool commandLineAssigned = variable.WasSetFromCommandLine();
    const int replacement = (static_cast<int>(mode) + 1) % 3;
    cvarInt alias("consoleExecutionMode", "Existing mode handle.", static_cast<int>(ConsoleExecutionMode::Legacy));
    CHECK(&alias == &variable);
    const auto revision = manager.GetRegistryRevision();
    for (auto source : { VariableState::DonutCode, VariableState::DonutIni,
        VariableState::DonutConsole, VariableState::DonutCommandLine })
    {
        variable.SetInt(replacement, source);
        variable.SetString(std::to_string(replacement), source);
        CHECK(!variable.SetValueFromString(std::to_string(replacement), source));
        CHECK(!variable.SetValueFromString(std::string_view("0"), source));
        CHECK(!variable.ResetToDefault(source));
        CheckValueViews(mode);
    }
    alias = replacement;
    manager.ResetToDefaults();
    CheckValueViews(mode);
    CHECK(alias.GetValue() == static_cast<int>(mode));
    CHECK(variable.GetState().setby == origin);
    CHECK(variable.WasSetFromCommandLine() == commandLineAssigned);
    CHECK(manager.GetRegistryRevision() == revision);
}

void CheckLockedMode()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.IsExecutionModeLocked());
    std::string diagnostic;
    for (auto mode : { ConsoleExecutionMode::Legacy, ConsoleExecutionMode::Queued,
        ConsoleExecutionMode::Compatibility })
    {
        CHECK(!manager.SetExecutionModeDefault(mode, &diagnostic));
        CHECK(!diagnostic.empty());
    }
    CheckRejectedWrites();
}

void CheckRegistryResetPreservesMode()
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    const auto mode = manager.GetExecutionMode();
    const auto origin = variable.GetState().setby;
    const bool commandLineAssigned = variable.WasSetFromCommandLine();
    manager.ResetRegistry();
    CHECK(&GetModeVariable() == &variable);
    CHECK(variable.IsRegistered());
    CHECK(variable.GetState().setby == origin);
    CHECK(variable.WasSetFromCommandLine() == commandLineAssigned);
    CheckValueViews(mode);
    CheckLockedMode();
    std::string diagnostic;
    CHECK(!manager.ApplyStartupArguments({}, &diagnostic));
    CHECK(!diagnostic.empty());
}

void TestDefaultAndReflection()
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    Interpreter interpreter;
    CheckValueViews(ConsoleExecutionMode::Legacy);
    CHECK(variable.GetDeclaredType() == VariableType::TYPE_INT);
    CHECK(variable.GetState().initializationOnly);
    CHECK(variable.GetState().setby == VariableState::DonutCode);
    CHECK(!variable.WasSetFromCommandLine());
    CHECK(HasConsoleVariableFlags(variable.GetFlags(),
        ConsoleVariableFlags::Integer | ConsoleVariableFlags::InitializationOnly));
    const auto variables = manager.GetVariables(ConsoleVariableFlags::Integer,
        ConsoleVariableFlags::InitializationOnly);
    CHECK(std::find(variables.begin(), variables.end(), &variable) != variables.end());
    const std::string prefix = "consoleExecutionM";
    const auto completion = interpreter.Complete(prefix, prefix.size());
    CHECK(completion.candidates.size() == 1);
    CHECK(manager.GetQueuedCommandCount() == 0);
    CHECK(!manager.IsExecutionModeLocked());
    CheckRejectedWrites();
    CHECK(!manager.IsExecutionModeLocked());
    std::string diagnostic = "stale diagnostic";
    CHECK(manager.ApplyStartupArguments({}, &diagnostic));
    CHECK(diagnostic.empty());
    CHECK(!manager.IsApplyingStartupArguments());
    CheckValueViews(ConsoleExecutionMode::Legacy);
    CheckLockedMode();
}

void TestStartupSelection(ConsoleExecutionMode mode)
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    const auto hostDefault = static_cast<ConsoleExecutionMode>((static_cast<int>(mode) + 1) % 3);
    std::string diagnostic = "stale diagnostic";
    CHECK(manager.SetExecutionModeDefault(hostDefault, &diagnostic));
    CHECK(diagnostic.empty());
    CheckValueViews(hostDefault);
    CHECK(!manager.IsExecutionModeLocked());
    CHECK(!variable.WasSetFromCommandLine());
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable& changed)
    {
        ++callbacks;
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(!manager.IsExecutionModeLocked());
        CHECK(manager.GetQueuedCommandCount() == 0);
        CHECK(changed.WasSetFromCommandLine());
        CheckValueViews(mode);
    });
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", std::to_string(static_cast<int>(mode)) },
        &diagnostic));
    CHECK(diagnostic.empty());
    CHECK(callbacks == 1);
    CHECK(variable.WasSetFromCommandLine());
    CHECK(variable.GetState().setby == VariableState::DonutCommandLine);
    CheckValueViews(mode);
    CheckLockedMode();
    CHECK(callbacks == 1);
    variable.SetOnChangeCallback({});
    CheckRegistryResetPreservesMode();
}

void TestInvalidSelections()
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Compatibility));
    const auto revision = manager.GetRegistryRevision();
    std::string diagnostic;
    for (int value : { -1, 3 })
    {
        CHECK(!manager.SetExecutionModeDefault(static_cast<ConsoleExecutionMode>(value), &diagnostic));
        CHECK(!diagnostic.empty());
    }
    CHECK(!manager.IsExecutionModeLocked());
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    Command::Args arguments;
    for (const char* value : { "-1", "3", "1.5", "1suffix", "2147483648", "-2147483649",
        "99999999999999999999999999", "+-0", "++1", "" })
    {
        arguments.insert(arguments.end(), { "+consoleExecutionMode", value });
    }
    arguments.push_back("+consoleExecutionMode");
    CHECK(manager.ApplyStartupArguments(arguments, &diagnostic));
    CHECK(!diagnostic.empty());
    CheckValueViews(ConsoleExecutionMode::Compatibility);
    CHECK(!variable.WasSetFromCommandLine());
    CHECK(variable.GetState().setby == VariableState::DonutCode);
    CHECK(manager.GetRegistryRevision() == revision);
    CHECK(callbacks == 0);
    CheckLockedMode();
    variable.SetOnChangeCallback({});
}

void TestNoOpMetadata()
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto revision = manager.GetRegistryRevision();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Legacy));
    CHECK(manager.GetRegistryRevision() == revision);
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", "0", "+consoleExecutionMode", "00",
        "+consoleExecutionMode", " +0 " }, &diagnostic));
    CHECK(diagnostic.empty());
    CheckValueViews(ConsoleExecutionMode::Legacy);
    CHECK(variable.WasSetFromCommandLine());
    CHECK(variable.GetState().setby == VariableState::DonutCode);
    CHECK(manager.GetRegistryRevision() == revision + 1);
    CHECK(callbacks == 0);
    CheckLockedMode();
    variable.SetOnChangeCallback({});
}

void TestRuntimeLock(const std::string& scenario)
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(ConsoleExecutionMode::Compatibility));
    CHECK(!manager.IsExecutionModeLocked());
    if (scenario == "execute-lock")
    {
        CHECK(!Interpreter().Execute("echo \"unterminated").status);
    }
    else if (scenario == "arguments-lock")
    {
        CHECK(!manager.ExecuteArguments({ "missingModeTestCommand" }).status);
    }
    else if (scenario == "submit-lock")
    {
        CHECK(!manager.Submit("echo \"unterminated"));
    }
    else if (scenario == "process-lock")
    {
        CHECK(manager.ProcessQueuedCommands().empty());
    }
    else if (scenario == "explicit-lock")
    {
        manager.LockExecutionMode();
        manager.LockExecutionMode();
    }
    else if (scenario == "worker-lock")
    {
        bool submitted = false;
        bool modeObserved = false;
        bool lockObserved = false;
        std::thread worker([&]()
        {
            auto& workerManager = ConsoleManager::Get();
            modeObserved = workerManager.GetExecutionMode() == ConsoleExecutionMode::Compatibility;
            submitted = workerManager.Submit("echo workerModeSelection");
            lockObserved = workerManager.IsExecutionModeLocked();
        });
        worker.join();
        CHECK(submitted && modeObserved && lockObserved);
        CHECK(manager.GetQueuedCommandCount() == 1);
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 1);
        CHECK(results.front().status);
        CHECK(results.front().output.find("workerModeSelection") != std::string::npos);
    }
    else
    {
        throw std::runtime_error("Unrecognized runtime mode-lock scenario.");
    }
    CheckLockedMode();
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", "0" }, &diagnostic));
    CHECK(!diagnostic.empty());
    CheckValueViews(ConsoleExecutionMode::Compatibility);
    CHECK(!GetModeVariable().WasSetFromCommandLine());
    CheckRegistryResetPreservesMode();
}

void TestStartupCallback(const std::string& scenario)
{
    auto& manager = ConsoleManager::Get();
    auto& variable = GetModeVariable();
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable& changed)
    {
        ++callbacks;
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(changed.WasSetFromCommandLine());
        CheckValueViews(ConsoleExecutionMode::Queued);
        if (scenario == "exception")
        {
            throw std::runtime_error("mode callback failure");
        }
        CHECK(!manager.Submit("echo \"unterminated"));
        CHECK(manager.IsExecutionModeLocked());
    });
    Command::Args arguments{ "+consoleExecutionMode", "1" };
    if (scenario == "callback-lock")
    {
        arguments.insert(arguments.end(), { "+consoleExecutionMode", "2" });
    }
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments(arguments, &diagnostic));
    CHECK(!diagnostic.empty());
    if (scenario == "exception")
    {
        CHECK(diagnostic.find("mode callback failure") != std::string::npos);
    }
    CHECK(callbacks == 1);
    CHECK(!manager.IsApplyingStartupArguments());
    CHECK(variable.WasSetFromCommandLine());
    CHECK(variable.GetState().setby == VariableState::DonutCommandLine);
    CheckValueViews(ConsoleExecutionMode::Queued);
    CheckLockedMode();
    variable.SetOnChangeCallback({});
    CheckRegistryResetPreservesMode();
}
}

int main(int argumentCount, char** arguments)
{
    donut::log::SetCallback([](donut::log::Severity, const char*)
    {
    });
    int exitCode = 0;
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        const std::string scenario = argumentCount > 1 ? arguments[1] : "default";
        if (scenario == "default")
        {
            TestDefaultAndReflection();
        }
        else if (scenario == "mode-0" || scenario == "mode-1" || scenario == "mode-2")
        {
            TestStartupSelection(static_cast<ConsoleExecutionMode>(scenario.back() - '0'));
        }
        else if (scenario == "invalid")
        {
            TestInvalidSelections();
        }
        else if (scenario == "no-op")
        {
            TestNoOpMetadata();
        }
        else if (scenario == "callback-lock" || scenario == "exception")
        {
            TestStartupCallback(scenario);
        }
        else
        {
            TestRuntimeLock(scenario);
        }
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
