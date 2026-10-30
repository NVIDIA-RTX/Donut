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

#include <donut/engine/ConsoleInterpreter.h>
#include <donut/core/log.h>
#include <donut/tests/utils.h>
#include <donut/tests/ConsoleTestUtils.h>

#include <algorithm>

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
void TestTokenization()
{
    Command::Args observed;
    size_t executions = 0;
    ScopedCommandRegistration capture("testCaptureArguments", "Capture parsed arguments.",
        [&](const Command::Args& arguments)
        {
            observed = arguments;
            ++executions;
            return Command::Result{ true, {} };
        });
    const auto parsed = donut::tests::ExecuteQueued("testCaptureArguments \"hello world\" '' 'one\"two' \"one'two\" escaped\\ space");
    CHECK(parsed.status);
    CHECK(observed == Command::Args({ "testCaptureArguments", "hello world", "", "one\"two", "one'two", "escaped space" }));
    for (const std::string& value : std::vector<std::string>{ "", "ordinary", "hello world", "two\"quotes\"",
        "single'quote", "C:\\directory\\file.txt", "semi;colon", "line\nbreak", "tab\tvalue", "trailing\\" })
    {
        const auto result = donut::tests::ExecuteQueued("echo " + Interpreter::EncodeArgument(value));
        CHECK(result.status && result.output == value);
    }
    const size_t beforeInvalid = executions;
    CHECK(!donut::tests::ExecuteQueued("testCaptureArguments; echo \"unterminated").status);
    CHECK(!donut::tests::ExecuteQueued("testCaptureArguments; echo trailing\\").status);
    CHECK(executions == beforeInvalid);
    CHECK(!donut::tests::ExecuteQueued(std::string("echo before\0after", 17)).status);
    CHECK(!donut::tests::ExecuteQueued("  \t ; \n").status);
    CHECK(donut::tests::ExecuteQueued("echo one; echo 'two;three'\necho four").output == "one\ntwo;three\nfour");
    const auto failed = donut::tests::ExecuteQueued("testUnknownName; echo following");
    CHECK(!failed.status && failed.output.find("testUnknownName") != std::string::npos
        && failed.output.find("following") != std::string::npos);
    ScopedCommandRegistration failure("testSilentFailure", "Return a failed status.",
        [](const auto&)
    {
        return Command::Result{};
    });
    CHECK(!donut::tests::ExecuteQueued("testSilentFailure").output.empty());
    CHECK(!donut::tests::ExecuteQueued(std::string(ConsoleManager::maximumCommandLength + 1, 'a')).status);
    std::string excessiveArguments = "testCaptureArguments";
    for (size_t index = 0; index < 256; ++index)
    {
        excessiveArguments += " value";
    }
    CHECK(!donut::tests::ExecuteQueued(excessiveArguments).status && executions == beforeInvalid);
    std::string excessiveCommands;
    for (size_t index = 0; index <= ConsoleManager::maximumCommandsPerSubmission; ++index)
    {
        excessiveCommands += "testCaptureArguments;";
    }
    CHECK(!donut::tests::ExecuteQueued(excessiveCommands).status && executions == beforeInvalid);
}

