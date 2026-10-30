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

#include <donut/core/CallbackLifecycle.h>
#include <donut/core/log.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/tests/utils.h>

#include <array>
#include <atomic>
#include <cstdio>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace donut::core;
using namespace donut::engine::console;

namespace
{
struct CopyCounts
{
    size_t copies = 0;
    size_t moves = 0;
};

class StatefulExecute
{
public:
    explicit StatefulExecute(std::shared_ptr<CopyCounts> counts) : m_counts(std::move(counts))
    {
    }

    StatefulExecute(const StatefulExecute& other) : m_counts(other.m_counts), m_calls(other.m_calls)
    {
        ++m_counts->copies;
    }

    StatefulExecute(StatefulExecute&& other) noexcept : m_counts(std::move(other.m_counts)), m_calls(other.m_calls)
    {
        ++m_counts->moves;
    }

    Command::Result operator()(const Command::Args&)
    {
        return { true, std::to_string(++m_calls) };
    }

private:
    std::shared_ptr<CopyCounts> m_counts;
    size_t m_calls = 0;
};

Command::Result ExecuteOne(std::string text)
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.GetQueuedCommandCount() == 0);
    CHECK(manager.Submit(std::move(text)));
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1);
    return results.front();
}

void TestStableCallbacks()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope scope(lifecycle);
    const auto counts = std::make_shared<CopyCounts>();
    CHECK(manager.RegisterDeferredCommand(scope, { "testDeferredState", "Persistent execution and completion state.",
        StatefulExecute(counts), [calls = size_t(0)](std::string_view, size_t) mutable
        {
            return std::vector<std::string>{ std::to_string(++calls) };
        } }));
    const CopyCounts installed = *counts;
    auto* command = manager.FindCommand("testDeferredState");
    CHECK(command != nullptr);
    for (size_t invocation = 1; invocation <= 64; ++invocation)
    {
        const auto result = ExecuteOne("testDeferredState");
        CHECK(result.status);
        CHECK(result.output == std::to_string(invocation));
        CHECK(command->Suggest("testDeferredState ", 18) == std::vector<std::string>{ std::to_string(invocation) });
    }
    if (manager.GetExecutionMode() == ConsoleExecutionMode::Compatibility)
    {
        CHECK(command->Execute({ "testDeferredState" }).output == "65");
    }
    Interpreter interpreter;
    const std::string commandLine = "testDeferredState ";
    const auto completion = interpreter.Complete(commandLine, commandLine.size());
    CHECK(completion.candidates.size() == 1);
    CHECK(completion.candidates.front().text == "65");
    CHECK(counts->copies == installed.copies);
    CHECK(counts->moves == installed.moves);
    CHECK(scope.Retire());
    CHECK(manager.FindCommand("testDeferredState") == command);
    CHECK(lifecycle.BeginFrame(1));
    CHECK(manager.FindCommand("testDeferredState") == nullptr);
    CHECK(interpreter.Complete(commandLine, commandLine.size()).candidates.empty());
    CHECK(lifecycle.Flush());
}

void TestPublicationAndCancellation()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope trigger(lifecycle);
    DeferredCallbackScope added(lifecycle);
    DeferredCallbackScope canceled(lifecycle);
    DeferredCallbackScope duplicate(lifecycle);
    const auto execute = [](const Command::Args&)
    {
        return Command::Result{ true, "added" };
    };
    CHECK(manager.RegisterDeferredCommand(trigger, { "testDeferredPublisher", "Publish after dispatch.",
        [&](const Command::Args&)
        {
            CHECK(manager.RegisterDeferredCommand(added, { "testDeferredAdded", "Added during execution.", execute }));
            CHECK(manager.FindCommand("testDeferredAdded") == nullptr);
            std::string diagnostic;
            CHECK(!manager.RegisterDeferredCommand(duplicate,
                { "testDeferredAdded", "Duplicate pending name.", execute }, &diagnostic));
            CHECK(diagnostic.find("already registered") != std::string::npos);
            ConsoleVariable variable("testDeferredPendingVariable", "1", ConsoleVariableFlags::Integer);
            manager.UnregisterVariable(variable);
            CHECK(!manager.RegisterVariable(variable, "testDeferredAdded", &diagnostic));
            CHECK(manager.RegisterDeferredCommand(canceled,
                { "testDeferredCanceled", "Retire before publication.", execute }));
            CHECK(canceled.Retire());
            CHECK(!lifecycle.BeginFrame(1));
            CHECK(!lifecycle.Flush());
            return Command::Result{ true, "published" };
        } }));
    CHECK(ExecuteOne("testDeferredPublisher").output == "published");
    CHECK(ExecuteOne("testDeferredAdded").output == "added");
    CHECK(manager.FindCommand("testDeferredCanceled") == nullptr);
    CHECK(!manager.RegisterScopedCommand({ "testDeferredCanceled", "Reserved until retirement.", execute }));
    CHECK(lifecycle.BeginFrame(1));
    auto replacement = manager.RegisterScopedCommand({ "testDeferredCanceled", "Reservation released.", execute });
    CHECK(replacement);
    CHECK(trigger.Retire());
    CHECK(added.Retire());
    CHECK(duplicate.Retire());
    CHECK(lifecycle.Flush());
}

