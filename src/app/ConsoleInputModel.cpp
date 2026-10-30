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

#include <donut/app/ConsoleInputModel.h>
#include <donut/core/string_utils.h>
#include <donut/engine/ConsoleManager.h>
#include <algorithm>
#include <utility>

using namespace donut::app;

ConsoleInputModel::ConsoleInputModel(std::shared_ptr<donut::engine::console::Interpreter> interpreter)
    : m_interpreter(std::move(interpreter))
{
}

void ConsoleInputModel::SetInput(std::string text, size_t cursorPosition)
{
    if (text.size() > maximumInputLength)
    {
        text.resize(maximumInputLength);
    }
    cursorPosition = std::min(cursorPosition, text.size());
    if (text != m_input || cursorPosition != m_cursorPosition)
    {
        EndCompletion();
        m_input = std::move(text);
        m_cursorPosition = cursorPosition;
    }
}

void ConsoleInputModel::EndCompletion()
{
    m_completion = {};
    m_selectedCandidate = -1;
}

void ConsoleInputModel::ReplaceToken(const std::string& replacement)
{
    const size_t begin = m_completion.replacementBegin;
    const size_t end = m_completion.replacementEnd;
    if (begin > end || end > m_completionOriginalInput.size())
    {
        return;
    }
    std::string result = m_completionOriginalInput.substr(0, begin) + replacement + m_completionOriginalInput.substr(end);
    if (result.size() > maximumInputLength)
    {
        return;
    }
    m_input = std::move(result);
    m_cursorPosition = begin + replacement.size();
}

void ConsoleInputModel::BeginCompletion(bool backward)
{
    if (!m_interpreter)
    {
        return;
    }
    m_completionOriginalInput = m_input;
    m_completionOriginalCursorPosition = m_cursorPosition;
    m_completion = m_interpreter->Complete(m_input, m_cursorPosition);
    m_selectedCandidate = -1;
    if (!HasSuggestions())
    {
        return;
    }
    if (m_completion.candidates.size() == 1 && !m_completion.prefix.empty())
    {
        ReplaceToken(m_completion.candidates.front().replacement);
        EndCompletion();
        return;
    }
    std::string commonPrefix = m_completion.candidates.front().text;
    for (const auto& candidate : m_completion.candidates)
    {
        size_t commonLength = 0;
        while (commonLength < commonPrefix.size() && commonLength < candidate.text.size()
            && donut::string_utils::ToLowerAscii(commonPrefix[commonLength])
                == donut::string_utils::ToLowerAscii(candidate.text[commonLength]))
        {
            ++commonLength;
        }
        commonPrefix.resize(commonLength);
    }
    if (!m_completion.prefix.empty() && commonPrefix.size() > m_completion.prefix.size())
    {
        ReplaceToken(donut::engine::console::Interpreter::EncodeArgument(commonPrefix));
    }
    // The first completion opens an unselected list, including Shift+Tab.
    (void)backward;
}

void ConsoleInputModel::RefreshCompletion()
{
    if (!HasSuggestions() || !m_interpreter)
    {
        return;
    }
    if (donut::engine::console::ConsoleManager::Get().GetRegistryRevision() == m_completion.registryRevision)
    {
        return;
    }
    auto updated = m_interpreter->Complete(m_completionOriginalInput, m_completionOriginalCursorPosition);
    std::string selectedText;
    if (m_selectedCandidate >= 0)
    {
        selectedText = m_completion.candidates[size_t(m_selectedCandidate)].text;
    }
    bool selectionRemoved = false;
    if (updated.registryRevision != m_completion.registryRevision)
    {
        m_selectedCandidate = -1;
        for (size_t index = 0; index < updated.candidates.size(); ++index)
        {
            if (updated.candidates[index].text == selectedText)
            {
                m_selectedCandidate = int(index);
            }
        }
        selectionRemoved = !selectedText.empty() && m_selectedCandidate < 0;
    }
    m_completion = std::move(updated);
    if (selectionRemoved || !HasSuggestions())
    {
        m_input = m_completionOriginalInput;
        m_cursorPosition = m_completionOriginalCursorPosition;
    }
}

