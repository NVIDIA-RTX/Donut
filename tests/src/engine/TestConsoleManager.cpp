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
#include <array>
#include <atomic>
#include <cmath>
#include <future>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <thread>
#include <utility>

using namespace donut::engine;
using namespace donut::engine::console;

Variable* ReferenceConsoleRegistrationFixture();

ConsoleVariable g_globallyDefinedVariable("testGlobalVariable", "7", ConsoleVariableFlags::Integer,
    "A namespace-scope definition without the static keyword.");
cvarFloat g_globallyDefinedLegacyVariable("testGlobalLegacyVariable", "Legacy global registration.", 2.0f);

namespace
{
class ThrowingCopyCommand
{
public:
    ThrowingCopyCommand(std::shared_ptr<bool> copyFailureEnabled, bool standardException)
        : m_copyFailureEnabled(std::move(copyFailureEnabled))
        , m_standardException(standardException)
    {
    }
    ThrowingCopyCommand(const ThrowingCopyCommand& other)
        : m_copyFailureEnabled(other.m_copyFailureEnabled)
        , m_standardException(other.m_standardException)
    {
        if (*m_copyFailureEnabled)
        {
            if (m_standardException)
            {
                throw std::runtime_error("expected callable copy failure");
            }
            throw 42;
        }
    }
    ~ThrowingCopyCommand() = default;
    ThrowingCopyCommand& operator=(const ThrowingCopyCommand&) = delete;
    ThrowingCopyCommand(ThrowingCopyCommand&&) noexcept = default;
    ThrowingCopyCommand& operator=(ThrowingCopyCommand&&) noexcept = default;
    Command::Result operator()(const Command::Args&) const
    {
        return { true, "The callback should not run when copying fails." };
    }

private:
    std::shared_ptr<bool> m_copyFailureEnabled;
    bool m_standardException;
};

class ThrowingQueryVariable : public Variable
{
public:
    explicit ThrowingQueryVariable(bool standardException)
        : Variable("A custom getter that throws.", VariableState(VariableType::TYPE_INT, VariableState::DonutCode))
        , m_standardException(standardException)
    {
    }

#define DEFINE_UNUSED_QUERY_ACCESSOR(name, type) \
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

    DEFINE_UNUSED_QUERY_ACCESSOR(Bool, bool)
    DEFINE_UNUSED_QUERY_ACCESSOR(Int, int)
    DEFINE_UNUSED_QUERY_ACCESSOR(Int2, donut::math::int2)
    DEFINE_UNUSED_QUERY_ACCESSOR(Int3, donut::math::int3)
    DEFINE_UNUSED_QUERY_ACCESSOR(Float, float)
    DEFINE_UNUSED_QUERY_ACCESSOR(Float2, donut::math::float2)
    DEFINE_UNUSED_QUERY_ACCESSOR(Float3, donut::math::float3)
    DEFINE_UNUSED_QUERY_ACCESSOR(Float4, donut::math::float4)

#undef DEFINE_UNUSED_QUERY_ACCESSOR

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
        if (m_standardException)
        {
            throw std::runtime_error("expected query failure");
        }
        throw 42;
    }

private:
    bool m_standardException;
    std::string m_text;
};

void CheckRegistryIntegrity()
{
    ConsoleManager& manager = ConsoleManager::Get();
    std::set<Variable*> visited;
    for (Variable* variable = manager.GetFirstVariable(); variable; variable = variable->GetNextVariable())
    {
        CHECK(visited.insert(variable).second);
        CHECK(variable->IsRegistered());
        CHECK(manager.FindVariable(variable->GetName()) == variable);
    }
    CHECK(visited.size() == manager.GetVariables().size());
}

