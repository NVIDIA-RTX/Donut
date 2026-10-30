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

#include <donut/core/log.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/tests/ConsoleTestUtils.h>
#include <donut/tests/utils.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
class VariableSnapshot
{
public:
    explicit VariableSnapshot(const ConsoleVariable& variable)
        : m_text(variable.GetString())
        , m_state(variable.GetState())
        , m_unsignedValue(variable.GetUnsignedInteger())
        , m_integerValue(variable.GetInteger())
        , m_floatValue(variable.GetFloat())
        , m_booleanValue(variable.GetBoolean())
        , m_unsignedValid(variable.HasUnsignedIntegerValue())
        , m_integerValid(variable.HasIntegerValue())
        , m_floatValid(variable.HasFloatValue())
        , m_booleanValid(variable.HasBooleanValue())
        , m_modified(variable.IsModified())
        , m_commandLineAssigned(variable.WasSetFromCommandLine())
        , m_revision(ConsoleManager::Get().GetRegistryRevision())
    {
    }

    void CheckUnchanged(const ConsoleVariable& variable) const
    {
        CHECK(variable.GetString() == m_text);
        CHECK(variable.GetState() == m_state);
        CHECK(variable.GetUnsignedInteger() == m_unsignedValue);
        CHECK(variable.GetInteger() == m_integerValue);
        CHECK(variable.GetFloat() == m_floatValue);
        CHECK(variable.GetBoolean() == m_booleanValue);
        CHECK(variable.HasUnsignedIntegerValue() == m_unsignedValid);
        CHECK(variable.HasIntegerValue() == m_integerValid);
        CHECK(variable.HasFloatValue() == m_floatValid);
        CHECK(variable.HasBooleanValue() == m_booleanValid);
        CHECK(variable.IsModified() == m_modified);
        CHECK(variable.WasSetFromCommandLine() == m_commandLineAssigned);
        CHECK(ConsoleManager::Get().GetRegistryRevision() == m_revision);
    }

private:
    std::string m_text;
    VariableState m_state;
    uint32_t m_unsignedValue;
    int m_integerValue;
    float m_floatValue;
    bool m_booleanValue;
    bool m_unsignedValid;
    bool m_integerValid;
    bool m_floatValid;
    bool m_booleanValid;
    bool m_modified;
    bool m_commandLineAssigned;
    uint64_t m_revision;
};

void TestValuesAndViews()
{
    ConsoleVariable variable("testUintViews", "0", ConsoleVariableFlags::UnsignedInteger);
    Variable& base = variable;
    CHECK(variable.GetDeclaredType() == VariableType::TYPE_UINT);
    CHECK(variable.GetFlags() == ConsoleVariableFlags::UnsignedInteger);
    CHECK(base.IsUint() && !base.IsInt() && !base.IsFloat());
    CHECK(variable.HasUnsignedIntegerValue() && base.GetUint() == 0);
    CHECK(variable.HasIntegerValue() && variable.GetInteger() == 0);
    CHECK(variable.HasFloatValue() && variable.GetFloat() == 0.0f);
    CHECK(variable.HasBooleanValue() && !variable.GetBoolean());
    CHECK(!variable.IsModified());

    constexpr uint32_t maximum = std::numeric_limits<uint32_t>::max();
    constexpr uint32_t signedMaximum = static_cast<uint32_t>(std::numeric_limits<int>::max());
    CHECK(variable.AssignUnsignedInteger(signedMaximum));
    CHECK(variable.HasIntegerValue() && variable.GetInteger() == std::numeric_limits<int>::max());
    CHECK(variable.AssignUnsignedInteger(signedMaximum + 1));
    CHECK(variable.GetUnsignedInteger() == signedMaximum + 1);
    CHECK(!variable.HasIntegerValue() && variable.GetInteger() == 0);
    CHECK(variable.AssignUnsignedInteger(maximum));
    CHECK(base.GetUint() == maximum && variable.GetString() == "4294967295");
    CHECK(variable.GetFloat() == static_cast<float>(maximum));
    CHECK(variable.GetBoolean() && !variable.HasIntegerValue());
    base.SetUint(17, VariableState::DonutIni);
    CHECK(variable.GetUnsignedInteger() == 17 && variable.GetState().setby == VariableState::DonutIni);
    CHECK(variable.Assign(" +0042 "));
    CHECK(variable.GetUnsignedInteger() == 42 && variable.GetString() == " +0042 ");
    CHECK(variable.AssignInteger(19) && variable.GetUnsignedInteger() == 19);
    CHECK(variable.AssignFloat(20.0f) && variable.GetUnsignedInteger() == 20);
    CHECK(variable.AssignBoolean(true) && variable.GetUnsignedInteger() == 1);
    CHECK(variable.ResetToDefault() && base.GetUint() == 0);
}

