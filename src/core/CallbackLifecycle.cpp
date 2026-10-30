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

#include <cstdio>
#include <cstdlib>
#include <utility>

namespace donut::core
{
struct CallbackLifecycle::Registration
{
    std::function<void()> activate;
    std::function<void()> remove;
    bool published = false;
    bool removed = false;
};

struct CallbackLifecycle::ScopeState
{
    std::vector<std::shared_ptr<Registration>> registrations;
    std::shared_ptr<void> owner;
    bool retiring = false;
    bool retired = false;
};

CallbackLifecycle& CallbackLifecycle::Get()
{
    // Application lifetime avoids static destruction ordering with console declarations.
    static auto* lifecycle = new CallbackLifecycle;
    return *lifecycle;
}

CallbackLifecycle::~CallbackLifecycle()
{
    if (m_dispatchDepth != 0 || m_registrationCount != 0
        || !m_pendingRegistrations.empty() || !m_pendingRemovals.empty())
    {
        std::fputs("Deferred callback lifecycle destroyed before all scopes retired and idle Flush completed.\n", stderr);
        std::abort();
    }
}

bool CallbackLifecycle::Initialize()
{
    if (m_initialized)
    {
        return IsOwnerThread();
    }
    m_ownerThread = std::this_thread::get_id();
    m_initialized = true;
    return true;
}

bool CallbackLifecycle::IsOwnerThread() const
{
    return m_initialized && m_ownerThread == std::this_thread::get_id();
}

bool CallbackLifecycle::IsDispatching() const
{
    return IsOwnerThread() && m_dispatchDepth != 0;
}

bool CallbackLifecycle::BeginDispatch()
{
    if (!IsOwnerThread() || m_maintaining || m_publishing)
    {
        return false;
    }
    ++m_dispatchDepth;
    return true;
}

void CallbackLifecycle::EndDispatch()
{
    --m_dispatchDepth;
    if (m_dispatchDepth == 0)
    {
        PublishRegistrations();
    }
}

CallbackLifecycle::DispatchScope::DispatchScope(CallbackLifecycle& lifecycle)
{
    if (lifecycle.BeginDispatch())
    {
        m_lifecycle = &lifecycle;
    }
}

CallbackLifecycle::DispatchScope::~DispatchScope()
{
    if (m_lifecycle)
    {
        m_lifecycle->EndDispatch();
    }
}

CallbackLifecycle::DispatchScope::operator bool() const
{
    return m_lifecycle != nullptr;
}

void CallbackLifecycle::PublishRegistrations()
{
    if (m_dispatchDepth != 0 || m_publishing || m_maintaining)
    {
        return;
    }
    m_publishing = true;
    std::vector<std::shared_ptr<Registration>> pending;
    pending.swap(m_pendingRegistrations);
    for (const auto& registration : pending)
    {
        if (!registration->removed)
        {
            registration->published = true;
            registration->activate();
        }
        registration->activate = {};
    }
    m_publishing = false;
}

bool CallbackLifecycle::AddRegistration(const std::shared_ptr<ScopeState>& scope,
    std::function<void()> activate, std::function<void()> remove)
{
    if (!IsOwnerThread() || m_publishing || scope->retiring || !activate || !remove)
    {
        return false;
    }
    auto registration = std::make_shared<Registration>();
    registration->activate = std::move(activate);
    registration->remove = std::move(remove);
    scope->registrations.push_back(registration);
    m_pendingRegistrations.push_back(std::move(registration));
    ++m_registrationCount;
    PublishRegistrations();
    return true;
}

bool CallbackLifecycle::DeferRemoval(std::function<void()> removal)
{
    if (!IsOwnerThread() || !removal)
    {
        return false;
    }
    m_pendingRemovals.push_back(std::move(removal));
    return true;
}

bool CallbackLifecycle::RetireScope(const std::shared_ptr<ScopeState>& scope, std::shared_ptr<void> owner)
{
    if (!IsOwnerThread() || scope->retired)
    {
        return false;
    }
    if (scope->retiring)
    {
        if (owner && !scope->owner)
        {
            scope->owner = std::move(owner);
        }
        return !owner || scope->owner == owner;
    }
    scope->owner = std::move(owner);
    scope->retiring = true;
    for (const auto& registration : scope->registrations)
    {
        if (!registration->published)
        {
            registration->removed = true;
        }
    }
    return DeferRemoval([this, scope]
    {
        // Remove every association before releasing any captured callback or owner.
        for (const auto& registration : scope->registrations)
        {
            registration->removed = true;
            registration->remove();
            --m_registrationCount;
        }
        scope->registrations.clear();
        scope->retired = true;
        scope->owner.reset();
    });
}

bool CallbackLifecycle::ApplyRemovals()
{
    if (!IsOwnerThread() || m_dispatchDepth != 0 || m_maintaining || m_publishing)
    {
        return false;
    }
    m_maintaining = true;
    std::vector<std::function<void()>> pending;
    pending.swap(m_pendingRemovals);
    for (const auto& removal : pending)
    {
        removal();
    }
    pending.clear();
    m_maintaining = false;
    PublishRegistrations();
    return true;
}

bool CallbackLifecycle::BeginFrame(uint64_t frameIndex)
{
    if (!IsOwnerThread() || m_dispatchDepth != 0 || m_maintaining || m_publishing)
    {
        return false;
    }
    if (m_hasFrame && frameIndex <= m_frameIndex)
    {
        return frameIndex == m_frameIndex;
    }
    m_hasFrame = true;
    m_frameIndex = frameIndex;
    return ApplyRemovals();
}

bool CallbackLifecycle::Flush()
{
    if (!IsOwnerThread() || m_dispatchDepth != 0 || m_maintaining || m_publishing)
    {
        return false;
    }
    // Owner release may enqueue retirement of another owned scope. Bound malformed
    // lifecycle hooks that perpetually schedule themselves during shutdown.
    constexpr size_t maximumMaintenanceBatches = 1024;
    for (size_t batch = 0; batch < maximumMaintenanceBatches; ++batch)
    {
        if (!ApplyRemovals())
        {
            return false;
        }
        if (m_pendingRemovals.empty())
        {
            return true;
        }
    }
    return false;
}

DeferredCallbackScope::DeferredCallbackScope(CallbackLifecycle& lifecycle)
    : m_lifecycle(&lifecycle), m_state(std::make_shared<CallbackLifecycle::ScopeState>())
{
}

DeferredCallbackScope::~DeferredCallbackScope()
{
    if (!m_state->retiring && !m_state->registrations.empty())
    {
        // A destructor cannot defer the destruction of its already-dying owner.
        std::fputs("Deferred callback scope destroyed without Retire or RetireOwner.\n", stderr);
        std::abort();
    }
}

CallbackLifecycle& DeferredCallbackScope::GetLifecycle() const
{
    return *m_lifecycle;
}

bool DeferredCallbackScope::AddRegistration(std::function<void()> activate, std::function<void()> remove)
{
    return m_lifecycle->AddRegistration(m_state, std::move(activate), std::move(remove));
}

bool DeferredCallbackScope::Retire()
{
    return m_lifecycle->RetireScope(m_state, {});
}

bool DeferredCallbackScope::RetireOwner(std::shared_ptr<void> owner)
{
    if (!owner)
    {
        return false;
    }
    return m_lifecycle->RetireScope(m_state, std::move(owner));
}

bool DeferredCallbackScope::IsRetiring() const
{
    return m_lifecycle->IsOwnerThread() && m_state->retiring;
}
}