void TestRegistration()
{
    ConsoleManager& manager = ConsoleManager::Get();
    CHECK(manager.FindVariable("testGlobalVariable") == &g_globallyDefinedVariable);
    CHECK(manager.FindVariable("testGlobalLegacyVariable") == &g_globallyDefinedLegacyVariable);
    CHECK(manager.FindVariable("testLinkedLibraryVariable") == ReferenceConsoleRegistrationFixture());
    CHECK(ReferenceConsoleRegistrationFixture()->GetInt() == 19);
    CheckRegistryIntegrity();
    Variable* originalHead = manager.GetFirstVariable();
    {
        auto first = std::make_unique<ConsoleVariable>("testFirstOwned", "1", ConsoleVariableFlags::Integer);
        auto second = std::make_unique<ConsoleVariable>("testSecondOwned", "2", ConsoleVariableFlags::Integer);
        auto third = std::make_unique<ConsoleVariable>("testThirdOwned", "3", ConsoleVariableFlags::Integer);
        CHECK(manager.GetFirstVariable() == third.get());
        second.reset();
        CHECK(third->GetNextVariable() == first.get());
        first.reset();
        CHECK(third->GetNextVariable() == originalHead);
        CheckRegistryIntegrity();
    }
    CHECK(manager.GetFirstVariable() == originalHead);
    CHECK(manager.FindVariable("testFirstOwned") == nullptr);
    static ConsoleVariable functionLocalVariable("testFunctionLocalVariable", "true", ConsoleVariableFlags::Boolean);
    CHECK(manager.FindVariable("testFunctionLocalVariable") == &functionLocalVariable);
    CHECK(!manager.RegisterCommand({ "testGlobalVariable", "conflicting command", [](const Command::Args&)
    {
        return Command::Result{ true, {} };
    } }));
    CheckRegistryIntegrity();
}

void TestConversionsAndPermissions()
{
    ConsoleVariable integer("testInteger", "42", ConsoleVariableFlags::Integer, "An integer.");
    ConsoleVariable floating("testFloat", "0.5", ConsoleVariableFlags::Float);
    ConsoleVariable boolean("testBoolean", "false", ConsoleVariableFlags::Boolean);
    ConsoleVariable string("testString", "123", ConsoleVariableFlags::String);
    CHECK(integer.GetInteger() == 42 && integer.GetFloat() == 42.0f && integer.GetBoolean());
    CHECK(integer.Assign("  +2147483647  "));
    CHECK(integer.GetString() == "  +2147483647  " && integer.GetInteger() == std::numeric_limits<int>::max());
    integer.ClearModified();
    CHECK(!integer.Assign("2147483648"));
    CHECK(!integer.Assign("12suffix"));
    CHECK(!integer.Assign("1.5"));
    CHECK(!integer.Assign("1e2"));
    CHECK(!integer.Assign(""));
    CHECK(!integer.Assign("+-1"));
    CHECK(!integer.IsModified() && integer.GetInteger() == std::numeric_limits<int>::max());
    CHECK(integer.Assign("-2147483648"));
    CHECK(integer.GetInteger() == std::numeric_limits<int>::min());
    CHECK(floating.Assign(" -1.25e2 "));
    CHECK(floating.GetFloat() == -125.0f && floating.GetInteger() == -125);
    CHECK(floating.Assign("-1.9") && floating.GetInteger() == -1);
    CHECK(!floating.Assign("nan") && !floating.Assign("inf") && !floating.Assign("1e999"));
    CHECK(floating.Assign("1e30") && !floating.HasIntegerValue() && floating.GetInteger() == 0);
    CHECK(floating.AssignFloat(std::numeric_limits<float>::max()));
    CHECK(floating.GetFloat() == std::numeric_limits<float>::max());
    CHECK(floating.AssignFloat(std::numeric_limits<float>::denorm_min()));
    CHECK(floating.GetFloat() == std::numeric_limits<float>::denorm_min());
    CHECK(boolean.Assign("oN") && boolean.GetBoolean() && boolean.GetInteger() == 1);
    CHECK(!boolean.Assign("2") && !boolean.Assign("truthy"));
    CHECK(boolean.AssignBoolean(false) && !boolean.GetBoolean());
    CHECK(string.GetDeclaredType() == VariableType::TYPE_STRING && string.GetInteger() == 123);
    CHECK(string.Assign("arbitrary text") && !string.HasIntegerValue() && !string.HasFloatValue());
    CHECK(string.Assign("") && string.GetString().empty());
    CHECK(string.Assign("substring"));
    CHECK(string.Assign(std::string_view(string.GetString()).substr(3)) && string.GetString() == "string");
    CHECK(string.ResetToDefault() && string.GetString() == "123");

    for (auto type : { ConsoleVariableFlags::String, ConsoleVariableFlags::Integer, ConsoleVariableFlags::Float, ConsoleVariableFlags::Boolean })
    {
        ConsoleVariable readOnly("testReadOnly", "0", type | ConsoleVariableFlags::ReadOnly);
        CHECK(!readOnly.Assign("1", VariableState::DonutCode));
        CHECK(!readOnly.Assign("1", VariableState::DonutConsole));
        CHECK(HasConsoleVariableFlags(readOnly.GetFlags(), type | ConsoleVariableFlags::ReadOnly));
        CHECK(!readOnly.Assign("1", VariableState::DonutIni));
        ConsoleVariable mutableVariable("testMutable", "0", type);
        CHECK(mutableVariable.GetFlags() == type);
        CHECK(mutableVariable.Assign("1", VariableState::DonutCode));
        CHECK(mutableVariable.Assign("0", VariableState::DonutConsole));
        CHECK(mutableVariable.Assign("1", VariableState::DonutIni));
    }
    size_t changes = 0;
    integer.SetOnChangeCallback([&](Variable& changed)
    {
        ++changes;
        CHECK(ConsoleManager::Get().FindVariable(changed.GetName()) == &changed);
        CHECK(boolean.AssignBoolean(true));
    });
    CHECK(integer.Assign("12", VariableState::DonutConsole));
    CHECK(integer.GetState().setby == VariableState::DonutConsole && changes == 1);
    CHECK(integer.Assign("12") && changes == 1);
    CHECK(!integer.Assign("bad") && changes == 1);
    CHECK(integer.ResetToDefault() && integer.GetInteger() == 42 && changes == 2);
}

