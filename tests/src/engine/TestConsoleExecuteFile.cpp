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

#include <donut/engine/ConsoleInterpreter.h>
#include <donut/core/log.h>
#include <donut/tests/utils.h>
#include <donut/tests/ConsoleTestUtils.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace donut::engine::console;

namespace
{
class TemporaryDirectory
{
public:
    TemporaryDirectory()
    {
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (size_t attempt = 0; attempt < 100; ++attempt)
        {
            const auto candidate = std::filesystem::temp_directory_path()
                / ("donut-console-execute-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate))
            {
                m_directory = candidate;
                return;
            }
        }
        throw std::runtime_error("Could not create a unique console test directory.");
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

class CurrentDirectoryGuard
{
public:
    explicit CurrentDirectoryGuard(const std::filesystem::path& directory)
        : m_previousDirectory(std::filesystem::current_path())
    {
        std::filesystem::current_path(directory);
    }

    ~CurrentDirectoryGuard()
    {
        std::error_code error;
        std::filesystem::current_path(m_previousDirectory, error);
    }

    CurrentDirectoryGuard(const CurrentDirectoryGuard&) = delete;
    CurrentDirectoryGuard& operator=(const CurrentDirectoryGuard&) = delete;

private:
    std::filesystem::path m_previousDirectory;
};

std::string ExecuteFileCommand(const std::filesystem::path& path)
{
    return "execute " + Interpreter::EncodeArgument(path.string());
}

void CheckFileResult(const Command::Result& result, bool success, const std::filesystem::path& path)
{
    CHECK(result.status == success);
    CHECK(result.output.find(path.filename().string()) != std::string::npos);
}

void CheckOutputOrder(const std::string& output, const std::vector<std::string>& expected)
{
    size_t position = 0;
    for (const auto& fragment : expected)
    {
        position = output.find(fragment, position);
        CHECK(position != std::string::npos);
        position += fragment.size();
    }
}

std::string RepeatCommand(const std::string& command, size_t count)
{
    std::string contents;
    for (size_t index = 0; index < count; ++index)
    {
        contents += command + '\n';
    }
    return contents;
}

void TestVariablesCommandsAndQuotedPaths()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    ConsoleVariable floating("testFileFloat", "0", ConsoleVariableFlags::Float);
    ConsoleVariable boolean("testFileBoolean", "false", ConsoleVariableFlags::Boolean);
    ConsoleVariable string("testFileString", "initial", ConsoleVariableFlags::String);
    std::vector<std::string> recorded;
    ScopedCommandRegistration command("testFileRecord", "Record a file argument.",
        [&](const Command::Args& arguments)
        {
            CHECK(arguments.size() == 2);
            recorded.push_back(arguments[1]);
            return Command::Result{ true, arguments[1] };
        });
    CHECK(command);
    const std::string stringValue = "quoted \"value\"; path\\file";
    const auto path = directory.Write("folder with spaces/settings file.cfg",
        "testFileInteger 17\r\ntestFileFloat -1.25; testFileBoolean on\r\n"
        "testFileString " + Interpreter::EncodeArgument(stringValue)
        + "\r\ntestFileRecord \"first output\"; echo 'second; output'\r\n");
    CHECK(path.is_absolute());
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(path));
    CheckFileResult(result, true, path);
    CHECK(integer.GetInteger() == 17 && floating.GetFloat() == -1.25f && boolean.GetBoolean());
    CHECK(string.GetString() == stringValue);
    CHECK(integer.GetState().setby == VariableState::DonutConsole);
    CHECK(floating.GetState().setby == VariableState::DonutConsole);
    CHECK(boolean.GetState().setby == VariableState::DonutConsole);
    CHECK(string.GetState().setby == VariableState::DonutConsole);
    CHECK(recorded == std::vector<std::string>({ "first output" }));
    CheckOutputOrder(result.output, { "first output", "second; output" });
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
}

void TestQueuedExecutionOrder()
{
    TemporaryDirectory directory;
    ConsoleManager& manager = ConsoleManager::Get();
    std::vector<std::string> recorded;
    ScopedCommandRegistration command("testFileRecord", "Record execution order.",
        [&](const Command::Args& arguments)
        {
            CHECK(arguments.size() == 2);
            recorded.push_back(arguments[1]);
            return Command::Result{ true, arguments[1] };
        });
    CHECK(command);
    const auto path = directory.Write("queued.cfg", "testFileRecord insideFirst; testFileRecord insideSecond");
    CHECK(manager.Submit("testFileRecord beforeFile; " + ExecuteFileCommand(path) + "; testFileRecord afterFile"));
    CHECK(recorded.empty() && manager.GetQueuedCommandCount() == 3);
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 3);
    CHECK(results[0].status && results[0].output == "beforeFile");
    CHECK(results[1].status && results[1].output.find("queued.cfg") != std::string::npos);
    CheckOutputOrder(results[1].output, { "insideFirst", "insideSecond" });
    CHECK(results[2].status && results[2].output == "afterFile");
    CHECK(recorded == std::vector<std::string>({ "beforeFile", "insideFirst", "insideSecond", "afterFile" }));
    CHECK(manager.GetQueuedCommandCount() == 0);
}

void TestRelativeAndNestedPaths()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    const auto path = directory.Write("configuration files/main.cfg", "Execute \"nested files/child.cfg\"; echo parentOutput");
    directory.Write("configuration files/nested files/child.cfg", "testFileInteger 23; Execute ../sibling.cfg");
    directory.Write("configuration files/sibling.cfg", "echo nestedOutput");
    CurrentDirectoryGuard workingDirectory(directory.GetPath());
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(std::filesystem::path("configuration files") / "main.cfg"));
    CheckFileResult(result, true, path);
    CHECK(integer.GetInteger() == 23);
    CHECK(result.output.find("child.cfg") != std::string::npos);
    CHECK(result.output.find("sibling.cfg") != std::string::npos);
    CheckOutputOrder(result.output, { "nestedOutput", "parentOutput" });
    CHECK(std::filesystem::current_path() == directory.GetPath());
}

