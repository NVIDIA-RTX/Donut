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
#include <donut/tests/ConsoleTestUtils.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

using namespace donut::engine;
using namespace donut::engine::console;

ConsoleVariable g_globallyDefinedStartupVariable("testGlobalStartupVariable", "5",
    ConsoleVariableFlags::Integer | ConsoleVariableFlags::InitializationOnly,
    "A globally registered initialization setting.");

namespace
{
constexpr auto g_initializationInteger = ConsoleVariableFlags::Integer | ConsoleVariableFlags::InitializationOnly;

class TemporaryDirectory
{
public:
    TemporaryDirectory()
    {
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (size_t attempt = 0; attempt < 100; ++attempt)
        {
            const auto candidate = std::filesystem::temp_directory_path()
                / ("donut-console-startup-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate))
            {
                m_directory = candidate;
                return;
            }
        }
        throw std::runtime_error("Could not create a unique startup test directory.");
    }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(m_directory, error);
    }

    const std::filesystem::path& GetPath() const
    {
        return m_directory;
    }

private:
    std::filesystem::path m_directory;
};

void CheckStartupClosed(ConsoleVariable& variable)
{
    auto& manager = ConsoleManager::Get();
    CHECK(!manager.IsApplyingStartupArguments());
    const auto value = variable.GetString();
    std::string diagnostic;
    CHECK(!manager.ApplyStartupArguments({ "+" + variable.GetName(), "42" }, &diagnostic));
    CHECK(!diagnostic.empty() && variable.GetString() == value);
    CHECK(!variable.Assign("42", VariableState::DonutCommandLine, &diagnostic));
    CHECK(!diagnostic.empty() && variable.GetString() == value);
    manager.ResetRegistry();
    CHECK(!manager.ApplyStartupArguments({}, &diagnostic));
    CHECK(!diagnostic.empty() && !manager.IsApplyingStartupArguments());
}

void TestSuccessfulStartupAndRuntimeRejection()
{
    auto& manager = ConsoleManager::Get();
    VariableState typedState(VariableType::TYPE_INT, VariableState::DonutCode);
    VariableState flaggedState(false, VariableType::TYPE_INT, VariableState::DonutCode);
    CHECK(!VariableState().initializationOnly && !typedState.initializationOnly && !flaggedState.initializationOnly);
    CHECK(typedState == flaggedState);
    flaggedState.initializationOnly = true;
    CHECK(typedState != flaggedState);
    typedState.initializationOnly = true;
    CHECK(typedState == flaggedState);
    ConsoleVariable integer("testStartupInteger", "4", g_initializationInteger, "Startup allocation count.", 1, 32);
    ConsoleVariable floating("testStartupFloat", "1", ConsoleVariableFlags::Float | ConsoleVariableFlags::InitializationOnly,
        "Startup scale.", 0, 4);
    ConsoleVariable boolean("testStartupBoolean", "false",
        ConsoleVariableFlags::Boolean | ConsoleVariableFlags::InitializationOnly, "Startup feature switch.");
    ConsoleVariable string("testStartupString", "default",
        ConsoleVariableFlags::String | ConsoleVariableFlags::InitializationOnly, "Startup resource path.");
    ConsoleVariable defaultOnly("testStartupDefaultOnly", "7", g_initializationInteger);
    ConsoleVariable mutableInteger("testStartupMutable", "2", ConsoleVariableFlags::Integer);
    ConsoleVariable literalString("testStartupLiteral", "default", ConsoleVariableFlags::String);
    ConsoleVariable emptyString("testStartupEmptyString", "default", ConsoleVariableFlags::String);
    cvarInt legacyInteger("testStartupLegacyInteger", "Legacy startup assignment.", 12);
    cvarInt integerAlias("testStartupInteger", "Existing alias.", 4);
    CHECK(g_globallyDefinedStartupVariable.GetInteger() == 5);
    CHECK(manager.FindVariable("testGlobalStartupVariable") == &g_globallyDefinedStartupVariable);
    CHECK(!g_globallyDefinedStartupVariable.AssignInteger(9));
    CHECK(!integer.AssignInteger(6) && !integer.WasSetFromCommandLine());
    CHECK(!defaultOnly.ResetToDefault());
    CHECK(!integer.AssignInteger(8, VariableState::DonutCommandLine));

    std::vector<int> observedValues;
    integer.SetOnChangeCallback([&](Variable& variable)
    {
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(variable.WasSetFromCommandLine());
        CHECK(variable.GetState().setby == VariableState::DonutCommandLine);
        observedValues.push_back(variable.GetInt());
        CHECK(!defaultOnly.AssignInteger(99));
        CHECK(!defaultOnly.Assign("99", VariableState::DonutConsole));
        CHECK(!defaultOnly.Assign("99", VariableState::DonutIni));
        integerAlias = 99;
        CHECK(integer.GetInteger() == observedValues.back());
    });

    const std::string resourcePath = "C:\\Resources with spaces\\scene;echo \"literal\".bin";
    std::string diagnostic = "old diagnostic";
    CHECK(manager.ApplyStartupArguments({
        "+testStartupInteger", "99", "-testStartupInteger", "-5",
        "-testStartupFloat", "10.5", "+testStartupBoolean", "on",
        "+testStartupString", resourcePath,
        "-testStartupLiteral", "-leading value; echo retained \\ path",
        "+testStartupEmptyString", "", "+testStartupMutable", "3", "-testStartupMutable", "4",
        "+testStartupLegacyInteger", "23", "+testGlobalStartupVariable", "9"
    }, &diagnostic));
    CHECK(diagnostic.empty() && !manager.IsApplyingStartupArguments());
    CHECK(observedValues == std::vector<int>({ 32, 1 }));
    CHECK(integer.GetInteger() == 1 && floating.GetFloat() == 4.0f && boolean.GetBoolean());
    CHECK(string.GetString() == resourcePath && emptyString.GetString().empty());
    CHECK(literalString.GetString() == "-leading value; echo retained \\ path");
    CHECK(mutableInteger.GetInteger() == 4 && legacyInteger.GetValue() == 23);
    CHECK(g_globallyDefinedStartupVariable.GetInteger() == 9);
    CHECK(defaultOnly.GetInteger() == 7 && !defaultOnly.WasSetFromCommandLine());
    CHECK(defaultOnly.GetState().setby == VariableState::DonutCode);
    for (Variable* variable : std::vector<Variable*>{ &integer, &floating, &boolean, &string,
        &mutableInteger, &literalString, &emptyString, &legacyInteger, &g_globallyDefinedStartupVariable })
    {
        CHECK(variable->WasSetFromCommandLine());
        CHECK(variable->GetState().setby == VariableState::DonutCommandLine);
    }

    CHECK(HasConsoleVariableFlags(integer.GetFlags(), g_initializationInteger));
    CHECK(integer.GetState().initializationOnly);
    auto initializationVariables = manager.GetVariables(ConsoleVariableFlags::Integer,
        ConsoleVariableFlags::InitializationOnly, "testStartup");
    CHECK(initializationVariables.size() == 2);
    CHECK(std::find(initializationVariables.begin(), initializationVariables.end(), &integer)
        != initializationVariables.end());
    CHECK(std::find(initializationVariables.begin(), initializationVariables.end(), &defaultOnly)
        != initializationVariables.end());

    Interpreter interpreter;
    for (const char* command : { "testStartupInteger", "help testStartupInteger", "listConsoleVariables testStartupInteger" })
    {
        const auto result = donut::tests::ExecuteQueued(command);
        CHECK(result.status && result.output.find("[initialization-only]") != std::string::npos);
    }
    const std::string completionPrefix = "testStartupInte";
    const auto completion = interpreter.Complete(completionPrefix, completionPrefix.size());
    CHECK(completion.candidates.size() == 1);
    CHECK(completion.candidates.front().description.find("[initialization-only]") != std::string::npos);

    integer.ClearModified();
    floating.ClearModified();
    boolean.ClearModified();
    string.ClearModified();
    const auto revision = manager.GetRegistryRevision();
    for (auto origin : { VariableState::DonutCode, VariableState::DonutConsole, VariableState::DonutIni, VariableState::DonutCommandLine })
    {
        CHECK(!integer.Assign("2", origin, &diagnostic) && !diagnostic.empty());
        CHECK(!integer.Assign("1", origin));
        CHECK(!integer.AssignInteger(2, origin));
        CHECK(!floating.AssignFloat(2.0f, origin));
        CHECK(!boolean.AssignBoolean(false, origin));
        CHECK(!string.Assign("replacement", origin));
        CHECK(!integer.ResetToDefault(origin));
        Variable* integerBase = &integer;
        CHECK(!integerBase->SetValueFromString(std::string_view("3"), origin));
        integerBase->SetInt(3, origin);
    }
    for (const char* command : { "testStartupInteger 3", "set testStartupInteger 3",
        "reset testStartupInteger", "toggle testStartupBoolean" })
    {
        const auto result = donut::tests::ExecuteQueued(command);
        CHECK(!result.status && !result.output.empty());
    }
    integerAlias = 3;
    ParseIniFile("testStartupInteger = 3\ntestStartupFloat = 2\ntestStartupBoolean = false\n", "startup.ini");
    TemporaryDirectory directory;
    const auto filename = directory.GetPath() / "runtime commands.cfg";
    std::ofstream output(filename, std::ios::binary);
    CHECK(output.is_open());
    output << "testStartupInteger 3\nset testStartupFloat 2\ntoggle testStartupBoolean\n";
    output.close();
    CHECK(output.good());
    CHECK(!donut::tests::ExecuteQueued("Execute " + Interpreter::EncodeArgument(filename.string())).status);
    CHECK(manager.Submit("testStartupInteger 3; reset testStartupInteger"));
    const auto queuedResults = manager.ProcessQueuedCommands();
    CHECK(queuedResults.size() == 2 && !queuedResults[0].status && !queuedResults[1].status);
    CHECK(integer.GetInteger() == 1 && floating.GetFloat() == 4.0f && boolean.GetBoolean());
    CHECK(string.GetString() == resourcePath && observedValues.size() == 2);
    CHECK(!integer.IsModified() && !floating.IsModified() && !boolean.IsModified() && !string.IsModified());
    CHECK(manager.GetRegistryRevision() == revision);
    CHECK(integer.GetState().setby == VariableState::DonutCommandLine);

    CHECK(mutableInteger.AssignInteger(8) && mutableInteger.GetInteger() == 8);
    CHECK(mutableInteger.WasSetFromCommandLine() && mutableInteger.GetState().setby == VariableState::DonutCode);
    CHECK(!mutableInteger.AssignInteger(20, VariableState::DonutCommandLine));
    CHECK(!(&legacyInteger)->SetValueFromString(std::string_view("20"), VariableState::DonutCommandLine));
    CHECK(legacyInteger.GetValue() == 23);
    legacyInteger = 24;
    CHECK(legacyInteger.GetValue() == 24 && (&legacyInteger)->WasSetFromCommandLine());
    manager.ResetToDefaults();
    CHECK(mutableInteger.GetInteger() == 2 && legacyInteger.GetValue() == 12);
    CHECK(integer.GetInteger() == 1 && floating.GetFloat() == 4.0f && boolean.GetBoolean());
    CHECK(string.GetString() == resourcePath && observedValues.size() == 2);
    CheckStartupClosed(integer);
}

void TestNoOpStartupMetadata()
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable exact("testStartupExactNoOp", "5", g_initializationInteger);
    ConsoleVariable clamped("testStartupClampedNoOp", "010", g_initializationInteger, "", 0, 10);
    ConsoleVariable floating("testStartupFloatNoOp", "1.25", ConsoleVariableFlags::Float);
    ConsoleVariable boolean("testStartupBooleanNoOp", "true", ConsoleVariableFlags::Boolean);
    ConsoleVariable string("testStartupStringNoOp", "same", ConsoleVariableFlags::String);
    cvarInt legacy("testStartupLegacyNoOp", "", 7);
    size_t callbacks = 0;
    for (Variable* variable : std::vector<Variable*>{ &exact, &clamped, &floating, &boolean, &string, &legacy })
    {
        variable->SetOnChangeCallback([&](Variable&)
        {
            ++callbacks;
        });
    }
    const auto revision = manager.GetRegistryRevision();
    CHECK(manager.ApplyStartupArguments({ "+testStartupExactNoOp", " +005 ", "+testStartupExactNoOp", "5",
        "-testStartupClampedNoOp", "99", "-testStartupClampedNoOp", "10", "+testStartupLegacyNoOp", "7",
        "+testStartupFloatNoOp", "1.2500", "+testStartupFloatNoOp", "1.25e0",
        "+testStartupBooleanNoOp", "ON", "+testStartupBooleanNoOp", "1",
        "+testStartupStringNoOp", "same", "+testStartupStringNoOp", "same" }));
    CHECK(callbacks == 0 && exact.GetString() == "5" && clamped.GetString() == "010");
    CHECK(floating.GetString() == "1.25" && boolean.GetString() == "true" && string.GetString() == "same");
    CHECK(!exact.IsModified() && !clamped.IsModified() && !floating.IsModified() && !boolean.IsModified() && !string.IsModified());
    CHECK(manager.GetRegistryRevision() == revision + 6);
    for (Variable* variable : std::vector<Variable*>{ &exact, &clamped, &floating, &boolean, &string, &legacy })
    {
        CHECK(variable->WasSetFromCommandLine());
        CHECK(variable->GetState().setby == VariableState::DonutCode);
    }
    CheckStartupClosed(exact);
}