void TestConcurrentLegacyRegistration()
{
    auto& manager = ConsoleManager::Get();
    constexpr size_t workerCount = 8;
    constexpr size_t sharedCount = 16;
    constexpr size_t registrationCount = sharedCount * (workerCount + 1);
    const auto initialCount = manager.GetVariables().size();
    const auto initialRevision = manager.GetRegistryRevision();
    std::array<std::array<Variable*, sharedCount>, workerCount> sharedRecords{};
    std::array<std::array<Variable*, sharedCount>, workerCount> uniqueRecords{};
    std::atomic<size_t> readyCount{ 0 };
    std::atomic<bool> started{ false };
    std::vector<std::future<void>> workers;
    workers.reserve(workerCount);
    for (size_t workerIndex = 0; workerIndex < workerCount; ++workerIndex)
    {
        workers.emplace_back(std::async(std::launch::async, [&, workerIndex]()
        {
            ++readyCount;
            while (!started.load())
            {
                std::this_thread::yield();
            }
            auto previousRevision = initialRevision;
            for (size_t index = 0; index < sharedCount; ++index)
            {
                const auto sharedName = "testConcurrentLegacyShared" + std::to_string(index);
                cvarInt shared(sharedName.c_str(), "Shared concurrent registration.", 37);
                sharedRecords[workerIndex][index] = &shared;
                CHECK(manager.FindVariable(sharedName) == &shared);
                CHECK(donut::engine::console::FindVariable(sharedName) == &shared);
                CHECK(shared.GetValue() == 37);
                const auto uniqueName = "testConcurrentLegacyUnique" + std::to_string(workerIndex)
                    + "_" + std::to_string(index);
                cvarInt unique(uniqueName.c_str(), "Unique concurrent registration.", static_cast<int>(index));
                uniqueRecords[workerIndex][index] = &unique;
                CHECK(manager.FindObject(uniqueName) == &unique);
                const auto variables = manager.GetVariables(ConsoleVariableFlags::Integer,
                    ConsoleVariableFlags::None, "testConcurrentLegacy");
                CHECK(std::find(variables.begin(), variables.end(), &shared) != variables.end());
                CHECK(std::find(variables.begin(), variables.end(), &unique) != variables.end());
                const auto revision = manager.GetRegistryRevision();
                CHECK(revision >= previousRevision);
                previousRevision = revision;
            }
        }));
    }
    while (readyCount.load() != workerCount)
    {
        std::this_thread::yield();
    }
    started = true;
    for (auto& worker : workers)
    {
        worker.get();
    }
    const auto completedRevision = manager.GetRegistryRevision();
    CHECK(completedRevision >= initialRevision + registrationCount);
    CHECK(manager.GetVariables().size() == initialCount + registrationCount);
    const auto objects = manager.GetObjects("testConcurrentLegacy");
    CHECK(objects.size() == registrationCount);
    CHECK(std::set<Object*>(objects.begin(), objects.end()).size() == registrationCount);
    for (size_t index = 0; index < sharedCount; ++index)
    {
        const auto name = "testConcurrentLegacyShared" + std::to_string(index);
        cvarInt duplicate(name.c_str(), "Shared concurrent registration.", 37);
        CHECK(manager.FindVariable(name) == &duplicate);
        for (size_t workerIndex = 0; workerIndex < workerCount; ++workerIndex)
        {
            CHECK(sharedRecords[workerIndex][index] == &duplicate);
            const auto uniqueName = "testConcurrentLegacyUnique" + std::to_string(workerIndex)
                + "_" + std::to_string(index);
            CHECK(manager.FindVariable(uniqueName) == uniqueRecords[workerIndex][index]);
            CHECK(uniqueRecords[workerIndex][index]->GetInt() == static_cast<int>(index));
        }
    }
    CheckRegistryIntegrity();
    CHECK(manager.GetRegistryRevision() == completedRevision);
}

