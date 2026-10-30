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

#include <donut/engine/ConsoleManager.h>
#include <donut/core/log.h>
#include <donut/tests/utils.h>

#include <array>
#include <cstdio>
#include <exception>
#include <future>
#include <memory>
#include <string>
#include <vector>

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
class CopiedVariable : public Variable
{
public:
    explicit CopiedVariable(const Variable& source) : Variable(source)
    {
    }
    bool IsInt() const override
    {
        return true;
    }
    int GetInt() const override
    {
        return m_value;
    }
    void SetInt(int value, SetBy origin) override
    {
        if (m_State.CanSetValue(origin))
        {
            m_value = value;
        }
    }
#define DEFINE_UNUSED_ACCESSOR(name, type) \
    bool Is##name() const override \
    { \
        return false; \
    } \
    type Get##name() const override \
    { \
        return {}; \
    } \
    void Set##name(type, SetBy) override \
    { \
    }
    DEFINE_UNUSED_ACCESSOR(Bool, bool)
    DEFINE_UNUSED_ACCESSOR(Int2, donut::math::int2)
    DEFINE_UNUSED_ACCESSOR(Int3, donut::math::int3)
    DEFINE_UNUSED_ACCESSOR(Float, float)
    DEFINE_UNUSED_ACCESSOR(Float2, donut::math::float2)
    DEFINE_UNUSED_ACCESSOR(Float3, donut::math::float3)
    DEFINE_UNUSED_ACCESSOR(Float4, donut::math::float4)
#undef DEFINE_UNUSED_ACCESSOR
    bool IsString() const override
    {
        return false;
    }
    const std::string& GetString() const override
    {
        return m_text;
    }
    void SetString(const std::string&, SetBy) override
    {
    }
    bool SetValueFromString(std::string_view, SetBy) override
    {
        return false;
    }
    bool SetValueFromString(const std::string&, SetBy) override
    {
        return false;
    }
    std::string GetValueAsString() const override
    {
        return std::to_string(m_value);
    }

private:
    int m_value = 27;
    std::string m_text;
};

struct VariableSnapshot
{
    std::string value;
    std::string defaultValue;
    std::string description;
    VariableState state;
    ConsoleVariableFlags flags;
    bool commandLineAssigned;
    bool modified;
    uint64_t revision;
};

VariableSnapshot Snapshot(const ConsoleVariable& variable)
{
    return { variable.GetValueAsString(), variable.GetDefaultValueAsString(), variable.GetDescription(),
        variable.GetState(), variable.GetFlags(), variable.WasSetFromCommandLine(), variable.IsModified(),
        ConsoleManager::Get().GetRegistryRevision() };
}

void CheckUnchanged(const ConsoleVariable& variable, const VariableSnapshot& before)
{
    const auto after = Snapshot(variable);
    CHECK(after.value == before.value && after.defaultValue == before.defaultValue);
    CHECK(after.description == before.description && after.flags == before.flags);
    CHECK(after.state.read_only == before.state.read_only && after.state.cheat == before.state.cheat);
    CHECK(after.state.initializationOnly == before.state.initializationOnly);
    CHECK(after.state.type == before.state.type && after.state.setby == before.state.setby);
    CHECK(after.commandLineAssigned == before.commandLineAssigned && after.modified == before.modified);
    CHECK(after.revision == before.revision);
}

