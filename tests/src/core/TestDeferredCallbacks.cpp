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

#include <donut/core/CallbackLifecycle.h>
#include <donut/core/log.h>
#include <donut/tests/utils.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace donut;

static void TestLifecycleBoundaries()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(10));
    core::DeferredCallbackScope canceled(lifecycle);
    int published = 0;
    int removed = 0;
    {
        core::CallbackLifecycle::DispatchScope outer(lifecycle);
        CHECK(outer);
        CHECK(canceled.AddRegistration([&]
        {
            ++published;
        }, [&]
        {
            ++removed;
        }));
        {
            core::CallbackLifecycle::DispatchScope inner(lifecycle);
            CHECK(inner);
            CHECK(published == 0);
            CHECK(!lifecycle.BeginFrame(11));
            CHECK(!lifecycle.Flush());
        }
        CHECK(published == 0);
        CHECK(canceled.Retire());
    }
    CHECK(published == 0 && removed == 0);
    CHECK(lifecycle.BeginFrame(10));
    CHECK(removed == 0);
    CHECK(!lifecycle.BeginFrame(9));
    CHECK(lifecycle.BeginFrame(11));
    CHECK(removed == 1);

    core::DeferredCallbackScope active(lifecycle);
    {
        core::CallbackLifecycle::DispatchScope dispatch(lifecycle);
        CHECK(active.AddRegistration([&]
        {
            ++published;
        }, [&]
        {
            ++removed;
        }));
        CHECK(published == 0);
    }
    CHECK(published == 1);
    CHECK(active.Retire());
    CHECK(lifecycle.BeginFrame(11));
    CHECK(removed == 1);
    CHECK(lifecycle.BeginFrame(12));
    CHECK(removed == 2);

    core::DeferredCallbackScope createdDuringRemoval(lifecycle);
    bool registeredDuringRemoval = false;
    int laterRemoval = 0;
    CHECK(lifecycle.DeferRemoval([&]
    {
        registeredDuringRemoval = createdDuringRemoval.AddRegistration([&]
        {
            ++published;
        }, [&]
        {
            ++removed;
        });
        lifecycle.DeferRemoval([&]
        {
            ++laterRemoval;
        });
    }));
    CHECK(lifecycle.BeginFrame(13));
    CHECK(registeredDuringRemoval && published == 2 && laterRemoval == 0);
    CHECK(lifecycle.BeginFrame(13));
    CHECK(laterRemoval == 0);
    CHECK(lifecycle.BeginFrame(14));
    CHECK(laterRemoval == 1);
    CHECK(createdDuringRemoval.Retire());
    CHECK(lifecycle.Flush());
    CHECK(removed == 3);

    bool wrongThreadRejected = false;
    std::thread wrongThread([&]
    {
        core::CallbackLifecycle::DispatchScope rejected(lifecycle);
        wrongThreadRejected = !rejected && !lifecycle.Initialize() && !lifecycle.BeginFrame(15)
            && !lifecycle.Flush() && !lifecycle.DeferRemoval([]
            {
            }) && !createdDuringRemoval.Retire();
    });
    wrongThread.join();
    CHECK(wrongThreadRejected);
}