void TestRegistryAccessFromCallbacks()
{
    auto& manager = ConsoleManager::Get();
    const auto registerOnWorker = [&](const char* name)
    {
        auto worker = std::async(std::launch::async, [&]()
        {
            cvarInt variable(name, "Registered while a user callback is running.", 19);
            CHECK(manager.FindVariable(name) == &variable);
            CHECK(manager.FindCommand("testRegistryCallbackCommand") != nullptr);
            return &variable;
        });
        return worker.get();
    };
    Variable* commandRegistration = nullptr;
    ScopedCommandRegistration command("testRegistryCallbackCommand", "Access the registry from another thread.",
        [&](const Command::Args&)
        {
            commandRegistration = registerOnWorker("testRegistryFromCommandCallback");
            return Command::Result{ true, "registered" };
        });
    Variable* assignmentRegistration = nullptr;
    ConsoleVariable value("testRegistryCallbackValue", "0", ConsoleVariableFlags::Integer);
    value.SetOnChangeCallback([&](Variable&)
    {
        assignmentRegistration = registerOnWorker("testRegistryFromAssignmentCallback");
    });
    CHECK(manager.Submit("testRegistryCallbackCommand; testRegistryCallbackValue 1"));
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 2 && results[0].status && results[1].status);
    CHECK(results[0].output == "registered" && value.GetInteger() == 1);
    CHECK(commandRegistration != nullptr && assignmentRegistration != nullptr);
    CHECK(manager.FindVariable("testRegistryFromCommandCallback") == commandRegistration);
    CHECK(manager.FindVariable("testRegistryFromAssignmentCallback") == assignmentRegistration);
    CheckRegistryIntegrity();
}