void TestStartupWarnings(const std::string& mode)
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable before("testStartupBeforeFailure", "1", g_initializationInteger);
    ConsoleVariable target("testStartupFailureTarget", "2", g_initializationInteger);
    ConsoleVariable after("testStartupAfterFailure", "3", g_initializationInteger);
    ConsoleVariable readOnly("testStartupReadOnly", "2", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly);
    cvarInt legacyReadOnly("testStartupLegacyReadOnly", "", 2, true);
    size_t commandExecutions = 0;
    ScopedCommandRegistration command("testStartupCommand", "", [&](const Command::Args&)
    {
        ++commandExecutions;
        return Command::Result{ true, {} };
    });
    Command::Args arguments{ "+testStartupBeforeFailure", "8" };
    if (mode == "unknown")
    {
        arguments.insert(arguments.end(), { "+testNoSuchStartupVariable", "1" });
    }
    else if (mode == "plain")
    {
        arguments.insert(arguments.end(), { "testStartupFailureTarget", "1" });
    }
    else if (mode == "double-sign")
    {
        arguments.insert(arguments.end(), { "--testStartupFailureTarget", "1" });
    }
    else if (mode == "mixed-sign")
    {
        arguments.insert(arguments.end(), { "+-testStartupFailureTarget", "1" });
    }
    else if (mode == "bare-sign")
    {
        arguments.insert(arguments.end(), { "+", "1" });
    }
    else if (mode == "missing-value")
    {
        arguments.push_back("+testStartupFailureTarget");
    }
    else if (mode == "invalid-value")
    {
        arguments.insert(arguments.end(), { "+testStartupFailureTarget", "1suffix" });
    }
    else if (mode == "overflow")
    {
        arguments.insert(arguments.end(), { "+testStartupFailureTarget", "2147483648" });
    }
    else if (mode == "command")
    {
        arguments.insert(arguments.end(), { "+testStartupCommand", "ignored" });
    }
    else if (mode == "read-only")
    {
        arguments.insert(arguments.end(), { "+testStartupReadOnly", "1" });
    }
    else if (mode == "legacy-read-only")
    {
        arguments.insert(arguments.end(), { "+testStartupLegacyReadOnly", "1" });
    }
    else
    {
        throw std::runtime_error("Unrecognized startup failure test mode.");
    }
    arguments.insert(arguments.end(), { "+testStartupAfterFailure", "9" });
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments(arguments, &diagnostic) && !diagnostic.empty());
    CHECK(before.GetInteger() == 8 && before.WasSetFromCommandLine());
    CHECK(target.GetInteger() == 2 && !target.WasSetFromCommandLine());
    CHECK(after.GetInteger() == 9 && after.WasSetFromCommandLine());
    CHECK(readOnly.GetInteger() == 2);
    CHECK(!readOnly.WasSetFromCommandLine());
    CHECK(legacyReadOnly.GetValue() == 2);
    CHECK(!(&legacyReadOnly)->WasSetFromCommandLine());
    CHECK(commandExecutions == 0);
    CheckStartupClosed(target);
}