void TestModernAliases(ConsoleExecutionMode mode)
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable initialization("testAliasInitialization", "2",
        ConsoleVariableFlags::Integer | ConsoleVariableFlags::InitializationOnly);
    CHECK(manager.ApplyStartupArguments({ "+testAliasInitialization", "7" }));
    const auto initializationBefore = Snapshot(initialization);
    size_t callbacks = 0;
    initialization.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    cvarInt initializationAlias("testAliasInitialization", "Do not fill an empty description.", 99);
    CHECK(&initializationAlias == &initialization);
    CheckUnchanged(initialization, initializationBefore);

    ConsoleVariable integer("testAliasInteger", "4", ConsoleVariableFlags::Integer, "", 0.0, 10.0);
    CHECK(integer.Assign("9", VariableState::DonutIni));
    integer.ClearModified();
    integer.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto integerBefore = Snapshot(integer);
    cvarInt integerAlias("testAliasInteger", "Must remain empty.", -50, true, true);
    CHECK(&integerAlias == &integer);
    CheckUnchanged(integer, integerBefore);
    CHECK(callbacks == 0);
    integerAlias = 100;
    CHECK(integer.GetInteger() == 10 && integer.IsModified() && callbacks == 1);
    CHECK(integer.GetState().setby == VariableState::DonutCode);
    CHECK(integer.ResetToDefault() && integer.GetInteger() == 4 && callbacks == 2);
    callbacks = 0;

    ConsoleVariable readOnly("testAliasReadOnly", "6", ConsoleVariableFlags::Integer | ConsoleVariableFlags::ReadOnly);
    readOnly.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto readOnlyBefore = Snapshot(readOnly);
    cvarInt readOnlyAlias("testAliasReadOnly", "Do not replace flags or description.", 1);
    CheckUnchanged(readOnly, readOnlyBefore);
    CHECK(!(&readOnlyAlias)->SetValueFromString(std::string_view("3"), VariableState::DonutConsole));
    CheckUnchanged(readOnly, readOnlyBefore);

    ConsoleVariable floating("testAliasFloat", "1.25", ConsoleVariableFlags::Float, "float", 0.0, 2.0);
    floating.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto floatBefore = Snapshot(floating);
    cvarFloat floatAlias("testAliasFloat", "replacement", 99.0f);
    CHECK(&floatAlias == &floating);
    CheckUnchanged(floating, floatBefore);
    ConsoleVariable boolean("testAliasBool", "true", ConsoleVariableFlags::Boolean);
    boolean.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto boolBefore = Snapshot(boolean);
    cvarBool boolAlias("testAliasBool", "replacement", false);
    CHECK(&boolAlias == &boolean);
    CheckUnchanged(boolean, boolBefore);
    ConsoleVariable text("testAliasString", "original", ConsoleVariableFlags::String);
    text.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    const auto textBefore = Snapshot(text);
    cvarString textAlias("testAliasString", "replacement", "different");
    CHECK(&textAlias == &text);
    CheckUnchanged(text, textBefore);
    CHECK(callbacks == 0);

    auto* modeVariable = manager.FindVariable("consoleExecutionMode");
    CHECK(modeVariable != nullptr);
    const auto modeState = modeVariable->GetState();
    const auto modeDefault = modeVariable->GetDefaultValueAsString();
    const auto modeDescription = modeVariable->GetDescription();
    const bool modeCommandLineAssigned = modeVariable->WasSetFromCommandLine();
    const auto modeRevision = manager.GetRegistryRevision();
    modeVariable->SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    cvarInt modeAlias("consoleExecutionMode", "replacement", (static_cast<int>(mode) + 1) % 3);
    CHECK(&modeAlias == modeVariable && modeAlias.GetValue() == static_cast<int>(mode));
    CHECK(modeVariable->GetState().setby == modeState.setby);
    CHECK(modeVariable->GetState().initializationOnly == modeState.initializationOnly);
    CHECK(modeVariable->GetState().read_only == modeState.read_only);
    CHECK(modeVariable->GetState().cheat == modeState.cheat && modeVariable->GetState().type == modeState.type);
    CHECK(modeVariable->WasSetFromCommandLine() == modeCommandLineAssigned);
    CHECK(modeVariable->GetDefaultValueAsString() == modeDefault);
    CHECK(modeVariable->GetDescription() == modeDescription);
    CHECK(manager.GetExecutionMode() == mode && manager.IsExecutionModeLocked());
    CHECK(manager.GetRegistryRevision() == modeRevision && callbacks == 0);
    modeVariable->SetOnChangeCallback({});
}

void TestLegacyReapplication(std::vector<std::string>& logs)
{
    auto& manager = ConsoleManager::Get();
    cvarInt original("testLegacyReapply", "", 9);
    size_t callbacks = 0;
    original.SetOnChangeCallback([&](Variable& variable)
    {
        ++callbacks;
        auto worker = std::async(std::launch::async, [&]()
        {
            CHECK(manager.FindVariable(variable.GetName()) == &variable);
            cvarInt nested("testLegacyReapplyNested", "Callback registry access.", 37);
            CHECK(manager.FindVariable(nested.GetName()) == &nested);
        });
        worker.get();
    });
    cvarInt same("testLegacyReapply", "filled", 9);
    CHECK(&same == &original && callbacks == 0 && original.GetDescription() == "filled");
    CHECK((&original)->SetValueFromString(std::string_view("31"), VariableState::DonutIni));
    CHECK(callbacks == 1);
    cvarInt changed("testLegacyReapply", "do not replace", 13, true, true);
    CHECK(changed.GetValue() == 13 && callbacks == 2 && original.GetState().setby == VariableState::DonutCode);
    CHECK(!original.GetState().read_only && !original.GetState().cheat);
    CHECK(original.GetDescription() == "filled" && (&original)->GetDefaultValueAsString() == "9");
    const auto revision = manager.GetRegistryRevision();
    cvarInt unchanged("testLegacyReapply", "", 13);
    CHECK(unchanged.GetValue() == 13 && callbacks == 2 && manager.GetRegistryRevision() == revision);
    CHECK((&original)->ResetToDefault() && original.GetValue() == 9 && callbacks == 3);
    original.SetOnChangeCallback({});

    cvarInt readOnly("testLegacyReapplyReadOnly", "readonly", 11, true);
    callbacks = 0;
    readOnly.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    cvarInt denied("testLegacyReapplyReadOnly", "replacement", 22);
    CHECK(&denied == &readOnly && denied.GetValue() == 11 && denied.GetState().read_only && callbacks == 0);
    CHECK(logs.size() == 1 && logs.front().find("read-only") != std::string::npos);
    readOnly.SetOnChangeCallback({});
    logs.clear();
    cvarInt cheat("testLegacyReapplyCheat", "cheat", 3, false, true);
    cvarInt cheatUpdate("testLegacyReapplyCheat", "replacement", 8);
    CHECK(cheat.GetValue() == 8 && cheatUpdate.GetState().cheat);
    CHECK(!(&cheat)->SetValueFromString(std::string_view("10"), VariableState::DonutConsole));
    CHECK(cheat.GetValue() == 8);

    cvarFloat floating("testLegacyReapplyFloat", "", 1.2345678f);
    cvarFloat floatUpdate("testLegacyReapplyFloat", "", 9.8765432f);
    CHECK(floating.GetValue() == 9.8765432f && floatUpdate.GetValue() == floating.GetValue());
    cvarFloat3 vector("testLegacyReapplyVector", "", donut::math::float3(1.0f));
    const donut::math::float3 expected(2.25f, 3.5f, 4.75f);
    cvarFloat3 vectorUpdate("testLegacyReapplyVector", "", expected);
    CHECK(&vectorUpdate == &vector);
    CHECK(donut::math::all(vector.GetValue() == expected));
    cvarString text("testLegacyReapplyString", "", "text");
    cvarString empty("testLegacyReapplyString", "", "");
    CHECK(text.GetValue().empty() && empty.GetValue().empty());
}

