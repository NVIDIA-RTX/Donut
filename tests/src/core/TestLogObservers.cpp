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
#include <donut/tests/utils.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

using namespace donut;

static void TestConcurrentObservation()
{
    std::atomic<int> primaryMessages{ 0 };
    std::atomic<int> observedMessages{ 0 };
    log::SetCallback([&](log::Severity, const char*)
    {
        ++primaryMessages;
    });
    auto subscription = log::Observe([&](log::Severity, const char*)
    {
        ++observedMessages;
    });
    std::vector<std::thread> producers;
    for (int producer = 0; producer < 4; ++producer)
    {
        producers.emplace_back([]
        {
            for (int message = 0; message < 500; ++message)
            {
                log::info("Concurrent message %d", message);
            }
        });
    }
    for (auto& producer : producers)
    {
        producer.join();
    }
    CHECK(primaryMessages == 2000);
    CHECK(observedMessages == 2000);
    subscription.Reset();
    log::info("Primary remains installed");
    CHECK(primaryMessages == 2001);
    CHECK(observedMessages == 2000);
    log::ResetCallback();
}

static void TestUnsubscribeInFlight()
{
    log::SetCallback([](log::Severity, const char*)
    {
    });
    std::promise<void> entered;
    std::promise<void> release;
    auto releaseFuture = release.get_future().share();
    std::atomic<int> calls{ 0 };
    auto subscription = log::Observe([&](log::Severity, const char*)
    {
        ++calls;
        entered.set_value();
        releaseFuture.wait();
    });
    std::thread producer([]
    {
        log::info("In flight");
    });
    entered.get_future().wait();
    auto removal = std::async(std::launch::async, [&]
    {
        subscription.Reset();
    });
    CHECK(removal.wait_for(std::chrono::milliseconds(20)) == std::future_status::timeout);
    release.set_value();
    removal.get();
    producer.join();
    log::info("Removed");
    CHECK(calls == 1);
    log::ResetCallback();
}

static void TestReentrancyAndExceptions()
{
    int primaryMessages = 0;
    int observedMessages = 0;
    log::SetCallback([&](log::Severity, const char*)
    {
        ++primaryMessages;
    });
    log::Subscription subscription;
    subscription = log::Observe([&](log::Severity, const char*)
    {
        ++observedMessages;
        log::info("Nested message");
        subscription.Reset();
    });
    log::info("Outer message");
    CHECK(primaryMessages == 2);
    CHECK(observedMessages == 1);
    auto throwingObserver = log::Observe([](log::Severity, const char*)
    {
        throw std::runtime_error("Observer failed");
    });
    log::info("Still delivered");
    CHECK(primaryMessages == 3);
    throwingObserver.Reset();
    log::ResetCallback();
}

int main()
{
    try
    {
        TestConcurrentObservation();
        TestUnsubscribeInFlight();
        TestReentrancyAndExceptions();
    }
    catch (const std::exception& exception)
    {
        std::fprintf(stderr, "%s\n", exception.what());
        return 1;
    }
    return 0;
}