void TestCompatibilityAndFiltering()
{
    ConsoleManager& manager = ConsoleManager::Get();
    ConsoleVariable variable("testSharedInteger", "3", ConsoleVariableFlags::Integer);
    cvarInt alias("testSharedInteger", "Alias description.", 99);
    cvarInt copiedAlias = alias;
    CHECK(alias.GetValue() == 3 && &alias == &variable);
    alias = 17;
    CHECK(variable.GetInteger() == 17 && copiedAlias.GetValue() == 17);
    CHECK(!(&alias)->SetValueFromString(std::string_view("23suffix")));
    CHECK(variable.GetInteger() == 17);
    cvarInt legacy("testLegacyInteger", "Legacy integer.", 1);
    CHECK((&legacy)->SetValueFromString(std::string_view("23suffix")));
    CHECK(legacy.GetValue() == 23);
    CHECK((&legacy)->ResetToDefault() && legacy.GetValue() == 1);
    const auto valueRevision = manager.GetRegistryRevision();
    legacy = 2;
    CHECK(manager.GetRegistryRevision() > valueRevision);
    const auto unchangedRevision = manager.GetRegistryRevision();
    legacy = 2;
    CHECK(manager.GetRegistryRevision() == unchangedRevision);
    const float preciseDefault = 1.2345678f;
    cvarFloat preciseLegacy("testPreciseLegacyDefault", "Retain the typed default.", preciseDefault);
    preciseLegacy = 2.0f;
    CHECK((&preciseLegacy)->ResetToDefault() && preciseLegacy.GetValue() == preciseDefault);
    cvarFloat3 vector("testLegacyVector", "Legacy vector.", donut::math::float3(1.0f));
    ConsoleVariable numericString("testNumericString", "123", ConsoleVariableFlags::String | ConsoleVariableFlags::ReadOnly);
    const auto integers = manager.GetVariables(ConsoleVariableFlags::Integer);
    CHECK(std::find(integers.begin(), integers.end(), &variable) != integers.end());
    CHECK(std::find(integers.begin(), integers.end(), &numericString) == integers.end());
    const auto floating = manager.GetVariables(ConsoleVariableFlags::Float);
    CHECK(std::find(floating.begin(), floating.end(), &vector) == floating.end());
    const auto strings = manager.GetVariables(ConsoleVariableFlags::String, ConsoleVariableFlags::ReadOnly);
    CHECK(strings.size() == 1 && strings.front() == &numericString);
    CheckRegistryIntegrity();
}