void TestConcurrentReapplication()
{
    cvarInt original("testConcurrentReapply", "shared", 0);
    constexpr size_t workerCount = 8;
    std::promise<void> start;
    const auto started = start.get_future().share();
    std::array<std::future<Variable*>, workerCount> workers;
    for (size_t index = 0; index < workerCount; ++index)
    {
        workers[index] = std::async(std::launch::async, [started, index]()
        {
            started.wait();
            Variable* record = nullptr;
            for (size_t repetition = 0; repetition < 64; ++repetition)
            {
                cvarInt repeated("testConcurrentReapply", "shared", static_cast<int>(index + 1));
                record = &repeated;
            }
            return record;
        });
    }
    start.set_value();
    for (auto& worker : workers)
    {
        CHECK(worker.get() == &original);
    }
    CHECK(original.GetValue() >= 1 && original.GetValue() <= static_cast<int>(workerCount));
    cvarInt last("testConcurrentReapply", "", 42);
    CHECK(last.GetValue() == 42 && original.GetValue() == 42);
    CHECK((&original)->GetDefaultValueAsString() == "0");
}

void TestCopiedSubclassAliases()
{
    auto& manager = ConsoleManager::Get();
    cvarInt source("testAliasCopySource", "", 5);
    manager.UnregisterVariable(*(&source));
    CopiedVariable copied(*(&source));
    CHECK(manager.RegisterVariable(copied, "testCopiedSubclass"));
    const auto revision = manager.GetRegistryRevision();
    cvarInt alias("testCopiedSubclass", "Do not fill.", 99);
    CHECK(&alias == &copied && copied.GetInt() == 27 && copied.GetDescription().empty());
    CHECK(manager.GetRegistryRevision() == revision);
    alias = 33;
    CHECK(copied.GetInt() == 33);

    auto owned = std::make_unique<CopiedVariable>(*(&source));
    Variable& adopted = manager.AdoptVariable(std::move(owned), "testAdoptedSubclass");
    cvarInt adoptedAlias("testAdoptedSubclass", "Do not fill.", 88);
    CHECK(&adoptedAlias == &adopted && adopted.GetInt() == 27 && adopted.GetDescription().empty());
    ConsoleVariable modern("testGenericModernAlias", "4", ConsoleVariableFlags::Integer);
    auto candidate = std::make_unique<CopiedVariable>(*(&source));
    candidate->SetDescription("Do not fill.");
    const auto before = Snapshot(modern);
    CHECK(&manager.FindOrAdoptVariable(std::move(candidate), modern.GetName()) == &modern);
    CheckUnchanged(modern, before);
}
}

int main(int argumentCount, char** arguments)
{
    std::vector<std::string> logs;
    donut::log::SetCallback([&](donut::log::Severity, const char* message)
    {
        logs.emplace_back(message);
    });
    int exitCode = 0;
    try
    {
        const std::string selectedMode = argumentCount > 1 ? arguments[1] : "0";
        CHECK(selectedMode == "0" || selectedMode == "1" || selectedMode == "2");
        const auto mode = static_cast<ConsoleExecutionMode>(selectedMode.front() - '0');
        CHECK(ConsoleManager::Get().SetExecutionModeDefault(mode));
        TestModernAliases(mode);
        TestLegacyReapplication(logs);
        TestConcurrentReapplication();
        TestCopiedSubclassAliases();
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