void TestCompletionPublicationAndRemoval()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(10));
    DeferredCallbackScope scope(lifecycle);
    DeferredCallbackScope added(lifecycle);
    CHECK(manager.RegisterDeferredCommand(scope, { "testDeferredCompletion", "Guard direct completion.",
        [](const Command::Args&)
        {
            return Command::Result{ true, {} };
        },
        [&, calls = size_t(0)](std::string_view, size_t) mutable
        {
            ++calls;
            CHECK(lifecycle.IsDispatching());
            CHECK(!lifecycle.BeginFrame(11));
            CHECK(!lifecycle.Flush());
            if (calls == 1)
            {
                CHECK(manager.RegisterDeferredCommand(added, { "testDeferredCompletionAdded", "Published after completion.",
                    [](const Command::Args&)
                    {
                        return Command::Result{ true, "completion-added" };
                    } }));
                CHECK(manager.FindCommand("testDeferredCompletionAdded") == nullptr);
                CHECK(manager.UnregisterCommand("testDeferredCompletion"));
            }
            return std::vector<std::string>{ std::to_string(calls) };
        } }));
    auto* command = manager.FindCommand("testDeferredCompletion");
    CHECK(command != nullptr);
    CHECK(command->Suggest("", 0) == std::vector<std::string>{ "1" });
    CHECK(manager.FindCommand("testDeferredCompletionAdded") != nullptr);
    CHECK(lifecycle.BeginFrame(10));
    CHECK(command->Suggest("", 0) == std::vector<std::string>{ "2" });
    CHECK(ExecuteOne("testDeferredCompletionAdded").output == "completion-added");
    CHECK(lifecycle.BeginFrame(11));
    CHECK(manager.FindCommand("testDeferredCompletion") == nullptr);
    CHECK(scope.Retire());
    CHECK(added.Retire());
    CHECK(lifecycle.Flush());
}

void TestExactRemovalAndLegacyReset()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope original(lifecycle);
    DeferredCallbackScope replacement(lifecycle);
    const auto execute = [](const Command::Args&)
    {
        return Command::Result{ true, "deferred" };
    };
    CHECK(manager.RegisterDeferredCommand(original, { "testDeferredReset", "Survives legacy reset.", execute }));
    auto immediate = manager.RegisterScopedCommand({ "testImmediateReset", "Retains immediate cleanup.", execute });
    CHECK(immediate);
    manager.ResetRegistry();
    CHECK(!immediate);
    CHECK(manager.FindCommand("testImmediateReset") == nullptr);
    CHECK(ExecuteOne("testDeferredReset").output == "deferred");
    CHECK(manager.UnregisterCommand("testDeferredReset"));
    CHECK(manager.UnregisterCommand("testDeferredReset"));
    CHECK(ExecuteOne("testDeferredReset").status);
    CHECK(lifecycle.BeginFrame(1));
    CHECK(manager.FindCommand("testDeferredReset") == nullptr);
    CHECK(manager.RegisterDeferredCommand(replacement, { "testDeferredReset", "New generation.", execute }));
    auto* current = manager.FindCommand("testDeferredReset");
    CHECK(original.Retire());
    CHECK(lifecycle.BeginFrame(2));
    CHECK(manager.FindCommand("testDeferredReset") == current);
    CHECK(ExecuteOne("testDeferredReset").status);
    CHECK(replacement.Retire());
    CHECK(lifecycle.Flush());
    auto legacy = manager.RegisterScopedCommand({ "testImmediateReset", "Immediate removal is unchanged.", execute });
    CHECK(legacy);
    legacy.Reset();
    CHECK(manager.FindCommand("testImmediateReset") == nullptr);
}