void TestCommandsAndQueue()
{
    ConsoleManager& manager = ConsoleManager::Get();
    size_t executions = 0;
    ScopedCommandRegistration command("testQueueCommand", "Count executions.",
        [&](const Command::Args& arguments)
        {
            CHECK(arguments.front() == "testQueueCommand");
            ++executions;
            return Command::Result{ true, "executed" };
        });
    CHECK(manager.Submit("testQueueCommand; testQueueCommand"));
    CHECK(executions == 0);
    CHECK(manager.ProcessQueuedCommands(1).size() == 1 && executions == 1);
    CHECK(manager.GetQueuedCommandCount() == 1);
    CHECK(manager.ProcessQueuedCommands().size() == 1 && executions == 2);
    CHECK(!manager.Submit("testQueueCommand; echo \"unterminated"));
    CHECK(manager.GetQueuedCommandCount() == 0 && executions == 2);
    ScopedCommandRegistration enqueue("testEnqueueCommand", "Enqueue another command.",
        [&](const Command::Args&)
        {
            CHECK(manager.Submit("testQueueCommand"));
            CHECK(manager.ProcessQueuedCommands().empty());
            return Command::Result{ true, {} };
        });
    CHECK(manager.Submit("testEnqueueCommand"));
    CHECK(manager.ProcessQueuedCommands().size() == 1 && executions == 2);
    CHECK(manager.ProcessQueuedCommands().size() == 1 && executions == 3);
    std::thread producer([&]
    {
        for (size_t index = 0; index < 20; ++index)
        {
            CHECK(manager.Submit("testQueueCommand"));
        }
    });
    producer.join();
    CHECK(manager.ProcessQueuedCommands().size() == 20 && executions == 23);
    CHECK(manager.Submit("testQueueCommand"));
    command.Reset();
    const auto removed = manager.ProcessQueuedCommands();
    CHECK(removed.size() == 1 && !removed.front().status && executions == 23);
    CHECK(!command);
    ScopedCommandRegistration original("testReplaceCommand", "Original command.", [](const auto&)
    {
        return Command::Result{ true, {} };
    });
    CHECK(manager.UnregisterCommand("testReplaceCommand"));
    ScopedCommandRegistration replacement("testReplaceCommand", "Replacement command.", [](const auto&)
    {
        return Command::Result{ true, {} };
    });
    original.Reset();
    CHECK(replacement && manager.FindCommand("testReplaceCommand"));
    ScopedCommandRegistration moved = std::move(replacement);
    CHECK(moved && !replacement);
    ScopedCommandRegistration selfRemoving;
    selfRemoving = manager.RegisterScopedCommand({ "testSelfRemoving", "Remove this registration.",
        [&](const auto&)
    {
        selfRemoving.Reset();
        return Command::Result{ true, "removed" };
    } });
    CHECK(donut::tests::ExecuteQueued("testSelfRemoving").output == "removed");
    CHECK(!manager.FindCommand("testSelfRemoving"));
    ScopedCommandRegistration reportedFailure("testReportedFailure", "Return an expected failure.",
        [](const auto& arguments)
        {
            return Command::Result{ false, arguments.size() > 1 ? "expected rejection" : "" };
        });
    CHECK(manager.Submit("testReportedFailure explicit; testReportedFailure; echo afterRejection"));
    const auto rejections = manager.ProcessQueuedCommands();
    CHECK(rejections.size() == 3 && !rejections[0].status && !rejections[1].status);
    CHECK(rejections[0].output == "expected rejection");
    CHECK(rejections[1].output == "Command 'testReportedFailure' failed.");
    CHECK(rejections[2].status && rejections[2].output == "afterRejection");
    ScopedCommandRegistration throwing("testThrowing", "Throw a diagnostic.", [](const auto&) -> Command::Result
    {
        throw std::runtime_error("expected failure");
    });
    CHECK(manager.Submit("testThrowing; echo following"));
    const auto failures = manager.ProcessQueuedCommands();
    CHECK(failures.size() == 2 && !failures.front().status && failures.back().output == "following");
    ConsoleVariable throwingVariable("testThrowingVariable", "0", ConsoleVariableFlags::Integer);
    throwingVariable.SetOnChangeCallback([](Variable&)
    {
        throw std::runtime_error("expected callback failure");
    });
    CHECK(manager.Submit("testThrowingVariable 1; echo afterCallback"));
    const auto callbackFailure = manager.ProcessQueuedCommands();
    CHECK(callbackFailure.size() == 2 && !callbackFailure.front().status && callbackFailure.back().output == "afterCallback");
    for (size_t index = 0; index < ConsoleManager::maximumQueuedCommands; ++index)
    {
        CHECK(manager.Submit("echo queued"));
    }
    CHECK(!manager.Submit("echo rejected"));
    CHECK(manager.GetQueuedCommandCount() == ConsoleManager::maximumQueuedCommands);
    manager.ClearQueuedCommands();
    CHECK(!manager.Submit(std::string(ConsoleManager::maximumCommandLength + 1, 'x')));
}

void TestCommandCopyExceptions()
{
    auto& manager = ConsoleManager::Get();
    for (const bool standardException : { true, false })
    {
        const auto copyFailureEnabled = std::make_shared<bool>(false);
        ScopedCommandRegistration command("testThrowingCopy", "Throw while copying the command callback.",
            ThrowingCopyCommand(copyFailureEnabled, standardException));
        *copyFailureEnabled = true;
        CHECK(manager.Submit("testThrowingCopy; echo afterCopyFailure"));
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 2 && !results.front().status);
        CHECK(results.front().output.find(standardException ? "expected callable copy failure" : "unknown exception")
            != std::string::npos);
        CHECK(results.back().status && results.back().output == "afterCopyFailure");
    }
}