void TestAssignmentsAndBuiltIns()
{
    ConsoleVariable text("testTextValue", "default", ConsoleVariableFlags::String, "Text description.");
    ConsoleVariable integer("testIntegerValue", "12", ConsoleVariableFlags::Integer);
    ConsoleVariable boolean("testBooleanValue", "false", ConsoleVariableFlags::Boolean);
    ConsoleVariable readOnly("testReadOnlyValue", "1", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly);
    CHECK(donut::tests::ExecuteQueued("testTextValue \"  exact  whitespace  \"").status);
    CHECK(text.GetString() == "  exact  whitespace  " && text.GetState().setby == VariableState::DonutConsole);
    CHECK(donut::tests::ExecuteQueued("set testTextValue ''").status && text.GetString().empty());
    CHECK(donut::tests::ExecuteQueued("set testIntegerValue 23").status && integer.GetInteger() == 23);
    CHECK(!donut::tests::ExecuteQueued("set testIntegerValue 23garbage").status && integer.GetInteger() == 23);
    CHECK(!donut::tests::ExecuteQueued("set missingVariable 42").status);
    CHECK(!donut::tests::ExecuteQueued("set help hello").status);
    CHECK(!donut::tests::ExecuteQueued("testReadOnlyValue 2").status && readOnly.GetInteger() == 1);
    CHECK(donut::tests::ExecuteQueued("toggle testBooleanValue").status && boolean.GetBoolean());
    CHECK(!donut::tests::ExecuteQueued("toggle testIntegerValue").status && integer.GetInteger() == 23);
    CHECK(donut::tests::ExecuteQueued("reset testTextValue").status && text.GetString() == "default");
    CHECK(!donut::tests::ExecuteQueued("reset testReadOnlyValue").status);
    cvarFloat3 vector("testVectorValue", "Legacy vector.", donut::math::float3(0.0f));
    CHECK(donut::tests::ExecuteQueued("testVectorValue 1 2 3").status);
    CHECK(donut::math::all(vector.GetValue() == donut::math::float3(1.0f, 2.0f, 3.0f)));
    const auto integerList = donut::tests::ExecuteQueued("listConsoleVariables test --type integer");
    CHECK(integerList.status && integerList.output.find("testIntegerValue") != std::string::npos);
    CHECK(integerList.output.find("testTextValue") == std::string::npos && integerList.output.find("testVectorValue") == std::string::npos);
    CHECK(integerList.output.find("default 12") != std::string::npos && integerList.output.find("[read-only]") != std::string::npos);
    CHECK(!donut::tests::ExecuteQueued("listConsoleVariables --type").status);
    CHECK(!donut::tests::ExecuteQueued("listConsoleVariables --type nonsense").status);
    CHECK(donut::tests::ExecuteQueued("listConsoleCommands ech").output.find("echo") != std::string::npos);
    CHECK(donut::tests::ExecuteQueued("help --list testText.*").output == "testTextValue\n");
}

