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

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

namespace donut::core
{
class DeferredCallbackScope;

// Owner-thread lifecycle for explicitly deferred callbacks. Worker threads may produce
// work, but registration, dispatch, and retirement belong to the initialized owner.
// This lifecycle must outlive its scopes. Retire every scope and Flush before shutdown.
class CallbackLifecycle
{
public:
    class DispatchScope
    {
    public:
        explicit DispatchScope(CallbackLifecycle& lifecycle = CallbackLifecycle::Get());
        ~DispatchScope();
        DispatchScope(const DispatchScope&) = delete;
        DispatchScope& operator=(const DispatchScope&) = delete;
        explicit operator bool() const;

    private:
        CallbackLifecycle* m_lifecycle = nullptr;
    };

    CallbackLifecycle() = default;
    ~CallbackLifecycle();
    CallbackLifecycle(const CallbackLifecycle&) = delete;
    CallbackLifecycle& operator=(const CallbackLifecycle&) = delete;
    static CallbackLifecycle& Get();
    // Call once on the owner thread before exposing this lifecycle to other threads.
    bool Initialize();
    bool IsOwnerThread() const;
    bool IsDispatching() const;
    // Call once before any deferred callbacks in a frame. Repeating a frame number
    // does not retire requests issued later in that frame. Older numbers are rejected.
    bool BeginFrame(uint64_t frameIndex);
    // Explicit idle maintenance for shutdown and hosts without a rendering loop.
    bool Flush();
    // Schedules a lifecycle operation, not a copied user callback. Owner thread only.
    // Removal hooks must not throw or dispatch user callbacks.
    bool DeferRemoval(std::function<void()> removal);

private:
    friend class DeferredCallbackScope;
    struct Registration;
    struct ScopeState;
    bool BeginDispatch();
    void EndDispatch();
    void PublishRegistrations();
    bool ApplyRemovals();
    bool AddRegistration(const std::shared_ptr<ScopeState>& scope,
        std::function<void()> activate, std::function<void()> remove);
    bool RetireScope(const std::shared_ptr<ScopeState>& scope, std::shared_ptr<void> owner);

    std::thread::id m_ownerThread;
    bool m_initialized = false;
    bool m_maintaining = false;
    bool m_publishing = false;
    bool m_hasFrame = false;
    uint64_t m_frameIndex = 0;
    size_t m_dispatchDepth = 0;
    size_t m_registrationCount = 0;
    std::vector<std::shared_ptr<Registration>> m_pendingRegistrations;
    std::vector<std::function<void()>> m_pendingRemovals;
};

// Explicit group of callback registrations. Retire before destroying this scope.
// For callbacks capturing an owner by pointer/reference, pass the still-live shared
// owner to RetireOwner BEFORE removing the owner's last application reference.
class DeferredCallbackScope
{
public:
    explicit DeferredCallbackScope(CallbackLifecycle& lifecycle = CallbackLifecycle::Get());
    ~DeferredCallbackScope();
    DeferredCallbackScope(const DeferredCallbackScope&) = delete;
    DeferredCallbackScope& operator=(const DeferredCallbackScope&) = delete;
    CallbackLifecycle& GetLifecycle() const;
    // Idle registration is immediately available. During dispatch, publication waits
    // until the outermost dispatch completes, allowing use later in the same frame.
    // Hooks implement registry publication/removal: they must not throw or dispatch
    // user callbacks. Remove also runs for canceled, never-published registrations.
    bool AddRegistration(std::function<void()> activate, std::function<void()> remove);
    // Retire alone requires borrowed callback targets to remain alive until maintenance.
    bool Retire();
    // All group registrations are removed before the retained owner is released.
    bool RetireOwner(std::shared_ptr<void> owner);
    bool IsRetiring() const;

private:
    CallbackLifecycle* m_lifecycle;
    std::shared_ptr<CallbackLifecycle::ScopeState> m_state;
};
}