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

#include <donut/engine/CommandResultSubscription.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/core/log.h>
#include <donut/tests/utils.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>

using namespace donut::engine::console;

static_assert(!std::is_copy_constructible_v<CommandResultSubscription>);
static_assert(!std::is_copy_assignable_v<CommandResultSubscription>);
static_assert(std::is_nothrow_move_constructible_v<CommandResultSubscription>);
static_assert(std::is_nothrow_move_assignable_v<CommandResultSubscription>);

namespace
{
class StartupFile
{
public:
    StartupFile()
    {
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (size_t attempt = 0; attempt < 100; ++attempt)
        {
            m_directory = std::filesystem::temp_directory_path()
                / ("donut-command-results-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(m_directory))
            {
                return;
            }
        }
        throw std::runtime_error("Could not create a unique command result test directory.");
    }

    ~StartupFile()
    {
        std::error_code error;
        std::filesystem::remove_all(m_directory, error);
    }

    StartupFile(const StartupFile&) = delete;
    StartupFile& operator=(const StartupFile&) = delete;
    StartupFile(StartupFile&&) = delete;
    StartupFile& operator=(StartupFile&&) = delete;

    std::filesystem::path Write() const
    {
        const auto filename = m_directory / "startup.cfg";
        std::ofstream output(filename, std::ios::binary);
        CHECK(output.is_open());
        output << "echo startup-result-marker";
        output.close();
        CHECK(output.good());
        return filename;
    }

private:
    std::filesystem::path m_directory;
};

void CheckResults(const std::vector<Command::Result>& actual, const std::vector<Command::Result>& expected)
{
    CHECK(actual.size() == expected.size());
    for (size_t index = 0; index < actual.size(); ++index)
    {
        CHECK(actual[index].status == expected[index].status);
        CHECK(actual[index].output == expected[index].output);
    }
}

void TestStartupAndImmediateResults()
{
    auto& manager = ConsoleManager::Get();
    size_t notifications = 0;
    auto subscription = manager.ObserveQueuedCommandResults([&](const Command::Result&)
    {
        ++notifications;
    });
    StartupFile file;
    std::string diagnostic;
    std::string output;
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", "2", "+execute", file.Write().string() },
        &diagnostic, &output));
    CHECK(diagnostic.empty());
    CHECK(output.find("startup-result-marker") != std::string::npos);
    CHECK(manager.GetExecutionMode() == ConsoleExecutionMode::Compatibility);
    CHECK(manager.IsExecutionModeLocked());
    CHECK(notifications == 0);

    Interpreter interpreter;
    const auto interpreted = interpreter.Execute("echo interpreter-result-marker");
    CHECK(interpreted.status && interpreted.output == "interpreter-result-marker");
    const auto arguments = manager.ExecuteArguments({ "echo", "arguments-result-marker" });
    CHECK(arguments.status && arguments.output == "arguments-result-marker");
    auto* command = manager.FindCommand("echo");
    CHECK(command != nullptr);
    const auto direct = command->Execute({ "echo", "direct-result-marker" });
    CHECK(direct.status && direct.output == "direct-result-marker");
    CHECK(notifications == 0);
}

void TestQueuedResultsAndLimits()
{
    auto& manager = ConsoleManager::Get();
    std::vector<Command::Result> observed;
    std::vector<Command::Result> secondObserved;
    auto first = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        observed.push_back(result);
    });
    auto second = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        secondObserved.push_back(result);
    });
    ScopedCommandRegistration command("testResultStatus", "Return successful, failed, or empty output.",
        [](const Command::Args& arguments)
        {
            const auto& value = arguments.at(1);
            return Command::Result{ value != "failure", value == "empty" ? std::string() : value };
        });
    std::vector<std::string> logs;
    auto logSubscription = donut::log::Observe([&](donut::log::Severity, const char* message)
    {
        logs.emplace_back(message);
    });
    std::string diagnostic;
    CHECK(!manager.Submit("echo \"unterminated", &diagnostic));
    CHECK(!diagnostic.empty());
    CHECK(manager.ProcessQueuedCommands().empty());
    CHECK(observed.empty() && secondObserved.empty());
    CHECK(manager.Submit("testResultStatus success; testResultStatus failure; testResultStatus empty; testResultMissing"));
    CHECK(observed.empty());
    CHECK(manager.ProcessQueuedCommands(0).empty());
    CHECK(observed.empty() && manager.GetQueuedCommandCount() == 4);
    const auto firstResults = manager.ProcessQueuedCommands(2);
    CheckResults(firstResults, { { true, "success" }, { false, "failure" } });
    CheckResults(observed, firstResults);
    CheckResults(secondObserved, firstResults);
    CHECK(manager.GetQueuedCommandCount() == 2);
    const auto remainingResults = manager.ProcessQueuedCommands();
    CHECK(remainingResults.size() == 2);
    CHECK(remainingResults[0].status && remainingResults[0].output.empty());
    CHECK(!remainingResults[1].status && !remainingResults[1].output.empty());
    auto allResults = firstResults;
    allResults.insert(allResults.end(), remainingResults.begin(), remainingResults.end());
    CheckResults(observed, allResults);
    CheckResults(secondObserved, allResults);
    CHECK(manager.ProcessQueuedCommands().empty());
    CHECK(observed.size() == 4 && secondObserved.size() == 4);
    CHECK(logs.empty());
}

