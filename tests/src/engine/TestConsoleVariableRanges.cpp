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

#include <chrono>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>

using namespace donut::engine;
using namespace donut::engine::console;

ConsoleVariable g_globallyDefinedRangedVariable("testGlobalRangedVariable", "100", ConsoleVariableFlags::Integer,
    "A global variable with optional bounds.", 0, 10);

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
                / ("donut-console-ranges-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate))
            {
                m_directory = candidate;
                return;
            }
        }
        throw std::runtime_error("Could not create a unique console range test directory.");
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

private:
    std::filesystem::path m_directory;
};

void CheckNumericViews(const ConsoleVariable& variable, int integerValue, float floatValue, bool booleanValue)
{
    CHECK(variable.HasIntegerValue() && variable.HasFloatValue() && variable.HasBooleanValue());
    CHECK(variable.GetInteger() == integerValue && variable.GetInt() == integerValue);
    CHECK(variable.GetFloat() == floatValue);
    CHECK(variable.GetBoolean() == booleanValue && variable.GetBool() == booleanValue);
    CHECK(variable.GetValueAsString() == variable.GetString());
}

void TestIntegerBoundsAndDefault()
{
    CHECK(ConsoleManager::Get().FindVariable("testGlobalRangedVariable") == &g_globallyDefinedRangedVariable);
    CHECK(g_globallyDefinedRangedVariable.GetInteger() == 10 && !g_globallyDefinedRangedVariable.IsModified());

    ConsoleVariable variable("testIntegerRange", "50", ConsoleVariableFlags::Integer, "Integer bounds.", -4, 10);
    CHECK(variable.GetString() == "10" && variable.GetDefaultValueAsString() == "10");
    CHECK(!variable.IsModified());
    CheckNumericViews(variable, 10, 10.0f, true);
    CHECK(variable.Assign("-100"));
    CHECK(variable.GetString() == "-4" && variable.IsModified());
    CheckNumericViews(variable, -4, -4.0f, true);
    CHECK(variable.Assign(" +0003 "));
    CHECK(variable.GetString() == " +0003 ");
    CheckNumericViews(variable, 3, 3.0f, true);
    CHECK(variable.AssignInteger(0));
    CheckNumericViews(variable, 0, 0.0f, false);
    CHECK(variable.AssignInteger(10) && variable.GetInteger() == 10);
    CHECK(variable.AssignInteger(-4) && variable.GetInteger() == -4);
    CHECK(variable.AssignInteger(100) && variable.GetInteger() == 10);
    CHECK(variable.AssignInteger(-100) && variable.GetInteger() == -4);
    CHECK(variable.ResetToDefault() && variable.GetString() == "10");

    ConsoleVariable unchangedDefault("testIntegerRangeDefault", " +0003 ", ConsoleVariableFlags::Integer,
        "Retain in-range default spelling.", -4, 10);
    CHECK(unchangedDefault.GetDefaultValueAsString() == " +0003 ");
    CHECK(unchangedDefault.AssignInteger(100));
    CHECK(unchangedDefault.ResetToDefault() && unchangedDefault.GetString() == " +0003 ");

    ConsoleVariable zeroEndpoint("testIntegerZeroEndpoint", "1", ConsoleVariableFlags::Integer, "Zero endpoint.", 0, 10);
    CHECK(zeroEndpoint.AssignInteger(-100));
    CheckNumericViews(zeroEndpoint, 0, 0.0f, false);
}

