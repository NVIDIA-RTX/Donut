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

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace donut::engine;
using namespace donut::engine::console;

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
                / ("donut-startup-execute-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate))
            {
                m_directory = candidate;
                return;
            }
        }
        throw std::runtime_error("Could not create a unique startup Execute test directory.");
    }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(m_directory, error);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

    const std::filesystem::path& GetPath() const
    {
        return m_directory;
    }

    std::filesystem::path Write(const std::filesystem::path& relativePath, const std::string& contents) const
    {
        const auto path = m_directory / relativePath;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream output(path, std::ios::binary);
        CHECK(output.is_open());
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
        CHECK(output.good());
        return path;
    }

private:
    std::filesystem::path m_directory;
};

void CheckOutputOrder(const std::string& output, const std::vector<std::string>& fragments)
{
    size_t position = 0;
    for (const auto& fragment : fragments)
    {
        position = output.find(fragment, position);
        CHECK(position != std::string::npos);
        position += fragment.size();
    }
}

void CheckStartupClosed(ConsoleVariable& variable)
{
    auto& manager = ConsoleManager::Get();
    CHECK(!manager.IsApplyingStartupArguments());
    const auto value = variable.GetString();
    const auto revision = manager.GetRegistryRevision();
    const auto origin = variable.GetState().setby;
    std::string diagnostic;
    CHECK(!manager.ApplyStartupArguments({}, &diagnostic) && !diagnostic.empty());
    CHECK(!variable.Assign("19", VariableState::DonutCommandLine));
    CHECK(!variable.Assign("19", VariableState::DonutCode));
    CHECK(!donut::tests::ExecuteQueued(variable.GetName() + " 19").status);
    CHECK(variable.GetString() == value && variable.GetState().setby == origin);
    CHECK(manager.GetRegistryRevision() == revision);
}

void TestArgumentRecognition()
{
    for (const char* argument : { "+execute", "+Execute", "+EXECUTE", "+eXeCuTe" })
    {
        CHECK(IsStartupExecuteArgument(argument));
    }
    for (const char* argument : { "", "+", "execute", "-execute", "--execute", "++execute",
        "+-execute", "+executor", "+executeFile", "+execute=commands.cfg", "+execute " })
    {
        CHECK(!IsStartupExecuteArgument(argument));
    }
}

void TestFilesAndAssignmentsInOrder()
{
    auto& manager = ConsoleManager::Get();
    TemporaryDirectory directory;
    ConsoleVariable integer("testStartupFileInteger", "4", g_initializationInteger, "", 1, 32);
    ConsoleVariable floating("testStartupFileFloat", "1", ConsoleVariableFlags::Float | ConsoleVariableFlags::InitializationOnly,
        "", 0, 4);
    ConsoleVariable boolean("testStartupFileBoolean", "false",
        ConsoleVariableFlags::Boolean | ConsoleVariableFlags::InitializationOnly);
    ConsoleVariable string("testStartupFileString", "default",
        ConsoleVariableFlags::String | ConsoleVariableFlags::InitializationOnly);
    CHECK(manager.UnregisterCommand("execute"));
    ConsoleVariable namedExecute("execute", "0", ConsoleVariableFlags::Integer);
    cvarInt legacy("testStartupFileLegacy", "", 0);
    std::vector<int> observedValues;
    integer.SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(manager.IsApplyingStartupArguments());
        CHECK(changed.WasSetFromCommandLine() && changed.GetState().setby == VariableState::DonutCommandLine);
        observedValues.push_back(changed.GetInt());
    });
    std::vector<std::string> recorded;
    ScopedCommandRegistration record("testStartupFileRecord", "Record startup file order.",
        [&](const Command::Args& arguments)
        {
            CHECK(manager.IsApplyingStartupArguments() && arguments.size() == 2);
            recorded.push_back(arguments[1]);
            return Command::Result{ true, arguments[1] };
        });
    const std::string resourcePath = "quoted \"resource\"; folder\\resource.bin";
    const auto filename = directory.Write("folder with spaces/startup 'quoted'; commands.cfg",
        "testStartupFileInteger 99; set testStartupFileFloat -1; testStartupFileBoolean true; "
        "testStartupFileString " + Interpreter::EncodeArgument(resourcePath)
        + "; testStartupFileRecord firstRecord; Execute \"nested files/child.cfg\"; echo parentOutput");
    directory.Write("folder with spaces/nested files/child.cfg",
        "set testStartupFileInteger 8; toggle testStartupFileBoolean; reset testStartupFileFloat; "
        "testStartupFileLegacy 20; testStartupFileRecord childRecord");
    std::string diagnostic = "stale diagnostic";
    std::string output = "stale output";
    CHECK(manager.ApplyStartupArguments({ "+testStartupFileInteger", "6", "+execute", filename.string(),
        "-testStartupFileInteger", "3", "+eXeCuTe", filename.string(), "+testStartupFileInteger", "11",
        "-execute", "7" }, &diagnostic, &output));
    CHECK(diagnostic.empty() && output.find("stale output") == std::string::npos);
    CHECK(observedValues == std::vector<int>({ 6, 32, 8, 3, 32, 8, 11 }));
    CHECK(recorded == std::vector<std::string>({ "firstRecord", "childRecord", "firstRecord", "childRecord" }));
    CHECK(integer.GetInteger() == 11 && floating.GetFloat() == 1.0f && !boolean.GetBoolean());
    CHECK(string.GetString() == resourcePath && legacy.GetValue() == 20 && namedExecute.GetInteger() == 7);
    for (Variable* variable : std::vector<Variable*>{ &integer, &floating, &boolean, &string, &legacy, &namedExecute })
    {
        CHECK(variable->WasSetFromCommandLine());
        CHECK(variable->GetState().setby == VariableState::DonutCommandLine);
    }
    CheckOutputOrder(output, { "firstRecord", "childRecord", "parentOutput", "firstRecord", "childRecord", "parentOutput" });
    CHECK(manager.GetQueuedCommandCount() == 0);
    const auto runtimeFilename = directory.Write("runtime.cfg",
        "testStartupFileInteger 2; set testStartupFileFloat 2; toggle testStartupFileBoolean");
    CHECK(!donut::tests::ExecuteQueued("Execute " + Interpreter::EncodeArgument(runtimeFilename.string())).status);
    CHECK(integer.GetInteger() == 11 && floating.GetFloat() == 1.0f && !boolean.GetBoolean());
    CheckStartupClosed(integer);
}

