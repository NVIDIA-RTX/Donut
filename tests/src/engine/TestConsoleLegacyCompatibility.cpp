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

#include <donut/engine/ConsoleObjects.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/engine/TextureCache.h>
#include <donut/core/log.h>
#include <donut/core/string_utils.h>
#include <donut/tests/utils.h>

#include <cstdio>
#include <memory>
#include <utility>
#include <vector>

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
static_assert(VariableState::UNSET == 0 && VariableState::CODE == 1
    && VariableState::INI == 2 && VariableState::CONSOLE == 3);

// This client uses the public and protected console API from before queued execution.
class LegacyVariable : public Variable
{
public:
    explicit LegacyVariable(const char* description)
        : Variable(description, VariableState(false, false, VariableType::TYPE_INT, VariableState::CODE))
    {
    }

    void SetLegacyDescription(const std::string& description)
    {
        m_Description = description;
    }

    void SetLegacyReadOnly(bool readOnly)
    {
        m_State.read_only = readOnly;
    }

    void SetLegacyCallback(Callback callback)
    {
        m_OnChange = std::move(callback);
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
            m_State.setby = origin;
            if (m_OnChange)
            {
                m_OnChange(*this);
            }
        }
    }

#define DEFINE_LEGACY_UNUSED_ACCESSOR(name, type) \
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

    DEFINE_LEGACY_UNUSED_ACCESSOR(Bool, bool)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Int2, donut::math::int2)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Int3, donut::math::int3)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Float, float)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Float2, donut::math::float2)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Float3, donut::math::float3)
    DEFINE_LEGACY_UNUSED_ACCESSOR(Float4, donut::math::float4)

#undef DEFINE_LEGACY_UNUSED_ACCESSOR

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

    bool SetValueFromString(std::string_view value, SetBy origin) override
    {
        const auto parsed = donut::string_utils::parse<int>(value);
        if (!parsed || !m_State.CanSetValue(origin))
        {
            return false;
        }
        SetInt(*parsed, origin);
        return true;
    }

    bool SetValueFromString(const std::string& value, SetBy origin) override
    {
        return SetValueFromString(std::string_view(value), origin);
    }

    std::string GetValueAsString() const override
    {
        return std::to_string(m_value);
    }

private:
    int m_value = 0;
    std::string m_text;
};

void TestLegacyStateAndCheatPermissions()
{
    VariableState state(false, true, VariableType::TYPE_INT, VariableState::CODE);
    CHECK(state.cheat && !state.read_only && state.IsInitalized());
    CHECK(state.CanSetValue(VariableState::CODE));
    CHECK(!state.CanSetValue(VariableState::INI) && !state.CanSetValue(VariableState::CONSOLE));
    VariableState ordinary(VariableType::TYPE_INT, VariableState::CODE);
    CHECK(!ordinary.cheat && ordinary.CanSetValue(VariableState::CONSOLE));
    CHECK(ordinary != state);
    ordinary.cheat = true;
    CHECK(ordinary == state);
    state.setby = VariableState::INI;
    CHECK(state.CanSetValue(VariableState::CONSOLE));
    state.read_only = true;
    CHECK(!state.CanSetValue(VariableState::CODE));

    cvarInt protectedValue("legacyProtectedValue", "Legacy cheat flag.", 7, false, true);
    cvarInt copiedHandle = protectedValue;
    size_t callbacks = 0;
    protectedValue.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    CHECK(protectedValue.GetState().cheat);
    CHECK(!(&protectedValue)->SetValueFromString(std::string_view("8"), VariableState::CONSOLE));
    CHECK(!(&protectedValue)->SetValueFromString(std::string_view("8"), VariableState::INI));
    CHECK(protectedValue.GetValue() == 7 && callbacks == 0);
    protectedValue = 9;
    CHECK(copiedHandle.GetValue() == 9 && callbacks == 1);
    CHECK(protectedValue.GetState().setby == VariableState::CODE);

    cvarInt lateProtected("legacyLateProtected", "Legacy protection after INI assignment.", 1);
    CHECK((&lateProtected)->SetValueFromString(std::string_view("2"), VariableState::INI));
    (&lateProtected)->SetCheat();
    CHECK((&lateProtected)->SetValueFromString(std::string_view("3"), VariableState::CONSOLE));
    lateProtected = 4;
    CHECK(!(&lateProtected)->SetValueFromString(std::string_view("5"), VariableState::CONSOLE));
    CHECK(lateProtected.GetValue() == 4);
    cvarInt readOnly("legacyReadOnlyCheat", "Read-only takes precedence.", 6, true, true);
    CHECK(!(&readOnly)->SetValueFromString(std::string_view("7"), VariableState::CODE));
    CHECK(readOnly.GetValue() == 6);
}

