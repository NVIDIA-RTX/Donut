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

#include <donut/engine/ConsoleObjects.h>

#include <functional>
#include <memory>

namespace donut::engine::console
{
// The result reference is valid only for the duration of the callback.
using CommandResultCallback = std::function<void(const Command::Result&)>;

// Deprecated immediate-lifetime subscription, retained for existing integrations.
// New integrations should use ObserveDeferredQueuedCommandResults with an owner scope.
// Registration, moves, Reset, and destruction belong to the console processing owner thread.
class CommandResultSubscription
{
public:
    CommandResultSubscription() = default;
    ~CommandResultSubscription();
    CommandResultSubscription(const CommandResultSubscription&) = delete;
    CommandResultSubscription& operator=(const CommandResultSubscription&) = delete;
    CommandResultSubscription(CommandResultSubscription&& other) noexcept;
    CommandResultSubscription& operator=(CommandResultSubscription&& other) noexcept;
    // Removes future deliveries; an already running callback completes before its captures are released.
    void Reset();
    explicit operator bool() const;

private:
    friend class ConsoleManager;
    struct State
    {
        CommandResultCallback callback;
        bool subscribed = true;
        core::CallbackLifecycle* lifecycle = nullptr;
    };

    explicit CommandResultSubscription(std::shared_ptr<State> state);
    std::shared_ptr<State> m_state;
};
}