void TestFloatBoundsAndDefault()
{
    ConsoleVariable variable("testFloatRange", "-9", ConsoleVariableFlags::Float, "Float bounds.", -1.5, 2.75);
    CHECK(variable.GetString() == "-1.5" && variable.GetDefaultValueAsString() == "-1.5");
    CHECK(!variable.IsModified());
    CheckNumericViews(variable, -1, -1.5f, true);
    CHECK(variable.Assign("99"));
    CHECK(variable.GetString() == "2.75");
    CheckNumericViews(variable, 2, 2.75f, true);
    CHECK(variable.Assign(" +1.2500 ") && variable.GetString() == " +1.2500 ");
    CheckNumericViews(variable, 1, 1.25f, true);
    CHECK(variable.AssignFloat(-1.5f) && variable.GetFloat() == -1.5f);
    CHECK(variable.AssignFloat(2.75f) && variable.GetFloat() == 2.75f);
    CHECK(variable.AssignFloat(100.0f) && variable.GetFloat() == 2.75f);
    CHECK(variable.AssignFloat(-100.0f) && variable.GetFloat() == -1.5f);
    CHECK(variable.ResetToDefault() && variable.GetString() == "-1.5");

    ConsoleVariable unchangedDefault("testFloatRangeDefault", " +1.2500 ", ConsoleVariableFlags::Float,
        "Retain in-range default spelling.", -1.5, 2.75);
    CHECK(unchangedDefault.GetDefaultValueAsString() == " +1.2500 ");
    CHECK(unchangedDefault.AssignFloat(100.0f));
    CHECK(unchangedDefault.ResetToDefault() && unchangedDefault.GetString() == " +1.2500 ");

    ConsoleVariable zeroEndpoint("testFloatZeroEndpoint", "0.5", ConsoleVariableFlags::Float, "Zero endpoint.", 0, 1);
    CHECK(zeroEndpoint.AssignFloat(-100.0f));
    CheckNumericViews(zeroEndpoint, 0, 0.0f, false);

    ConsoleVariable roundedEndpoint("testFloatRoundedEndpoint", "1", ConsoleVariableFlags::Float,
        "Round decimal bounds to float precision.", 0.1, 20.0);
    CHECK(roundedEndpoint.AssignFloat(-100.0f));
    CheckNumericViews(roundedEndpoint, 0, 0.1f, true);
    const std::string& storedValue = roundedEndpoint.GetString();
    float reparsedValue = 0.0f;
    const auto conversion = std::from_chars(storedValue.data(), storedValue.data() + storedValue.size(), reparsedValue);
    CHECK(conversion.ec == std::errc() && conversion.ptr == storedValue.data() + storedValue.size());
    CHECK(reparsedValue == roundedEndpoint.GetFloat());
    CHECK(roundedEndpoint.Assign("1e20"));
    CheckNumericViews(roundedEndpoint, 20, 20.0f, true);
}

void TestUnboundedCompatibility()
{
    ConsoleVariable integer("testUnboundedInteger", " +003 ", ConsoleVariableFlags::Integer);
    CHECK(integer.GetString() == " +003 " && integer.GetDefaultValueAsString() == " +003 ");
    CHECK(integer.Assign(" -2147483648 ") && integer.GetString() == " -2147483648 ");
    CHECK(integer.GetInteger() == std::numeric_limits<int>::min());
    CHECK(integer.AssignInteger(std::numeric_limits<int>::max()));
    CHECK(integer.GetInteger() == std::numeric_limits<int>::max());
    ConsoleVariable floating("testUnboundedFloat", " +1.2500 ", ConsoleVariableFlags::Float);
    CHECK(floating.GetDefaultValueAsString() == " +1.2500 ");
    CHECK(floating.Assign(" -1.25e20 ") && floating.GetString() == " -1.25e20 ");
    CHECK(floating.GetFloat() == -1.25e20f && !floating.HasIntegerValue());
    CHECK(floating.AssignFloat(std::numeric_limits<float>::max()));
    CHECK(floating.GetFloat() == std::numeric_limits<float>::max());
    ConsoleVariable string("testUnboundedString", "anything", ConsoleVariableFlags::String);
    CHECK(string.Assign("any other string"));
    ConsoleVariable boolean("testUnboundedBoolean", "false", ConsoleVariableFlags::Boolean);
    CHECK(boolean.Assign("ON") && boolean.GetBoolean());
}

