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

#include <donut/engine/CommandResultSubscription.h>

#include <utility>

namespace donut::engine::console
{
CommandResultSubscription::CommandResultSubscription(std::shared_ptr<State> state)
    : m_state(std::move(state))
{
}

CommandResultSubscription::~CommandResultSubscription()
{
    Reset();
}

CommandResultSubscription::CommandResultSubscription(CommandResultSubscription&& other) noexcept
    : m_state(std::move(other.m_state))
{
}

CommandResultSubscription& CommandResultSubscription::operator=(CommandResultSubscription&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        m_state = std::move(other.m_state);
    }
    return *this;
}

void CommandResultSubscription::Reset()
{
    if (m_state)
    {
        m_state->subscribed = false;
        m_state.reset();
    }
}

CommandResultSubscription::operator bool() const
{
    return static_cast<bool>(m_state);
}
}
