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

#pragma once

#include <donut/engine/ConsoleInterpreter.h>
#include <deque>
#include <memory>
#include <string>

namespace donut::app
{
enum class ConsoleInputKey
{
    CompleteForward,
    CompleteBackward,
    Previous,
    Next,
    Accept,
    Cancel,
    ScrollPageBackward,
    ScrollPageForward,
    ScrollBeginning,
    ScrollEnd
};

enum class ConsoleInputAction
{
    None,
    Submit,
    Close
};
enum class ConsoleScrollAction
{
    None,
    PageBackward,
    PageForward,
    Beginning,
    End
};

// Keyboard behavior is independent of ImGui focus and GPU rendering.
class ConsoleInputModel
{
public:
    static constexpr size_t maximumInputLength = 4095;
    static constexpr size_t maximumHistoryLength = 1024;

    explicit ConsoleInputModel(std::shared_ptr<engine::console::Interpreter> interpreter);
    void SetInput(std::string text, size_t cursorPosition);
    const std::string& GetInput() const
    {
        return m_input;
    }
    size_t GetCursorPosition() const
    {
        return m_cursorPosition;
    }
    ConsoleInputAction HandleKey(ConsoleInputKey key);
    std::string TakeSubmission();
    ConsoleScrollAction TakeScrollAction();
    void ClearHistory();
    void EndCompletion();
    void RefreshCompletion();
    bool HasSuggestions() const
    {
        return !m_completion.candidates.empty();
    }
    const engine::console::CompletionResult& GetCompletion() const
    {
        return m_completion;
    }
    int GetSelectedCandidate() const
    {
        return m_selectedCandidate;
    }

private:
    void BeginCompletion(bool backward);
    void SelectCandidate(bool backward, bool previewEnabled);
    void ReplaceToken(const std::string& replacement);
    void RecallHistory(bool previous);

    std::shared_ptr<engine::console::Interpreter> m_interpreter;
    std::string m_input;
    size_t m_cursorPosition = 0;
    std::deque<std::string> m_history;
    size_t m_historyPosition = 0;
    std::string m_unfinishedInput;
    size_t m_unfinishedCursorPosition = 0;
    engine::console::CompletionResult m_completion;
    std::string m_completionOriginalInput;
    size_t m_completionOriginalCursorPosition = 0;
    int m_selectedCandidate = -1;
    std::string m_submission;
    ConsoleScrollAction m_scrollAction = ConsoleScrollAction::None;
};
}