void CheckUnchangedAssignment(ConsoleVariable& variable, std::string_view value, VariableState::SetBy origin)
{
    const std::string original = variable.GetString();
    const auto state = variable.GetState();
    const bool modified = variable.IsModified();
    const int integerValue = variable.GetInteger();
    const float floatValue = variable.GetFloat();
    const bool booleanValue = variable.GetBoolean();
    const bool integerValid = variable.HasIntegerValue();
    const bool floatValid = variable.HasFloatValue();
    const bool booleanValid = variable.HasBooleanValue();
    const auto revision = ConsoleManager::Get().GetRegistryRevision();
    CHECK(variable.Assign(value, origin));
    CHECK(variable.GetString() == original && variable.GetState() == state && variable.IsModified() == modified);
    CHECK(variable.GetInteger() == integerValue && variable.GetFloat() == floatValue && variable.GetBoolean() == booleanValue);
    CHECK(std::signbit(variable.GetFloat()) == std::signbit(floatValue));
    CHECK(variable.HasIntegerValue() == integerValid && variable.HasFloatValue() == floatValid
        && variable.HasBooleanValue() == booleanValid);
    CHECK(ConsoleManager::Get().GetRegistryRevision() == revision);
}

void TestSemanticNoOps()
{
    const struct AssignmentCase
    {
        ConsoleVariableFlags flags;
        const char* initial;
        const char* equivalent;
        const char* changed;
        std::optional<double> minimum = std::nullopt;
        std::optional<double> maximum = std::nullopt;
    } cases[] = {
        { ConsoleVariableFlags::Integer, "3", " +0003 ", "4" },
        { ConsoleVariableFlags::Integer, "16777216", "+016777216", "16777217" },
        { ConsoleVariableFlags::Float, "1.25", " +1.2500e0 ", "1.5" },
        { ConsoleVariableFlags::Float, "1.25", "1.25000001", "1.5" },
        { ConsoleVariableFlags::Float, "-0", "+0.0", "1" },
        { ConsoleVariableFlags::Boolean, "true", " oN ", "false" },
        { ConsoleVariableFlags::Boolean, "false", "0", "true" },
        { ConsoleVariableFlags::Integer, "3", " +0003 ", "4", 0, 10 },
        { ConsoleVariableFlags::Float, "1.25", " +1.2500e0 ", "1.5", 0, 10 },
        { ConsoleVariableFlags::String, "1", "1", "01" }
    };
    for (const auto& test : cases)
    {
        ConsoleVariable variable("testSemanticNoOp", test.initial, test.flags, "", test.minimum, test.maximum);
        size_t callbacks = 0;
        variable.SetOnChangeCallback([&](Variable& changed)
        {
            ++callbacks;
            CHECK(&changed == &variable && variable.IsModified());
            CHECK(variable.GetString() == test.changed && variable.GetState().setby == VariableState::DonutConsole);
        });
        for (auto origin : { VariableState::DonutConsole, VariableState::DonutIni, VariableState::DonutCode })
        {
            CheckUnchangedAssignment(variable, test.equivalent, origin);
            CHECK(callbacks == 0);
        }
        const auto revision = ConsoleManager::Get().GetRegistryRevision();
        CHECK(variable.Assign(test.changed, VariableState::DonutConsole));
        CHECK(callbacks == 1 && variable.IsModified());
        CHECK(ConsoleManager::Get().GetRegistryRevision() == revision + 1);
        const std::string equivalent = variable.IsString() ? test.changed : " " + std::string(test.changed) + " ";
        CheckUnchangedAssignment(variable, equivalent, VariableState::DonutIni);
        CHECK(callbacks == 1);
    }
}