void TestUsageAndFileErrors()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    const auto path = directory.Write("valid.cfg", "testFileInteger 1");
    const std::vector<std::string> invalidCommands = {
        "Execute", "Execute \"\"", ExecuteFileCommand(path) + " extraArgument",
        "EXECUTE " + Interpreter::EncodeArgument(path.string())
    };
    for (const auto& command : invalidCommands)
    {
        const auto result = donut::tests::ExecuteQueued(command);
        CHECK(!result.status && !result.output.empty());
        CHECK(integer.GetInteger() == 0);
    }
    const auto missingPath = directory.GetPath() / "missing.cfg";
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(missingPath)), false, missingPath);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(directory.GetPath())), false, directory.GetPath());
    CHECK(integer.GetInteger() == 0);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(path)), true, path);
    CHECK(integer.GetInteger() == 1);
}

void TestMalformedFileAtomicity()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    const std::vector<std::string> malformedContents = {
        "testFileInteger 1; echo \"unterminated",
        "testFileInteger 1; echo dangling\\",
        std::string("testFileInteger 1; echo embedded") + '\0' + "null"
    };
    for (size_t index = 0; index < malformedContents.size(); ++index)
    {
        const auto path = directory.Write("malformed" + std::to_string(index) + ".cfg", malformedContents[index]);
        const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(path));
        CheckFileResult(result, false, path);
        CHECK(integer.GetInteger() == 0 && !integer.IsModified());
    }
    const auto path = directory.Write("recovered.cfg", "testFileInteger 2");
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(path)), true, path);
    CHECK(integer.GetInteger() == 2);
}

void TestRuntimeFailuresContinue()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    ConsoleVariable readOnly("testFileReadOnly", "7", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly);
    ScopedCommandRegistration throwingCommand("testFileThrow", "Throw during a file command.",
        [](const Command::Args&) -> Command::Result
    {
        throw std::runtime_error("file callback failure");
    });
    CHECK(throwingCommand);
    const auto path = directory.Write("runtime errors.cfg",
        "testFileInteger 1; echo beforeFailure; testFileMissingCommand; "
        "testFileInteger invalid; testFileReadOnly 8; testFileThrow; testFileInteger 2; echo afterFailure");
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(path));
    CheckFileResult(result, false, path);
    CHECK(integer.GetInteger() == 2 && readOnly.GetInteger() == 7);
    CheckOutputOrder(result.output, { "beforeFailure", "testFileMissingCommand", "testFileInteger",
        "testFileReadOnly", "file callback failure", "afterFailure" });
    const auto validPath = directory.Write("after failure.cfg", "testFileInteger 3");
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(validPath)), true, validPath);
    CHECK(integer.GetInteger() == 3);
}

