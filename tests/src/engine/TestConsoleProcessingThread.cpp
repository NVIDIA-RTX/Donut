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
#include <donut/engine/ConsoleManager.h>
#include <donut/tests/utils.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <future>
#include <string>
#include <thread>
#include <vector>

using namespace donut::core;
using namespace donut::engine::console;

namespace
{
bool IsRejected(const std::vector<Command::Result>& results)
{
    return results.size() == 1 && !results.front().status && !results.front().output.empty();
}

// Exercise immediate registrations alongside deferred registrations without hiding other warnings.
ScopedCommandRegistration RegisterImmediateTestCommand(const CommandDesc& description)
{
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    auto registration = ConsoleManager::Get().RegisterScopedCommand(description);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    return registration;
}

void TestExplicitInitialization(ConsoleExecutionMode mode, const std::atomic<size_t>& logCount)
{
    auto firstAccess = std::async(std::launch::async, []
    {
        auto& manager = ConsoleManager::Get();
        const bool initiallyUnlocked = !manager.IsExecutionModeLocked();
        const auto results = manager.ProcessQueuedCommands();
        return initiallyUnlocked && IsRejected(results) && !manager.IsExecutionModeLocked()
            && manager.GetQueuedCommandCount() == 0;
    });
    CHECK(firstAccess.get());
    auto& manager = ConsoleManager::Get();
    CHECK(IsRejected(manager.ProcessQueuedCommands()));
    CHECK(!manager.IsExecutionModeLocked());
    CHECK(manager.SetExecutionModeDefault(mode));
    auto uninitializedWorker = std::async(std::launch::async, [&]
    {
        return IsRejected(manager.ProcessQueuedCommands());
    });
    CHECK(uninitializedWorker.get());
    CHECK(!manager.IsExecutionModeLocked());
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    DeferredCallbackScope scope(lifecycle);
    std::string diagnostic;
    CHECK(!manager.RegisterDeferredCommand(scope,
        { "testProcessingUninitialized", "Reject registration without a processing owner.", [](const Command::Args&)
        {
            return Command::Result{ true, {} };
        } }, &diagnostic));
    CHECK(!diagnostic.empty());
    CHECK(!manager.ObserveDeferredQueuedCommandResults(scope, [](const Command::Result&)
    {
    }));
    CHECK(manager.FindCommand("testProcessingUninitialized") == nullptr);
    CHECK(!manager.IsExecutionModeLocked());
    CHECK(scope.Retire());
    CHECK(lifecycle.Flush());
    CHECK(manager.Submit("echo initialized-on-owner"));
    CHECK(IsRejected(manager.ProcessQueuedCommands()));
    CHECK(manager.GetQueuedCommandCount() == 1);
    CHECK(logCount.load() == 0);

    CHECK(manager.InitializeProcessingThread(&diagnostic));
    CHECK(diagnostic.empty());
    CHECK(manager.InitializeProcessingThread(&diagnostic));
    CHECK(diagnostic.empty());
    auto rebind = std::async(std::launch::async, [&]
    {
        std::string workerDiagnostic;
        return !manager.InitializeProcessingThread(&workerDiagnostic) && !workerDiagnostic.empty();
    });
    CHECK(rebind.get());
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1);
    CHECK(results.front().status && results.front().output == "initialized-on-owner");
    CHECK(manager.GetQueuedCommandCount() == 0);
    CHECK(logCount.load() == 0);
}

void TestInitializedRejectionDoesNotLockMode(ConsoleExecutionMode mode, const std::atomic<size_t>& logCount)
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.SetExecutionModeDefault(mode));
    CHECK(manager.InitializeProcessingThread());
    CHECK(!manager.IsExecutionModeLocked());
    auto worker = std::async(std::launch::async, [&]
    {
        return IsRejected(manager.ProcessQueuedCommands());
    });
    CHECK(worker.get());
    CHECK(!manager.IsExecutionModeLocked());
    CHECK(manager.GetQueuedCommandCount() == 0 && logCount.load() == 0);
    CHECK(manager.SetExecutionModeDefault(mode));
    CHECK(manager.ProcessQueuedCommands().empty());
    CHECK(manager.IsExecutionModeLocked());
}