struct OwnerObservations
{
    size_t executions = 0;
    size_t completions = 0;
    size_t notifications = 0;
    bool destroyed = false;
    bool removedBeforeDestruction = false;
};

class CallbackOwner
{
public:
    explicit CallbackOwner(OwnerObservations& observations) : m_observations(observations)
    {
    }

    ~CallbackOwner()
    {
        m_observations.removedBeforeDestruction = ConsoleManager::Get().FindCommand("testDeferredOwner") == nullptr;
        m_observations.destroyed = true;
    }

    Command::Result Execute(const Command::Args&)
    {
        ++m_observations.executions;
        return { true, "owner-alive" };
    }

    std::vector<std::string> Suggest(std::string_view, size_t)
    {
        ++m_observations.completions;
        return { "owner-alive" };
    }

    void Observe(const Command::Result&)
    {
        ++m_observations.notifications;
    }

private:
    OwnerObservations& m_observations;
};

void TestOwnerRetirement()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope scope(lifecycle);
    OwnerObservations observations;
    auto owner = std::make_shared<CallbackOwner>(observations);
    std::weak_ptr<CallbackOwner> lifetime = owner;
    auto* instance = owner.get();
    CHECK(manager.RegisterDeferredCommand(scope, { "testDeferredOwner", "Retain borrowed owner until retirement.",
        [instance, &owner, &scope](const Command::Args& arguments)
        {
            const auto result = instance->Execute(arguments);
            if (owner)
            {
                CHECK(scope.RetireOwner(owner));
                owner.reset();
            }
            return result;
        },
        [instance](std::string_view text, size_t cursor)
        {
            return instance->Suggest(text, cursor);
        } }));
    CHECK(manager.ObserveDeferredQueuedCommandResults(scope,
        [instance](const Command::Result& result)
        {
            instance->Observe(result);
        }));
    CHECK(ExecuteOne("testDeferredOwner").status);
    CHECK(!owner);
    CHECK(!lifetime.expired());
    CHECK(lifecycle.BeginFrame(0));
    CHECK(ExecuteOne("testDeferredOwner").status);
    auto* command = manager.FindCommand("testDeferredOwner");
    CHECK(command != nullptr);
    CHECK(command->Suggest("", 0) == std::vector<std::string>{ "owner-alive" });
    CHECK(observations.executions == 2);
    CHECK(observations.completions == 1);
    CHECK(observations.notifications == 2);
    CHECK(!observations.destroyed);
    CHECK(lifecycle.BeginFrame(1));
    CHECK(lifetime.expired());
    CHECK(observations.destroyed);
    CHECK(observations.removedBeforeDestruction);
    CHECK(!ExecuteOne("testDeferredOwner").status);
    CHECK(observations.notifications == 2);
    CHECK(lifecycle.Flush());
}

void TestDeferredResultObservers()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope first(lifecycle);
    DeferredCallbackScope added(lifecycle);
    std::vector<size_t> counts;
    size_t laterCalls = 0;
    CHECK(manager.ObserveDeferredQueuedCommandResults(first,
        [&, calls = size_t(0)](const Command::Result&) mutable
        {
            counts.push_back(++calls);
            CHECK(lifecycle.IsDispatching());
            if (calls == 1)
            {
                CHECK(manager.ObserveDeferredQueuedCommandResults(added,
                    [&](const Command::Result&)
                    {
                        ++laterCalls;
                    }));
                CHECK(first.Retire());
                CHECK(!lifecycle.Flush());
            }
        }));
    CHECK(manager.Submit("echo first; echo second"));
    CHECK(manager.ProcessQueuedCommands().size() == 2);
    CHECK(counts == (std::vector<size_t>{ 1, 2 }));
    CHECK(laterCalls == 1);
    CHECK(lifecycle.BeginFrame(0));
    CHECK(ExecuteOne("echo third").status);
    CHECK(counts == (std::vector<size_t>{ 1, 2, 3 }));
    CHECK(laterCalls == 2);
    CHECK(lifecycle.BeginFrame(1));
    CHECK(ExecuteOne("echo fourth").status);
    CHECK(counts.size() == 3);
    CHECK(laterCalls == 3);
    CHECK(added.Retire());
    CHECK(lifecycle.Flush());
}