void TestEmptyFilesAndByteOrderMark()
{
    TemporaryDirectory directory;
    const std::string byteOrderMark = "\xEF\xBB\xBF";
    const std::vector<std::string> emptyContents = { "", " \t\r\n; ;\n\v\f", byteOrderMark, byteOrderMark + " \r\n;\t" };
    for (size_t index = 0; index < emptyContents.size(); ++index)
    {
        const auto path = directory.Write("empty" + std::to_string(index) + ".cfg", emptyContents[index]);
        CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(path)), true, path);
    }
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    const auto path = directory.Write("byte order mark.cfg", byteOrderMark + "testFileInteger 31\r\necho markedOutput");
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(path));
    CheckFileResult(result, true, path);
    CHECK(integer.GetInteger() == 31 && result.output.find("markedOutput") != std::string::npos);
}

void TestFileLengthLimits()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    std::string exactContents = "testFileInteger 41;";
    exactContents.resize(ConsoleManager::maximumCommandLength, ' ');
    const auto exactPath = directory.Write("exact length.cfg", exactContents);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(exactPath)), true, exactPath);
    CHECK(integer.GetInteger() == 41);
    CHECK(integer.AssignInteger(0));
    const auto markedPath = directory.Write("exact marked length.cfg", std::string("\xEF\xBB\xBF") + exactContents);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(markedPath)), true, markedPath);
    CHECK(integer.GetInteger() == 41);
    CHECK(integer.AssignInteger(0));
    const auto excessivePath = directory.Write("excessive length.cfg", exactContents + ' ');
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(excessivePath)), false, excessivePath);
    CHECK(integer.GetInteger() == 0);
    const auto excessiveMarkedPath = directory.Write("excessive marked length.cfg",
        std::string("\xEF\xBB\xBF") + exactContents + ' ');
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(excessiveMarkedPath)), false, excessiveMarkedPath);
    CHECK(integer.GetInteger() == 0);
}

void TestPerFileCommandLimits()
{
    TemporaryDirectory directory;
    size_t executionCount = 0;
    ScopedCommandRegistration command("testFileCount", "Count file commands.",
        [&](const Command::Args&)
    {
        ++executionCount;
        return Command::Result{ true, {} };
    });
    CHECK(command);
    const auto exactPath = directory.Write("exact commands.cfg",
        RepeatCommand("testFileCount", ConsoleManager::maximumCommandsPerSubmission));
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(exactPath)), true, exactPath);
    CHECK(executionCount == ConsoleManager::maximumCommandsPerSubmission);
    executionCount = 0;
    const auto excessivePath = directory.Write("excessive commands.cfg",
        RepeatCommand("testFileCount", ConsoleManager::maximumCommandsPerSubmission + 1));
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(excessivePath)), false, excessivePath);
    CHECK(executionCount == 0);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(exactPath)), true, exactPath);
    CHECK(executionCount == ConsoleManager::maximumCommandsPerSubmission);
}