void ConsoleInputModel::SelectCandidate(bool backward, bool previewEnabled)
{
    RefreshCompletion();
    if (!HasSuggestions())
    {
        return;
    }
    const int count = int(m_completion.candidates.size());
    m_selectedCandidate = m_selectedCandidate < 0 ? (backward ? count - 1 : 0)
        : (m_selectedCandidate + (backward ? count - 1 : 1)) % count;
    if (previewEnabled)
    {
        ReplaceToken(m_completion.candidates[size_t(m_selectedCandidate)].replacement);
    }
}

void ConsoleInputModel::RecallHistory(bool previous)
{
    if (m_history.empty())
    {
        return;
    }
    if (m_historyPosition == m_history.size())
    {
        m_unfinishedInput = m_input;
        m_unfinishedCursorPosition = m_cursorPosition;
    }
    if (previous && m_historyPosition > 0)
    {
        --m_historyPosition;
    }
    else if (!previous && m_historyPosition < m_history.size())
    {
        ++m_historyPosition;
    }
    if (m_historyPosition == m_history.size())
    {
        m_input = m_unfinishedInput;
        m_cursorPosition = m_unfinishedCursorPosition;
    }
    else
    {
        m_input = m_history[m_historyPosition];
        m_cursorPosition = m_input.size();
    }
}

ConsoleInputAction ConsoleInputModel::HandleKey(ConsoleInputKey key)
{
    switch (key)
    {
    case ConsoleInputKey::ScrollPageBackward:
        m_scrollAction = ConsoleScrollAction::PageBackward;
        return ConsoleInputAction::None;
    case ConsoleInputKey::ScrollPageForward:
        m_scrollAction = ConsoleScrollAction::PageForward;
        return ConsoleInputAction::None;
    case ConsoleInputKey::ScrollBeginning:
        m_scrollAction = ConsoleScrollAction::Beginning;
        return ConsoleInputAction::None;
    case ConsoleInputKey::ScrollEnd:
        m_scrollAction = ConsoleScrollAction::End;
        return ConsoleInputAction::None;
    default:
        break;
    }
    RefreshCompletion();
    switch (key)
    {
    case ConsoleInputKey::CompleteForward:
    case ConsoleInputKey::CompleteBackward:
        if (HasSuggestions())
        {
            SelectCandidate(key == ConsoleInputKey::CompleteBackward, true);
        }
        else
        {
            BeginCompletion(key == ConsoleInputKey::CompleteBackward);
        }
        break;
    case ConsoleInputKey::Previous:
    case ConsoleInputKey::Next:
        if (HasSuggestions())
        {
            SelectCandidate(key == ConsoleInputKey::Previous, false);
        }
        else
        {
            RecallHistory(key == ConsoleInputKey::Previous);
        }
        break;
    case ConsoleInputKey::Cancel:
        if (!HasSuggestions())
        {
            return ConsoleInputAction::Close;
        }
        m_input = m_completionOriginalInput;
        m_cursorPosition = m_completionOriginalCursorPosition;
        EndCompletion();
        break;
    case ConsoleInputKey::Accept:
        if (HasSuggestions() && m_selectedCandidate >= 0)
        {
            ReplaceToken(m_completion.candidates[size_t(m_selectedCandidate)].replacement);
            EndCompletion();
            break;
        }
        EndCompletion();
        if (m_input.empty())
        {
            break;
        }
        m_submission = m_input;
        m_history.push_back(m_input);
        if (m_history.size() > maximumHistoryLength)
        {
            m_history.pop_front();
        }
        m_historyPosition = m_history.size();
        m_unfinishedInput.clear();
        m_input.clear();
        m_cursorPosition = 0;
        return ConsoleInputAction::Submit;
    default:
        break;
    }
    return ConsoleInputAction::None;
}

std::string ConsoleInputModel::TakeSubmission()
{
    return std::exchange(m_submission, {});
}
ConsoleScrollAction ConsoleInputModel::TakeScrollAction()
{
    return std::exchange(m_scrollAction, ConsoleScrollAction::None);
}
void ConsoleInputModel::ClearHistory()
{
    m_history.clear();
    m_historyPosition = 0;
    m_unfinishedInput.clear();
    m_unfinishedCursorPosition = 0;
}