void TestLegacySubclassStorage()
{
    LegacyVariable original("original");
    size_t originalCallbacks = 0;
    original.SetLegacyCallback([&](Variable& variable)
    {
        CHECK(&variable == &original);
        ++originalCallbacks;
    });
    original.SetInt(1, VariableState::CODE);
    CHECK(originalCallbacks == 1 && original.GetInt() == 1);
    original.SetLegacyDescription("legacy description");
    CHECK(original.GetDescription() == "legacy description");
    original.SetDescription("public description");
    CHECK(original.GetDescription() == "public description");

    LegacyVariable copied = original;
    size_t copiedCallbacks = 0;
    copied.SetLegacyCallback([&](Variable&)
    {
        ++copiedCallbacks;
    });
    copied.SetLegacyDescription("copy");
    copied.SetLegacyReadOnly(true);
    CHECK(copied.GetState().read_only && !original.GetState().read_only);
    CHECK(original.GetDescription() == "public description");
    copied.SetLegacyReadOnly(false);
    copied.SetInt(2, VariableState::CODE);
    CHECK(copiedCallbacks == 1 && originalCallbacks == 1 && original.GetInt() == 1);

    LegacyVariable moved(std::move(copied));
    moved.SetLegacyDescription("move");
    moved.SetInt(3, VariableState::CODE);
    CHECK(moved.GetDescription() == "move" && copiedCallbacks == 2);
    CHECK(original.GetDescription() == "public description" && original.GetInt() == 1);
    LegacyVariable assigned("assigned");
    assigned = original;
    assigned.SetLegacyCallback({});
    assigned.SetLegacyDescription("assignment");
    assigned.SetInt(4, VariableState::CODE);
    CHECK(original.GetDescription() == "public description" && original.GetInt() == 1 && originalCallbacks == 1);
}

void TestModernCommandOwnership()
{
    auto& manager = ConsoleManager::Get();
    auto owner = std::make_shared<int>(17);
    std::weak_ptr<int> lifetime = owner;
    CHECK(manager.RegisterCommand({ "modernCommandOwnership", "Modern manager ownership.",
        [owner](const Command::Args&)
        {
            return Command::Result{ true, std::to_string(*owner) };
        } }));
    owner.reset();
    auto* command = FindCommand("modernCommandOwnership");
    CHECK(command != nullptr && !lifetime.expired());
    auto rejectedOwner = std::make_shared<int>(23);
    std::weak_ptr<int> rejectedLifetime = rejectedOwner;
    const auto revision = manager.GetRegistryRevision();
    CHECK(!RegisterCommand({ "modernCommandOwnership", "Rejected legacy duplicate.",
        [rejectedOwner](const Command::Args&)
        {
            return Command::Result{ true, std::to_string(*rejectedOwner) };
        } }));
    rejectedOwner.reset();
    CHECK(rejectedLifetime.expired() && manager.GetRegistryRevision() == revision);
    CHECK(FindCommand("modernCommandOwnership") == command);
    CHECK(command->Execute({ "modernCommandOwnership" }).output == "17");
    CHECK(manager.UnregisterCommand("modernCommandOwnership"));
    CHECK(lifetime.expired());

    owner = std::make_shared<int>(31);
    lifetime = owner;
    auto scoped = manager.RegisterScopedCommand({ "modernScopedOwnership", "Modern scoped ownership.",
        [owner](const Command::Args&)
        {
            return Command::Result{ true, std::to_string(*owner) };
        } });
    CHECK(scoped && FindCommand("modernScopedOwnership") != nullptr);
    owner.reset();
    CHECK(!lifetime.expired());
    scoped.Reset();
    CHECK(lifetime.expired() && FindCommand("modernScopedOwnership") == nullptr);
}

