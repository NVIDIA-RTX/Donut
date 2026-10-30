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

#pragma once

#include <donut/engine/ConsoleManager.h>

namespace donut::engine
{
class TextureCache;

namespace console
{
enum class TokenType
{
    INVALID = 0,
    STRING
};

struct Token
{
    TokenType type = TokenType::INVALID;
    std::string value;
};

struct CompletionCandidate
{
    std::string text;
    std::string description;
    std::string replacement;
    bool variableCandidate = false;
};

struct CompletionResult
{
    size_t replacementBegin = 0;
    size_t replacementEnd = 0;
    std::string prefix;
    uint64_t registryRevision = 0;
    std::vector<CompletionCandidate> candidates;
};

class Interpreter
{
public:
    Interpreter();

    struct Result
    {
        bool status = false;
        std::string output;
    };

    struct ParseResult
    {
        bool status = false;
        std::string output;
        std::vector<Command::Args> commands;
    };

    // Deprecated immediate API, available in consoleExecutionMode 0 and 2.
    // Executes one command: semicolons are literal and newlines separate arguments.
    // Parse, unknown-name and assignment failures are logged and return empty output.
    // Prefer ConsoleManager::Submit and ProcessQueuedCommands for structured results.
    [[deprecated("Use ConsoleManager::Submit and ProcessQueuedCommands")]]
    Result Execute(std::string_view commandLine);
    // Deprecated compatibility completion wrapper; prefer Complete for structured candidates.
    [[deprecated("Use Complete for structured completion candidates")]]
    std::vector<std::string> Suggest(std::string_view commandLine, size_t cursorPosition);
    CompletionResult Complete(std::string_view commandLine, size_t cursorPosition);
    // Parses queued/file syntax with semicolon and newline command separators; does not execute or log.
    static ParseResult Parse(std::string_view commandLine);
    static std::string EncodeArgument(std::string_view value);
    // Deprecated: retains texture_cache and the cache after unregister/reset or interpreter destruction.
    // Existing integrations may use RegisterScopedCommands for interpreter-owned lifetime.
    [[deprecated("Use RegisterScopedCommands for texture_cache lifetime; use RegisterDeferredCommand for new commands")]]
    bool RegisterCommands(std::shared_ptr<TextureCache> textureCache);
    // Existing immediate-lifetime texture_cache helper; no deferred helper is provided.
    // Registers texture_cache for this interpreter; invalid input or duplicate names return false.
    bool RegisterScopedCommands(std::shared_ptr<TextureCache> textureCache);

private:
    ScopedCommandRegistration m_textureCommand;
};
}
}