static void TestStableCallbacksAndFairDelivery()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    core::DeferredCallbackScope first(lifecycle);
    core::DeferredCallbackScope second(lifecycle);
    std::vector<int> firstCounts;
    std::vector<int> secondCounts;
    CHECK(log::ObserveDeferred(first, [count = 0, &firstCounts](log::Severity, const char*) mutable
    {
        firstCounts.push_back(++count);
    }));
    CHECK(log::ObserveDeferred(second, [count = 0, &secondCounts](log::Severity, const char*) mutable
    {
        secondCounts.push_back(++count);
    }));
    log::info("first");
    log::info("second");
    CHECK(firstCounts.empty() && secondCounts.empty());
    CHECK(log::ProcessDeferredMessages(lifecycle, 1) == 1);
    CHECK(log::ProcessDeferredMessages(lifecycle, 1) == 1);
    CHECK(firstCounts == std::vector<int>{ 1 } && secondCounts == std::vector<int>{ 1 });
    CHECK(log::ProcessDeferredMessages(lifecycle, 1) == 1);
    CHECK(log::ProcessDeferredMessages(lifecycle, 1) == 1);
    CHECK((firstCounts == std::vector<int>{ 1, 2 }));
    CHECK((secondCounts == std::vector<int>{ 1, 2 }));
    CHECK(log::ProcessDeferredMessages(lifecycle) == 0);
    CHECK(first.Retire() && second.Retire());
    CHECK(lifecycle.Flush());
}

static void TestSameFramePublicationAndReciprocalRetirement()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    core::DeferredCallbackScope first(lifecycle);
    core::DeferredCallbackScope added(lifecycle);
    bool registered = false;
    bool attempted = false;
    bool reentryRejected = false;
    std::vector<std::string> addedMessages;
    CHECK(log::ObserveDeferred(first, [&](log::Severity, const char*)
    {
        if (!attempted)
        {
            attempted = true;
            registered = log::ObserveDeferred(added, [&](log::Severity, const char* message)
            {
                addedMessages.emplace_back(message);
            });
            reentryRejected = log::ProcessDeferredMessages(lifecycle) == 0
                && !lifecycle.BeginFrame(1) && !lifecycle.Flush();
            log::info("during-dispatch");
        }
    }));
    log::info("before-publication");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 1);
    CHECK(registered && reentryRejected);
    log::info("after-publication");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 3);
    CHECK(addedMessages == std::vector<std::string>{ "after-publication" });
    CHECK(first.Retire() && added.Retire());
    CHECK(lifecycle.BeginFrame(1));

    core::DeferredCallbackScope left(lifecycle);
    core::DeferredCallbackScope right(lifecycle);
    int leftCalls = 0;
    int rightCalls = 0;
    bool retirementAccepted = true;
    CHECK(log::ObserveDeferred(left, [&](log::Severity, const char*)
    {
        ++leftCalls;
        retirementAccepted = right.Retire() && retirementAccepted;
    }));
    CHECK(log::ObserveDeferred(right, [&](log::Severity, const char*)
    {
        ++rightCalls;
        retirementAccepted = left.Retire() && retirementAccepted;
    }));
    log::info("reciprocal-first");
    log::info("reciprocal-second");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 4);
    CHECK(retirementAccepted && leftCalls == 2 && rightCalls == 2);
    CHECK(lifecycle.BeginFrame(1));
    log::info("same-frame");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 2);
    CHECK(lifecycle.BeginFrame(2));
    log::info("next-frame");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 0);
    CHECK(leftCalls == 3 && rightCalls == 3);
    CHECK(lifecycle.Flush());
}

class RetiredOwner
{
public:
    RetiredOwner(core::CallbackLifecycle& lifecycle, bool& destroyed, bool& removedBeforeDestruction)
        : scope(lifecycle), m_destroyed(destroyed), m_removedBeforeDestruction(removedBeforeDestruction)
    {
    }

    ~RetiredOwner()
    {
        m_removedBeforeDestruction = associationsRemoved;
        m_destroyed = true;
        log::info("owner-destroyed");
    }

    core::DeferredCallbackScope scope;
    bool associationsRemoved = false;
    int calls = 0;

private:
    bool& m_destroyed;
    bool& m_removedBeforeDestruction;
};