void TestNestedCommandBudget()
{
    TemporaryDirectory directory;
    size_t executionCount = 0;
    ScopedCommandRegistration command("testFileCount", "Count nested commands.",
        [&](const Command::Args&)
    {
        ++executionCount;
        return Command::Result{ true, {} };
    });
    CHECK(command);
    const size_t commandsPerChild = (ConsoleManager::maximumCommandsPerSubmission - 2) / 2;
    directory.Write("budget child.cfg", RepeatCommand("testFileCount", commandsPerChild));
    const auto exactPath = directory.Write("exact budget.cfg", "Execute \"budget child.cfg\"; Execute \"budget child.cfg\"");
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(exactPath)), true, exactPath);
    CHECK(executionCount == ConsoleManager::maximumCommandsPerSubmission - 2);
    executionCount = 0;
    directory.Write("first branch.cfg", RepeatCommand("testFileCount", 60));
    const size_t excessiveBranchCount = ConsoleManager::maximumCommandsPerSubmission - 4 - 60 + 1;
    directory.Write("second branch.cfg", RepeatCommand("testFileCount", excessiveBranchCount));
    const auto excessivePath = directory.Write("excessive budget.cfg",
        "Execute \"first branch.cfg\"; echo afterFirstBranch; Execute \"second branch.cfg\"; echo afterSecondBranch");
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(excessivePath));
    CheckFileResult(result, false, excessivePath);
    CHECK(executionCount == 60);
    CheckOutputOrder(result.output, { "afterFirstBranch", "second branch.cfg", "afterSecondBranch" });
    executionCount = 0;
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(exactPath)), true, exactPath);
    CHECK(executionCount == ConsoleManager::maximumCommandsPerSubmission - 2);
}

void WriteDepthChain(const TemporaryDirectory& directory, const std::string& prefix, size_t depth)
{
    for (size_t index = 0; index < depth; ++index)
    {
        const std::string contents = index + 1 == depth ? "testFileInteger 53"
            : "Execute " + prefix + std::to_string(index + 1) + ".cfg";
        directory.Write(prefix + std::to_string(index) + ".cfg", contents);
    }
}

void TestNestedDepthLimit()
{
    TemporaryDirectory directory;
    ConsoleVariable integer("testFileInteger", "0", ConsoleVariableFlags::Integer);
    WriteDepthChain(directory, "allowedDepth", 8);
    WriteDepthChain(directory, "excessiveDepth", 9);
    const auto allowedPath = directory.GetPath() / "allowedDepth0.cfg";
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(allowedPath)), true, allowedPath);
    CHECK(integer.GetInteger() == 53);
    CHECK(integer.AssignInteger(0));
    const auto excessivePath = directory.GetPath() / "excessiveDepth0.cfg";
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(excessivePath));
    CheckFileResult(result, false, excessivePath);
    CHECK(result.output.find("excessiveDepth8.cfg") != std::string::npos);
    CHECK(integer.GetInteger() == 0);
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(allowedPath)), true, allowedPath);
    CHECK(integer.GetInteger() == 53);
}

void TestRecursiveFiles()
{
    TemporaryDirectory directory;
    std::vector<std::string> recorded;
    ScopedCommandRegistration command("testFileRecord", "Record recursion continuation.",
        [&](const Command::Args& arguments)
        {
            CHECK(arguments.size() == 2);
            recorded.push_back(arguments[1]);
            return Command::Result{ true, arguments[1] };
        });
    CHECK(command);
    const auto directPath = directory.Write("recursive.cfg", "Execute ./recursive.cfg; testFileRecord directTail");
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(directPath)), false, directPath);
    CHECK(recorded == std::vector<std::string>({ "directTail" }));
    recorded.clear();
    const auto indirectPath = directory.Write("indirect.cfg", "Execute nested/child.cfg; testFileRecord parentTail");
    directory.Write("nested/child.cfg", "Execute ../indirect.cfg; testFileRecord childTail");
    const auto result = donut::tests::ExecuteQueued(ExecuteFileCommand(indirectPath));
    CheckFileResult(result, false, indirectPath);
    CHECK(recorded == std::vector<std::string>({ "childTail", "parentTail" }));
    CheckOutputOrder(result.output, { "childTail", "parentTail" });
    directory.Write("recursive.cfg", "testFileRecord recoveredTail");
    CheckFileResult(donut::tests::ExecuteQueued(ExecuteFileCommand(directPath)), true, directPath);
    CHECK(recorded.back() == "recoveredTail");
    CHECK(ConsoleManager::Get().GetQueuedCommandCount() == 0);
}