void TestMixedStartupWarnings()
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable integer("testStartupRecoveryInteger", "1", g_initializationInteger);
    ConsoleVariable floating("testStartupRecoveryFloat", "2", ConsoleVariableFlags::Float);
    ConsoleVariable boolean("testStartupRecoveryBoolean", "false", ConsoleVariableFlags::Boolean);
    ConsoleVariable string("testStartupRecoveryString", "default", ConsoleVariableFlags::String);
    ConsoleVariable trailing("testStartupRecoveryTrailing", "7", g_initializationInteger);
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments({
        "+testStartupRecoveryInteger", "3", "+unknownStartupRecoveryVariable", "4",
        "+testStartupRecoveryInteger", "invalid", "+testStartupRecoveryFloat", "NaN",
        "-testStartupRecoveryFloat", "-2.5", "+testStartupRecoveryBoolean", "invalid",
        "+testStartupRecoveryInteger", "+testStartupRecoveryBoolean", "on",
        "+testStartupRecoveryString", "+testStartupRecoveryInteger",
        "+testStartupRecoveryInteger", "5", "+testStartupRecoveryTrailing"
    }, &diagnostic));
    for (const char* fragment : { "unknownStartupRecoveryVariable", "testStartupRecoveryFloat", "testStartupRecoveryBoolean", "Missing startup value" })
    {
        CHECK(diagnostic.find(fragment) != std::string::npos);
    }
    CHECK(integer.GetInteger() == 5 && integer.WasSetFromCommandLine());
    CHECK(floating.GetFloat() == -2.5f && boolean.GetBoolean());
    CHECK(string.GetString() == "+testStartupRecoveryInteger");
    CHECK(trailing.GetInteger() == 7 && !trailing.WasSetFromCommandLine());
    CheckStartupClosed(integer);
}