void TestVariableQueryExceptions()
{
    auto& manager = ConsoleManager::Get();
    std::vector<std::string> logs;
    auto logSubscription = donut::log::Observe([&](donut::log::Severity, const char* message)
    {
        logs.emplace_back(message);
    });
    for (const bool standardException : { true, false })
    {
        ThrowingQueryVariable variable(standardException);
        CHECK(manager.RegisterVariable(variable, "testThrowingQuery"));
        CHECK(manager.Submit("testThrowingQuery; echo afterQuery"));
        const auto results = manager.ProcessQueuedCommands();
        CHECK(results.size() == 2 && !results.front().status);
        CHECK(results.front().output.find(standardException ? "expected query failure" : "unknown exception")
            != std::string::npos);
        CHECK(results.back().status && results.back().output == "afterQuery");
        CHECK(logs.empty());
    }
}

void TestConcurrentRegistryReset()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.GetExecutionMode() == ConsoleExecutionMode::Legacy);
    constexpr size_t workerCount = 4;
    constexpr size_t roundCount = 32;
    constexpr size_t resetsPerWorker = 8;
    const std::string description = "Help remains compatible after concurrent registry resets.";
    for (size_t round = 0; round < roundCount; ++round)
    {
        const auto initialRevision = manager.GetRegistryRevision();
        std::promise<void> start;
        const auto started = start.get_future().share();
        std::array<std::future<void>, workerCount> workers;
        for (auto& worker : workers)
        {
            worker = std::async(std::launch::async, [started, resetsPerWorker]()
            {
                started.wait();
                for (size_t reset = 0; reset < resetsPerWorker; ++reset)
                {
                    ResetAll();
                }
            });
        }
        start.set_value();
        for (auto& worker : workers)
        {
            worker.get();
        }
        CHECK(manager.GetRegistryRevision() > initialRevision);
        for (const char* name : { "help", "echo", "Execute", "set", "reset", "toggle",
            "listConsoleCommands", "listConsoleVariables" })
        {
            CHECK(manager.FindCommand(name) != nullptr);
        }
        cvarInt variable("testConcurrentResetHelp", description.c_str(), 23);
        CHECK(manager.FindVariable(variable.GetName()) == &variable);
        const auto result = manager.ExecuteArguments({ "help", variable.GetName() });
        CHECK(result.status && result.output == description);
        CHECK(manager.GetVariables().size() == 2);
        CheckRegistryIntegrity();
    }
}

void TestResetLifetime()
{
    ConsoleManager& manager = ConsoleManager::Get();
    cvarInt legacy("testRetainedHandle", "Retained legacy record.", 9);
    Variable* record = &legacy;
    const auto revision = manager.GetRegistryRevision();
    manager.ResetRegistry();
    CHECK(manager.GetRegistryRevision() > revision);
    CHECK(legacy.GetValue() == 9 && legacy.GetName() == "testRetainedHandle");
    CHECK(!record->IsRegistered() && !manager.FindVariable("testRetainedHandle"));
    CHECK(manager.FindCommand("help") != nullptr);
    CHECK(manager.FindCommand("set") != nullptr);
    CHECK(donut::tests::ExecuteQueued("help").status);
    CHECK(!g_globallyDefinedVariable.IsRegistered() && g_globallyDefinedVariable.GetInteger() == 7);
    CHECK(manager.RegisterVariable(g_globallyDefinedVariable, "testGlobalVariable"));
    CHECK(manager.RegisterVariable(*ReferenceConsoleRegistrationFixture(), "testLinkedLibraryVariable"));
    CheckRegistryIntegrity();
}
}

int main(int argumentCount, char** arguments)
{
    donut::log::SetCallback([](donut::log::Severity, const char*)
    {
    });
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        if (argumentCount > 1)
        {
            CHECK(std::string(arguments[1]) == "registry-reset");
            TestConcurrentRegistryReset();
            return 0;
        }
        CHECK(donut::engine::console::ConsoleManager::Get().SetExecutionModeDefault(
            donut::engine::console::ConsoleExecutionMode::Queued));
        TestRegistration();
        TestConversionsAndPermissions();
        TestConcurrentLegacyRegistration();
        TestRegistryAccessFromCallbacks();
        TestCompatibilityAndFiltering();
        TestCommandsAndQueue();
        TestCommandCopyExceptions();
        TestVariableQueryExceptions();
        TestResetLifetime();
    }
    catch (const std::exception& error)
    {
        fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