void TestConversionBoundaries()
{
    ConsoleVariable integer("testUintIntegerView", "-1", ConsoleVariableFlags::Integer);
    CHECK(!integer.HasUnsignedIntegerValue() && integer.GetUnsignedInteger() == 0);
    CHECK(integer.AssignInteger(0));
    CHECK(integer.HasUnsignedIntegerValue() && integer.GetUnsignedInteger() == 0);
    CHECK(integer.AssignInteger(std::numeric_limits<int>::max()));
    CHECK(integer.GetUnsignedInteger() == static_cast<uint32_t>(std::numeric_limits<int>::max()));
    const VariableSnapshot integerSnapshot(integer);
    CHECK(!integer.AssignUnsignedInteger(std::numeric_limits<uint32_t>::max()));
    integerSnapshot.CheckUnchanged(integer);

    ConsoleVariable floating("testUintFloatView", "4294967296", ConsoleVariableFlags::Float);
    CHECK(!floating.HasUnsignedIntegerValue() && floating.GetUnsignedInteger() == 0);
    const float belowUnsignedLimit = std::nextafter(4294967296.0f, 0.0f);
    CHECK(floating.AssignFloat(belowUnsignedLimit));
    CHECK(floating.HasUnsignedIntegerValue());
    CHECK(floating.GetUnsignedInteger() == 4294967040u);
    CHECK(floating.AssignFloat(-1.0f));
    CHECK(!floating.HasUnsignedIntegerValue() && floating.GetUnsignedInteger() == 0);
    CHECK(floating.AssignFloat(-0.5f));
    CHECK(floating.HasUnsignedIntegerValue() && floating.GetUnsignedInteger() == 0);
    CHECK(floating.AssignFloat(3.75f));
    CHECK(floating.HasUnsignedIntegerValue() && floating.GetUnsignedInteger() == 3);

    ConsoleVariable boolean("testUintBooleanView", "true", ConsoleVariableFlags::Boolean);
    CHECK(boolean.HasUnsignedIntegerValue() && boolean.GetUnsignedInteger() == 1);
    CHECK(boolean.AssignBoolean(false));
    CHECK(boolean.HasUnsignedIntegerValue() && boolean.GetUnsignedInteger() == 0);

    ConsoleVariable string("testUintStringView", "4294967295", ConsoleVariableFlags::String);
    CHECK(string.HasUnsignedIntegerValue());
    CHECK(string.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max());
    CHECK(string.Assign("-1"));
    CHECK(!string.HasUnsignedIntegerValue() && string.GetUnsignedInteger() == 0);
    CHECK(string.Assign("1.0"));
    CHECK(!string.HasUnsignedIntegerValue());
    CHECK(string.Assign(" +0042 "));
    CHECK(string.HasUnsignedIntegerValue() && string.GetUnsignedInteger() == 42);
    CHECK(string.GetString() == " +0042 ");
}

void TestInvalidAssignmentsAreAtomic()
{
    ConsoleVariable variable("testUintInvalid", "4294967295", ConsoleVariableFlags::UnsignedInteger);
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const std::vector<std::string> invalidValues = { "", " ", "-1", "-0", "+-1", "--1", "++1", "+",
        "1.0", "1e2", "4294967296", "18446744073709551616", "1tail", "0x10", "1,2", "1 2",
        "nan", "inf", "-inf", std::string("1\0tail", 6) };
    for (const auto& text : invalidValues)
    {
        const VariableSnapshot snapshot(variable);
        std::string diagnostic;
        CHECK(!variable.Assign(text, VariableState::DonutConsole, &diagnostic));
        CHECK(diagnostic.find("uint") != std::string::npos);
        snapshot.CheckUnchanged(variable);
        CHECK(callbacks == 0);
    }
    const VariableSnapshot snapshot(variable);
    CHECK(!variable.AssignInteger(-1));
    CHECK(!variable.AssignFloat(1.5f));
    CHECK(!variable.AssignFloat(std::numeric_limits<float>::infinity()));
    CHECK(!variable.AssignFloat(std::numeric_limits<float>::quiet_NaN()));
    snapshot.CheckUnchanged(variable);
    CHECK(callbacks == 0);
}