void TestStartupException(bool standardException)
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable variable("testStartupException", "1", g_initializationInteger);
    ConsoleVariable after("testStartupAfterException", "2", g_initializationInteger);
    variable.SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(manager.IsApplyingStartupArguments() && changed.WasSetFromCommandLine());
        if (standardException)
        {
            throw std::runtime_error("Startup callback failure.");
        }
        throw 42;
    });
    std::string diagnostic;
    CHECK(manager.ApplyStartupArguments({ "+testStartupException", "3", "+testStartupAfterException", "4" }, &diagnostic));
    CHECK(!diagnostic.empty());
    CHECK(variable.GetInteger() == 3 && variable.WasSetFromCommandLine());
    CHECK(after.GetInteger() == 4 && after.WasSetFromCommandLine());
    CheckStartupClosed(variable);
}

void TestReentrancy()
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable variable("testStartupReentrant", "1", g_initializationInteger);
    ConsoleVariable after("testStartupAfterReentrant", "2", g_initializationInteger);
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
        std::string diagnostic;
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(!manager.ApplyStartupArguments({ "+testStartupAfterReentrant", "99" }, &diagnostic));
        CHECK(!diagnostic.empty() && manager.IsApplyingStartupArguments());
        CHECK(after.GetInteger() == 2);
    });
    CHECK(manager.ApplyStartupArguments({ "+testStartupReentrant", "3", "+testStartupAfterReentrant", "4" }));
    CHECK(callbacks == 1 && variable.GetInteger() == 3 && after.GetInteger() == 4);
    CheckStartupClosed(variable);
}