void TestConcurrentSubmissionStress()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    constexpr size_t frameCount = 48;
    constexpr size_t workerCount = 4;
    constexpr size_t submissionsPerWorker = 96;
    constexpr size_t expectedCalls = workerCount * submissionsPerWorker;
    for (size_t frame = 0; frame < frameCount; ++frame)
    {
        CHECK(lifecycle.BeginFrame(frame));
        DeferredCallbackScope scope(lifecycle);
        size_t executions = 0;
        size_t notifications = 0;
        CHECK(manager.RegisterDeferredCommand(scope, { "testDeferredStress", "Concurrent producers and deferred removal.",
            [&, calls = size_t(0)](const Command::Args&) mutable
            {
                CHECK(++calls == ++executions);
                if (calls == 1)
                {
                    CHECK(manager.UnregisterCommand("testDeferredStress"));
                    CHECK(!lifecycle.BeginFrame(frame + 1));
                }
                return Command::Result{ true, std::to_string(calls) };
            } }));
        CHECK(manager.ObserveDeferredQueuedCommandResults(scope,
            [&](const Command::Result& result)
            {
                CHECK(result.status);
                CHECK(result.output == std::to_string(++notifications));
            }));
        std::promise<void> start;
        const auto started = start.get_future().share();
        std::array<std::thread, workerCount> workers;
        std::atomic<size_t> finished = 0;
        std::atomic<bool> accepted = true;
        for (auto& worker : workers)
        {
            worker = std::thread([&]
            {
                started.wait();
                for (size_t submission = 0; submission < submissionsPerWorker; ++submission)
                {
                    if (!manager.Submit("testDeferredStress"))
                    {
                        accepted = false;
                    }
                }
                ++finished;
            });
        }
        start.set_value();
        bool successfulResults = true;
        bool repeatedFrameAccepted = true;
        while (finished != workerCount || manager.GetQueuedCommandCount() != 0)
        {
            for (const auto& result : manager.ProcessQueuedCommands(17))
            {
                successfulResults = successfulResults && result.status;
            }
            repeatedFrameAccepted = lifecycle.BeginFrame(frame) && repeatedFrameAccepted;
            std::this_thread::yield();
        }
        for (auto& worker : workers)
        {
            worker.join();
        }
        CHECK(accepted);
        CHECK(successfulResults);
        CHECK(repeatedFrameAccepted);
        CHECK(executions == expectedCalls);
        CHECK(notifications == expectedCalls);
        CHECK(manager.FindCommand("testDeferredStress") != nullptr);
        CHECK(scope.Retire());
        CHECK(lifecycle.Flush());
        CHECK(manager.FindCommand("testDeferredStress") == nullptr);
    }
}

void TestOwnerThreadRejections()
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    DeferredCallbackScope scope(lifecycle);
    CHECK(manager.RegisterDeferredCommand(scope, { "testDeferredThread", "Reject worker-side lifecycle mutation.",
        [](const Command::Args&)
        {
            return Command::Result{ true, "owner" };
        }, [](std::string_view, size_t)
        {
            return std::vector<std::string>{ "owner" };
        } }));
    auto* command = manager.FindCommand("testDeferredThread");
    CHECK(command != nullptr);
    auto rejected = std::async(std::launch::async, [&]
    {
        const bool registered = manager.RegisterDeferredCommand(scope, { "testDeferredWorker", "Rejected registration.",
            [](const Command::Args&)
            {
                return Command::Result{ true, {} };
            } });
        const bool observed = manager.ObserveDeferredQueuedCommandResults(scope, [](const Command::Result&)
        {
        });
        return !registered && !observed && !manager.UnregisterCommand("testDeferredThread")
            && command->Suggest("", 0).empty() && !lifecycle.BeginFrame(1) && !lifecycle.Flush();
    });
    CHECK(rejected.get());
    CHECK(ExecuteOne("testDeferredThread").output == "owner");
    CHECK(command->Suggest("", 0) == std::vector<std::string>{ "owner" });
    CHECK(scope.Retire());
    CHECK(lifecycle.Flush());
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
        const auto mode = argumentCount > 1 && std::string(arguments[1]) == "compatibility"
            ? ConsoleExecutionMode::Compatibility : ConsoleExecutionMode::Queued;
        CHECK(ConsoleManager::Get().SetExecutionModeDefault(mode));
        TestStableCallbacks();
        TestPublicationAndCancellation();
        TestCompletionPublicationAndRemoval();
        TestExactRemovalAndLegacyReset();
        TestOwnerRetirement();
        TestDeferredResultObservers();
        TestConcurrentSubmissionStress();
        TestOwnerThreadRejections();
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