void TestSemanticNoOpsAndPrecision()
{
    ConsoleVariable variable("testUintNoOp", " +0005 ", ConsoleVariableFlags::UnsignedInteger);
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(&changed == &variable);
        CHECK(variable.IsModified());
        ++callbacks;
    });
    for (auto origin : { VariableState::DonutCode, VariableState::DonutIni, VariableState::DonutConsole })
    {
        const VariableSnapshot snapshot(variable);
        CHECK(variable.Assign("5", origin));
        CHECK(variable.AssignUnsignedInteger(5, origin));
        snapshot.CheckUnchanged(variable);
        CHECK(callbacks == 0);
    }
    CHECK(variable.Assign("16777216", VariableState::DonutConsole));
    variable.ClearModified();
    const auto previousFloat = variable.GetFloat();
    CHECK(variable.Assign("16777217", VariableState::DonutIni));
    CHECK(variable.GetUnsignedInteger() == 16777217u && variable.GetFloat() == previousFloat);
    CHECK(callbacks == 2 && variable.IsModified());
    CHECK(variable.GetState().setby == VariableState::DonutIni);
    CHECK(variable.AssignUnsignedInteger(std::numeric_limits<uint32_t>::max()));
    variable.ClearModified();
    const auto maximumFloat = variable.GetFloat();
    CHECK(variable.AssignUnsignedInteger(std::numeric_limits<uint32_t>::max() - 1));
    CHECK(variable.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max() - 1);
    CHECK(variable.GetFloat() == maximumFloat && !variable.HasIntegerValue());
    CHECK(callbacks == 4 && variable.IsModified());
    const VariableSnapshot modifiedSnapshot(variable);
    CHECK(variable.Assign(" +04294967294 ", VariableState::DonutConsole));
    modifiedSnapshot.CheckUnchanged(variable);
    CHECK(callbacks == 4);
}

void TestRangesAndPermissions(std::vector<std::string>& logs)
{
    ConsoleVariable bounded("testUintRange", "4294967295", ConsoleVariableFlags::UnsignedInteger,
        "Unsigned range.", 10, 20);
    CHECK(bounded.GetUnsignedInteger() == 20 && bounded.GetDefaultValueAsString() == "20");
    CHECK(!bounded.IsModified());
    CHECK(bounded.AssignUnsignedInteger(0) && bounded.GetUnsignedInteger() == 10);
    bounded.ClearModified();
    const VariableSnapshot endpoint(bounded);
    CHECK(bounded.Assign(" +0000 ", VariableState::DonutIni));
    endpoint.CheckUnchanged(bounded);
    CHECK(!bounded.Assign("-1") && !bounded.Assign("4294967296"));
    endpoint.CheckUnchanged(bounded);
    CHECK(bounded.Assign(" +0015 ") && bounded.GetString() == " +0015 ");
    CHECK(bounded.ResetToDefault() && bounded.GetUnsignedInteger() == 20);

    ConsoleVariable upper("testUintUpperRange", "0", ConsoleVariableFlags::UnsignedInteger,
        "Upper unsigned endpoint.", std::nullopt, 4294967294.0);
    CHECK(upper.AssignUnsignedInteger(std::numeric_limits<uint32_t>::max()));
    CHECK(upper.GetUnsignedInteger() == 4294967294u && upper.GetString() == "4294967294");
    ConsoleVariable lower("testUintLowerRange", "0", ConsoleVariableFlags::UnsignedInteger,
        "Lower unsigned endpoint.", 4294967294.0);
    CHECK(lower.GetUnsignedInteger() == 4294967294u);
    CHECK(lower.AssignUnsignedInteger(std::numeric_limits<uint32_t>::max()));
    CHECK(lower.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max());

    ConsoleVariable protectedValue("testUintReadOnly", "7",
        ConsoleVariableFlags::UnsignedInteger | ConsoleVariableFlags::ReadOnly);
    CHECK(HasConsoleVariableFlags(protectedValue.GetFlags(), ConsoleVariableFlags::UnsignedInteger));
    CHECK(HasConsoleVariableFlags(protectedValue.GetFlags(), ConsoleVariableFlags::ReadOnly));
    const VariableSnapshot protectedSnapshot(protectedValue);
    for (auto origin : { VariableState::DonutCode, VariableState::DonutIni, VariableState::DonutConsole })
    {
        CHECK(!protectedValue.AssignUnsignedInteger(8, origin));
        CHECK(logs.empty());
        CHECK(!protectedValue.ResetToDefault(origin));
        if (origin != VariableState::DonutConsole)
        {
            CHECK(logs.size() == 1);
            CHECK(logs.front() == "Console variable 'testUintReadOnly' is read-only or protected for this change origin.");
            logs.clear();
        }
        CHECK(logs.empty());
        protectedSnapshot.CheckUnchanged(protectedValue);
    }
}