void TestEndpointNoOpsAndNotifications()
{
    ConsoleManager& manager = ConsoleManager::Get();
    ConsoleVariable integer("testIntegerRangeNotifications", "0", ConsoleVariableFlags::Integer, "", -10, 10);
    size_t integerChanges = 0;
    integer.SetOnChangeCallback([&](Variable& changed)
    {
        ++integerChanges;
        CHECK(&changed == &integer);
        CHECK(integer.GetInteger() >= -10 && integer.GetInteger() <= 10);
        CHECK(integer.GetFloat() == static_cast<float>(integer.GetInteger()));
    });
    const auto beforeChange = manager.GetRegistryRevision();
    CHECK(integer.Assign("99", VariableState::DonutConsole));
    CHECK(integerChanges == 1 && integer.IsModified() && manager.GetRegistryRevision() > beforeChange);
    integer.ClearModified();
    const auto afterChange = manager.GetRegistryRevision();
    CHECK(integer.AssignInteger(1000));
    CHECK(integer.Assign("9999", VariableState::DonutIni));
    CHECK(integerChanges == 1 && !integer.IsModified() && manager.GetRegistryRevision() == afterChange);
    CHECK(integer.GetState().setby == VariableState::DonutConsole && integer.GetString() == "10");

    CHECK(integer.Assign(" -0010 ", VariableState::DonutIni));
    integer.ClearModified();
    const auto formattedRevision = manager.GetRegistryRevision();
    CHECK(integer.Assign("-100", VariableState::DonutConsole));
    CHECK(integerChanges == 2 && !integer.IsModified() && manager.GetRegistryRevision() == formattedRevision);
    CHECK(integer.GetState().setby == VariableState::DonutIni && integer.GetString() == " -0010 ");

    ConsoleVariable floating("testFloatRangeNotifications", " +2.7500 ", ConsoleVariableFlags::Float, "", -1.5, 2.75);
    size_t floatChanges = 0;
    floating.SetOnChangeCallback([&](Variable& changed)
    {
        ++floatChanges;
        CHECK(&changed == &floating);
        CHECK(floating.GetFloat() >= -1.5f && floating.GetFloat() <= 2.75f);
    });
    const auto unchangedRevision = manager.GetRegistryRevision();
    CHECK(floating.Assign("99", VariableState::DonutConsole));
    CHECK(floating.AssignFloat(1000.0f, VariableState::DonutIni));
    CHECK(floatChanges == 0 && !floating.IsModified() && manager.GetRegistryRevision() == unchangedRevision);
    CHECK(floating.GetString() == " +2.7500 " && floating.GetState().setby == VariableState::DonutCode);
    CHECK(floating.Assign("-100", VariableState::DonutConsole));
    CHECK(floatChanges == 1 && floating.IsModified());
    floating.ClearModified();
    const auto lowerRevision = manager.GetRegistryRevision();
    CHECK(floating.AssignFloat(-1000.0f));
    CHECK(floatChanges == 1 && !floating.IsModified() && manager.GetRegistryRevision() == lowerRevision);
    CHECK(floating.GetState().setby == VariableState::DonutConsole);
}

void TestOneSidedBounds()
{
    ConsoleVariable integerMinimum("testIntegerMinimumOnly", "-99", ConsoleVariableFlags::Integer, "", -4);
    ConsoleVariable integerMaximum("testIntegerMaximumOnly", "99", ConsoleVariableFlags::Integer, "", std::nullopt, -2);
    ConsoleVariable floatMinimum("testFloatMinimumOnly", "-99", ConsoleVariableFlags::Float, "", -1.5);
    ConsoleVariable floatMaximum("testFloatMaximumOnly", "99", ConsoleVariableFlags::Float, "", std::nullopt, -0.25);
    CHECK(integerMinimum.GetInteger() == -4 && integerMinimum.GetDefaultValueAsString() == "-4");
    CHECK(integerMaximum.GetInteger() == -2 && integerMaximum.GetDefaultValueAsString() == "-2");
    CHECK(floatMinimum.GetFloat() == -1.5f && floatMinimum.GetDefaultValueAsString() == "-1.5");
    CHECK(floatMaximum.GetFloat() == -0.25f && floatMaximum.GetDefaultValueAsString() == "-0.25");

    CHECK(integerMinimum.AssignInteger(std::numeric_limits<int>::max()));
    CHECK(integerMinimum.GetInteger() == std::numeric_limits<int>::max());
    CHECK(integerMaximum.AssignInteger(std::numeric_limits<int>::min()));
    CHECK(integerMaximum.GetInteger() == std::numeric_limits<int>::min());
    CHECK(floatMinimum.AssignFloat(std::numeric_limits<float>::max()));
    CHECK(floatMinimum.GetFloat() == std::numeric_limits<float>::max());
    CHECK(floatMaximum.AssignFloat(-std::numeric_limits<float>::max()));
    CHECK(floatMaximum.GetFloat() == -std::numeric_limits<float>::max());

    CHECK(integerMinimum.ResetToDefault() && integerMinimum.GetInteger() == -4);
    CHECK(integerMaximum.ResetToDefault() && integerMaximum.GetInteger() == -2);
    CHECK(floatMinimum.ResetToDefault() && floatMinimum.GetFloat() == -1.5f);
    CHECK(floatMaximum.ResetToDefault() && floatMaximum.GetFloat() == -0.25f);
    CHECK(integerMinimum.Assign(" -004 ") && integerMinimum.GetString() == "-4");
    CHECK(floatMaximum.Assign(" -0.2500 ") && floatMaximum.GetString() == "-0.25");

    size_t changes = 0;
    for (ConsoleVariable* variable : { &integerMinimum, &integerMaximum, &floatMinimum, &floatMaximum })
    {
        variable->ClearModified();
        variable->SetOnChangeCallback([&](Variable&)
        {
            ++changes;
        });
    }
    const auto revision = ConsoleManager::Get().GetRegistryRevision();
    CHECK(integerMinimum.Assign("-100", VariableState::DonutConsole));
    CHECK(integerMaximum.Assign("100", VariableState::DonutConsole));
    CHECK(floatMinimum.Assign("-100", VariableState::DonutConsole));
    CHECK(floatMaximum.Assign("100", VariableState::DonutConsole));
    CHECK(changes == 0 && ConsoleManager::Get().GetRegistryRevision() == revision);
    CHECK(integerMinimum.GetString() == "-4" && floatMaximum.GetString() == "-0.25");
    for (ConsoleVariable* variable : { &integerMinimum, &integerMaximum, &floatMinimum, &floatMaximum })
    {
        CHECK(!variable->IsModified() && variable->GetState().setby == VariableState::DonutCode);
    }
    CheckNumericViews(integerMinimum, -4, -4.0f, true);
    CheckNumericViews(integerMaximum, -2, -2.0f, true);
    CheckNumericViews(floatMinimum, -1, -1.5f, true);
    CheckNumericViews(floatMaximum, 0, -0.25f, true);
}