void TestRejectedProcessingPreservesState(const std::atomic<size_t>& logCount)
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    DeferredCallbackScope scope(lifecycle);
    ConsoleVariable value("testProcessingValue", "3", ConsoleVariableFlags::Integer);
    value.ClearModified();
    size_t variableChanges = 0;
    size_t immediateCalls = 0;
    size_t deferredCalls = 0;
    std::vector<Command::Result> observed;
    value.SetOnChangeCallback([&](Variable&)
    {
        ++variableChanges;
    });
    auto immediate = RegisterImmediateTestCommand({ "testProcessingImmediate", "Count immediate registrations.",
        [&](const Command::Args&)
        {
            ++immediateCalls;
            return Command::Result{ true, "immediate-result" };
        } });
    CHECK(static_cast<bool>(immediate));
    CHECK(manager.RegisterDeferredCommand(scope, { "testProcessingDeferred", "Count deferred registrations.",
        [&](const Command::Args&)
        {
            ++deferredCalls;
            return Command::Result{ true, "deferred-result" };
        } }));
    CHECK(manager.ObserveDeferredQueuedCommandResults(scope, [&](const Command::Result& result)
    {
        observed.push_back(result);
    }));
    CHECK(manager.Submit("testProcessingValue 9; testProcessingImmediate; testProcessingDeferred"));
    const auto originalState = value.GetState();
    const auto originalValue = value.GetString();
    const bool originalCommandLineAssignment = value.WasSetFromCommandLine();
    const auto originalRevision = manager.GetRegistryRevision();
    const auto originalLogs = logCount.load();
    auto worker = std::async(std::launch::async, [&]
    {
        const bool rejectedRetirement = !scope.Retire();
        return rejectedRetirement && IsRejected(manager.ProcessQueuedCommands());
    });
    CHECK(worker.get());
    CHECK(manager.GetQueuedCommandCount() == 3);
    CHECK(value.GetInteger() == 3 && value.GetString() == originalValue);
    CHECK(value.GetState() == originalState && !value.IsModified());
    CHECK(value.WasSetFromCommandLine() == originalCommandLineAssignment);
    CHECK(manager.GetRegistryRevision() == originalRevision);
    CHECK(variableChanges == 0 && immediateCalls == 0 && deferredCalls == 0);
    CHECK(observed.empty() && logCount.load() == originalLogs);
    CHECK(!scope.IsRetiring());

    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 3 && observed.size() == 3);
    for (size_t index = 0; index < results.size(); ++index)
    {
        CHECK(results[index].status && observed[index].status);
        CHECK(results[index].output == observed[index].output);
    }
    CHECK(results[1].output == "immediate-result" && results[2].output == "deferred-result");
    CHECK(value.GetInteger() == 9 && value.IsModified());
    CHECK(value.GetState().setby == VariableState::DonutConsole);
    CHECK(variableChanges == 1 && immediateCalls == 1 && deferredCalls == 1);
    CHECK(manager.ProcessQueuedCommands().empty());
    CHECK(observed.size() == 3 && logCount.load() == originalLogs);
    CHECK(scope.Retire());
    CHECK(lifecycle.BeginFrame(1));
    CHECK(lifecycle.Flush());
}

void TestWorkerOwnedLifecycleIsRejected()
{
    auto& manager = ConsoleManager::Get();
    auto worker = std::async(std::launch::async, [&]
    {
        CallbackLifecycle lifecycle;
        const bool initialized = lifecycle.Initialize();
        DeferredCallbackScope scope(lifecycle);
        std::string diagnostic;
        const bool registered = manager.RegisterDeferredCommand(scope,
            { "testProcessingForeignOwner", "Reject a separately owned lifecycle.", [](const Command::Args&)
            {
                return Command::Result{ true, "wrong-owner" };
            } }, &diagnostic);
        const bool observed = manager.ObserveDeferredQueuedCommandResults(scope, [](const Command::Result&)
        {
        });
        const bool retired = scope.Retire();
        const bool flushed = lifecycle.Flush();
        return initialized && !registered && !diagnostic.empty() && !observed && retired && flushed;
    });
    CHECK(worker.get());
    CHECK(manager.FindCommand("testProcessingForeignOwner") == nullptr);
    CHECK(manager.GetQueuedCommandCount() == 0);
}

void CheckRecreatedLifecycle()
{
    auto& manager = ConsoleManager::Get();
    CHECK(manager.InitializeProcessingThread());
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    DeferredCallbackScope scope(lifecycle);
    size_t calls = 0;
    CHECK(manager.RegisterDeferredCommand(scope, { "testProcessingRecreated", "Recreate a console lifecycle.",
        [&](const Command::Args&)
        {
            ++calls;
            return Command::Result{ true, "recreated" };
        } }));
    manager.ResetRegistry();
    CHECK(manager.FindCommand("testProcessingRecreated") != nullptr);
    auto worker = std::async(std::launch::async, [&]
    {
        return !manager.InitializeProcessingThread() && IsRejected(manager.ProcessQueuedCommands());
    });
    CHECK(worker.get());
    CHECK(manager.InitializeProcessingThread());
    CHECK(manager.Submit("testProcessingRecreated"));
    const auto results = manager.ProcessQueuedCommands();
    CHECK(results.size() == 1 && results.front().status && results.front().output == "recreated");
    CHECK(calls == 1);
    CHECK(scope.Retire());
    CHECK(lifecycle.Flush());
}

