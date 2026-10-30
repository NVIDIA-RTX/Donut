/*
* Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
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

#include <donut/core/log.h>
#include <cstdio>
#include <cstdarg>
#include <iterator>
#include <mutex>
#include <atomic>
#include <algorithm>
#include <vector>
#include <condition_variable>
#include <deque>
#include <utility>
#if _WIN32
#include <Windows.h>
#endif

namespace donut::log
{
    static constexpr size_t g_MessageBufferSize = 4096;

    static std::string g_ErrorMessageCaption = "Error";

#if _WIN32
    static std::atomic<bool> g_OutputToMessageBox = true;
    static std::atomic<bool> g_OutputToDebug = true;
    static std::atomic<bool> g_OutputToConsole = false;
#else
    static std::atomic<bool> g_OutputToMessageBox = false;
    static std::atomic<bool> g_OutputToDebug = false;
    static std::atomic<bool> g_OutputToConsole = true;
#endif

    static std::mutex g_LogMutex;
    
    void DefaultCallback(Severity severity, const char* message)
    {
        const char* severityText = "";
        switch (severity)
        {
        case Severity::Debug: severityText = "DEBUG";  break;
        case Severity::Info: severityText = "INFO";  break;
        case Severity::Warning: severityText = "WARNING"; break;
        case Severity::Error: severityText = "ERROR"; break;
        case Severity::Fatal: severityText = "FATAL ERROR"; break;
		default:
			break;
        }

        char buf[g_MessageBufferSize];
        snprintf(buf, std::size(buf), "%s: %s", severityText, message);

        {
            std::lock_guard<std::mutex> lockGuard(g_LogMutex);

#if _WIN32
            if (g_OutputToDebug)
            {
                OutputDebugStringA(buf);
                OutputDebugStringA("\n");
            }

            if (g_OutputToMessageBox)
            {
                if (severity == Severity::Error || severity == Severity::Fatal)
                {
                    MessageBoxA(0, buf, g_ErrorMessageCaption.c_str(), MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND | MB_TASKMODAL);
                }
            }

#endif
            if (g_OutputToConsole)
            {
                if (severity == Severity::Error || severity == Severity::Fatal)
                    fprintf(stderr, "%s\n", buf);
                else
                    fprintf(stdout, "%s\n", buf);
            }
        }

        if (severity == Severity::Fatal)
            abort();
    }

    void SetErrorMessageCaption(const char* caption)
    {
        std::lock_guard<std::mutex> lockGuard(g_LogMutex);
        g_ErrorMessageCaption = (caption) ? caption : "";
    }

    static Callback g_Callback = &DefaultCallback;
    static std::atomic<Severity> g_MinSeverity = Severity::Info;

struct ObserverState
{
    std::mutex mutex;
    std::condition_variable idle;
    Callback callback;
    bool enabled = true;
    size_t activeCalls = 0;
};

static thread_local std::vector<const ObserverState*> g_activeObservers;

struct CallbackRegistry
{
    std::mutex mutex;
    std::vector<std::shared_ptr<ObserverState>> observers;
};

static CallbackRegistry& GetCallbackRegistry()
{
    static auto* registry = new CallbackRegistry;
    return *registry;
}

Subscription::Subscription(std::shared_ptr<ObserverState> state) : m_state(std::move(state))
{
}
Subscription::~Subscription()
{
    Reset();
}
Subscription::Subscription(Subscription&& other) noexcept : m_state(std::move(other.m_state))
{
}
Subscription& Subscription::operator=(Subscription&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        m_state = std::move(other.m_state);
    }
    return *this;
}

void Subscription::Reset()
{
    auto state = std::move(m_state);
    if (!state)
    {
        return;
    }
    auto& registry = GetCallbackRegistry();
    {
        std::lock_guard<std::mutex> registryLock(registry.mutex);
        registry.observers.erase(std::remove(registry.observers.begin(), registry.observers.end(), state), registry.observers.end());
    }
    std::unique_lock<std::mutex> callbackLock(state->mutex);
    state->enabled = false;
    state->callback = nullptr;
    const size_t ownCalls = std::count(g_activeObservers.begin(), g_activeObservers.end(), state.get());
    state->idle.wait(callbackLock, [&]
    {
        return state->activeCalls <= ownCalls;
    });
}

Subscription Observe(Callback callback)
{
    if (!callback)
    {
        return {};
    }
    auto state = std::make_shared<ObserverState>();
    state->callback = std::move(callback);
    auto& registry = GetCallbackRegistry();
    std::lock_guard<std::mutex> registryLock(registry.mutex);
    registry.observers.push_back(state);
    return Subscription(std::move(state));
}

struct DeferredLogMessage
{
    Severity severity;
    std::string text;
};

struct DeferredObserverState
{
    core::CallbackLifecycle* lifecycle = nullptr;
    Callback callback;
    std::deque<DeferredLogMessage> messages;
    uint64_t lastDeliveryOrder = 0;
};

struct DeferredObserverRegistry
{
    std::mutex mutex;
    std::vector<std::shared_ptr<DeferredObserverState>> observers;
    uint64_t nextDeliveryOrder = 1;
};

static DeferredObserverRegistry& GetDeferredObserverRegistry()
{
    static auto* registry = new DeferredObserverRegistry;
    return *registry;
}

static void QueueDeferredMessage(Severity severity, const char* message)
{
    auto& registry = GetDeferredObserverRegistry();
    std::lock_guard<std::mutex> lock(registry.mutex);
    for (const auto& observer : registry.observers)
    {
        if (observer->messages.size() == maximumDeferredLogMessages)
        {
            observer->messages.pop_front();
        }
        observer->messages.push_back({ severity, message });
    }
}

bool ObserveDeferred(core::DeferredCallbackScope& scope, Callback callback)
{
    if (!callback || !scope.GetLifecycle().IsOwnerThread() || scope.IsRetiring())
    {
        return false;
    }
    auto observer = std::make_shared<DeferredObserverState>();
    observer->lifecycle = &scope.GetLifecycle();
    observer->callback = std::move(callback);
    return scope.AddRegistration([observer]
    {
        auto& registry = GetDeferredObserverRegistry();
        std::lock_guard<std::mutex> lock(registry.mutex);
        registry.observers.push_back(observer);
    }, [observer]
    {
        auto& registry = GetDeferredObserverRegistry();
        {
            std::lock_guard<std::mutex> lock(registry.mutex);
            registry.observers.erase(std::remove(registry.observers.begin(), registry.observers.end(), observer),
                registry.observers.end());
            observer->messages.clear();
        }
        // Captured objects may log during destruction. Release them on the owner
        // thread only after unlinking, without holding the producer queue lock.
        observer->callback = {};
    });
}

size_t ProcessDeferredMessages(core::CallbackLifecycle& lifecycle, size_t maximumMessages)
{
    if (!lifecycle.IsOwnerThread() || lifecycle.IsDispatching() || maximumMessages == 0)
    {
        return 0;
    }
    core::CallbackLifecycle::DispatchScope dispatch(lifecycle);
    if (!dispatch)
    {
        return 0;
    }
    struct Delivery
    {
        std::shared_ptr<DeferredObserverState> observer;
        DeferredLogMessage message;
    };
    std::vector<Delivery> deliveries;
    {
        auto& registry = GetDeferredObserverRegistry();
        std::lock_guard<std::mutex> lock(registry.mutex);
        while (deliveries.size() < maximumMessages)
        {
            std::shared_ptr<DeferredObserverState> selected;
            for (const auto& observer : registry.observers)
            {
                if (observer->lifecycle == &lifecycle && !observer->messages.empty()
                    && (!selected || observer->lastDeliveryOrder < selected->lastDeliveryOrder))
                {
                    selected = observer;
                }
            }
            if (!selected)
            {
                break;
            }
            // Persist fairness across calls, including a budget smaller than the
            // number of observers. Each observer's own messages remain ordered.
            selected->lastDeliveryOrder = registry.nextDeliveryOrder++;
            deliveries.push_back({ selected, std::move(selected->messages.front()) });
            selected->messages.pop_front();
        }
    }
    for (const auto& delivery : deliveries)
    {
        // This is the user-code boundary: one failing observer must not suppress
        // delivery to remaining observers. Expected API failures use return values.
        try
        {
            delivery.observer->callback(delivery.message.severity, delivery.message.text.c_str());
        }
        catch (...)
        {
            continue;
        }
    }
    return deliveries.size();
}
static void DispatchMessage(Severity severity, const char* message)
{
    QueueDeferredMessage(severity, message);
    Callback primaryCallback;
    std::vector<std::shared_ptr<ObserverState>> observers;
    {
        auto& registry = GetCallbackRegistry();
        std::lock_guard<std::mutex> registryLock(registry.mutex);
        primaryCallback = g_Callback;
        observers = registry.observers;
    }
    for (const auto& observer : observers)
    {
        if (std::find(g_activeObservers.begin(), g_activeObservers.end(), observer.get()) != g_activeObservers.end())
        {
            continue;
        }
        Callback callback;
        {
            std::lock_guard<std::mutex> callbackLock(observer->mutex);
            if (!observer->enabled)
            {
                continue;
            }
            callback = observer->callback;
            ++observer->activeCalls;
        }
        g_activeObservers.push_back(observer.get());
        try
        {
            callback(severity, message);
        }
        catch (...)
        {
            g_activeObservers.pop_back();
            std::lock_guard<std::mutex> callbackLock(observer->mutex);
            --observer->activeCalls;
            observer->idle.notify_all();
            // An observer must not suppress the primary destination, including fatal handling.
            continue;
        }
        g_activeObservers.pop_back();
        std::lock_guard<std::mutex> callbackLock(observer->mutex);
        --observer->activeCalls;
        observer->idle.notify_all();
    }
    if (primaryCallback)
    {
        primaryCallback(severity, message);
    }
}

    void SetMinSeverity(Severity severity)
    {
        g_MinSeverity = severity;
    }

    void SetCallback(Callback func)
    {
        std::lock_guard<std::mutex> registryLock(GetCallbackRegistry().mutex);
        g_Callback = func;
    }

	Callback GetCallback()
	{
        std::lock_guard<std::mutex> registryLock(GetCallbackRegistry().mutex);
		return g_Callback;
	}

    void ResetCallback()
    {
        SetCallback(&DefaultCallback);
    }
    
    void EnableOutputToMessageBox(bool enable)
    {
        g_OutputToMessageBox = enable;
    }
    
    void EnableOutputToConsole(bool enable)
    {
        g_OutputToConsole = enable;
    }
    
    void EnableOutputToDebug(bool enable)
    {
        g_OutputToDebug = enable;
    }

    void ConsoleApplicationMode()
    {
        g_OutputToConsole = true;
        g_OutputToDebug = true;
        g_OutputToMessageBox = false;
    }

    void message(Severity severity, const char* fmt...)
    {
        if (static_cast<int>(g_MinSeverity.load()) > static_cast<int>(severity))
        {
            return;
        }

        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(severity, buffer);

        va_end(args);
    }

    void debug(const char* fmt...)
    {
        if (static_cast<int>(g_MinSeverity.load()) > static_cast<int>(Severity::Debug))
        {
            return;
        }

        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(Severity::Debug, buffer);

        va_end(args);
    }

    void info(const char* fmt...)
    {
        if (static_cast<int>(g_MinSeverity.load()) > static_cast<int>(Severity::Info))
        {
            return;
        }

        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(Severity::Info, buffer);

        va_end(args);
    }

    void warning(const char* fmt...)
    {
        if (static_cast<int>(g_MinSeverity.load()) > static_cast<int>(Severity::Warning))
        {
            return;
        }

        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(Severity::Warning, buffer);

        va_end(args);
    }

    void error(const char* fmt...)
    {
        if (static_cast<int>(g_MinSeverity.load()) > static_cast<int>(Severity::Error))
        {
            return;
        }

        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(Severity::Error, buffer);

        va_end(args);
    }

    void fatal(const char* fmt...)
    {
        char buffer[g_MessageBufferSize];
        va_list args;
        va_start(args, fmt);
        vsnprintf(buffer, std::size(buffer), fmt, args);

        DispatchMessage(Severity::Fatal, buffer);

        va_end(args);
    }
}