void TestRetainedLegacyCommands()
{
    auto& manager = ConsoleManager::Get();
    auto owner = std::make_shared<int>(0);
    std::weak_ptr<int> lifetime = owner;
    CHECK(RegisterCommand({ "legacyRetainedCommand", "Retained legacy callback.",
        [owner](const Command::Args&)
        {
            return Command::Result{ true, "legacy-" + std::to_string(++*owner) };
        } }));
    auto* retained = FindCommand("legacyRetainedCommand");
    CHECK(retained != nullptr);
    owner.reset();
    CHECK(UnregisterCommand("legacyRetainedCommand"));
    CHECK(FindCommand("legacyRetainedCommand") == nullptr && !lifetime.expired());
    CHECK(retained->GetName() == "legacyRetainedCommand");
    CHECK(retained->GetDescription() == "Retained legacy callback.");
    CHECK(retained->Execute({ "legacyRetainedCommand" }).output == "legacy-1");

    auto modernOwner = std::make_shared<int>(42);
    std::weak_ptr<int> modernLifetime = modernOwner;
    auto replacement = manager.RegisterScopedCommand({ "legacyRetainedCommand", "Modern replacement.",
        [modernOwner](const Command::Args&)
        {
            return Command::Result{ true, std::to_string(*modernOwner) };
        } });
    modernOwner.reset();
    CHECK(replacement && FindCommand("legacyRetainedCommand") != retained);
    CHECK(FindCommand("legacyRetainedCommand")->Execute({ "legacyRetainedCommand" }).output == "42");
    CHECK(retained->Execute({ "legacyRetainedCommand" }).output == "legacy-2");

    ConsoleVariable described("retainedHelpValue", "3", ConsoleVariableFlags::Integer, "Retained help description.");
    auto* help = FindCommand("help");
    CHECK(help != nullptr);
    CHECK(UnregisterCommand("help"));
    CHECK(FindCommand("help") == nullptr);
    CHECK(help->Execute({ "help", "retainedHelpValue" }).output == "Retained help description.");
    CHECK(RegisterCommand({ "help", "Custom legacy help.", [](const Command::Args&)
        {
            return Command::Result{ true, "custom-help" };
        } }));
    auto* customHelp = FindCommand("help");
    CHECK(customHelp != nullptr && customHelp != help);
    CHECK(customHelp->Execute({ "help", "retainedHelpValue" }).output == "custom-help");
    CHECK(help->Execute({ "help", "retainedHelpValue" }).output == "Retained help description.");

    ResetAll();
    CHECK(modernLifetime.expired() && !replacement);
    CHECK(!lifetime.expired() && retained->Execute({ "legacyRetainedCommand" }).output == "legacy-3");
    CHECK(FindCommand("help") == help);
    CHECK(manager.RegisterVariable(described, "retainedHelpValue"));
    CHECK(help->Execute({ "help", "retainedHelpValue" }).output == "Retained help description.");
    CHECK(customHelp->Execute({ "help" }).output == "custom-help");
    CHECK(RegisterCommand({ "legacyRetainedCommand", "Legacy replacement.", [](const Command::Args&)
        {
            return Command::Result{ true, "replacement" };
        } }));
    auto* latest = FindCommand("legacyRetainedCommand");
    CHECK(latest != nullptr && latest != retained);
    replacement.Reset();
    CHECK(FindCommand("legacyRetainedCommand") == latest);
    CHECK(latest->Execute({ "legacyRetainedCommand" }).output == "replacement");
    CHECK(retained->Execute({ "legacyRetainedCommand" }).output == "legacy-4");
}

void TestTextureCommandOwnership()
{
    auto cache = std::make_shared<TextureCache>(nullptr, nullptr, nullptr);
    std::weak_ptr<TextureCache> legacyLifetime = cache;
    Command* retained = nullptr;
    {
        Interpreter interpreter;
        CHECK(!interpreter.RegisterCommands(nullptr));
        CHECK(interpreter.RegisterCommands(cache));
        CHECK(!interpreter.RegisterScopedCommands(cache));
        retained = FindCommand("texture_cache");
        CHECK(retained != nullptr);
        cache.reset();
    }
    CHECK(!legacyLifetime.expired());
    CHECK(UnregisterCommand("texture_cache"));
    CHECK(retained->Execute({ "texture_cache", "--list" }).output == "0 files found.\n");

    std::weak_ptr<TextureCache> scopedLifetime;
    {
        Interpreter interpreter;
        CHECK(!interpreter.RegisterScopedCommands(nullptr));
        cache = std::make_shared<TextureCache>(nullptr, nullptr, nullptr);
        scopedLifetime = cache;
        CHECK(interpreter.RegisterScopedCommands(cache));
        CHECK(!interpreter.RegisterCommands(cache));
        auto* scoped = FindCommand("texture_cache");
        CHECK(scoped != nullptr && scoped != retained);
        CHECK(scoped->Execute({ "texture_cache", "--list" }).output == "0 files found.\n");
        cache.reset();
        CHECK(!scopedLifetime.expired());
    }
    CHECK(scopedLifetime.expired() && FindCommand("texture_cache") == nullptr);
    ResetAll();
    CHECK(!legacyLifetime.expired());
    CHECK(retained->Execute({ "texture_cache", "--list" }).output == "0 files found.\n");
}