void TestFileNoOpMetadata()
{
    auto& manager = ConsoleManager::Get();
    TemporaryDirectory directory;
    ConsoleVariable exact("testStartupFileExact", "5", g_initializationInteger);
    ConsoleVariable clamped("testStartupFileClamped", "010", g_initializationInteger, "", 0, 10);
    cvarInt legacy("testStartupFileLegacy", "", 7);
    size_t callbacks = 0;
    for (Variable* variable : std::vector<Variable*>{ &exact, &clamped, &legacy })
    {
        variable->SetOnChangeCallback([&](Variable&)
        {
            ++callbacks;
        });
    }
    const auto filename = directory.Write("no-op.cfg",
        "testStartupFileExact 5; reset testStartupFileExact; set testStartupFileClamped 99; "
        "testStartupFileClamped 99; testStartupFileLegacy 7");
    const auto revision = manager.GetRegistryRevision();
    CHECK(manager.ApplyStartupArguments({ "+execute", filename.string() }));
    CHECK(callbacks == 0 && exact.GetString() == "5" && clamped.GetString() == "010");
    CHECK(!exact.IsModified() && !clamped.IsModified());
    CHECK(manager.GetRegistryRevision() == revision + 3);
    for (Variable* variable : std::vector<Variable*>{ &exact, &clamped, &legacy })
    {
        CHECK(variable->WasSetFromCommandLine());
        CHECK(variable->GetState().setby == VariableState::DonutCode);
    }
    CheckStartupClosed(exact);
}