void TestSubscriptionLifetime()
{
    auto& manager = ConsoleManager::Get();
    CommandResultSubscription empty;
    CHECK(!empty);
    empty.Reset();
    auto noCallback = manager.ObserveQueuedCommandResults({});
    CHECK(!noCallback);
    size_t notifications = 0;
    size_t replacedNotifications = 0;
    {
        auto original = manager.ObserveQueuedCommandResults([&](const Command::Result&)
        {
            ++notifications;
        });
        CHECK(original);
        auto moved = std::move(original);
        CHECK(!original && moved);
        original.Reset();
        auto assigned = manager.ObserveQueuedCommandResults([&](const Command::Result&)
        {
            ++replacedNotifications;
        });
        assigned = std::move(moved);
        CHECK(!moved && assigned);
        CHECK(manager.Submit("echo lifetime"));
        CHECK(manager.ProcessQueuedCommands().size() == 1);
        CHECK(notifications == 1 && replacedNotifications == 0);
        assigned.Reset();
        assigned.Reset();
        CHECK(!assigned);
        CHECK(manager.Submit("echo reset"));
        CHECK(manager.ProcessQueuedCommands().size() == 1);
        CHECK(notifications == 1);
        assigned = manager.ObserveQueuedCommandResults([&](const Command::Result&)
        {
            ++notifications;
        });
    }
    CHECK(manager.Submit("echo destroyed"));
    CHECK(manager.ProcessQueuedCommands().size() == 1);
    CHECK(notifications == 1 && replacedNotifications == 0);

    std::vector<int> capturedCounts;
    auto mutableSubscription = manager.ObserveQueuedCommandResults([count = 0, &capturedCounts](const Command::Result&) mutable
    {
        capturedCounts.push_back(++count);
    });
    CHECK(manager.Submit("echo first; echo second"));
    CHECK(manager.ProcessQueuedCommands().size() == 2);
    CHECK(capturedCounts == std::vector<int>({ 1, 2 }));
}

void TestSubscriptionChangesDuringNotification()
{
    auto& manager = ConsoleManager::Get();
    std::vector<std::string> delivery;
    CommandResultSubscription first;
    CommandResultSubscription removed;
    CommandResultSubscription added;
    first = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        delivery.push_back("first:" + result.output);
        first.Reset();
        removed.Reset();
        added = manager.ObserveQueuedCommandResults([&](const Command::Result& next)
        {
            delivery.push_back("added:" + next.output);
        });
    });
    removed = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        delivery.push_back("removed:" + result.output);
    });
    auto stable = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        delivery.push_back("stable:" + result.output);
    });
    CHECK(manager.Submit("echo one; echo two"));
    CHECK(manager.ProcessQueuedCommands().size() == 2);
    CHECK(delivery == std::vector<std::string>({ "first:one", "stable:one", "stable:two", "added:two" }));
    CHECK(!first && !removed && added && stable);
}