void TestConsoleIntegration(bool compatibility)
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable variable("testUintConsoleValue", "12", ConsoleVariableFlags::UnsignedInteger,
        "An unsigned console variable.");
    ConsoleVariable signedValue("testUintConsoleSigned", "-3", ConsoleVariableFlags::Integer);
    // Exercise an existing legacy declaration alongside the new unsigned variable.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    cvarInt legacy("testUintConsoleLegacy", "Existing signed declaration.", 4);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    const auto variables = manager.GetVariables(ConsoleVariableFlags::UnsignedInteger,
        ConsoleVariableFlags::None, "testUintConsole");
    CHECK(variables.size() == 1 && variables.front() == &variable);
    CHECK(donut::tests::ExecuteQueued("set testUintConsoleValue 4294967295").status);
    CHECK(variable.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max());
    const auto query = donut::tests::ExecuteQueued("testUintConsoleValue");
    CHECK(query.status && query.output.find("4294967295 (uint)") != std::string::npos);
    const auto listed = donut::tests::ExecuteQueued("listConsoleVariables testUintConsole --type uint");
    CHECK(listed.status && listed.output.find("testUintConsoleValue (uint)") != std::string::npos);
    CHECK(listed.output.find("default 12") != std::string::npos);
    CHECK(listed.output.find(signedValue.GetName()) == std::string::npos);
    CHECK(listed.output.find(legacy.GetName()) == std::string::npos);
    const VariableSnapshot snapshot(variable);
    const auto invalid = donut::tests::ExecuteQueued("testUintConsoleValue -1");
    CHECK(!invalid.status && invalid.output.find("declared type: uint") != std::string::npos);
    snapshot.CheckUnchanged(variable);
    CHECK(donut::tests::ExecuteQueued("reset testUintConsoleValue").status);
    CHECK(variable.GetUnsignedInteger() == 12);
    CHECK(donut::tests::ExecuteQueued("testUintConsoleLegacy 9").status && legacy.GetValue() == 9);

    Interpreter interpreter;
    const std::string typePrefix = "listConsoleVariables --type UI";
    const auto completion = interpreter.Complete(typePrefix, typePrefix.size());
    const auto candidate = std::find_if(completion.candidates.begin(), completion.candidates.end(), [](const auto& entry)
    {
        return entry.text == "uint";
    });
    CHECK(candidate != completion.candidates.end());
    CHECK(donut::tests::ExecuteQueued(typePrefix.substr(0, completion.replacementBegin)
        + candidate->replacement).status);
    if (compatibility)
    {
        // Compatibility mode must retain the immediate interpreter entry point.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        CHECK(interpreter.Execute("testUintConsoleValue 2147483648").status);
        CHECK(variable.GetUnsignedInteger() == 2147483648u);
        CHECK(interpreter.Execute("testUintConsoleValue").output == "2147483648");
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    }
}