static void TestOwnerRetirementAndShutdown()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    CHECK(lifecycle.BeginFrame(0));
    bool destroyed = false;
    bool removedBeforeDestruction = false;
    auto owner = std::make_shared<RetiredOwner>(lifecycle, destroyed, removedBeforeDestruction);
    auto* borrowedOwner = owner.get();
    CHECK(log::ObserveDeferred(owner->scope, [borrowedOwner](log::Severity, const char*)
    {
        ++borrowedOwner->calls;
    }));
    CHECK(owner->scope.AddRegistration([]
    {
    }, [borrowedOwner]
    {
        borrowedOwner->associationsRemoved = true;
    }));
    std::weak_ptr<RetiredOwner> weakOwner = owner;
    CHECK(owner->scope.RetireOwner(owner));
    owner.reset();
    log::info("owner-still-alive");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 1);
    CHECK(!destroyed && borrowedOwner->calls == 1);
    CHECK(lifecycle.BeginFrame(0));
    CHECK(!weakOwner.expired());
    log::info("discard-at-retirement");
    CHECK(lifecycle.BeginFrame(1));
    CHECK(destroyed && removedBeforeDestruction && weakOwner.expired());
    CHECK(log::ProcessDeferredMessages(lifecycle) == 0);

    auto shutdownOwner = std::make_shared<RetiredOwner>(lifecycle, destroyed, removedBeforeDestruction);
    destroyed = false;
    CHECK(shutdownOwner->scope.AddRegistration([]
    {
    }, []
    {
    }));
    CHECK(shutdownOwner->scope.RetireOwner(shutdownOwner));
    shutdownOwner.reset();
    CHECK(!destroyed);
    CHECK(lifecycle.Flush());
    CHECK(destroyed);
}

static void TestOverflowAndObserverFailures()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    core::DeferredCallbackScope scope(lifecycle);
    std::vector<std::string> messages;
    CHECK(log::ObserveDeferred(scope, [&](log::Severity, const char* message)
    {
        messages.emplace_back(message);
    }));
    for (size_t message = 0; message <= log::maximumDeferredLogMessages; ++message)
    {
        log::info("%zu", message);
    }
    CHECK(log::ProcessDeferredMessages(lifecycle, 0) == 0);
    CHECK(log::ProcessDeferredMessages(lifecycle, log::maximumDeferredLogMessages + 1)
        == log::maximumDeferredLogMessages);
    CHECK(messages.front() == "1" && messages.back() == std::to_string(log::maximumDeferredLogMessages));
    CHECK(scope.Retire());
    CHECK(lifecycle.Flush());

    core::DeferredCallbackScope failures(lifecycle);
    int remainingCalls = 0;
    CHECK(log::ObserveDeferred(failures, [](log::Severity, const char*)
    {
        throw std::runtime_error("Expected observer failure");
    }));
    CHECK(log::ObserveDeferred(failures, [&](log::Severity, const char*)
    {
        ++remainingCalls;
    }));
    log::info("after-failure");
    CHECK(log::ProcessDeferredMessages(lifecycle) == 2);
    CHECK(remainingCalls == 1);
    CHECK(failures.Retire());
    CHECK(lifecycle.Flush());
}

class CaptureLifetime
{
public:
    CaptureLifetime(std::thread::id ownerThread, std::atomic<int>& destroyed, std::atomic<bool>& correctThread)
        : m_ownerThread(ownerThread), m_destroyed(destroyed), m_correctThread(correctThread)
    {
    }

    ~CaptureLifetime()
    {
        if (std::this_thread::get_id() != m_ownerThread)
        {
            m_correctThread = false;
        }
        ++m_destroyed;
        log::info("capture-destroyed");
    }

private:
    std::thread::id m_ownerThread;
    std::atomic<int>& m_destroyed;
    std::atomic<bool>& m_correctThread;
};