void TestExecuteAlias()
{
    TemporaryDirectory directory;
    size_t executions = 0;
    ScopedCommandRegistration command("testExecuteAliasRecord", "Record file executions through either spelling.",
        [&](const Command::Args&)
        {
            ++executions;
            return Command::Result{ true, "alias-file-output" };
        });
    const auto validPath = directory.Write("alias file.cfg", "testExecuteAliasRecord; echo afterAlias");
    const auto malformedPath = directory.Write("malformed alias.cfg", "testExecuteAliasRecord; echo \"unterminated");
    const std::vector<std::string> arguments = {
        Interpreter::EncodeArgument(validPath.string()),
        Interpreter::EncodeArgument((directory.GetPath() / "missing.cfg").string()),
        Interpreter::EncodeArgument(malformedPath.string()),
        "", "\"\"", Interpreter::EncodeArgument(validPath.string()) + " extra"
    };
    for (size_t index = 0; index < arguments.size(); ++index)
    {
        const auto lower = donut::tests::ExecuteQueued("execute " + arguments[index]);
        const auto compatible = donut::tests::ExecuteQueued("Execute " + arguments[index]);
        CHECK(lower.status == (index == 0));
        CHECK(compatible.status == lower.status && compatible.output == lower.output);
        CHECK(!lower.output.empty());
    }
    CHECK(executions == 2);
}

void TestHelpAndCompletion()
{
    Interpreter interpreter;
    CHECK(ConsoleManager::Get().FindCommand("execute") != nullptr);
    CHECK(ConsoleManager::Get().FindCommand("Execute") != nullptr);
    const auto help = donut::tests::ExecuteQueued("help execute");
    CHECK(help.status && help.output.find("execute filename:") == 0);
    const auto compatibleHelp = donut::tests::ExecuteQueued("help Execute");
    CHECK(compatibleHelp.status && compatibleHelp.output.find("compatibility alias for execute") != std::string::npos);
    const auto commands = donut::tests::ExecuteQueued("listConsoleCommands");
    CHECK(commands.status && commands.output.find("execute - execute filename:") != std::string::npos);
    CHECK(commands.output.find("Execute - Execute filename: compatibility alias for execute.") != std::string::npos);
    const auto completion = interpreter.Complete("eXe", 3);
    CHECK(completion.candidates.size() == 2);
    CHECK(completion.candidates[0].text == "execute" && completion.candidates[0].replacement == "execute");
    CHECK(completion.candidates[0].description == help.output && !completion.candidates[0].variableCandidate);
    CHECK(completion.candidates[1].text == "Execute" && completion.candidates[1].replacement == "Execute");
    CHECK(completion.candidates[1].description == compatibleHelp.output);

    const auto mixed = interpreter.Complete("", 0);
    const auto findCandidate = [&](const char* name)
    {
        return std::find_if(mixed.candidates.begin(), mixed.candidates.end(),
            [name](const CompletionCandidate& candidate)
            {
                return candidate.text == name;
            });
    };
    const auto echo = findCandidate("echo");
    const auto lower = findCandidate("execute");
    const auto compatible = findCandidate("Execute");
    CHECK(echo != mixed.candidates.end() && lower != mixed.candidates.end() && compatible != mixed.candidates.end());
    CHECK(echo < lower && lower < compatible);
}

void TestExecuteAliasesAfterReset()
{
    ConsoleManager::Get().ResetRegistry();
    TestHelpAndCompletion();
    TestExecuteAlias();
    const auto invalidCase = donut::tests::ExecuteQueued("EXECUTE");
    CHECK(!invalidCase.status);
}
}

int main()
{
    std::vector<std::string> errors;
    donut::log::SetCallback([&](donut::log::Severity severity, const char* message)
    {
        if (severity >= donut::log::Severity::Error)
        {
            errors.emplace_back(message);
        }
    });
    int exitCode = 0;
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        CHECK(donut::engine::console::ConsoleManager::Get().SetExecutionModeDefault(
            donut::engine::console::ConsoleExecutionMode::Queued));
        TestVariablesCommandsAndQuotedPaths();
        TestQueuedExecutionOrder();
        TestRelativeAndNestedPaths();
        TestUsageAndFileErrors();
        TestMalformedFileAtomicity();
        TestRuntimeFailuresContinue();
        TestEmptyFilesAndByteOrderMark();
        TestFileLengthLimits();
        TestPerFileCommandLimits();
        TestNestedCommandBudget();
        TestNestedDepthLimit();
        TestRecursiveFiles();
        TestExecuteAlias();
        TestHelpAndCompletion();
        TestExecuteAliasesAfterReset();
        CHECK(errors.empty());
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