void TestPublicExecutionOriginIsolation()
{
    auto& manager = ConsoleManager::Get();
    TemporaryDirectory directory;
    ConsoleVariable initialization("testStartupFileProtected", "1", g_initializationInteger);
    ConsoleVariable initializationBoolean("testStartupFileProtectedBoolean", "false",
        ConsoleVariableFlags::Boolean | ConsoleVariableFlags::InitializationOnly);
    ConsoleVariable ordinary("testStartupFileOrdinary", "1", ConsoleVariableFlags::Integer);
    ConsoleVariable queued("testStartupFileQueued", "1", ConsoleVariableFlags::Integer);
    const auto runtimeFile = directory.Write("runtime invocation.cfg",
        "testStartupFileOrdinary 3; testStartupFileProtected 3");
    size_t callbacks = 0;
    ScopedCommandRegistration probe("testStartupFileProbe", "Exercise public entry points during startup.",
        [&](const Command::Args&)
        {
            ++callbacks;
            CHECK(manager.IsApplyingStartupArguments());
            CHECK(!manager.ExecuteArguments({ "testStartupFileProtected", "2" }).status);
            CHECK(!Interpreter().Execute("set testStartupFileProtected 2").status);
            CHECK(!Interpreter().Execute("reset testStartupFileProtected").status);
            CHECK(!Interpreter().Execute("toggle testStartupFileProtectedBoolean").status);
            CHECK(!manager.FindCommand("set")->Execute({ "set", "testStartupFileProtected", "2" }).status);
            CHECK(!manager.FindCommand("reset")->Execute({ "reset", "testStartupFileProtected" }).status);
            CHECK(!manager.FindCommand("toggle")->Execute({ "toggle", "testStartupFileProtectedBoolean" }).status);
            CHECK(!initializationBoolean.GetBoolean());
            CHECK(!initialization.AssignInteger(2));
            CHECK(manager.ExecuteArguments({ "testStartupFileOrdinary", "2" }).status);
            CHECK(ordinary.GetState().setby == VariableState::DonutConsole && !ordinary.WasSetFromCommandLine());
            CHECK(!Interpreter().Execute("Execute " + Interpreter::EncodeArgument(runtimeFile.string())).status);
            CHECK(ordinary.GetInteger() == 3 && ordinary.GetState().setby == VariableState::DonutConsole);
            CHECK(!ordinary.WasSetFromCommandLine() && initialization.GetInteger() == 1);
            CHECK(!manager.FindCommand("Execute")->Execute({ "Execute", runtimeFile.string() }).status);
            CHECK(initialization.GetInteger() == 1 && !initialization.WasSetFromCommandLine());
            CHECK(manager.FindCommand("set")->Execute({ "set", "testStartupFileOrdinary", "8" }).status);
            CHECK(ordinary.GetInteger() == 8 && ordinary.GetState().setby == VariableState::DonutConsole);
            CHECK(!ordinary.WasSetFromCommandLine());
            CHECK(ordinary.AssignInteger(4));
            CHECK(ordinary.GetState().setby == VariableState::DonutCode && !ordinary.WasSetFromCommandLine());
            CHECK(manager.Submit("testStartupFileProtected 5; testStartupFileQueued 5"));
            const auto results = manager.ProcessQueuedCommands();
            CHECK(results.size() == 2 && !results[0].status && results[1].status);
            CHECK(queued.GetInteger() == 5 && queued.GetState().setby == VariableState::DonutConsole);
            CHECK(!queued.WasSetFromCommandLine() && initialization.GetInteger() == 1);
            CHECK(manager.Submit("testStartupFileProtected 6; testStartupFileQueued 6"));
            return Command::Result{ true, "public execution remained runtime-scoped" };
        });
    const auto filename = directory.Write("startup scope.cfg",
        "testStartupFileProbe; set testStartupFileProtected 9");
    CHECK(manager.ApplyStartupArguments({ "+execute", filename.string() }));
    CHECK(callbacks == 1 && initialization.GetInteger() == 9 && initialization.WasSetFromCommandLine());
    CHECK(initialization.GetState().setby == VariableState::DonutCommandLine);
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 2 && !results[0].status && results[1].status);
    CHECK(queued.GetInteger() == 6 && queued.GetState().setby == VariableState::DonutConsole);
    CHECK(!queued.WasSetFromCommandLine());
    CheckStartupClosed(initialization);
}