static void TestConcurrentProducerRetirementStress()
{
    core::CallbackLifecycle lifecycle;
    CHECK(lifecycle.Initialize());
    constexpr int iterationCount = 64;
    constexpr int producerCount = 4;
    constexpr int messagesBeforeRetirement = 100;
    constexpr int messagesDuringRetirement = 200;
    std::mutex mutex;
    std::condition_variable changed;
    int generation = -1;
    int ready = 0;
    int finished = 0;
    bool releaseRetirementRace = false;
    bool stop = false;
    std::vector<std::thread> producers;
    for (int producerIndex = 0; producerIndex < producerCount; ++producerIndex)
    {
        producers.emplace_back([&, producerIndex]
        {
            int processedGeneration = -1;
            for (;;)
            {
                std::unique_lock<std::mutex> lock(mutex);
                changed.wait(lock, [&]
                {
                    return stop || generation != processedGeneration;
                });
                if (stop)
                {
                    return;
                }
                processedGeneration = generation;
                lock.unlock();
                for (int message = 0; message < messagesBeforeRetirement; ++message)
                {
                    log::info("before-%d-%d-%d", processedGeneration, producerIndex, message);
                }
                lock.lock();
                ++ready;
                changed.notify_all();
                changed.wait(lock, [&]
                {
                    return releaseRetirementRace;
                });
                lock.unlock();
                for (int message = 0; message < messagesDuringRetirement; ++message)
                {
                    log::info("racing-%d-%d-%d", processedGeneration, producerIndex, message);
                }
                lock.lock();
                ++finished;
                changed.notify_all();
            }
        });
    }
    std::atomic<int> destroyed{ 0 };
    std::atomic<bool> correctThread{ true };
    bool stressPassed = true;
    for (int iteration = 0; iteration < iterationCount; ++iteration)
    {
        CHECK(lifecycle.BeginFrame(static_cast<uint64_t>(iteration) * 2));
        core::DeferredCallbackScope scope(lifecycle);
        int delivered = 0;
        auto capture = std::make_shared<CaptureLifetime>(std::this_thread::get_id(), destroyed, correctThread);
        CHECK(log::ObserveDeferred(scope, [capture, &delivered](log::Severity, const char*)
        {
            ++delivered;
        }));
        capture.reset();
        {
            std::lock_guard<std::mutex> lock(mutex);
            ready = 0;
            finished = 0;
            releaseRetirementRace = false;
            generation = iteration;
        }
        changed.notify_all();
        {
            std::unique_lock<std::mutex> lock(mutex);
            stressPassed = changed.wait_for(lock, std::chrono::seconds(10), [&]
            {
                return ready == producerCount;
            })
                && stressPassed;
        }
        stressPassed = log::ProcessDeferredMessages(lifecycle, 17) == 17 && delivered == 17 && stressPassed;
        CHECK(scope.Retire());
        {
            std::lock_guard<std::mutex> lock(mutex);
            releaseRetirementRace = true;
        }
        changed.notify_all();
        CHECK(lifecycle.BeginFrame(static_cast<uint64_t>(iteration) * 2 + 1));
        {
            std::unique_lock<std::mutex> lock(mutex);
            stressPassed = changed.wait_for(lock, std::chrono::seconds(10), [&]
            {
                return finished == producerCount;
            })
                && stressPassed;
        }
        stressPassed = log::ProcessDeferredMessages(lifecycle) == 0 && delivered == 17
            && destroyed == iteration + 1 && correctThread && stressPassed;
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        stop = true;
    }
    changed.notify_all();
    for (auto& producer : producers)
    {
        producer.join();
    }
    CHECK(stressPassed);
    CHECK(lifecycle.Flush());
}

int main()
{
    log::SetCallback([](log::Severity, const char*)
    {
    });
    try
    {
        TestLifecycleBoundaries();
        TestStableCallbacksAndFairDelivery();
        TestSameFramePublicationAndReciprocalRetirement();
        TestOwnerRetirementAndShutdown();
        TestOverflowAndObserverFailures();
        TestConcurrentProducerRetirementStress();
    }
    catch (const std::exception& exception)
    {
        std::fprintf(stderr, "%s\n", exception.what());
        log::ResetCallback();
        return 1;
    }
    log::ResetCallback();
    return 0;
}