void TestExplicitAbsentBounds()
{
    ConsoleVariable integer("testExplicitUnboundedInteger", " +003 ", ConsoleVariableFlags::Integer,
        "", std::nullopt, std::nullopt);
    ConsoleVariable floating("testExplicitUnboundedFloat", " +1.2500 ", ConsoleVariableFlags::Float, "", std::nullopt);
    ConsoleVariable string("testExplicitUnboundedString", "arbitrary text", ConsoleVariableFlags::String,
        "", std::nullopt, std::nullopt);
    ConsoleVariable boolean("testExplicitUnboundedBoolean", "ON", ConsoleVariableFlags::Boolean,
        "", std::nullopt, std::nullopt);
    CHECK(integer.GetString() == " +003 " && floating.GetString() == " +1.2500 ");
    CHECK(integer.AssignInteger(std::numeric_limits<int>::min()));
    CHECK(integer.GetInteger() == std::numeric_limits<int>::min());
    CHECK(integer.AssignInteger(std::numeric_limits<int>::max()));
    CHECK(integer.GetInteger() == std::numeric_limits<int>::max());
    CHECK(floating.AssignFloat(-std::numeric_limits<float>::max()));
    CHECK(floating.GetFloat() == -std::numeric_limits<float>::max());
    CHECK(floating.AssignFloat(std::numeric_limits<float>::max()));
    CHECK(floating.GetFloat() == std::numeric_limits<float>::max());
    CHECK(integer.ResetToDefault() && integer.GetString() == " +003 ");
    CHECK(floating.ResetToDefault() && floating.GetString() == " +1.2500 ");
    CHECK(string.Assign("more text") && string.GetString() == "more text");
    CHECK(boolean.Assign("OFF") && !boolean.GetBoolean());
}