void TestEmptyStartup()
{
    ConsoleVariable variable("testStartupWithoutArguments", "7", g_initializationInteger);
    std::string diagnostic = "old diagnostic";
    CHECK(ConsoleManager::Get().ApplyStartupArguments({}, &diagnostic) && diagnostic.empty());
    CHECK(variable.GetInteger() == 7 && !variable.WasSetFromCommandLine());
    CHECK(!variable.AssignInteger(8) && !variable.ResetToDefault());
    CheckStartupClosed(variable);
}

void TestCallbackRemovesVariable()
{
    auto& manager = ConsoleManager::Get();
    auto variable = std::make_unique<ConsoleVariable>("testStartupSelfRemoving", "1", g_initializationInteger);
    ConsoleVariable after("testStartupAfterRemoval", "2", g_initializationInteger);
    size_t callbacks = 0;
    variable->SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(changed.GetInt() == 3 && changed.WasSetFromCommandLine());
        ++callbacks;
        variable.reset();
    });
    CHECK(manager.ApplyStartupArguments({ "+testStartupSelfRemoving", "3", "+testStartupAfterRemoval", "4" }));
    CHECK(callbacks == 1 && !variable && manager.FindVariable("testStartupSelfRemoving") == nullptr);
    CHECK(after.GetInteger() == 4 && after.WasSetFromCommandLine());
    CheckStartupClosed(after);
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
        CHECK(donut::engine::console::ConsoleManager::Get().SetExecutionModeDefault(
            donut::engine::console::ConsoleExecutionMode::Queued));
        const std::string mode = argumentCount > 1 ? arguments[1] : "success";
        if (mode == "success")
        {
            TestSuccessfulStartupAndRuntimeRejection();
        }
        else if (mode == "no-op")
        {
            TestNoOpStartupMetadata();
        }
        else if (mode == "mixed-warnings")
        {
            TestMixedStartupWarnings();
        }
        else if (mode == "exception")
        {
            TestStartupException(true);
        }
        else if (mode == "unknown-exception")
        {
            TestStartupException(false);
        }
        else if (mode == "reentrancy")
        {
            TestReentrancy();
        }
        else if (mode == "empty")
        {
            TestEmptyStartup();
        }
        else if (mode == "self-removal")
        {
            TestCallbackRemovesVariable();
        }
        else
        {
            TestStartupWarnings(mode);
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
