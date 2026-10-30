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

#pragma once

#include <donut/app/ConsoleInputModel.h>
#include <donut/core/CallbackLifecycle.h>
#include <donut/core/log.h>
#include <donut/engine/ConsoleManager.h>
#include <imgui.h>
#include <array>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#define GLFW_INCLUDE_NONE // Do not include any OpenGL headers
#include <GLFW/glfw3.h>

namespace donut::app
{
class RegisteredFont;
class ImGui_Renderer;

class ImGui_Console
{
public:
    struct Options
    {
        std::shared_ptr<RegisteredFont> font;
        bool auto_scroll = true;
        bool scroll_to_bottom = false;
        bool capture_log = true;
        bool show_info = false;
        bool show_warnings = true;
        bool show_errors = true;
        bool overlayEnabled = false;
        float heightFraction = 0.5f;
        float animationDuration = 0.18f;
        // A layout-independent GLFW key token, not a Unicode character.
        int toggleKey = GLFW_KEY_GRAVE_ACCENT;
        // Deprecated and ignored; retained for source compatibility.
        std::u32string toggleCharacters = U"\x60~";
        // The deprecated immediate path remains the default for existing applications (modes 0/2).
        // Opt in for modes 1/2 and call ProcessQueuedCommands at the application's safe point.
        // Queued command results are displayed automatically, independently of capture_log.
        bool queuedExecution = false;
        // Recommended for new integrations; requires queuedExecution.
        // Leaving this unset selects the deprecated immediate-lifetime integration without a compiler warning.
        // Initialize the manager's processing owner and its lifecycle on the same thread before construction.
        // Call Retire on that thread before releasing this display.
        std::shared_ptr<core::DeferredCallbackScope> deferredCallbacks;
    };

    ImGui_Console(std::shared_ptr<engine::console::Interpreter> interpreter, const Options& options);
    ~ImGui_Console();
    ImGui_Console(const ImGui_Console&) = delete;
    ImGui_Console& operator=(const ImGui_Console&) = delete;

    // Retains a deferred display until the next frame removes all of its callbacks.
    // DetachConsole only changes presentation for this integration. Retire before dropping ownership.
    static bool Retire(std::shared_ptr<ImGui_Console> console);

    void Print(const char* format, ...);
    void Print(std::string_view text);
    void Print(std::string_view text, donut::log::Severity severity);
    void ClearLog();
    void ClearHistory();
    void Render(bool* open = nullptr);
    void Animate(float elapsedTimeSeconds);
    void Open();
    void Close();
    void Toggle();
    bool IsCapturingInput() const
    {
        return m_targetOpen || (m_options.overlayEnabled && m_visibleFraction > 0.0f);
    }
    bool IsOpen() const
    {
        return m_attached && !m_options.overlayEnabled ? m_floatingWindowOpen : m_targetOpen;
    }

    bool KeyboardUpdate(int key, int action, int modifiers);
    bool KeyboardCharInput(unsigned int character);
    void HandleInputCanceled();

private:
    friend class ImGui_Renderer;
    void SetAttached(bool attached);
    void StartLogObservation();
    void StartCommandResultObservation();
    void DrainLog();
    void ClearDisplayedLog();
    void DrawContents();
    int HandleInput(ImGuiInputTextCallbackData* callbackData);
    void SynchronizeInputBuffer();
    void SubmitInput();
    float CalculateSuggestionHeight() const;
    void DrawSuggestions(float height);
    void ApplyScrollAction();
    void CollectNavigationKeys();
    void PrepareInputFrame();
    void RestoreDeferredInputEvents();

    struct LogItem
    {
        donut::log::Severity severity = donut::log::Severity::None;
        std::string text;
        float renderedHeight = 0.0f;
    };
    struct PendingLog;
    class InputFrameState;
    static constexpr size_t s_maximumLogItems = 5000;
    Options m_options;
    std::shared_ptr<engine::console::Interpreter> m_interpreter;
    ConsoleInputModel m_inputModel;
    std::array<char, ConsoleInputModel::maximumInputLength + 1> m_inputBuffer{};
    std::deque<LogItem> m_logItems;
    std::shared_ptr<PendingLog> m_pendingLog;
    std::unique_ptr<InputFrameState> m_inputFrameState;
    donut::log::Subscription m_logSubscription;
    engine::console::CommandResultSubscription m_commandResultSubscription;
    engine::console::ScopedCommandRegistration m_clearCommand;
    std::vector<ConsoleInputKey> m_pendingKeys;
    ConsoleScrollAction m_scrollAction = ConsoleScrollAction::None;
    int m_descriptionScrollDirection = 0;
    bool m_targetOpen = false;
    bool m_floatingWindowOpen = true;
    bool m_attached = false;
    bool m_deferredClearRegistered = false;
    bool m_inputFocusPending = false;
    bool m_toggleTextSuppressed = false;
    bool m_completionEndForCursorMovementPending = false;
    bool m_logTailFollowing = true;
    bool m_newOutputAvailable = false;
    float m_removedLogHeight = 0.0f;
    float m_logScrollPosition = 0.0f;
    float m_visibleFraction = 0.0f;
    int m_lastDisplayedSelection = -1;
};
}
