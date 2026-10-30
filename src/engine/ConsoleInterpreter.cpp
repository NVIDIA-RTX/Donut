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

#include <donut/engine/ConsoleInterpreter.h>
#include <donut/engine/TextureCache.h>
#include <donut/core/string_utils.h>
#include <donut/core/log.h>

#include <algorithm>
#include <regex>

namespace donut::engine::console
{
namespace
{
struct ParsedToken
{
    std::string value;
    size_t beginning = 0;
    size_t ending = 0;
};

struct ParsedCommand
{
    size_t beginning = 0;
    size_t ending = 0;
    std::vector<ParsedToken> tokens;
};

struct ScannedInput
{
    std::vector<ParsedCommand> commands;
    std::string error;
};

bool IsWhitespace(char character)
{
    return character == ' ' || character == '\t' || character == '\r'
        || character == '\n' || character == '\v' || character == '\f';
}

enum class CommandSeparators
{
    Single,
    Batch
};

ScannedInput Scan(std::string_view input, bool incompleteAllowed, CommandSeparators separators = CommandSeparators::Batch)
{
    ScannedInput result;
    result.commands.push_back({ 0, input.size(), {} });
    if (input.size() > ConsoleManager::maximumCommandLength)
    {
        result.error = "Console input exceeds the maximum command length.";
        return result;
    }
    if (input.find('\0') != std::string_view::npos)
    {
        result.error = "Console input contains an embedded null character.";
        return result;
    }
    size_t position = 0;
    while (position < input.size())
    {
        const char character = input[position];
        if (separators == CommandSeparators::Batch && (character == ';' || character == '\n'))
        {
            result.commands.back().ending = position;
            result.commands.push_back({ position + 1, input.size(), {} });
            ++position;
            continue;
        }
        if (IsWhitespace(character))
        {
            ++position;
            continue;
        }
        ParsedToken token;
        token.beginning = position;
        char quote = 0;
        while (position < input.size())
        {
            const char current = input[position];
            if (current == '\\')
            {
                ++position;
                if (position == input.size())
                {
                    if (!incompleteAllowed)
                    {
                        result.error = "Syntax error: missing escaped character.";
                    }
                    break;
                }
                token.value += input[position++];
            }
            else if (quote != 0)
            {
                if (current == quote)
                {
                    quote = 0;
                }
                else
                {
                    token.value += current;
                }
                ++position;
            }
            else if (current == '\'' || current == '"')
            {
                quote = current;
                ++position;
            }
            else if ((separators == CommandSeparators::Batch && current == ';') || IsWhitespace(current))
            {
                break;
            }
            else
            {
                token.value += current;
                ++position;
            }
        }
        if (quote && !incompleteAllowed)
        {
            result.error = "Syntax error: missing closing quote.";
        }
        token.ending = position;
        result.commands.back().tokens.push_back(std::move(token));
        if (result.commands.back().tokens.size() > 256)
        {
            result.error = "A console command has too many arguments.";
        }
        if (!result.error.empty())
        {
            return result;
        }
    }
    return result;
}

std::string DecodePrefix(std::string_view input)
{
    const auto parsed = Scan(input, true);
    if (!parsed.commands.empty() && !parsed.commands.front().tokens.empty())
    {
        return parsed.commands.front().tokens.front().value;
    }
    return {};
}
}

Interpreter::Interpreter()
{
    ConsoleManager::Get();
}

Interpreter::ParseResult Interpreter::Parse(std::string_view commandLine)
{
    ParseResult result;
    auto scanned = Scan(commandLine, false);
    if (!scanned.error.empty())
    {
        result.output = std::move(scanned.error);
        return result;
    }
    for (auto& command : scanned.commands)
    {
        if (command.tokens.empty())
        {
            continue;
        }
        Command::Args arguments;
        for (auto& token : command.tokens)
        {
            arguments.push_back(std::move(token.value));
        }
        result.commands.push_back(std::move(arguments));
        if (result.commands.size() > ConsoleManager::maximumCommandsPerSubmission)
        {
            result.commands.clear();
            result.output = "Console input contains too many commands.";
            return result;
        }
    }
    result.status = !result.commands.empty();
    if (!result.status)
    {
        result.output = "Empty command.";
    }
    return result;
}

Interpreter::Result Interpreter::Execute(std::string_view commandLine)
{
    ConsoleManager& manager = ConsoleManager::Get();
    std::string diagnostic;
    if (!manager.BeginRuntimeExecution(ConsoleManager::ExecutionStyle::Legacy, &diagnostic))
    {
        return { false, std::move(diagnostic) };
    }
    auto scanned = Scan(commandLine, false, CommandSeparators::Single);
    if (!scanned.error.empty())
    {
        log::error("%s", scanned.error.c_str());
        return { false, {} };
    }
    Command::Args arguments;
    for (auto& token : scanned.commands.front().tokens)
    {
        arguments.push_back(std::move(token.value));
    }
    // The legacy interpreter keeps immediate execution and diagnostic behavior.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    const auto result = manager.ExecuteArguments(arguments);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    return { result.status, result.output };
}

std::string Interpreter::EncodeArgument(std::string_view value)
{
    if (!value.empty() && value.find_first_of(" \t\r\n\v\f;\\\"'") == std::string_view::npos)
    {
        return std::string(value);
    }
    std::string encoded = "\"";
    for (char character : value)
    {
        if (character == '\\' || character == '"')
        {
            encoded += '\\';
        }
        encoded += character;
    }
    encoded += '"';
    return encoded;
}

CompletionResult Interpreter::Complete(std::string_view commandLine, size_t cursorPosition)
{
    ConsoleManager& manager = ConsoleManager::Get();
    CompletionResult result;
    result.registryRevision = manager.GetRegistryRevision();
    result.replacementBegin = result.replacementEnd = std::min(cursorPosition, commandLine.size());
    if (cursorPosition > commandLine.size())
    {
        return result;
    }
    const auto scanned = Scan(commandLine, true);
    if (!scanned.error.empty())
    {
        return result;
    }
    const ParsedCommand* selectedCommand = nullptr;
    for (const auto& command : scanned.commands)
    {
        if (command.beginning <= cursorPosition && cursorPosition <= command.ending)
        {
            selectedCommand = &command;
            break;
        }
    }
    if (!selectedCommand)
    {
        return result;
    }
    size_t tokenIndex = 0;
    for (const auto& token : selectedCommand->tokens)
    {
        if (token.beginning <= cursorPosition && cursorPosition <= token.ending)
        {
            result.replacementBegin = token.beginning;
            result.replacementEnd = token.ending;
            result.prefix = DecodePrefix(commandLine.substr(token.beginning, cursorPosition - token.beginning));
            break;
        }
        if (token.ending < cursorPosition)
        {
            ++tokenIndex;
        }
    }
    const auto matchesPrefix = [&result](std::string_view text)
    {
        return text.size() >= result.prefix.size()
            && std::equal(result.prefix.begin(), result.prefix.end(), text.begin(),
                [](char first, char second)
                {
                    return string_utils::ToLowerAscii(first) == string_utils::ToLowerAscii(second);
                });
    };
    const std::string commandName = selectedCommand->tokens.empty() ? "" : selectedCommand->tokens.front().value;
    bool variableNamesExpected = tokenIndex == 1 && (commandName == "set" || commandName == "reset" || commandName == "toggle");
    const bool objectNamesExpected = tokenIndex == 0 || (tokenIndex == 1 && commandName == "help");
    if (objectNamesExpected || variableNamesExpected)
    {
        for (Object* object : manager.GetObjects())
        {
            if (!matchesPrefix(object->GetName()))
            {
                continue;
            }
            Variable* variable = object->AsVariable();
            if (variableNamesExpected && !variable)
            {
                continue;
            }
            if (commandName == "toggle" && tokenIndex == 1 && variable->GetDeclaredType() != VariableType::TYPE_BOOL)
            {
                continue;
            }
            result.candidates.push_back({ object->GetName(), GetObjectDescription(*object),
                EncodeArgument(object->GetName()), variable != nullptr });
        }
    }
    else if (tokenIndex > 0)
    {
        std::vector<std::string> suggestions;
        if (commandName == "listConsoleVariables" && tokenIndex > 1
            && selectedCommand->tokens.size() >= tokenIndex
            && selectedCommand->tokens[tokenIndex - 1].value == "--type")
        {
            suggestions = { "string", "integer", "uint", "float", "boolean", "int2", "int3", "int4",
                "uint2", "uint3", "uint4", "float2", "float3", "float4" };
        }
        else if (Command* command = manager.FindCommand(commandName))
        {
            const auto fragment = commandLine.substr(selectedCommand->beginning,
                selectedCommand->ending - selectedCommand->beginning);
            suggestions = command->Suggest(fragment, cursorPosition - selectedCommand->beginning);
        }
        for (const auto& suggestion : suggestions)
        {
            if (matchesPrefix(suggestion))
            {
                Object* object = manager.FindObject(suggestion);
                result.candidates.push_back({ suggestion, object ? GetObjectDescription(*object) : "",
                    EncodeArgument(suggestion), object && object->AsVariable() });
            }
        }
    }
    std::sort(result.candidates.begin(), result.candidates.end(), [](const auto& first, const auto& second)
    {
        const std::string_view firstKey = first.text == "Execute" ? std::string_view("execute") : first.text;
        const std::string_view secondKey = second.text == "Execute" ? std::string_view("execute") : second.text;
        if (firstKey == secondKey)
        {
            return first.text > second.text;
        }
        return firstKey < secondKey;
    });
    result.candidates.erase(std::unique(result.candidates.begin(), result.candidates.end(),
        [](const auto& first, const auto& second)
    {
        return first.text == second.text;
    }), result.candidates.end());
    return result;
}

std::vector<std::string> Interpreter::Suggest(std::string_view commandLine, size_t cursorPosition)
{
    if (commandLine.empty())
    {
        return {};
    }
    std::vector<std::string> suggestions;
    for (const auto& candidate : Complete(commandLine, cursorPosition).candidates)
    {
        suggestions.push_back(candidate.text);
    }
    return suggestions;
}

static CommandDesc MakeTextureCacheCommand(std::shared_ptr<TextureCache> textureCache)
{
    return { "texture_cache",
        "texture_cache --list [regular expression]: describe cached textures.",
        [textureCache = std::move(textureCache)](const Command::Args& arguments) -> Command::Result
        {
            if (arguments.size() < 2 || arguments[1] != "--list" || arguments.size() > 3)
            {
                return { false, "Usage: texture_cache --list [regular expression]" };
            }
            std::regex expression;
            try
            {
                expression = arguments.size() == 3 ? arguments[2] : ".*";
            }
            catch (const std::regex_error& error)
            {
                return { false, error.what() };
            }
            size_t count = 0;
            std::string output;
            for (auto iterator = textureCache->begin(); iterator != textureCache->end(); ++iterator)
            {
                if (!std::regex_match(iterator->first.path, expression))
                {
                    continue;
                }
                output += iterator->first.path + " (" + std::to_string(iterator->second->width) + " x "
                    + std::to_string(iterator->second->height) + " x " + std::to_string(iterator->second->arraySize) + ")\n";
                ++count;
            }
            output += std::to_string(count) + " files found.\n";
            return { true, output };
        } };
}

// Existing texture_cache integrations retain their immediate-lifetime registrations.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
bool Interpreter::RegisterCommands(std::shared_ptr<TextureCache> textureCache)
{
    return textureCache && RegisterCommand(MakeTextureCacheCommand(std::move(textureCache)));
}

bool Interpreter::RegisterScopedCommands(std::shared_ptr<TextureCache> textureCache)
{
    if (!textureCache || m_textureCommand)
    {
        return false;
    }
    m_textureCommand = ConsoleManager::Get().RegisterScopedCommand(MakeTextureCacheCommand(std::move(textureCache)));
    return bool(m_textureCommand);
}
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
}