void TestObserverExceptions()
{
    auto& manager = ConsoleManager::Get();
    size_t failures = 0;
    size_t deliveries = 0;
    auto throwing = manager.ObserveQueuedCommandResults([&](const Command::Result&)
    {
        if (++failures == 1)
        {
            throw std::runtime_error("Expected observer failure.");
        }
        throw 7;
    });
    auto following = manager.ObserveQueuedCommandResults([&](const Command::Result&)
    {
        ++deliveries;
    });
    const auto previousCallback = donut::log::GetCallback();
    donut::log::SetCallback([](donut::log::Severity, const char*)
    {
        throw std::runtime_error("Expected warning logger failure.");
    });
    CHECK(manager.Submit("echo one; echo two"));
    const auto results = manager.ProcessQueuedCommands();
    donut::log::SetCallback(previousCallback);
    CheckResults(results, { { true, "one" }, { true, "two" } });
    CHECK(failures == 2 && deliveries == 2);
    CHECK(manager.GetQueuedCommandCount() == 0);
}

void TestReentryAndSubmissionDuringNotification()
{
    auto& manager = ConsoleManager::Get();
    const auto processingThread = std::this_thread::get_id();
    std::vector<std::thread::id> callbackThreads;
    std::vector<Command::Result> nestedResults;
    bool callbackSubmitted = false;
    bool workerSubmitted = false;
    auto subscription = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        callbackThreads.push_back(std::this_thread::get_id());
        if (result.output == "outer")
        {
            nestedResults = manager.ProcessQueuedCommands();
            callbackSubmitted = manager.Submit("echo callback");
            std::thread worker([&]()
            {
                workerSubmitted = manager.Submit("echo worker");
            });
            worker.join();
        }
    });
    CHECK(manager.Submit("echo outer"));
    CheckResults(manager.ProcessQueuedCommands(), { { true, "outer" } });
    CHECK(nestedResults.empty());
    CHECK(callbackSubmitted && workerSubmitted);
    CHECK(manager.GetQueuedCommandCount() == 2);
    CHECK(callbackThreads == std::vector<std::thread::id>({ processingThread }));
    CheckResults(manager.ProcessQueuedCommands(), { { true, "callback" }, { true, "worker" } });
    CHECK(callbackThreads == std::vector<std::thread::id>({ processingThread, processingThread, processingThread }));
    CHECK(manager.GetQueuedCommandCount() == 0);
}

void TestRegistryResetPreservesObservers()
{
    auto& manager = ConsoleManager::Get();
    std::vector<Command::Result> observed;
    auto subscription = manager.ObserveQueuedCommandResults([&](const Command::Result& result)
    {
        observed.push_back(result);
    });
    CHECK(manager.Submit("echo discarded"));
    manager.ResetRegistry();
    CHECK(manager.GetQueuedCommandCount() == 0);
    CHECK(observed.empty() && subscription);
    ScopedCommandRegistration command("testResultAfterReset", "Return output after the registry is cleared.",
        [](const Command::Args&)
        {
            return Command::Result{ true, "after-reset" };
        });
    CHECK(manager.Submit("testResultAfterReset"));
    const auto results = manager.ProcessQueuedCommands();
    CheckResults(results, { { true, "after-reset" } });
    CheckResults(observed, results);
}

void TestLegacyModeRejection()
{
    auto& manager = ConsoleManager::Get();
    size_t notifications = 0;
    auto subscription = manager.ObserveQueuedCommandResults([&](const Command::Result&)
    {
        ++notifications;
    });
    CHECK(manager.ApplyStartupArguments({ "+consoleExecutionMode", "0" }));
    std::string diagnostic;
    CHECK(!manager.Submit("echo rejected", &diagnostic));
    CHECK(!diagnostic.empty());
    const auto rejected = manager.ProcessQueuedCommands();
    CHECK(rejected.size() == 1);
    CHECK(!rejected.front().status && !rejected.front().output.empty());
    Interpreter interpreter;
    CHECK(interpreter.Execute("echo immediate").status);
    CHECK(notifications == 0);
}
}

int main(int argumentCount, char** arguments)
{
    donut::log::ConsoleApplicationMode();
    try
    {
        CHECK(donut::engine::console::ConsoleManager::Get().InitializeProcessingThread());
        if (argumentCount > 1)
        {
            CHECK(std::string(arguments[1]) == "legacy");
            TestLegacyModeRejection();
            return 0;
        }
        TestStartupAndImmediateResults();
        TestQueuedResultsAndLimits();
        TestSubscriptionLifetime();
        TestSubscriptionChangesDuringNotification();
        TestObserverExceptions();
        TestReentryAndSubmissionDuringNotification();
        TestRegistryResetPreservesObservers();
    }
    catch (const std::exception& exception)
    {
        std::fprintf(stderr, "%s\n", exception.what());
        return 1;
    }
    return 0;
}