void TestConcurrentSubmissionAndRejectedProcessing(const std::atomic<size_t>& logCount)
{
    auto& manager = ConsoleManager::Get();
    CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    DeferredCallbackScope scope(lifecycle);
    constexpr size_t producerCount = 2;
    constexpr size_t commandsPerProducer = 128;
    constexpr size_t expectedCommands = producerCount * commandsPerProducer;
    const auto owner = std::this_thread::get_id();
    std::atomic<size_t> callbacks = 0;
    std::atomic<size_t> observations = 0;
    std::atomic<size_t> wrongThreadCallbacks = 0;
    CHECK(manager.RegisterDeferredCommand(scope, { "testProcessingStress", "Reject competing queue processors.",
        [&](const Command::Args&)
        {
            ++callbacks;
            if (std::this_thread::get_id() != owner)
            {
                ++wrongThreadCallbacks;
            }
            return Command::Result{ true, "stress" };
        } }));
    CHECK(manager.ObserveDeferredQueuedCommandResults(scope, [&](const Command::Result&)
    {
        ++observations;
        if (std::this_thread::get_id() != owner)
        {
            ++wrongThreadCallbacks;
        }
    }));
    const auto originalLogs = logCount.load();
    std::atomic<size_t> completedProducers = 0;
    std::atomic<size_t> rejectedSubmissions = 0;
    std::atomic<size_t> acceptedWorkerProcessing = 0;
    std::array<std::thread, producerCount> producers;
    for (auto& producer : producers)
    {
        producer = std::thread([&]
        {
            for (size_t command = 0; command < commandsPerProducer; ++command)
            {
                if (!manager.Submit("testProcessingStress"))
                {
                    ++rejectedSubmissions;
                }
                std::this_thread::yield();
            }
            ++completedProducers;
        });
    }
    std::thread competingProcessor([&]
    {
        for (size_t attempt = 0; attempt < expectedCommands * 2; ++attempt)
        {
            if (!IsRejected(manager.ProcessQueuedCommands(3)))
            {
                ++acceptedWorkerProcessing;
            }
            std::this_thread::yield();
        }
    });
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    size_t returnedResults = 0;
    bool validResults = true;
    while ((completedProducers.load() != producerCount || manager.GetQueuedCommandCount() != 0)
        && std::chrono::steady_clock::now() < deadline)
    {
        for (const auto& result : manager.ProcessQueuedCommands(17))
        {
            ++returnedResults;
            validResults = validResults && result.status && result.output == "stress";
        }
        std::this_thread::yield();
    }
    for (auto& producer : producers)
    {
        producer.join();
    }
    competingProcessor.join();
    const size_t remainingCommands = manager.GetQueuedCommandCount();
    manager.ClearQueuedCommands();
    CHECK(scope.Retire());
    CHECK(lifecycle.Flush());
    CHECK(remainingCommands == 0 && rejectedSubmissions.load() == 0);
    CHECK(acceptedWorkerProcessing.load() == 0 && wrongThreadCallbacks.load() == 0);
    CHECK(validResults && returnedResults == expectedCommands);
    CHECK(callbacks.load() == expectedCommands && observations.load() == expectedCommands);
    CHECK(logCount.load() == originalLogs);
}
}

int main(int argumentCount, char** arguments)
{
    std::atomic<size_t> logCount = 0;
    donut::log::SetCallback([&](donut::log::Severity, const char*)
    {
        ++logCount;
    });
    int exitCode = 0;
    try
    {
        CHECK(argumentCount <= 2);
        const std::string scenario = argumentCount == 2 ? arguments[1] : "queued";
        CHECK(scenario == "queued" || scenario == "compatibility"
            || scenario == "queued-unlocked" || scenario == "compatibility-unlocked");
        const auto mode = scenario == "compatibility" || scenario == "compatibility-unlocked"
            ? ConsoleExecutionMode::Compatibility : ConsoleExecutionMode::Queued;
        if (scenario == "queued-unlocked" || scenario == "compatibility-unlocked")
        {
            TestInitializedRejectionDoesNotLockMode(mode, logCount);
        }
        else
        {
            TestExplicitInitialization(mode, logCount);
            TestRejectedProcessingPreservesState(logCount);
            TestWorkerOwnedLifecycleIsRejected();
            CheckRecreatedLifecycle();
            CheckRecreatedLifecycle();
            TestConcurrentSubmissionAndRejectedProcessing(logCount);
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