void TestWarningsContinueAndCloseStartup(const std::string& mode)
{
    auto& manager = ConsoleManager::Get();
    TemporaryDirectory directory;
    ConsoleVariable before("testStartupFileBefore", "1", g_initializationInteger);
    ConsoleVariable inside("testStartupFileInside", "2", g_initializationInteger);
    ConsoleVariable after("testStartupFileAfter", "3", g_initializationInteger);
    ConsoleVariable readOnly("testStartupFileReadOnly", "7", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly);
    ScopedCommandRegistration throwingCommand("testStartupFileThrow", "Throw during startup file execution.",
        [&](const Command::Args&) -> Command::Result
        {
            if (mode == "unknown-exception")
            {
                throw 42;
            }
            throw std::runtime_error("startup file callback failure");
        });
    const auto precedingFile = directory.Write("successful earlier.cfg", "echo successfulEarlierFile");
    std::filesystem::path filename = directory.GetPath() / "missing.cfg";
    int expectedInside = 2;
    if (mode == "malformed")
    {
        filename = directory.Write("malformed.cfg", "testStartupFileInside 4; echo \"unterminated");
    }
    else if (mode == "command-error" || mode == "exception" || mode == "unknown-exception")
    {
        filename = directory.Write("command failure.cfg", "testStartupFileInside 4; echo beforeFailure; "
            + std::string(mode == "command-error" ? "missingStartupFileCommand" : "testStartupFileThrow")
            + "; testStartupFileInside 5; echo afterFailure");
        expectedInside = 5;
    }
    else if (mode == "recursion")
    {
        filename = directory.Write("recursive.cfg", "Execute recursive.cfg; testStartupFileInside 5; echo afterFailure");
        expectedInside = 5;
    }
    else if (mode == "depth")
    {
        for (size_t index = 0; index <= ConsoleManager::maximumFileExecutionDepth; ++index)
        {
            directory.Write("depth" + std::to_string(index) + ".cfg", index == ConsoleManager::maximumFileExecutionDepth
                ? "testStartupFileInside 5" : "Execute depth" + std::to_string(index + 1) + ".cfg");
        }
        filename = directory.GetPath() / "depth0.cfg";
    }
    else if (mode == "command-budget")
    {
        std::string childContents;
        for (size_t index = 0; index < ConsoleManager::maximumCommandsPerSubmission; ++index)
        {
            childContents += "testStartupFileInside 5;";
        }
        directory.Write("budget child.cfg", childContents);
        filename = directory.Write("budget.cfg", "Execute \"budget child.cfg\"");
    }
    else if (mode == "length")
    {
        std::string contents = "testStartupFileInside 5;";
        contents.resize(ConsoleManager::maximumCommandLength + 1, ' ');
        filename = directory.Write("length.cfg", contents);
    }
    else if (mode == "protected")
    {
        filename = directory.Write("protected.cfg",
            "testStartupFileReadOnly 2; testStartupFileInside 5; echo afterFailure");
        expectedInside = 5;
    }
    else if (mode != "missing-file" && mode != "missing-filename" && mode != "empty-filename")
    {
        throw std::runtime_error("Unrecognized startup Execute test mode.");
    }

    Command::Args arguments{ "+testStartupFileBefore", "8", "+execute", precedingFile.string(), "+execute" };
    if (mode != "missing-filename")
    {
        arguments.push_back(mode == "empty-filename" ? "" : filename.string());
    }
    arguments.insert(arguments.end(), { "+testStartupFileAfter", "9" });
    const auto laterFile = directory.Write("successful later.cfg", "echo successfulLaterFile");
    arguments.insert(arguments.end(), { "+execute", laterFile.string() });
    std::string diagnostic = "stale diagnostic";
    std::string output = "stale output";
    CHECK(manager.ApplyStartupArguments(arguments, &diagnostic, &output));
    CHECK(!diagnostic.empty() && diagnostic.find("stale diagnostic") == std::string::npos);
    CHECK(output.find("successfulEarlierFile") != std::string::npos && output.find("stale output") == std::string::npos);
    CHECK(output.find("afterFailure") == std::string::npos);
    CheckOutputOrder(output, { "successfulEarlierFile", "successfulLaterFile" });
    if (expectedInside == 5)
    {
        CHECK(diagnostic.find("afterFailure") != std::string::npos);
    }
    if (mode == "exception")
    {
        CHECK(diagnostic.find("startup file callback failure") != std::string::npos);
    }
    CHECK(before.GetInteger() == 8 && before.WasSetFromCommandLine());
    CHECK(inside.GetInteger() == expectedInside && inside.WasSetFromCommandLine() == (expectedInside != 2));
    CHECK(after.GetInteger() == 9 && after.WasSetFromCommandLine());
    CHECK(readOnly.GetInteger() == 7);
    CHECK(!readOnly.WasSetFromCommandLine());
    CHECK(!manager.IsApplyingStartupArguments());
    ConsoleVariable recovery("testStartupFileRecovery", "1", ConsoleVariableFlags::Integer);
    const auto recoveryFile = directory.Write("recovery.cfg", "testStartupFileRecovery 6");
    CHECK(donut::tests::ExecuteQueued("Execute " + Interpreter::EncodeArgument(recoveryFile.string())).status);
    CHECK(recovery.GetInteger() == 6 && recovery.GetState().setby == VariableState::DonutConsole);
    CHECK(!recovery.WasSetFromCommandLine());
    CheckStartupClosed(inside);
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
        TestArgumentRecognition();
        const std::string mode = argumentCount > 1 ? arguments[1] : "success";
        CHECK(ConsoleManager::Get().SetExecutionModeDefault(mode == "scope"
            ? ConsoleExecutionMode::Compatibility : ConsoleExecutionMode::Queued));
        if (mode == "success")
        {
            TestFilesAndAssignmentsInOrder();
        }
        else if (mode == "no-op")
        {
            TestFileNoOpMetadata();
        }
        else if (mode == "scope")
        {
            TestPublicExecutionOriginIsolation();
        }
        else
        {
            TestWarningsContinueAndCloseStartup(mode);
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