void TestInvalidAssignments()
{
    ConsoleManager& manager = ConsoleManager::Get();
    ConsoleVariable integer("testIntegerRangeInvalidInput", "2", ConsoleVariableFlags::Integer, "", -10, 10);
    ConsoleVariable floating("testFloatRangeInvalidInput", "2.5", ConsoleVariableFlags::Float, "", -10, 10);
    size_t callbacks = 0;
    integer.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    floating.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto revision = manager.GetRegistryRevision();
    for (const char* value : { "2147483648", "-2147483649", "1.5", "1e2", "99suffix", "", "+-1" })
    {
        std::string diagnostic;
        CHECK(!integer.Assign(value, VariableState::DonutCode, &diagnostic) && !diagnostic.empty());
    }
    for (const char* value : { "nan", "inf", "-inf", "1e999", "-1e999", "99suffix", "" })
    {
        std::string diagnostic;
        CHECK(!floating.Assign(value, VariableState::DonutCode, &diagnostic) && !diagnostic.empty());
    }
    CHECK(!floating.AssignFloat(std::numeric_limits<float>::infinity()));
    CHECK(!floating.AssignFloat(std::numeric_limits<float>::quiet_NaN()));
    CHECK(integer.GetString() == "2" && floating.GetString() == "2.5");
    CHECK(!integer.IsModified() && !floating.IsModified() && callbacks == 0);
    CHECK(manager.GetRegistryRevision() == revision);
    CHECK(integer.GetState().setby == VariableState::DonutCode && floating.GetState().setby == VariableState::DonutCode);
}

void TestPermissionsBeforeClamping()
{
    ConsoleVariable readOnly("testReadOnlyRange", "99", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly,
        "", 0, 10);
    CHECK(readOnly.GetInteger() == 10 && readOnly.GetDefaultValueAsString() == "10");
    size_t changes = 0;
    readOnly.SetOnChangeCallback([&](Variable&)
    {
        ++changes;
    });
    const auto revision = ConsoleManager::Get().GetRegistryRevision();
    for (auto origin : { VariableState::DonutCode, VariableState::DonutConsole, VariableState::DonutIni })
    {
        CHECK(!readOnly.Assign("100", origin));
        CHECK(!readOnly.Assign("-100", origin));
        CHECK(!readOnly.Assign("invalid", origin));
    }
    CHECK(readOnly.GetInteger() == 10);
    CHECK(changes == 0 && ConsoleManager::Get().GetRegistryRevision() == revision);
    CHECK(!readOnly.IsModified());
}