void TestCaseInsensitiveCompletion()
{
    Interpreter interpreter;
    ConsoleVariable variable("caseCompletionVariable", "31", ConsoleVariableFlags::Integer,
        "Preserve the registered variable description.\nIncluding this second line.");
    ConsoleVariable boolean("caseCompletionBoolean", "true", ConsoleVariableFlags::Boolean);
    ConsoleVariable literal("caseCompletion[Literal]", "text", ConsoleVariableFlags::String);
    Command::Args observedArguments;
    std::string observedSuggestionInput;
    size_t observedSuggestionCursor = 0;
    ScopedCommandRegistration command("caseCompletionCommand", "Preserve the registered command description.",
        [&](const Command::Args& arguments)
        {
            observedArguments = arguments;
            return Command::Result{ true, {} };
        },
        [&](std::string_view input, size_t cursorPosition)
        {
            observedSuggestionInput = input;
            observedSuggestionCursor = cursorPosition;
            return std::vector<std::string>{ "Hello World", "HELLO;Again", "Hello[Literal]", "Caf\xC3\xA9", "Unrelated" };
        });

    const auto checkCompletion = [&](const std::string& input, const std::string& expected)
    {
        const auto completion = interpreter.Complete(input, input.size());
        CHECK(completion.candidates.size() == 1);
        CHECK(completion.candidates.front().text == expected);
        CHECK(completion.candidates.front().replacement == Interpreter::EncodeArgument(expected));
        if (const auto* object = ConsoleManager::Get().FindObject(expected))
        {
            CHECK(completion.candidates.front().description == GetObjectDescription(*object));
        }
    };
    for (const std::string& prefix : { "casecompletionvar", "CASECOMPLETIONVAR", "CaSeCoMpLeTiOnVaR" })
    {
        checkCompletion(prefix, variable.GetName());
    }
    for (const std::string& prefix : { "casecompletioncom", "CASECOMPLETIONCOM", "CaSeCoMpLeTiOnCoM" })
    {
        checkCompletion(prefix, "caseCompletionCommand");
    }
    for (const std::string& builtIn : { "set", "reset", "help" })
    {
        checkCompletion(builtIn + " CASECOMPLETIONVAR", variable.GetName());
    }
    checkCompletion("toggle CaSeCoMpLeTiOn", boolean.GetName());
    const std::string floatPrefix = "listConsoleVariables --type FLO";
    const auto floatTypes = interpreter.Complete(floatPrefix, floatPrefix.size());
    CHECK(floatTypes.candidates.size() == 4);
    for (const std::string& expected : { "float", "float2", "float3", "float4" })
    {
        CHECK(std::any_of(floatTypes.candidates.begin(), floatTypes.candidates.end(), [&](const auto& candidate)
        {
            return candidate.text == expected && candidate.replacement == Interpreter::EncodeArgument(expected);
        }));
    }
    checkCompletion("CASECOMPLETION[", literal.GetName());
    CHECK(interpreter.Complete("caseCompletion.*", 16).candidates.empty());
    CHECK(interpreter.Suggest("CASECOMPLETIONCOM", 17) == std::vector<std::string>{ "caseCompletionCommand" });

    const std::string partial = "caseCompletionCommand \"hELLo";
    const auto suggestions = interpreter.Complete(partial, partial.size());
    CHECK(observedSuggestionInput == partial && observedSuggestionCursor == partial.size());
    CHECK(suggestions.candidates.size() == 3);
    CHECK(suggestions.prefix == "hELLo" && observedArguments.empty());
    for (const auto& candidate : suggestions.candidates)
    {
        const auto result = donut::tests::ExecuteQueued(partial.substr(0, suggestions.replacementBegin) + candidate.replacement);
        CHECK(result.status && observedArguments.size() == 2 && observedArguments[1] == candidate.text);
    }
    checkCompletion("caseCompletionCommand hELLo[", "Hello[Literal]");
    checkCompletion("caseCompletionCommand caf\xC3\xA9", "Caf\xC3\xA9");
    const std::string differentBytes = "caseCompletionCommand caf\xC3\x89";
    CHECK(interpreter.Complete(differentBytes, differentBytes.size()).candidates.empty());

    CHECK(ConsoleManager::Get().GetObjects("CASECOMPLETION").empty());
    CHECK(!donut::tests::ExecuteQueued("CASECOMPLETIONVARIABLE").status);
    CHECK(!donut::tests::ExecuteQueued("CASECOMPLETIONCOMMAND").status);
    CHECK(!donut::tests::ExecuteQueued("set CASECOMPLETIONVARIABLE 99").status);
    CHECK(variable.GetInteger() == 31);
}