void TestStartupAssignments(std::vector<std::string>& logs)
{
    auto& manager = ConsoleManager::Get();
    const auto initializationFlags = ConsoleVariableFlags::UnsignedInteger | ConsoleVariableFlags::InitializationOnly;
    ConsoleVariable changed("testUintStartupChanged", "1", initializationFlags);
    ConsoleVariable mutableValue("testUintStartupMutable", "2", ConsoleVariableFlags::UnsignedInteger);
    ConsoleVariable unchanged("testUintStartupNoOp", " +0005 ", initializationFlags);
    ConsoleVariable clamped("testUintStartupClamped", "20", initializationFlags, "", 10, 20);
    ConsoleVariable protectedValue("testUintStartupProtected", "7",
        ConsoleVariableFlags::UnsignedInteger | ConsoleVariableFlags::ReadOnly);
    ConsoleVariable invalid("testUintStartupInvalid", "9", initializationFlags);
    ConsoleVariable following("testUintStartupFollowing", "10", initializationFlags);
    size_t changedCallbacks = 0;
    size_t noOpCallbacks = 0;
    changed.SetOnChangeCallback([&](Variable& value)
    {
        CHECK(&value == &changed && changed.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max());
        CHECK(changed.WasSetFromCommandLine() && changed.GetState().setby == VariableState::DonutCommandLine);
        ++changedCallbacks;
    });
    unchanged.SetOnChangeCallback([&](Variable&)
    {
        ++noOpCallbacks;
    });
    clamped.SetOnChangeCallback([&](Variable&)
    {
        ++noOpCallbacks;
    });
    std::string diagnostic;
    std::string output;
    CHECK(manager.ApplyStartupArguments({ "+testUintStartupChanged", "4294967295",
        "+testUintStartupMutable", "2147483648", "+testUintStartupNoOp", "5",
        "+testUintStartupClamped", "4294967295", "+testUintStartupProtected", "8",
        "+testUintStartupInvalid", "4294967296", "+testUintStartupFollowing", "12" }, &diagnostic, &output));
    CHECK(output.empty());
    CHECK(diagnostic.find("testUintStartupProtected") != std::string::npos);
    CHECK(diagnostic.find("testUintStartupInvalid") != std::string::npos);
    CHECK(changed.GetUnsignedInteger() == std::numeric_limits<uint32_t>::max() && changedCallbacks == 1);
    CHECK(mutableValue.GetUnsignedInteger() == 2147483648u && mutableValue.WasSetFromCommandLine());
    CHECK(unchanged.GetString() == " +0005 " && !unchanged.IsModified() && unchanged.WasSetFromCommandLine());
    CHECK(clamped.GetString() == "20" && !clamped.IsModified() && clamped.WasSetFromCommandLine());
    CHECK(unchanged.GetState().setby == VariableState::DonutCode && clamped.GetState().setby == VariableState::DonutCode);
    CHECK(noOpCallbacks == 0);
    CHECK(protectedValue.GetUnsignedInteger() == 7 && !protectedValue.WasSetFromCommandLine());
    CHECK(invalid.GetUnsignedInteger() == 9 && !invalid.WasSetFromCommandLine());
    CHECK(following.GetUnsignedInteger() == 12 && following.WasSetFromCommandLine());
    const VariableSnapshot snapshot(changed);
    CHECK(!changed.AssignUnsignedInteger(0));
    CHECK(!changed.AssignUnsignedInteger(0, VariableState::DonutCommandLine));
    CHECK(logs.empty());
    CHECK(!changed.ResetToDefault());
    CHECK(logs.size() == 1);
    CHECK(logs.front() == "Console variable 'testUintStartupChanged' is initialization-only; use its startup command-line argument.");
    logs.clear();
    const auto runtime = donut::tests::ExecuteQueued("testUintStartupChanged 3");
    CHECK(!runtime.status && runtime.output.find("initialization-only") != std::string::npos);
    snapshot.CheckUnchanged(changed);
    CHECK(mutableValue.AssignUnsignedInteger(0));
    CHECK(mutableValue.WasSetFromCommandLine() && mutableValue.GetState().setby == VariableState::DonutCode);
    CHECK(mutableValue.ResetToDefault() && mutableValue.GetUnsignedInteger() == 2);
}
}

int main(int argumentCount, char** arguments)
{
    std::vector<std::string> logs;
    donut::log::SetCallback([&](donut::log::Severity, const char* text)
    {
        logs.emplace_back(text);
    });
    int exitCode = 0;
    try
    {
        CHECK(argumentCount <= 2);
        const std::string scenario = argumentCount == 2 ? arguments[1] : "queued";
        CHECK(scenario == "queued" || scenario == "compatibility"
            || scenario == "startup" || scenario == "startup-compatibility");
        const bool compatibility = scenario == "compatibility" || scenario == "startup-compatibility";
        auto& manager = ConsoleManager::Get();
        CHECK(manager.InitializeProcessingThread());
        CHECK(manager.SetExecutionModeDefault(compatibility ? ConsoleExecutionMode::Compatibility : ConsoleExecutionMode::Queued));
        if (scenario == "startup" || scenario == "startup-compatibility")
        {
            TestStartupAssignments(logs);
        }
        else
        {
            TestValuesAndViews();
            TestConversionBoundaries();
            TestInvalidAssignmentsAreAtomic();
            TestSemanticNoOpsAndPrecision();
            TestRangesAndPermissions(logs);
            TestConsoleIntegration(compatibility);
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