void TestEqualAndExtremeBounds()
{
    ConsoleVariable fixedInteger("testFixedIntegerRange", "100", ConsoleVariableFlags::Integer, "", 5, 5);
    CHECK(fixedInteger.GetInteger() == 5 && fixedInteger.GetDefaultValueAsString() == "5");
    CHECK(fixedInteger.AssignInteger(-100) && fixedInteger.GetInteger() == 5 && !fixedInteger.IsModified());
    ConsoleVariable fixedFloat("testFixedFloatRange", "-100", ConsoleVariableFlags::Float, "", 1.25, 1.25);
    CHECK(fixedFloat.GetFloat() == 1.25f && fixedFloat.GetDefaultValueAsString() == "1.25");
    CHECK(fixedFloat.AssignFloat(100.0f) && fixedFloat.GetFloat() == 1.25f && !fixedFloat.IsModified());

    ConsoleVariable integer("testExtremeIntegerRange", "0", ConsoleVariableFlags::Integer, "",
        std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    CHECK(integer.AssignInteger(std::numeric_limits<int>::min()) && integer.GetInteger() == std::numeric_limits<int>::min());
    CHECK(integer.AssignInteger(std::numeric_limits<int>::max()) && integer.GetInteger() == std::numeric_limits<int>::max());
    ConsoleVariable floating("testExtremeFloatRange", "0", ConsoleVariableFlags::Float, "",
        -std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
    CHECK(floating.AssignFloat(std::numeric_limits<float>::max()) && floating.GetFloat() == std::numeric_limits<float>::max());
    CHECK(!floating.HasIntegerValue() && floating.GetInteger() == 0 && floating.GetBoolean());
    CHECK(floating.AssignFloat(-std::numeric_limits<float>::max()) && floating.GetFloat() == -std::numeric_limits<float>::max());
    const float smallestFloat = std::numeric_limits<float>::denorm_min();
    ConsoleVariable tinyFloat("testTinyFloatRange", "0", ConsoleVariableFlags::Float, "", smallestFloat, smallestFloat);
    CHECK(tinyFloat.GetFloat() == smallestFloat && tinyFloat.GetBoolean());
    CHECK(tinyFloat.AssignFloat(1.0f) && tinyFloat.GetFloat() == smallestFloat && !tinyFloat.IsModified());
}

void TestAssignmentEntryPoints()
{
    ConsoleVariable integer("testRoutedRangeInteger", "0", ConsoleVariableFlags::Integer, "", -10, 10);
    ConsoleVariable floating("testRoutedRangeFloat", "0", ConsoleVariableFlags::Float, "", -1.5, 2.75);
    Interpreter interpreter;
    CHECK(interpreter.Execute("testRoutedRangeInteger 99").status && integer.GetInteger() == 10);
    CHECK(interpreter.Execute("set testRoutedRangeInteger -99").status && integer.GetInteger() == -10);
    CHECK(integer.GetState().setby == VariableState::DonutConsole);
    CHECK(interpreter.Execute("testRoutedRangeFloat -99").status && floating.GetFloat() == -1.5f);
    CHECK(interpreter.Execute("set testRoutedRangeFloat 99").status && floating.GetFloat() == 2.75f);
    CHECK(floating.GetState().setby == VariableState::DonutConsole);
    CHECK(ConsoleManager::Get().Submit("testRoutedRangeInteger 99; testRoutedRangeFloat -99"));
    const auto queuedResults = ConsoleManager::Get().ProcessQueuedCommands();
    CHECK(queuedResults.size() == 2 && queuedResults[0].status && queuedResults[1].status);
    CHECK(integer.GetInteger() == 10 && floating.GetFloat() == -1.5f);

    TemporaryDirectory directory;
    const auto commandFile = directory.GetPath() / "range commands.cfg";
    std::ofstream output(commandFile, std::ios::binary);
    CHECK(output.is_open());
    output << "testRoutedRangeInteger -99\nset testRoutedRangeFloat 99\n";
    output.close();
    CHECK(output.good());
    CHECK(interpreter.Execute("Execute " + Interpreter::EncodeArgument(commandFile.string())).status);
    CHECK(integer.GetInteger() == -10 && floating.GetFloat() == 2.75f);
    CHECK(integer.GetState().setby == VariableState::DonutConsole && floating.GetState().setby == VariableState::DonutConsole);

    ParseIniFile("testRoutedRangeInteger = 99\ntestRoutedRangeFloat = -99\n", "ranges.ini");
    CHECK(integer.GetInteger() == 10 && floating.GetFloat() == -1.5f);
    CHECK(integer.GetState().setby == VariableState::DonutIni && floating.GetState().setby == VariableState::DonutIni);

    cvarInt integerAlias("testRoutedRangeInteger", "Legacy integer alias.", 0);
    cvarFloat floatAlias("testRoutedRangeFloat", "Legacy float alias.", 0.0f);
    integerAlias = -99;
    floatAlias = 99.0f;
    CHECK(integer.GetInteger() == -10 && integerAlias.GetValue() == -10);
    CHECK(floating.GetFloat() == 2.75f && floatAlias.GetValue() == 2.75f);
    CHECK(integer.GetState().setby == VariableState::DonutCode && floating.GetState().setby == VariableState::DonutCode);
    Variable* integerBase = &integer;
    Variable* floatBase = &floating;
    CHECK(integerBase->SetValueFromString(std::string_view("99")) && integer.GetInteger() == 10);
    CHECK(floatBase->SetValueFromString(std::string_view("-99")) && floating.GetFloat() == -1.5f);
    CHECK(interpreter.Execute("reset testRoutedRangeInteger").status && integer.GetInteger() == 0);
    CHECK(interpreter.Execute("reset testRoutedRangeFloat").status && floating.GetFloat() == 0.0f);
}
}

int main()
{
    donut::log::SetCallback([](donut::log::Severity, const char*)
    {
    });
    int exitCode = 0;
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        CHECK(ConsoleManager::Get().SetExecutionModeDefault(ConsoleExecutionMode::Compatibility));
        TestIntegerBoundsAndDefault();
        TestFloatBoundsAndDefault();
        TestUnboundedCompatibility();
        TestSemanticNoOps();
        TestEndpointNoOpsAndNotifications();
        TestOneSidedBounds();
        TestExplicitAbsentBounds();
        TestInvalidAssignments();
        TestPermissionsBeforeClamping();
        TestEqualAndExtremeBounds();
        TestAssignmentEntryPoints();
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