void TestDescriptionsAndCompletion()
{
    Interpreter interpreter;
    ConsoleVariable described("testDescriptionValue", "31", ConsoleVariableFlags::Integer,
        "First description line.\nSecond description line with more details.");
    const auto query = donut::tests::ExecuteQueued("testDescriptionValue");
    CHECK(query.status && query.output.find("31 (integer)") != std::string::npos);
    CHECK(query.output.find(described.GetDescription()) != std::string::npos);
    CHECK(!described.IsModified());
    const auto completion = interpreter.Complete("testDes", 7);
    CHECK(completion.candidates.size() == 1 && completion.candidates.front().variableCandidate);
    CHECK(completion.candidates.front().text == described.GetName());
    CHECK(completion.candidates.front().description == described.GetDescription());
    CHECK(completion.replacementBegin == 0 && completion.replacementEnd == 7 && completion.prefix == "testDes");
    const uint64_t revision = completion.registryRevision;
    described.SetDescription(std::string(500, 'd') + "\nUpdated description.");
    const auto updated = interpreter.Complete("testDes", 7);
    CHECK(updated.registryRevision > revision && updated.candidates.front().description == described.GetDescription());
    CHECK(donut::tests::ExecuteQueued("testDescriptionValue").output.find(described.GetDescription()) != std::string::npos);
    CHECK(described.Assign("32"));
    const auto changedValue = interpreter.Complete("testDes", 7);
    CHECK(changedValue.registryRevision > updated.registryRevision);
    CHECK(described.Assign("32"));
    CHECK(interpreter.Complete("testDes", 7).registryRevision == changedValue.registryRevision);
    described.SetReadOnly(true);
    const auto changedFlags = interpreter.Complete("testDes", 7).registryRevision;
    CHECK(changedFlags > changedValue.registryRevision);
    described.SetReadOnly(true);
    CHECK(interpreter.Complete("testDes", 7).registryRevision == changedFlags);
    described.SetReadOnly(false);
    described.SetDescription(" \t\n");
    CHECK(interpreter.Complete("testDes", 7).candidates.front().description == "No description available.");
    CHECK(donut::tests::ExecuteQueued("testDescriptionValue").output.find("No description available.") != std::string::npos);

    const std::string middle = "set testDesWrong suffix";
    const auto replacement = interpreter.Complete(middle, 11);
    CHECK(replacement.candidates.size() == 1 && replacement.replacementBegin == 4);
    CHECK(replacement.replacementEnd == middle.find(' ', 4));
    CHECK(middle.substr(0, replacement.replacementBegin) + replacement.candidates.front().replacement
        + middle.substr(replacement.replacementEnd) == "set testDescriptionValue suffix");
    CHECK(!interpreter.Complete("", 0).candidates.empty());
    CHECK(interpreter.Complete("testDoesNotExist", 16).candidates.empty());
    CHECK(interpreter.Complete("echo", 100).candidates.empty());
    ConsoleVariable literal("testLiteral[entry]", "text", ConsoleVariableFlags::String);
    CHECK(interpreter.Complete("testLiteral[", 12).candidates.size() == 1);
    ConsoleVariable boolean("testCompletionBoolean", "true", ConsoleVariableFlags::Boolean);
    ConsoleVariable integer("testCompletionInteger", "2", ConsoleVariableFlags::Integer);
    const auto toggle = interpreter.Complete("toggle testCompletion", 21);
    CHECK(toggle.candidates.size() == 1 && toggle.candidates.front().text == "testCompletionBoolean");
    CHECK(interpreter.Complete("set testCompletion", 18).candidates.size() == 2);
    CHECK(interpreter.Complete("help testCompletion", 19).candidates.size() == 2);
    CHECK(interpreter.Complete("echo previous; testDes", 22).candidates.size() == 1);
    const auto beforeRemoval = interpreter.Complete("testTemporary", 13).registryRevision;
    {
        ConsoleVariable temporary("testTemporaryValue", "0", ConsoleVariableFlags::Integer);
        CHECK(interpreter.Complete("testTemporary", 13).candidates.size() == 1);
    }
    const auto afterRemoval = interpreter.Complete("testTemporary", 13);
    CHECK(afterRemoval.registryRevision > beforeRemoval && afterRemoval.candidates.empty());
    Command::Args observed;
    ScopedCommandRegistration suggested("testArgumentSuggestion", "Custom arguments.",
        [&](const Command::Args& arguments)
    {
        observed = arguments;
        return Command::Result{ true, {} };
    },
        [](std::string_view, size_t)
    {
        return std::vector<std::string>{ "hello world", "hello;again" };
    });
    const std::string partial = "testArgumentSuggestion \"hello";
    const auto arguments = interpreter.Complete(partial, partial.size());
    CHECK(arguments.candidates.size() == 2);
    const std::string accepted = partial.substr(0, arguments.replacementBegin) + arguments.candidates[0].replacement;
    CHECK(observed.empty());
    CHECK(donut::tests::ExecuteQueued(accepted).status);
    CHECK(observed.size() == 2 && observed[1] == arguments.candidates[0].text);
}
}

int main()
{
    donut::log::SetCallback([](donut::log::Severity, const char*)
    {
    });
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        CHECK(donut::engine::console::ConsoleManager::Get().SetExecutionModeDefault(
            donut::engine::console::ConsoleExecutionMode::Queued));
        TestTokenization();
        TestAssignmentsAndBuiltIns();
        TestCaseInsensitiveCompletion();
        TestDescriptionsAndCompletion();
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