void TestLegacyExecution()
{
    std::vector<std::pair<donut::log::Severity, std::string>> logs;
    donut::log::SetCallback([&](donut::log::Severity severity, const char* message)
    {
        logs.emplace_back(severity, message);
    });
    Interpreter interpreter;
    cvarInt integer("legacyExecutionInteger", "A legacy integer.", 5);
    cvarFloat floating("legacyExecutionFloat", "A legacy float.", 0.0f);
    cvarBool boolean("legacyExecutionBoolean", "A legacy Boolean.", false);
    cvarFloat3 vector("legacyExecutionVector", "A legacy vector.", donut::math::float3(0.0f));
    cvarString text("legacyExecutionText", "A legacy string.", std::string("default"));
    cvarInt readOnly("legacyExecutionReadOnly", "A protected legacy value.", 1, true);
    CHECK(interpreter.Execute("legacyExecutionInteger").output == "5");
    CHECK(interpreter.Execute("help legacyExecutionInteger").output == "A legacy integer.");
    CHECK(interpreter.Execute("legacyExecutionInteger 9").status && integer.GetValue() == 9);
    CHECK(interpreter.Execute("legacyExecutionFloat 0.5").status && floating.GetValue() == 0.5f);
    CHECK(interpreter.Execute("legacyExecutionBoolean true").status && boolean.GetValue());
    CHECK(interpreter.Execute("legacyExecutionVector 1 2 3").status);
    CHECK(vector.GetValue().x == 1.0f && vector.GetValue().y == 2.0f && vector.GetValue().z == 3.0f);
    CHECK(interpreter.Execute("legacyExecutionText \"two words\"").status && text.GetValue() == "two words");
    CHECK(interpreter.Execute("legacyExecutionText alpha;beta").status && text.GetValue() == "alpha;beta");
    CHECK(integer.GetState().setby == VariableState::CONSOLE);
    CHECK(logs.empty());

    static std::vector<Command::Args> executions;
    executions.clear();
    CHECK(RegisterCommand({ "legacyExecutionRecord", "Record legacy arguments.",
        [](const Command::Args& arguments)
        {
            executions.push_back(arguments);
            return Command::Result{ true, "legacy output" };
        } }));
    const auto literal = interpreter.Execute("legacyExecutionRecord first; legacyExecutionRecord second");
    CHECK(literal.status && literal.output == "legacy output");
    CHECK(executions.size() == 1);
    CHECK(executions.back() == Command::Args({ "legacyExecutionRecord", "first;", "legacyExecutionRecord", "second" }));
    CHECK(interpreter.Execute("legacyExecutionRecord first\nsecond").status);
    CHECK(executions.size() == 2);
    CHECK(executions.back() == Command::Args({ "legacyExecutionRecord", "first", "second" }));
    auto* command = FindCommand("legacyExecutionRecord");
    CHECK(command != nullptr);
    const auto direct = command->Execute({ "legacyExecutionRecord", "direct" });
    CHECK(direct.status && direct.output == "legacy output");
    CHECK(executions.size() == 3 && executions.back().back() == "direct");
    CHECK(RegisterCommand({ "legacyExecutionSilentFailure", "A callback may fail without output.",
        [](const Command::Args&)
        {
            return Command::Result{ false, {} };
        } }));
    const auto silent = interpreter.Execute("legacyExecutionSilentFailure");
    CHECK(!silent.status && silent.output.empty() && logs.empty());
    const auto empty = interpreter.Execute(" \t\n");
    CHECK(!empty.status && empty.output.empty() && logs.empty());
    for (const char* input : { "legacyExecutionMissing", "legacyExecutionInteger invalid",
        "legacyExecutionReadOnly 2", "legacyExecutionRecord \"unterminated" })
    {
        const auto rejected = interpreter.Execute(input);
        CHECK(!rejected.status && rejected.output.empty());
        CHECK(logs.size() == 1 && logs.front().first == donut::log::Severity::Error);
        CHECK(!logs.front().second.empty());
        CHECK(integer.GetValue() == 9 && readOnly.GetValue() == 1 && executions.size() == 3);
        logs.clear();
    }
    donut::log::ResetCallback();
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
        TestLegacyStateAndCheatPermissions();
        TestLegacySubclassStorage();
        TestModernCommandOwnership();
        TestRetainedLegacyCommands();
        TestTextureCommandOwnership();
        TestLegacyExecution();
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
