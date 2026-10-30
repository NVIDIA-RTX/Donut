/*
* Copyright (c) 2014-2025, NVIDIA CORPORATION. All rights reserved.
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

/*
License for Dear ImGui

Copyright (c) 2014-2025 Omar Cornut

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <donut/app/imgui_console.h>
#include <donut/app/imgui_renderer.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <iterator>
#include <imgui_internal.h>

using namespace donut::app;

struct ImGui_Console::PendingLog
{
    std::mutex mutex;
    std::deque<LogItem> messages;
    bool clearRequested = false;
};

class ImGui_Console::InputFrameState
{
public:
    void Detach();
    void CancelInput();
    void PrepareInputFrame(bool inputOwned, bool inputCaptured);
    void RestoreDeferredInputEvents();
    template<typename HandleKey>
    bool CollectNavigationKeys(ImGuiID inputIdentifier, const HandleKey& handleKey);
    void DrawInputText(char* buffer, size_t bufferSize, ImGuiInputTextCallback callback, void* userData);
    static bool IsOutputScrollbarActive();

private:
    std::vector<ImGuiInputEvent> m_deferredEvents;
    ImGuiID m_inputIdentifier = 0;
    bool m_trickleOverridden = false;
    bool m_previousTrickleValue = true;
    bool m_processedControlDown = false;
    bool m_processedShiftDown = false;
};

void ImGui_Console::InputFrameState::Detach()
{
    m_deferredEvents.clear();
    if (m_trickleOverridden && ImGui::GetCurrentContext())
    {
        ImGui::GetIO().ConfigInputTrickleEventQueue = m_previousTrickleValue;
    }
    m_trickleOverridden = false;
}

void ImGui_Console::InputFrameState::CancelInput()
{
    m_deferredEvents.clear();
    m_processedControlDown = false;
    m_processedShiftDown = false;
}

void ImGui_Console::InputFrameState::PrepareInputFrame(bool inputOwned, bool inputCaptured)
{
    auto& inputOutput = ImGui::GetIO();
    if (!inputOwned)
    {
        m_deferredEvents.clear();
        if (inputCaptured)
        {
            inputOutput.ClearEventsQueue();
            inputOutput.ClearInputKeys();
        }
        if (m_trickleOverridden)
        {
            inputOutput.ConfigInputTrickleEventQueue = m_previousTrickleValue;
        }
        m_trickleOverridden = false;
        return;
    }
    if (!m_trickleOverridden)
    {
        m_previousTrickleValue = inputOutput.ConfigInputTrickleEventQueue;
        m_trickleOverridden = true;
    }
    inputOutput.ConfigInputTrickleEventQueue = true;
    GImGui->WantTextInputNextFrame = 1;

    auto& queued = GImGui->InputEventsQueue;
    std::vector<ImGuiInputEvent> ordered;
    ordered.reserve(size_t(queued.Size) + m_deferredEvents.size());
    std::merge(queued.begin(), queued.end(), m_deferredEvents.begin(), m_deferredEvents.end(),
        std::back_inserter(ordered), [](const auto& first, const auto& second)
    {
        return first.EventId < second.EventId;
    });
    queued.clear();
    m_deferredEvents.clear();

    if (m_inputIdentifier == 0 || GImGui->ActiveId != m_inputIdentifier)
    {
        // Scrollbars still need pointer motion/releases while text waits for prompt focus.
        for (const auto& event : ordered)
        {
            if (event.Type == ImGuiInputEventType_Key || event.Type == ImGuiInputEventType_Text)
            {
                m_deferredEvents.push_back(event);
            }
            else
            {
                queued.push_back(event);
            }
        }
        return;
    }

    size_t boundary = 0;
    if (m_inputIdentifier != 0 && GImGui->ActiveId == m_inputIdentifier)
    {
        bool keyPressFound = false;
        for (; boundary < ordered.size(); ++boundary)
        {
            const auto& event = ordered[boundary];
            if (event.Type != ImGuiInputEventType_Key || !event.Key.Down
                || event.Key.Key == ImGuiMod_Ctrl || event.Key.Key == ImGuiMod_Shift
                || event.Key.Key == ImGuiMod_Alt || event.Key.Key == ImGuiMod_Super
                || (event.Key.Key >= ImGuiKey_LeftCtrl && event.Key.Key <= ImGuiKey_RightSuper))
            {
                continue;
            }
            // InputText handles native edits before its callback. Separate key presses
            // so native edits and completion actions keep their event order.
            if (keyPressFound)
            {
                break;
            }
            keyPressFound = true;
        }
    }
    for (size_t index = 0; index < boundary; ++index)
    {
        queued.push_back(ordered[index]);
    }
    m_deferredEvents.assign(ordered.begin() + boundary, ordered.end());
}

void ImGui_Console::InputFrameState::RestoreDeferredInputEvents()
{
    auto& deferred = m_deferredEvents;
    if (deferred.empty())
    {
        return;
    }
    auto& queued = GImGui->InputEventsQueue;
    std::vector<ImGuiInputEvent> ordered;
    ordered.reserve(size_t(queued.Size) + deferred.size());
    std::merge(queued.begin(), queued.end(), deferred.begin(), deferred.end(),
        std::back_inserter(ordered), [](const auto& first, const auto& second)
    {
        return first.EventId < second.EventId;
    });
    queued.clear();
    for (const auto& event : ordered)
    {
        queued.push_back(event);
    }
    deferred.clear();
}

template<typename HandleKey>
bool ImGui_Console::InputFrameState::CollectNavigationKeys(ImGuiID inputIdentifier, const HandleKey& handleKey)
{
    m_inputIdentifier = inputIdentifier;
    if (GImGui->ActiveId != m_inputIdentifier)
    {
        m_processedControlDown = ImGui::GetIO().KeyCtrl;
        m_processedShiftDown = ImGui::GetIO().KeyShift;
        return false;
    }
    // ImGui's processed event trail preserves the order of queued text and key input.
    std::vector<ImGuiKey> pressedKeys;
    for (const auto& event : GImGui->InputEventsTrail)
    {
        if (event.Type != ImGuiInputEventType_Key)
        {
            continue;
        }
        const auto key = event.Key.Key;
        if (key == ImGuiMod_Ctrl)
        {
            m_processedControlDown = event.Key.Down;
        }
        if (key == ImGuiMod_Shift)
        {
            m_processedShiftDown = event.Key.Down;
        }
        if (event.Key.Down)
        {
            handleKey(key, m_processedControlDown, m_processedShiftDown);
            pressedKeys.push_back(key);
        }
    }
    for (auto key : { ImGuiKey_Tab, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_PageUp,
        ImGuiKey_PageDown, ImGuiKey_Home, ImGuiKey_End, ImGuiKey_LeftArrow, ImGuiKey_RightArrow })
    {
        if (ImGui::IsKeyPressed(key, true) && std::find(pressedKeys.begin(), pressedKeys.end(), key) == pressedKeys.end())
        {
            handleKey(key, ImGui::GetIO().KeyCtrl, ImGui::GetIO().KeyShift);
        }
    }
    return true;
}

void ImGui_Console::InputFrameState::DrawInputText(char* buffer, size_t bufferSize,
    ImGuiInputTextCallback callback, void* userData)
{
    // Keep the native editor for text/clipboard/cursor editing. Console actions are handled
    // by the model without native Enter deactivation or Escape reverting the entire field.
    constexpr std::array<ImGuiKey, 10> reservedKeys = { ImGuiKey_Tab, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
        ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Escape, ImGuiKey_PageUp, ImGuiKey_PageDown,
        ImGuiKey_Home, ImGuiKey_End };
    std::array<std::pair<ImGuiKeyData*, ImGuiKeyData>, reservedKeys.size()> savedKeys{};
    size_t savedKeyCount = 0;
    for (auto key : reservedKeys)
    {
        if ((key == ImGuiKey_Home || key == ImGuiKey_End) && !ImGui::GetIO().KeyCtrl)
        {
            continue;
        }
        auto* keyData = ImGui::GetKeyData(key);
        savedKeys[savedKeyCount++] = { keyData, *keyData };
        keyData->Down = false;
        keyData->DownDuration = -1.0f;
    }
    ImGui::InputText("##ConsoleInput", buffer, bufferSize,
        ImGuiInputTextFlags_CallbackAlways | ImGuiInputTextFlags_CallbackCompletion | ImGuiInputTextFlags_EnterReturnsTrue,
        callback, userData);
    for (size_t index = 0; index < savedKeyCount; ++index)
    {
        *savedKeys[index].first = savedKeys[index].second;
    }
}

bool ImGui_Console::InputFrameState::IsOutputScrollbarActive()
{
    const ImGuiID scrollbarIdentifier = ImGui::GetWindowScrollbarID(ImGui::GetCurrentWindow(), ImGuiAxis_Y);
    return GImGui->ActiveId == scrollbarIdentifier || GImGui->ActiveIdPreviousFrame == scrollbarIdentifier;
}

static bool IsPrintableGlfwKey(int key)
{
    return key == GLFW_KEY_SPACE
        || (key >= GLFW_KEY_APOSTROPHE && key <= GLFW_KEY_WORLD_2)
        || (key >= GLFW_KEY_KP_0 && key <= GLFW_KEY_KP_ADD)
        || key == GLFW_KEY_KP_EQUAL;
}

static ImVec4 GetSeverityColor(donut::log::Severity severity)
{
    switch (severity)
    {
    case donut::log::Severity::Warning:
        return ImVec4(1.0f, 0.76f, 0.30f, 1.0f);
    case donut::log::Severity::Error:
    case donut::log::Severity::Fatal:
        return ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
    case donut::log::Severity::Debug:
        return ImVec4(0.58f, 0.65f, 0.59f, 1.0f);
    default:
        return ImVec4(0.83f, 0.89f, 0.84f, 1.0f);
    }
}

ImGui_Console::ImGui_Console(std::shared_ptr<donut::engine::console::Interpreter> interpreter, const Options& options)
    : m_options(options)
    , m_interpreter(interpreter ? std::move(interpreter) : std::make_shared<donut::engine::console::Interpreter>())
    , m_inputModel(m_interpreter)
    , m_pendingLog(std::make_shared<PendingLog>())
    , m_inputFrameState(std::make_unique<InputFrameState>())
{
    StartLogObservation();
    StartCommandResultObservation();
}

ImGui_Console::~ImGui_Console()
{
    SetAttached(false);
}

bool ImGui_Console::Retire(std::shared_ptr<ImGui_Console> console)
{
    if (!console || !console->m_options.queuedExecution || !console->m_options.deferredCallbacks)
    {
        return false;
    }
    auto& scope = *console->m_options.deferredCallbacks;
    return scope.RetireOwner(std::move(console));
}

void ImGui_Console::StartLogObservation()
{
    if (!m_options.capture_log)
    {
        return;
    }
    m_logSubscription.Reset();
    auto pending = m_pendingLog;
    auto callback = [pending](donut::log::Severity severity, const char* message)
    {
        std::lock_guard<std::mutex> pendingLock(pending->mutex);
        if (pending->messages.size() == s_maximumLogItems)
        {
            pending->messages.pop_front();
        }
        pending->messages.push_back({ severity, message });
    };
    if (m_options.queuedExecution && m_options.deferredCallbacks)
    {
        if (!donut::log::ObserveDeferred(*m_options.deferredCallbacks, std::move(callback)))
        {
            donut::log::warning("Could not register the deferred console log observer.");
        }
    }
    else
    {
        // The compatibility display keeps synchronous log observation.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        m_logSubscription = donut::log::Observe(std::move(callback));
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    }
}

void ImGui_Console::StartCommandResultObservation()
{
    m_commandResultSubscription.Reset();
    if (!m_options.queuedExecution)
    {
        return;
    }
    auto pending = m_pendingLog;
    auto callback = [pending](const engine::console::Command::Result& result)
    {
        if (result.output.empty())
        {
            return;
        }
        std::lock_guard<std::mutex> pendingLock(pending->mutex);
        if (pending->messages.size() == s_maximumLogItems)
        {
            pending->messages.pop_front();
        }
        const auto severity = result.status ? donut::log::Severity::Info : donut::log::Severity::Warning;
        pending->messages.push_back({ severity, result.output });
    };
    auto& manager = engine::console::ConsoleManager::Get();
    if (m_options.deferredCallbacks)
    {
        if (!manager.ObserveDeferredQueuedCommandResults(*m_options.deferredCallbacks, std::move(callback)))
        {
            donut::log::warning("Could not register the deferred console result observer.");
        }
    }
    else
    {
        // The compatibility display keeps immediate result-subscription lifetime.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        m_commandResultSubscription = manager.ObserveQueuedCommandResults(std::move(callback));
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    }
}

void ImGui_Console::SetAttached(bool attached)
{
    m_attached = attached;
    if (attached)
    {
        if (m_options.queuedExecution && m_options.deferredCallbacks)
        {
            if (!m_deferredClearRegistered && !m_options.deferredCallbacks->IsRetiring())
            {
                auto pending = m_pendingLog;
                m_deferredClearRegistered = engine::console::ConsoleManager::Get().RegisterDeferredCommand(
                    *m_options.deferredCallbacks, { "clear", "Clear the console output.",
                    [pending](const engine::console::Command::Args&)
                    {
                        std::lock_guard<std::mutex> pendingLock(pending->mutex);
                        pending->messages.clear();
                        pending->clearRequested = true;
                        return engine::console::Command::Result{ true, {} };
                    } });
            }
        }
        else
        {
            StartLogObservation();
            StartCommandResultObservation();
            donut::engine::console::CommandDesc description;
            description.name = "clear";
            description.description = "Clear the console output.";
            description.on_execute = [this](const donut::engine::console::Command::Args&)
            {
                ClearLog();
                return donut::engine::console::Command::Result{ true, {} };
            };
            // The compatibility display keeps immediate command-registration lifetime.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
            m_clearCommand = donut::engine::console::ConsoleManager::Get().RegisterScopedCommand(description);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
        }
    }
    else
    {
        m_clearCommand.Reset();
        m_logSubscription.Reset();
        m_commandResultSubscription.Reset();
        m_targetOpen = false;
        m_toggleTextSuppressed = false;
        m_visibleFraction = 0.0f;
        m_pendingKeys.clear();
        m_inputFrameState->Detach();
    }
}

void ImGui_Console::Print(const char* format, ...)
{
    std::va_list arguments;
    va_start(arguments, format);
    std::va_list countArguments;
    va_copy(countArguments, arguments);
    const int length = std::vsnprintf(nullptr, 0, format, countArguments);
    va_end(countArguments);
    if (length >= 0)
    {
        std::vector<char> buffer(size_t(length) + 1);
        std::vsnprintf(buffer.data(), buffer.size(), format, arguments);
        Print(std::string_view(buffer.data(), size_t(length)));
    }
    va_end(arguments);
}

void ImGui_Console::Print(std::string_view text)
{
    Print(text, donut::log::Severity::None);
}

void ImGui_Console::Print(std::string_view text, donut::log::Severity severity)
{
    std::lock_guard<std::mutex> pendingLock(m_pendingLog->mutex);
    if (m_pendingLog->messages.size() == s_maximumLogItems)
    {
        m_pendingLog->messages.pop_front();
    }
    m_pendingLog->messages.push_back({ severity, std::string(text) });
}

void ImGui_Console::DrainLog()
{
    std::deque<LogItem> pending;
    {
        std::lock_guard<std::mutex> pendingLock(m_pendingLog->mutex);
        if (m_pendingLog->clearRequested)
        {
            ClearDisplayedLog();
            m_pendingLog->clearRequested = false;
        }
        pending.swap(m_pendingLog->messages);
    }
    for (auto& item : pending)
    {
        // Bound logical lines even when one producer writes a multiline message.
        size_t beginning = 0;
        for (size_t position = 0; position <= item.text.size(); ++position)
        {
            if (position == item.text.size() || item.text[position] == '\n' || item.text[position] == '\r')
            {
                if (position > beginning || position < item.text.size())
                {
                    if (m_logItems.size() == s_maximumLogItems)
                    {
                        if (!m_logTailFollowing)
                        {
                            m_removedLogHeight += m_logItems.front().renderedHeight;
                        }
                        m_logItems.pop_front();
                    }
                    m_logItems.push_back({ item.severity, item.text.substr(beginning, position - beginning) });
                    m_newOutputAvailable = true;
                }
                if (position < item.text.size() && item.text[position] == '\r'
                    && position + 1 < item.text.size() && item.text[position + 1] == '\n')
                {
                    ++position;
                }
                beginning = position + 1;
            }
        }
    }
}

void ImGui_Console::ClearLog()
{
    std::lock_guard<std::mutex> pendingLock(m_pendingLog->mutex);
    m_pendingLog->messages.clear();
    m_pendingLog->clearRequested = false;
    ClearDisplayedLog();
}

void ImGui_Console::ClearDisplayedLog()
{
    m_logItems.clear();
    m_logTailFollowing = true;
    m_removedLogHeight = 0.0f;
    m_logScrollPosition = 0.0f;
}

void ImGui_Console::ClearHistory()
{
    m_inputModel.ClearHistory();
}
void ImGui_Console::Open()
{
    m_targetOpen = true;
    m_floatingWindowOpen = true;
    m_inputFocusPending = true;
}
void ImGui_Console::Close()
{
    m_targetOpen = false;
    m_floatingWindowOpen = false;
    m_inputModel.EndCompletion();
}
void ImGui_Console::Toggle()
{
    if (IsOpen())
    {
        Close();
    }
    else
    {
        Open();
    }
}

void ImGui_Console::Animate(float elapsedTimeSeconds)
{
    DrainLog();
    const float duration = std::max(m_options.animationDuration, 0.001f);
    const float distance = std::max(elapsedTimeSeconds, 0.0f) / duration;
    m_visibleFraction = m_targetOpen ? std::min(1.0f, m_visibleFraction + distance)
        : std::max(0.0f, m_visibleFraction - distance);
}

void ImGui_Console::HandleInputCanceled()
{
    m_toggleTextSuppressed = false;
    m_pendingKeys.clear();
    m_inputFrameState->CancelInput();
    m_completionEndForCursorMovementPending = false;
    m_descriptionScrollDirection = 0;
    m_inputFocusPending = m_targetOpen;
}

void ImGui_Console::PrepareInputFrame()
{
    m_toggleTextSuppressed = false;
    const bool inputOwned = m_attached && m_options.overlayEnabled && m_targetOpen;
    const bool inputCaptured = m_attached && m_options.overlayEnabled && IsCapturingInput();
    m_inputFrameState->PrepareInputFrame(inputOwned, inputCaptured);
}

void ImGui_Console::RestoreDeferredInputEvents()
{
    m_inputFrameState->RestoreDeferredInputEvents();
}

bool ImGui_Console::KeyboardCharInput(unsigned int)
{
    return m_toggleTextSuppressed;
}

bool ImGui_Console::KeyboardUpdate(int key, int action, int modifiers)
{
    m_toggleTextSuppressed = false;
    if (key == m_options.toggleKey)
    {
        if (action == GLFW_PRESS)
        {
            Toggle();
        }
        if (action == GLFW_PRESS || action == GLFW_REPEAT)
        {
            m_toggleTextSuppressed = IsPrintableGlfwKey(key);
        }
        return true;
    }
    if (!IsCapturingInput())
    {
        return false;
    }
    if (!m_targetOpen)
    {
        return true;
    }
    return false;
}

void ImGui_Console::CollectNavigationKeys()
{
    auto handleKey = [&](ImGuiKey key, bool controlDown, bool shiftDown)
    {
        switch (key)
        {
        case ImGuiKey_Tab:
            m_pendingKeys.push_back(shiftDown ? ConsoleInputKey::CompleteBackward : ConsoleInputKey::CompleteForward);
            break;
        case ImGuiKey_UpArrow:
        case ImGuiKey_DownArrow:
            if (controlDown && m_inputModel.GetSelectedCandidate() >= 0)
            {
                m_descriptionScrollDirection += key == ImGuiKey_UpArrow ? -1 : 1;
            }
            else if (!controlDown)
            {
                m_pendingKeys.push_back(key == ImGuiKey_UpArrow ? ConsoleInputKey::Previous : ConsoleInputKey::Next);
            }
            break;
        case ImGuiKey_Enter:
        case ImGuiKey_KeypadEnter:
            m_pendingKeys.push_back(ConsoleInputKey::Accept);
            break;
        case ImGuiKey_Escape:
            m_pendingKeys.push_back(ConsoleInputKey::Cancel);
            break;
        case ImGuiKey_PageUp:
            m_pendingKeys.push_back(ConsoleInputKey::ScrollPageBackward);
            break;
        case ImGuiKey_PageDown:
            m_pendingKeys.push_back(ConsoleInputKey::ScrollPageForward);
            break;
        case ImGuiKey_Home:
        case ImGuiKey_End:
            if (controlDown)
            {
                m_pendingKeys.push_back(key == ImGuiKey_Home ? ConsoleInputKey::ScrollBeginning : ConsoleInputKey::ScrollEnd);
            }
            else
            {
                m_completionEndForCursorMovementPending = true;
            }
            break;
        case ImGuiKey_LeftArrow:
        case ImGuiKey_RightArrow:
            m_completionEndForCursorMovementPending = true;
            break;
        default:
            break;
        }
    };

    if (!m_inputFrameState->CollectNavigationKeys(ImGui::GetID("##ConsoleInput"), handleKey))
    {
        m_pendingKeys.clear();
        m_completionEndForCursorMovementPending = false;
        m_descriptionScrollDirection = 0;
    }
}

void ImGui_Console::SynchronizeInputBuffer()
{
    const auto& text = m_inputModel.GetInput();
    std::memcpy(m_inputBuffer.data(), text.data(), text.size());
    m_inputBuffer[text.size()] = 0;
}

void ImGui_Console::SubmitInput()
{
    std::string submission = m_inputModel.TakeSubmission();
    Print(std::string("> ") + submission);
    if (m_options.queuedExecution)
    {
        std::string diagnostic;
        if (!donut::engine::console::ConsoleManager::Get().Submit(std::move(submission), &diagnostic))
        {
            Print(diagnostic, donut::log::Severity::Error);
        }
    }
    else
    {
        // The compatibility display executes immediately in modes 0 and 2.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        const auto result = m_interpreter->Execute(submission);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
        if (!result.output.empty())
        {
            Print(result.output, result.status ? donut::log::Severity::None : donut::log::Severity::Error);
        }
    }
    if (m_options.auto_scroll)
    {
        m_options.scroll_to_bottom = true;
    }
}

int ImGui_Console::HandleInput(ImGuiInputTextCallbackData* callbackData)
{
    const int originalCursorPosition = callbackData->CursorPos;
    m_inputModel.SetInput(std::string(callbackData->Buf, size_t(callbackData->BufTextLen)), size_t(callbackData->CursorPos));
    if (m_completionEndForCursorMovementPending)
    {
        m_inputModel.EndCompletion();
        m_completionEndForCursorMovementPending = false;
    }
    m_inputModel.RefreshCompletion();
    for (const auto key : m_pendingKeys)
    {
        const auto action = m_inputModel.HandleKey(key);
        if (action == ConsoleInputAction::Submit)
        {
            SubmitInput();
        }
        if (action == ConsoleInputAction::Close)
        {
            Close();
        }
        const auto scroll = m_inputModel.TakeScrollAction();
        if (scroll != ConsoleScrollAction::None)
        {
            m_scrollAction = scroll;
        }
    }
    m_pendingKeys.clear();
    const auto& text = m_inputModel.GetInput();
    const bool inputChanged = text != std::string_view(callbackData->Buf, size_t(callbackData->BufTextLen));
    if (inputChanged)
    {
        callbackData->DeleteChars(0, callbackData->BufTextLen);
        callbackData->InsertChars(0, text.c_str());
    }
    if (inputChanged || int(m_inputModel.GetCursorPosition()) != originalCursorPosition)
    {
        callbackData->CursorPos = int(m_inputModel.GetCursorPosition());
        callbackData->SelectionStart = callbackData->SelectionEnd = callbackData->CursorPos;
    }
    return 0;
}

void ImGui_Console::ApplyScrollAction()
{
    const float page = ImGui::GetWindowHeight() * 0.85f;
    auto setScrollPosition = [this](float position)
    {
        // ImGui applies this target on the next BeginChild; eviction must preserve it meanwhile.
        m_logScrollPosition = position;
        ImGui::SetScrollY(position);
    };
    switch (m_scrollAction)
    {
    case ConsoleScrollAction::PageBackward:
        setScrollPosition(std::max(0.0f, ImGui::GetScrollY() - page));
        m_logTailFollowing = false;
        break;
    case ConsoleScrollAction::PageForward:
        setScrollPosition(std::min(ImGui::GetScrollMaxY(), ImGui::GetScrollY() + page));
        m_logTailFollowing = ImGui::GetScrollY() + page >= ImGui::GetScrollMaxY();
        break;
    case ConsoleScrollAction::Beginning:
        setScrollPosition(0.0f);
        m_logTailFollowing = false;
        break;
    case ConsoleScrollAction::End:
        ImGui::SetScrollHereY(1.0f);
        m_logTailFollowing = true;
        break;
    default:
        if (m_options.scroll_to_bottom || (m_options.auto_scroll && m_logTailFollowing && m_newOutputAvailable))
        {
            ImGui::SetScrollHereY(1.0f);
        }
        break;
    }
    m_scrollAction = ConsoleScrollAction::None;
    m_options.scroll_to_bottom = false;
    m_newOutputAvailable = false;
}

static constexpr const char* g_completionDescriptionShortcut = "Ctrl+Up/Down: description";

static std::string GetCompletionDescriptionSummary(const std::string& description)
{
    const size_t summaryLength = std::min(description.find_first_of("\r\n"), size_t(80));
    std::string summary = description.substr(0, summaryLength);
    if (summary.size() < description.size())
    {
        summary += "...";
    }
    return summary;
}

static float MeasureCompletionHeadingHeight(const std::string& name, float width)
{
    return ImGui::CalcTextSize(name.c_str(), nullptr, false, width).y
        + ImGui::CalcTextSize(g_completionDescriptionShortcut, nullptr, false, width).y
        + ImGui::GetStyle().ItemSpacing.y * 2.0f;
}

float ImGui_Console::CalculateSuggestionHeight() const
{
    if (!m_inputModel.HasSuggestions())
    {
        return 0.0f;
    }
    const auto& style = ImGui::GetStyle();
    const auto available = ImGui::GetContentRegionAvail();
    float height = std::min(ImGui::GetWindowHeight() * 0.45f, ImGui::GetTextLineHeightWithSpacing() * 12.0f);
    const int selected = m_inputModel.GetSelectedCandidate();
    if (selected >= 0)
    {
        const auto& candidate = m_inputModel.GetCompletion().candidates[size_t(selected)];
        const float width = std::max(1.0f, available.x - style.WindowPadding.x * 2.0f - style.ScrollbarSize);
        const std::string summary = GetCompletionDescriptionSummary(candidate.description);
        const float candidateHeight = ImGui::CalcTextSize(candidate.text.c_str(), nullptr, false, width).y
            + ImGui::CalcTextSize(summary.c_str(), nullptr, false, width).y + style.ItemSpacing.y * 2.0f;
        const float descriptionHeight = ImGui::GetTextLineHeight() * 2.0f + style.ItemSpacing.y;
        const float minimumHeight = candidateHeight + style.ItemSpacing.y
            + MeasureCompletionHeadingHeight(candidate.text, width) + descriptionHeight + style.WindowPadding.y * 2.0f;
        height = std::max(height, minimumHeight);
    }
    const float maximumHeight = std::max(1.0f, available.y - ImGui::GetFrameHeightWithSpacing()
        - ImGui::GetTextLineHeight() - style.ItemSpacing.y);
    return std::min(height, maximumHeight);
}

void ImGui_Console::DrawSuggestions(float height)
{
    if (!m_inputModel.HasSuggestions())
    {
        m_lastDisplayedSelection = -1;
        return;
    }
    const int selected = m_inputModel.GetSelectedCandidate();
    const bool selectionChanged = selected != m_lastDisplayedSelection;
    ImGui::BeginChild("Completion", ImVec2(0.0f, height), true, ImGuiWindowFlags_NoNav);
    const auto& candidates = m_inputModel.GetCompletion().candidates;
    float listHeight = 0.0f;
    if (selected >= 0)
    {
        const auto available = ImGui::GetContentRegionAvail();
        const auto& style = ImGui::GetStyle();
        const float width = std::max(1.0f, available.x - style.ScrollbarSize);
        const float descriptionHeight = ImGui::GetTextLineHeight() * 2.0f + style.ItemSpacing.y;
        const float maximumListHeight = available.y - MeasureCompletionHeadingHeight(candidates[size_t(selected)].text, width)
            - descriptionHeight - style.ItemSpacing.y;
        listHeight = std::max(1.0f, std::min(available.y * 0.45f, maximumListHeight));
    }
    ImGui::BeginChild("CompletionCandidates", ImVec2(0.0f, listHeight), false, ImGuiWindowFlags_NoNav);
    for (size_t index = 0; index < candidates.size(); ++index)
    {
        const bool highlighted = int(index) == selected;
        ImGui::BeginGroup();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, highlighted ? ImVec4(0.62f, 0.90f, 0.18f, 1.0f) : ImVec4(0.82f, 0.88f, 0.80f, 1.0f));
        ImGui::TextUnformatted(candidates[index].text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        const std::string summary = GetCompletionDescriptionSummary(candidates[index].description);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(0.65f, 0.72f, 0.65f, 1.0f), "%s", summary.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndGroup();
        if (highlighted && selectionChanged)
        {
            ImGui::SetScrollHereY(0.5f);
        }
        if (index + 1 < candidates.size())
        {
            ImGui::Separator();
        }
    }
    ImGui::EndChild();
    if (selected >= 0)
    {
        const auto& candidate = candidates[size_t(selected)];
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ImVec4(0.62f, 0.90f, 0.18f, 1.0f), "%s", candidate.text.c_str());
        ImGui::TextDisabled("%s", g_completionDescriptionShortcut);
        ImGui::PopTextWrapPos();
        ImGui::BeginChild("CompletionDescription", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_NoNav);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(candidate.description.c_str());
        ImGui::PopTextWrapPos();
        if (selectionChanged)
        {
            ImGui::SetScrollY(0.0f);
        }
        else if (m_descriptionScrollDirection != 0)
        {
            ImGui::SetScrollY(std::clamp(ImGui::GetScrollY()
                + float(m_descriptionScrollDirection) * ImGui::GetTextLineHeightWithSpacing() * 3.0f,
                0.0f, ImGui::GetScrollMaxY()));
        }
        ImGui::EndChild();
    }
    m_descriptionScrollDirection = 0;
    m_lastDisplayedSelection = selected;
    ImGui::EndChild();
}
void ImGui_Console::DrawContents()
{
    CollectNavigationKeys();
    const float suggestionHeight = CalculateSuggestionHeight();
    const float footerHeight = ImGui::GetFrameHeightWithSpacing() + suggestionHeight
        + (suggestionHeight > 0.0f ? ImGui::GetStyle().ItemSpacing.y : 0.0f);
    if (m_removedLogHeight > 0.0f && !m_logTailFollowing)
    {
        ImGui::SetNextWindowScroll(ImVec2(-1.0f, std::max(0.0f, m_logScrollPosition - m_removedLogHeight)));
    }
    m_removedLogHeight = 0.0f;
    ImGui::BeginChild("Output", ImVec2(0.0f, -footerHeight), false, ImGuiWindowFlags_NoNav);
    const bool scrollbarActive = InputFrameState::IsOutputScrollbarActive();
    if (scrollbarActive || (ImGui::IsWindowHovered() && ImGui::GetIO().MouseWheel != 0.0f))
    {
        m_logTailFollowing = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f;
    }
    for (auto& item : m_logItems)
    {
        item.renderedHeight = 0.0f;
        if ((item.severity == donut::log::Severity::Info && !m_options.show_info)
            || (item.severity == donut::log::Severity::Warning && !m_options.show_warnings)
            || (item.severity == donut::log::Severity::Error && !m_options.show_errors))
        {
            continue;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, GetSeverityColor(item.severity));
        const float beginning = ImGui::GetCursorPosY();
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(item.text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        item.renderedHeight = ImGui::GetCursorPosY() - beginning;
    }
    m_logScrollPosition = ImGui::GetScrollY();
    ApplyScrollAction();
    ImGui::EndChild();
    DrawSuggestions(suggestionHeight);
    ImGui::TextColored(ImVec4(0.47f, 0.73f, 0.0f, 1.0f), ">");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (m_inputFocusPending && !ImGui::IsAnyItemActive())
    {
        ImGui::SetKeyboardFocusHere();
        m_inputFocusPending = false;
    }
    m_inputFrameState->DrawInputText(m_inputBuffer.data(), m_inputBuffer.size(),
        [](ImGuiInputTextCallbackData* callbackData)
        {
            return static_cast<ImGui_Console*>(callbackData->UserData)->HandleInput(callbackData);
        }, this);
    if (m_targetOpen && !ImGui::IsAnyItemActive())
    {
        m_inputFocusPending = true;
    }
}

void ImGui_Console::Render(bool* open)
{
    m_toggleTextSuppressed = false;
    DrainLog();
    const bool attachedFloatingWindow = m_attached && !m_options.overlayEnabled;
    if (open && !*open)
    {
        if (attachedFloatingWindow)
        {
            Close();
        }
        return;
    }
    if (attachedFloatingWindow)
    {
        if (!m_floatingWindowOpen)
        {
            return;
        }
        if (!open)
        {
            open = &m_floatingWindowOpen;
        }
    }
    if (m_options.overlayEnabled && !IsCapturingInput())
    {
        return;
    }

    const auto* viewport = ImGui::GetMainViewport();
    const float fullHeight = std::max(120.0f, viewport->Size.y * std::clamp(m_options.heightFraction, 0.15f, 1.0f));
    ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;
    if (m_options.overlayEnabled)
    {
        ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y - fullHeight * (1.0f - m_visibleFraction)), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, fullHeight), ImGuiCond_Always);
        windowFlags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
            | ImGuiWindowFlags_NoNavFocus;
        if (m_targetOpen)
        {
            ImGui::SetNextWindowFocus();
        }
    }
    else
    {
        ImGui::SetNextWindowSize(ImVec2(800.0f, 600.0f), ImGuiCond_FirstUseEver);
    }

    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.025f, 0.035f, 0.027f, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.47f, 0.73f, 0.0f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.065f, 0.085f, 0.065f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ImVec4(0.30f, 0.48f, 0.04f, 0.65f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    if (m_options.font)
    {
        ImGui::PushFont(m_options.font->GetScaledFont());
    }
    if (ImGui::Begin("Console", open, windowFlags))
    {
        ImGui::TextColored(ImVec4(0.47f, 0.73f, 0.0f, 1.0f), "NVIDIA  /  CONSOLE");
        ImGui::SameLine();
        ImGui::TextDisabled("Tab complete   Up/Down recall   PgUp/PgDn scroll");
        ImGui::Separator();
        DrawContents();
    }
    ImGui::End();
    if (m_options.font)
    {
        ImGui::PopFont();
    }
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(4);
    if (attachedFloatingWindow && !*open)
    {
        Close();
    }
}
