/*
* Copyright (c) 2014-2026, NVIDIA CORPORATION. All rights reserved.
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

#include <donut/engine/ConsoleManager.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/core/string_utils.h>
#include <donut/core/log.h>

#include "ConsoleDeclaration.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <exception>
#include <fstream>
#include <regex>
#include <system_error>
#include <utility>

namespace donut::engine::console
{
std::unique_ptr<Variable> CreateExecutionModeVariable(ConsoleManager& manager);

namespace
{
class StartupArgumentsGuard
{
public:
    StartupArgumentsGuard(bool& active, ConsoleManager& manager);
    ~StartupArgumentsGuard();
    StartupArgumentsGuard(const StartupArgumentsGuard&) = delete;
    StartupArgumentsGuard& operator=(const StartupArgumentsGuard&) = delete;
    StartupArgumentsGuard(StartupArgumentsGuard&&) = delete;
    StartupArgumentsGuard& operator=(StartupArgumentsGuard&&) = delete;

private:
    bool& m_active;
    ConsoleManager& m_manager;
};

StartupArgumentsGuard::StartupArgumentsGuard(bool& active, ConsoleManager& manager)
    : m_active(active), m_manager(manager)
{
    m_active = true;
}

StartupArgumentsGuard::~StartupArgumentsGuard()
{
    m_active = false;
    m_manager.LockExecutionMode();
}

class ExecutionOriginGuard
{
public:
    ExecutionOriginGuard(VariableState::SetBy& current, VariableState::SetBy origin);
    ~ExecutionOriginGuard();
    ExecutionOriginGuard(const ExecutionOriginGuard&) = delete;
    ExecutionOriginGuard& operator=(const ExecutionOriginGuard&) = delete;
    ExecutionOriginGuard(ExecutionOriginGuard&&) = delete;
    ExecutionOriginGuard& operator=(ExecutionOriginGuard&&) = delete;

private:
    VariableState::SetBy& m_current;
    VariableState::SetBy m_previous;
};

ExecutionOriginGuard::ExecutionOriginGuard(VariableState::SetBy& current, VariableState::SetBy origin)
    : m_current(current), m_previous(std::exchange(current, origin))
{
}

ExecutionOriginGuard::~ExecutionOriginGuard()
{
    m_current = m_previous;
}

bool IsValidName(std::string_view name)
{
    return !name.empty() && name.size() <= 256
        && name.find_first_of(" \t\r\n\v\f;\"'\\") == std::string_view::npos
        && std::none_of(name.begin(), name.end(), [](unsigned char character)
    {
        return character < 32;
    });
}

bool Fail(std::string* diagnostic, std::string message)
{
    if (diagnostic)
    {
        *diagnostic = std::move(message);
    }
    return false;
}

std::string JoinArguments(const Command::Args& arguments, size_t beginning)
{
    std::string value;
    for (size_t index = beginning; index < arguments.size(); ++index)
    {
        if (index != beginning)
        {
            value += ' ';
        }
        value += arguments[index];
    }
    return value;
}

std::string DescribeVariable(const Variable& variable)
{
    return variable.GetName() + " = " + Interpreter::EncodeArgument(variable.GetValueAsString())
        + " (" + std::string(GetVariableTypeName(variable.GetDeclaredType())) + ")\n"
        + GetObjectDescription(variable);
}
}

bool IsStartupExecuteArgument(std::string_view argument)
{
    constexpr std::string_view directive = "+execute";
    return argument.size() == directive.size()
        && std::equal(argument.begin(), argument.end(), directive.begin(),
            [](char first, char second)
    {
        return string_utils::ToLowerAscii(first) == second;
    });
}

std::string_view GetVariableTypeName(VariableType::Type type)
{
    switch (type)
    {
    case VariableType::TYPE_STRING:
        return "string";
    case VariableType::TYPE_INT:
        return "integer";
    case VariableType::TYPE_UINT:
        return "uint";
    case VariableType::TYPE_FLOAT:
        return "float";
    case VariableType::TYPE_BOOL:
        return "boolean";
    case VariableType::TYPE_INT2:
        return "integer2";
    case VariableType::TYPE_INT3:
        return "integer3";
    case VariableType::TYPE_INT4:
        return "integer4";
    case VariableType::TYPE_UINT2:
        return "uint2";
    case VariableType::TYPE_UINT3:
        return "uint3";
    case VariableType::TYPE_UINT4:
        return "uint4";
    case VariableType::TYPE_FLOAT2:
        return "float2";
    case VariableType::TYPE_FLOAT3:
        return "float3";
    case VariableType::TYPE_FLOAT4:
        return "float4";
    default:
        return "unknown";
    }
}

std::string GetObjectDescription(const Object& object)
{
    const std::string& description = object.GetDescription();
    std::string result = description.find_first_not_of(" \t\r\n\f\v") == std::string::npos
        ? "No description available." : description;
    if (const auto* variable = object.AsVariable(); variable && variable->GetState().initializationOnly)
    {
        result += " [initialization-only]";
    }
    return result;
}

ConsoleManager& ConsoleManager::Get()
{
    // Global declarations can unregister during static destruction in any translation unit.
    static ConsoleManager* manager = new ConsoleManager;
    return *manager;
}

std::mutex& ConsoleManager::GetRegistryMutex()
{
    // Variable destruction can access this before manager construction or during static teardown.
    static std::mutex* registryMutex = new std::mutex;
    return *registryMutex;
}

ConsoleManager::ConsoleManager()
    : m_helpCommand(new Command("help [name]\nhelp --list [regular expression]",
        [this](const Command::Args& arguments) -> Command::Result
        {
            return ExecuteHelp(arguments, false);
        }, {}))
{
    m_helpCommand->m_name = "help";
    m_executionModeVariable = &AdoptVariable(CreateExecutionModeVariable(*this), "consoleExecutionMode");
    RegisterBuiltInCommands();
}

Object* ConsoleManager::FindObject(std::string_view name) const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    const auto found = m_objects.find(name);
    return found == m_objects.end() ? nullptr : found->second;
}

Variable* ConsoleManager::FindVariable(std::string_view name) const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    const auto found = m_objects.find(name);
    return found == m_objects.end() || m_commands.find(name) != m_commands.end()
        ? nullptr : static_cast<Variable*>(found->second);
}

Command* ConsoleManager::FindCommand(std::string_view name) const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    const auto found = m_commands.find(name);
    return found == m_commands.end() ? nullptr : found->second.command.get();
}

std::vector<Object*> ConsoleManager::GetObjects(std::string_view prefix) const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    std::vector<Object*> objects;
    for (const auto& entry : m_objects)
    {
        if (entry.first.compare(0, prefix.size(), prefix) == 0)
        {
            objects.push_back(entry.second);
        }
    }
    return objects;
}

std::vector<Variable*> ConsoleManager::GetVariables(ConsoleVariableFlags declaredType,
    ConsoleVariableFlags requiredFlags, std::string_view prefix) const
{
    constexpr auto typeMask = ConsoleVariableFlags::String | ConsoleVariableFlags::Integer
        | ConsoleVariableFlags::Float | ConsoleVariableFlags::Boolean | ConsoleVariableFlags::UnsignedInteger
        | ConsoleVariableFlags::Int2 | ConsoleVariableFlags::Int3 | ConsoleVariableFlags::Int4
        | ConsoleVariableFlags::Uint2 | ConsoleVariableFlags::Uint3 | ConsoleVariableFlags::Uint4
        | ConsoleVariableFlags::Float2 | ConsoleVariableFlags::Float3 | ConsoleVariableFlags::Float4;
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    std::vector<Variable*> variables;
    for (const auto& entry : m_objects)
    {
        if (entry.first.compare(0, prefix.size(), prefix) != 0 || m_commands.find(entry.first) != m_commands.end())
        {
            continue;
        }
        auto* variable = static_cast<Variable*>(entry.second);
        if ((declaredType == ConsoleVariableFlags::None || (variable->GetFlags() & typeMask) == declaredType)
            && HasConsoleVariableFlags(variable->GetFlags(), requiredFlags))
        {
            variables.push_back(variable);
        }
    }
    return variables;
}

Variable* ConsoleManager::GetFirstVariable() const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    return m_firstVariable;
}

uint64_t ConsoleManager::GetRegistryRevision() const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    return m_registryRevision;
}

void ConsoleManager::NotifyMetadataChanged()
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    ++m_registryRevision;
}

bool ConsoleManager::RegisterVariable(Variable& variable, std::string_view name, std::string* diagnostic)
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    return RegisterVariableLocked(variable, name, diagnostic);
}

bool ConsoleManager::RegisterVariableLocked(Variable& variable, std::string_view name, std::string* diagnostic)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    if (!IsValidName(name))
    {
        return Fail(diagnostic, "Invalid console variable name '" + std::string(name) + "'.");
    }
    if (variable.m_registered || m_objects.find(name) != m_objects.end()
        || m_pendingCommands.find(name) != m_pendingCommands.end())
    {
        return Fail(diagnostic, "Console object '" + std::string(name) + "' is already registered.");
    }
    variable.m_name = name;
    m_objects.emplace(variable.m_name, &variable);
    variable.m_nextVariable = m_firstVariable;
    m_firstVariable = &variable;
    variable.m_registered = true;
    ++m_registryRevision;
    return true;
}

void ConsoleManager::UnregisterVariable(Variable& variable)
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    UnregisterVariableLocked(variable);
}

void ConsoleManager::UnregisterVariableLocked(Variable& variable)
{
    if (!variable.m_registered)
    {
        return;
    }
    Variable** previousLink = &m_firstVariable;
    while (*previousLink && *previousLink != &variable)
    {
        previousLink = &(*previousLink)->m_nextVariable;
    }
    if (*previousLink)
    {
        *previousLink = variable.m_nextVariable;
    }
    const auto found = m_objects.find(variable.m_name);
    if (found != m_objects.end() && found->second == &variable)
    {
        m_objects.erase(found);
    }
    variable.m_nextVariable = nullptr;
    variable.m_registered = false;
    ++m_registryRevision;
}

Variable& ConsoleManager::AdoptVariable(std::unique_ptr<Variable> variable, std::string_view name)
{
    return AdoptVariable(std::move(variable), name, false);
}

Variable& ConsoleManager::FindOrAdoptVariable(std::unique_ptr<Variable> variable, std::string_view name)
{
    return AdoptVariable(std::move(variable), name, true);
}

Variable& ConsoleManager::AdoptVariable(std::unique_ptr<Variable> variable, std::string_view name, bool reuseExisting)
{
    variable->m_defaultValue = variable->GetValueAsString();
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    if (reuseExisting)
    {
        const auto existing = m_objects.find(name);
        if (existing != m_objects.end())
        {
            auto* registered = m_commands.find(name) == m_commands.end()
                ? static_cast<Variable*>(existing->second) : nullptr;
            if (!registered || registered->GetDeclaredType() != variable->GetDeclaredType())
            {
                detail::FailDeclaration(name, "Console object '" + std::string(name) + "' has a conflicting declared type.");
            }
            return *registered;
        }
    }
    std::string diagnostic;
    if (!RegisterVariableLocked(*variable, name, &diagnostic))
    {
        detail::FailDeclaration(name, diagnostic);
    }
    Variable& result = *variable;
    m_ownedVariables.push_back(std::move(variable));
    return result;
}

bool ConsoleManager::RegisterCommand(const CommandDesc& description, std::string* diagnostic)
{
    uint64_t registrationIdentifier = 0;
    return RegisterCommand(description, diagnostic, registrationIdentifier);
}

bool ConsoleManager::RegisterCommand(const CommandDesc& description, std::string* diagnostic,
    uint64_t& registrationIdentifier, bool legacyRegistration)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    const std::string name = description.name ? description.name : "";
    if (!IsValidName(name) || !description.on_execute)
    {
        return Fail(diagnostic, "Invalid console command declaration '" + name + "'.");
    }
    auto command = std::shared_ptr<Command>(new Command(description.description,
        description.on_execute, description.on_suggest));
    command->m_name = name;
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    return RegisterCommandLocked(command, diagnostic, registrationIdentifier, legacyRegistration);
}

bool ConsoleManager::RegisterCommandLocked(const std::shared_ptr<Command>& command, std::string* diagnostic,
    uint64_t& registrationIdentifier, bool legacyRegistration)
{
    const auto& name = command->m_name;
    if (m_objects.find(name) != m_objects.end() || m_pendingCommands.find(name) != m_pendingCommands.end())
    {
        return Fail(diagnostic, "Console object '" + name + "' is already registered.");
    }
    const auto newRegistrationIdentifier = m_nextRegistrationIdentifier++;
    m_commands.emplace(name, CommandRecord{ command, newRegistrationIdentifier });
    m_objects.emplace(name, command.get());
    if (legacyRegistration)
    {
        m_legacyCommands.push_back(command);
    }
    registrationIdentifier = newRegistrationIdentifier;
    ++m_registryRevision;
    return true;
}

ScopedCommandRegistration ConsoleManager::RegisterScopedCommand(const CommandDesc& description, std::string* diagnostic)
{
    ScopedCommandRegistration registration;
    if (RegisterCommand(description, diagnostic, registration.m_registrationIdentifier))
    {
        registration.m_manager = this;
        registration.m_name = description.name;
    }
    return registration;
}

bool ConsoleManager::RegisterDeferredCommand(core::DeferredCallbackScope& scope, const CommandDesc& description,
    std::string* diagnostic)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    if (!IsProcessingThread() || !scope.GetLifecycle().IsOwnerThread() || scope.IsRetiring())
    {
        return Fail(diagnostic, "Deferred commands require the initialized console processing thread, "
            "a lifecycle owned by that thread, and an active scope.");
    }
    const std::string name = description.name ? description.name : "";
    if (!IsValidName(name) || !description.on_execute)
    {
        return Fail(diagnostic, "Invalid console command declaration '" + name + "'.");
    }
    auto state = std::make_shared<DeferredCommandState>();
    state->command = std::shared_ptr<Command>(new Command(description.description,
        description.on_execute, description.on_suggest));
    state->command->m_name = name;
    state->command->m_callbackLifecycle = &scope.GetLifecycle();
    state->name = name;
    state->lifecycle = &scope.GetLifecycle();
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        if (m_objects.find(name) != m_objects.end() || m_pendingCommands.find(name) != m_pendingCommands.end())
        {
            return Fail(diagnostic, "Console object '" + name + "' is already registered.");
        }
        state->registrationIdentifier = m_nextRegistrationIdentifier++;
        m_pendingCommands.emplace(name, state);
    }
    if (!scope.AddRegistration([this, state]
        {
            PublishDeferredCommand(state);
        }, [this, state]
        {
            RemoveDeferredCommand(state);
        }))
    {
        RemoveDeferredCommand(state);
        return Fail(diagnostic, "The deferred command lifecycle is unavailable for registration.");
    }
    return true;
}

void ConsoleManager::PublishDeferredCommand(const std::shared_ptr<DeferredCommandState>& state)
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    const auto pending = m_pendingCommands.find(state->name);
    if (!state->command || state->removalRequested || pending == m_pendingCommands.end() || pending->second != state)
    {
        return;
    }
    m_commands.emplace(state->name, CommandRecord{ state->command, state->registrationIdentifier, state });
    m_objects.emplace(state->name, state->command.get());
    m_pendingCommands.erase(pending);
    ++m_registryRevision;
}

void ConsoleManager::RemoveDeferredCommand(const std::shared_ptr<DeferredCommandState>& state)
{
    std::shared_ptr<Command> removedCommand;
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        const auto pending = m_pendingCommands.find(state->name);
        if (pending != m_pendingCommands.end() && pending->second == state)
        {
            m_pendingCommands.erase(pending);
        }
        const auto found = m_commands.find(state->name);
        if (found != m_commands.end() && found->second.registrationIdentifier == state->registrationIdentifier)
        {
            m_objects.erase(found->first);
            m_commands.erase(found);
            ++m_registryRevision;
        }
        removedCommand = std::move(state->command);
    }
}

uint64_t ConsoleManager::GetCommandRegistrationIdentifier(std::string_view name) const
{
    std::lock_guard<std::mutex> lock(GetRegistryMutex());
    const auto found = m_commands.find(name);
    return found == m_commands.end() ? 0 : found->second.registrationIdentifier;
}

bool ConsoleManager::UnregisterCommand(std::string_view name, uint64_t registrationIdentifier)
{
    std::shared_ptr<Command> removedCommand;
    std::shared_ptr<DeferredCommandState> deferred;
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        const auto found = m_commands.find(name);
        if (found != m_commands.end())
        {
            if (registrationIdentifier != 0 && found->second.registrationIdentifier != registrationIdentifier)
            {
                return false;
            }
            deferred = found->second.deferred;
            if (!deferred)
            {
                removedCommand = std::move(found->second.command);
                m_objects.erase(found->first);
                m_commands.erase(found);
                ++m_registryRevision;
                return true;
            }
        }
        else
        {
            const auto pending = m_pendingCommands.find(name);
            if (pending == m_pendingCommands.end()
                || (registrationIdentifier != 0 && pending->second->registrationIdentifier != registrationIdentifier))
            {
                return false;
            }
            deferred = pending->second;
        }
    }
    if (!deferred->lifecycle->IsOwnerThread())
    {
        return false;
    }
    if (deferred->removalRequested)
    {
        return true;
    }
    deferred->removalRequested = deferred->lifecycle->DeferRemoval([this, deferred]
    {
        RemoveDeferredCommand(deferred);
    });
    return deferred->removalRequested;
}

bool ConsoleManager::UnregisterCommand(std::string_view name)
{
    return UnregisterCommand(name, 0);
}

ScopedCommandRegistration::ScopedCommandRegistration(const char* name, const char* description,
    Command::OnExecuteFunction execute, Command::OnSuggestFunction suggest)
{
    std::string diagnostic;
    // This legacy constructor preserves immediate registration ownership.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    *this = ConsoleManager::Get().RegisterScopedCommand({ name, description, std::move(execute), std::move(suggest) }, &diagnostic);
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    if (!*this)
    {
        detail::FailDeclaration(name ? name : "", diagnostic);
    }
}

ScopedCommandRegistration::~ScopedCommandRegistration()
{
    Reset();
}

ScopedCommandRegistration::ScopedCommandRegistration(ScopedCommandRegistration&& other) noexcept
    : m_manager(std::exchange(other.m_manager, nullptr))
    , m_name(std::move(other.m_name))
    , m_registrationIdentifier(std::exchange(other.m_registrationIdentifier, 0))
{
}

ScopedCommandRegistration& ScopedCommandRegistration::operator=(ScopedCommandRegistration&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        m_manager = std::exchange(other.m_manager, nullptr);
        m_name = std::move(other.m_name);
        m_registrationIdentifier = std::exchange(other.m_registrationIdentifier, 0);
    }
    return *this;
}

void ScopedCommandRegistration::Reset()
{
    if (m_manager)
    {
        m_manager->UnregisterCommand(m_name, m_registrationIdentifier);
    }
    m_manager = nullptr;
    m_registrationIdentifier = 0;
    m_name.clear();
}

ScopedCommandRegistration::operator bool() const
{
    return m_manager && m_manager->GetCommandRegistrationIdentifier(m_name) == m_registrationIdentifier;
}

bool ConsoleManager::SetExecutionModeDefault(ConsoleExecutionMode mode, std::string* diagnostic)
{
    return SetExecutionModeValue(static_cast<int>(mode), VariableState::DonutCode, true, diagnostic);
}

ConsoleExecutionMode ConsoleManager::GetExecutionMode() const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    return m_executionMode;
}

bool ConsoleManager::IsExecutionModeLocked() const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    return m_executionModeLocked;
}

void ConsoleManager::LockExecutionMode()
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_executionModeLocked = true;
}

bool ConsoleManager::SetExecutionModeValue(int value, VariableState::SetBy origin, bool startupDefault,
    std::string* diagnostic)
{
    if (value < static_cast<int>(ConsoleExecutionMode::Legacy)
        || value > static_cast<int>(ConsoleExecutionMode::Compatibility))
    {
        return Fail(diagnostic, "consoleExecutionMode accepts only 0 (legacy), 1 (queued only), or 2 (compatibility).");
    }
    bool changed;
    {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        if (m_executionModeLocked)
        {
            return Fail(diagnostic, "consoleExecutionMode is locked for this process; select it before runtime console use.");
        }
        if (startupDefault ? m_startupArgumentsApplied
            : origin != VariableState::DonutCommandLine || !m_applyingStartupArguments)
        {
            return Fail(diagnostic, "consoleExecutionMode is initialization-only; use startup arguments or SetExecutionModeDefault before startup.");
        }
        const VariableState state = m_executionModeVariable->GetState();
        if (state.read_only || (state.cheat && state.setby <= VariableState::DonutCode && origin > VariableState::DonutCode))
        {
            return Fail(diagnostic, "consoleExecutionMode is read-only/protected.");
        }
        const auto mode = static_cast<ConsoleExecutionMode>(value);
        changed = m_executionMode != mode;
        if (changed)
        {
            m_executionMode = mode;
            m_executionModeVariable->m_State.setby = origin;
        }
    }
    if (diagnostic)
    {
        diagnostic->clear();
    }
    if (changed)
    {
        NotifyMetadataChanged();
    }
    m_executionModeVariable->RecordCommandLineAssignment(origin);
    if (changed)
    {
        const auto callback = m_executionModeVariable->m_OnChange;
        if (callback)
        {
            callback(*m_executionModeVariable);
        }
    }
    return true;
}

bool ConsoleManager::SetExecutionModeFromString(std::string_view value, VariableState::SetBy origin,
    std::string* diagnostic)
{
    const size_t first = value.find_first_not_of(" \t\r\n\v\f");
    if (first == std::string_view::npos)
    {
        return Fail(diagnostic, "consoleExecutionMode requires an integer: 0, 1, or 2.");
    }
    value = value.substr(first, value.find_last_not_of(" \t\r\n\v\f") - first + 1);
    if (value.front() == '+')
    {
        value.remove_prefix(1);
        if (value.empty() || value.front() == '-' || value.front() == '+')
        {
            return Fail(diagnostic, "consoleExecutionMode requires an integer: 0, 1, or 2.");
        }
    }
    int parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (value.empty() || result.ec != std::errc() || result.ptr != value.data() + value.size())
    {
        return Fail(diagnostic, "consoleExecutionMode requires an integer: 0, 1, or 2.");
    }
    return SetExecutionModeValue(parsed, origin, false, diagnostic);
}

bool ConsoleManager::BeginRuntimeExecution(ExecutionStyle style, std::string* diagnostic)
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_executionModeLocked = true;
    if (style == ExecutionStyle::Legacy && m_executionMode == ConsoleExecutionMode::Queued)
    {
        return Fail(diagnostic, "Immediate console execution is disabled in consoleExecutionMode 1. Use Submit and ProcessQueuedCommands, or select mode 0 or 2 at startup.");
    }
    if (style == ExecutionStyle::Structured && m_executionMode == ConsoleExecutionMode::Legacy)
    {
        return Fail(diagnostic, "Queued console execution is disabled in consoleExecutionMode 0. Select mode 1 or 2 at startup with +consoleExecutionMode, or use the legacy immediate API.");
    }
    if (diagnostic)
    {
        diagnostic->clear();
    }
    return true;
}

bool ConsoleManager::InitializeProcessingThread(std::string* diagnostic)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    std::lock_guard<std::mutex> lock(m_queueMutex);
    const auto currentThread = std::this_thread::get_id();
    if (m_processingThreadId == std::thread::id{})
    {
        m_processingThreadId = currentThread;
    }
    else if (m_processingThreadId != currentThread)
    {
        return Fail(diagnostic, "The console processing owner is already initialized on another thread.");
    }
    return true;
}

bool ConsoleManager::IsProcessingThread() const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    return m_processingThreadId == std::this_thread::get_id();
}

bool ConsoleManager::Submit(std::string text, std::string* diagnostic)
{
    if (!BeginRuntimeExecution(ExecutionStyle::Structured, diagnostic))
    {
        return false;
    }
    const auto parsed = Interpreter::Parse(text);
    if (!parsed.status)
    {
        return Fail(diagnostic, parsed.output);
    }
    std::lock_guard<std::mutex> lock(m_queueMutex);
    if (m_queuedCommands.size() + parsed.commands.size() > maximumQueuedCommands)
    {
        return Fail(diagnostic, "The console command queue is full.");
    }
    for (const auto& arguments : parsed.commands)
    {
        m_queuedCommands.push_back(arguments);
    }
    if (diagnostic)
    {
        diagnostic->clear();
    }
    return true;
}

size_t ConsoleManager::GetQueuedCommandCount() const
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    return m_queuedCommands.size();
}

void ConsoleManager::ClearQueuedCommands()
{
    std::lock_guard<std::mutex> lock(m_queueMutex);
    m_queuedCommands.clear();
}

CommandResultSubscription ConsoleManager::ObserveQueuedCommandResults(CommandResultCallback callback)
{
    PruneQueuedCommandResultObservers();
    if (!callback)
    {
        return {};
    }
    auto state = std::make_shared<CommandResultSubscription::State>();
    state->callback = std::move(callback);
    m_queuedCommandResultObservers.push_back(state);
    return CommandResultSubscription(std::move(state));
}

bool ConsoleManager::ObserveDeferredQueuedCommandResults(core::DeferredCallbackScope& scope,
    CommandResultCallback callback)
{
    if (!IsProcessingThread() || !callback || !scope.GetLifecycle().IsOwnerThread() || scope.IsRetiring())
    {
        return false;
    }
    auto state = std::make_shared<CommandResultSubscription::State>();
    state->callback = std::move(callback);
    state->subscribed = false;
    state->lifecycle = &scope.GetLifecycle();
    return scope.AddRegistration([this, state]
        {
            PruneQueuedCommandResultObservers();
            state->subscribed = true;
            m_queuedCommandResultObservers.push_back(state);
        }, [this, state]
        {
            state->subscribed = false;
            PruneQueuedCommandResultObservers();
        });
}

void ConsoleManager::PruneQueuedCommandResultObservers()
{
    m_queuedCommandResultObservers.erase(std::remove_if(m_queuedCommandResultObservers.begin(),
        m_queuedCommandResultObservers.end(), [](const auto& observer)
        {
            const auto state = observer.lock();
            return !state || !state->subscribed;
        }), m_queuedCommandResultObservers.end());
}

void ConsoleManager::NotifyQueuedCommandResult(const Command::Result& result)
{
    PruneQueuedCommandResultObservers();
    const auto observers = m_queuedCommandResultObservers;
    for (const auto& observer : observers)
    {
        const auto state = observer.lock();
        if (!state || !state->subscribed)
        {
            continue;
        }
        try
        {
            // The state lease preserves mutable captures and keeps self-removal safe.
            if (state->lifecycle)
            {
                core::CallbackLifecycle::DispatchScope dispatch(*state->lifecycle);
                if (dispatch)
                {
                    state->callback(result);
                }
            }
            else
            {
                state->callback(result);
            }
        }
        catch (...)
        {
            try
            {
                log::warning("A queued console command result observer threw an exception.");
            }
            catch (...)
            {
                // A failing logger must not suppress other observers or queued commands.
            }
        }
    }
}

std::vector<Command::Result> ConsoleManager::ProcessQueuedCommands(size_t maximumCommands)
{
    if (!IsProcessingThread())
    {
        return { { false, "Call InitializeProcessingThread during startup and process queued commands on that owner thread." } };
    }
    std::string diagnostic;
    if (!BeginRuntimeExecution(ExecutionStyle::Structured, &diagnostic))
    {
        return { { false, std::move(diagnostic) } };
    }
    if (m_draining)
    {
        return {};
    }
    class DrainGuard
    {
    public:
        bool& active;
        explicit DrainGuard(bool& state) : active(state)
        {
            active = true;
        }
        ~DrainGuard()
        {
            active = false;
        }
    } guard(m_draining);
    std::deque<Command::Args> pending;
    {
        std::lock_guard<std::mutex> lock(m_queueMutex);
        const size_t count = std::min(maximumCommands, m_queuedCommands.size());
        for (size_t index = 0; index < count; ++index)
        {
            pending.push_back(std::move(m_queuedCommands.front()));
            m_queuedCommands.pop_front();
        }
    }
    std::vector<Command::Result> results;
    results.reserve(pending.size());
    for (const auto& arguments : pending)
    {
        results.push_back(ExecuteArguments(arguments, VariableState::DonutConsole));
        NotifyQueuedCommandResult(results.back());
    }
    return results;
}

bool ConsoleManager::ApplyStartupArguments(const Command::Args& arguments, std::string* diagnostic,
    std::string* output)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    if (output)
    {
        output->clear();
    }
    if (m_startupArgumentsApplied)
    {
        return Fail(diagnostic, "Console startup arguments have already been applied.");
    }
    m_startupArgumentsApplied = true;
    StartupArgumentsGuard guard(m_applyingStartupArguments, *this);

    const auto appendWarning = [diagnostic](const std::string& message)
    {
        if (diagnostic)
        {
            if (!diagnostic->empty())
            {
                *diagnostic += '\n';
            }
            *diagnostic += message;
        }
    };
    const auto beginsStartupItem = [this](const std::string& argument)
    {
        return IsStartupExecuteArgument(argument)
            || (argument.size() > 1 && (argument.front() == '+' || argument.front() == '-')
                && FindVariable(std::string_view(argument).substr(1)));
    };
    for (size_t index = 0; index < arguments.size();)
    {
        const std::string& argument = arguments[index++];
        const bool fileExecutionRequested = IsStartupExecuteArgument(argument);
        const bool validPrefix = argument.size() > 1 && (argument.front() == '+' || argument.front() == '-')
            && argument[1] != '+' && argument[1] != '-';
        const std::string variableName = validPrefix ? argument.substr(1) : std::string();
        Variable* variable = validPrefix && !fileExecutionRequested ? FindVariable(variableName) : nullptr;
        if (!fileExecutionRequested && !variable)
        {
            appendWarning(validPrefix ? "Unknown startup console variable '" + variableName + "'."
                : "Expected +name value, -name value, or +execute filename at startup: '" + argument + "'.");
            if (index < arguments.size() && !beginsStartupItem(arguments[index]))
            {
                ++index;
            }
            continue;
        }
        // String arguments remain literal, even when they spell another option.
        const bool literalString = variable && variable->GetDeclaredType() == VariableType::TYPE_STRING;
        if (index == arguments.size() || (!literalString && beginsStartupItem(arguments[index])))
        {
            appendWarning(fileExecutionRequested ? "Missing filename for startup +execute."
                : "Missing startup value for console variable '" + variableName + "'.");
            continue;
        }
        const std::string& value = arguments[index++];
        if (fileExecutionRequested && value.empty())
        {
            appendWarning("Missing filename for startup +execute.");
            continue;
        }
        const auto result = fileExecutionRequested ? ExecuteFile(value, VariableState::DonutCommandLine)
            : ExecuteArguments({ variableName, value }, VariableState::DonutCommandLine);
        if (!result.status)
        {
            appendWarning(result.output);
        }
        else if (output && !result.output.empty())
        {
            if (!output->empty() && output->back() != '\n')
            {
                *output += '\n';
            }
            *output += result.output;
        }
    }
    return true;
}

Command::Result ConsoleManager::ExecuteArguments(const Command::Args& arguments)
{
    std::string diagnostic;
    if (!BeginRuntimeExecution(ExecutionStyle::Legacy, &diagnostic))
    {
        return { false, std::move(diagnostic) };
    }
    return ExecuteArguments(arguments, VariableState::DonutConsole, ExecutionStyle::Legacy);
}

Command::Result ConsoleManager::ExecuteCommand(Command& command, const Command::Args& arguments)
{
    std::string diagnostic;
    if (!BeginRuntimeExecution(ExecutionStyle::Legacy, &diagnostic))
    {
        return { false, std::move(diagnostic) };
    }
    ExecutionOriginGuard guard(m_executionOrigin, VariableState::DonutConsole);
    return InvokeCommand(command, arguments, ExecutionStyle::Legacy);
}

Command::Result ConsoleManager::InvokeCommand(Command& command, const Command::Args& arguments, ExecutionStyle style)
{
    const std::string name = command.GetName();
    const bool legacyHelp = style == ExecutionStyle::Legacy && &command == m_helpCommand.get();
    Command::Result result;
    try
    {
        if (legacyHelp)
        {
            result = ExecuteHelp(arguments, true);
        }
        else
        {
            if (command.m_callbackLifecycle)
            {
                core::CallbackLifecycle::DispatchScope dispatch(*command.m_callbackLifecycle);
                if (!dispatch)
                {
                    return { false, "Deferred console commands require idle maintenance followed by owner-thread execution." };
                }
                if (command.m_onExecute)
                {
                    result = command.m_onExecute(arguments);
                }
            }
            else
            {
                // Preserve the established lifetime behavior of immediate registrations.
                const auto callback = command.m_onExecute;
                if (callback)
                {
                    result = callback(arguments);
                }
            }
        }
    }
    catch (const std::exception& error)
    {
        return { false, "Command '" + name + "' failed: " + error.what() };
    }
    catch (...)
    {
        return { false, "Command '" + name + "' failed with an unknown exception." };
    }
    if (style == ExecutionStyle::Structured && !result.status && result.output.empty())
    {
        result.output = "Command '" + name + "' failed.";
    }
    return result;
}

Command::Result ConsoleManager::ReportExecutionFailure(std::string message, ExecutionStyle style)
{
    if (style == ExecutionStyle::Legacy)
    {
        log::error("%s", message.c_str());
        return { false, {} };
    }
    return { false, std::move(message) };
}

Command::Result ConsoleManager::ExecuteArguments(const Command::Args& arguments, VariableState::SetBy origin,
    ExecutionStyle style)
{
    if (arguments.empty())
    {
        return { false, style == ExecutionStyle::Legacy ? "" : "Empty command." };
    }
    ExecutionOriginGuard guard(m_executionOrigin, origin);
    std::shared_ptr<Command> command;
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        const auto foundCommand = m_commands.find(arguments.front());
        if (foundCommand != m_commands.end())
        {
            // A command may remove itself or its owner while its callback is running.
            command = foundCommand->second.command;
        }
    }
    if (command)
    {
        return InvokeCommand(*command, arguments, style);
    }
    Variable* variable = FindVariable(arguments.front());
    if (!variable)
    {
        return ReportExecutionFailure("no console object with name '" + arguments.front() + "' found", style);
    }
    const bool query = arguments.size() == 1;
    const bool executionModeAssignment = !query && variable == m_executionModeVariable;
    if (!query && !executionModeAssignment && variable->GetState().initializationOnly
        && origin != VariableState::DonutCommandLine)
    {
        return ReportExecutionFailure("Console variable '" + arguments.front()
            + "' is initialization-only; use its startup command-line argument.", style);
    }
    const std::string value = query ? std::string() : JoinArguments(arguments, 1);
    const std::string declaredType(GetVariableTypeName(variable->GetDeclaredType()));
    const bool assignmentAllowed = variable->GetState().CanSetValue(origin);
    Command::Result result{ true, {} };
    std::string diagnostic;
    try
    {
        if (query)
        {
            result.output = style == ExecutionStyle::Legacy ? variable->GetValueAsString() : DescribeVariable(*variable);
        }
        else if (executionModeAssignment)
        {
            result.status = SetExecutionModeFromString(value, origin, &diagnostic);
        }
        else
        {
            result.status = variable->SetValueFromString(value, origin);
        }
    }
    catch (const std::exception& error)
    {
        return ReportExecutionFailure("Command '" + arguments.front() + "' failed: " + error.what(), style);
    }
    catch (...)
    {
        return ReportExecutionFailure("Command '" + arguments.front() + "' failed with an unknown exception.", style);
    }
    if (result.status)
    {
        return result;
    }
    if (executionModeAssignment)
    {
        return ReportExecutionFailure(std::move(diagnostic), style);
    }
    return ReportExecutionFailure("Cannot assign '" + arguments.front() + "' (declared type: " + declaredType
        + (assignmentAllowed ? "): the value is invalid for this type." : "): the variable is read-only/protected."), style);
}

Command::Result ConsoleManager::ExecuteFile(std::string_view filename, VariableState::SetBy origin)
{
    const std::string requestedFile(filename);
    if (m_executingFiles.size() >= maximumFileExecutionDepth)
    {
        return { false, "Execute '" + requestedFile + "': maximum nesting depth of "
            + std::to_string(maximumFileExecutionDepth) + " files exceeded." };
    }

    std::filesystem::path filePath;
    try
    {
        filePath = std::filesystem::u8path(filename);
    }
    catch (const std::system_error& error)
    {
        return { false, "Execute '" + requestedFile + "': cannot decode file path: " + error.what() };
    }
    if (filePath.is_relative() && !m_executingFiles.empty())
    {
        filePath = m_executingFiles.back().parent_path() / filePath;
    }
    std::error_code filesystemError;
    filePath = std::filesystem::absolute(filePath, filesystemError).lexically_normal();
    if (filesystemError)
    {
        return { false, "Execute '" + requestedFile + "': cannot resolve file path: " + filesystemError.message() };
    }
    const std::string fileLabel = "Execute '" + filePath.u8string() + "'";
    if (!std::filesystem::is_regular_file(filePath, filesystemError))
    {
        return { false, fileLabel + ": cannot read file: "
            + (filesystemError ? filesystemError.message() : "not a regular file.") };
    }
    for (const auto& activeFile : m_executingFiles)
    {
        if (std::filesystem::equivalent(filePath, activeFile, filesystemError))
        {
            return { false, fileLabel + ": recursive file execution is not allowed." };
        }
    }

    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open())
    {
        return { false, fileLabel + ": cannot open file for reading." };
    }
    // Read one byte beyond the content limit, allowing an optional three-byte UTF-8 BOM.
    std::array<char, maximumCommandLength + 4> buffer;
    file.read(buffer.data(), std::streamsize(buffer.size()));
    if (file.bad() || (file.fail() && !file.eof()))
    {
        return { false, fileLabel + ": failed while reading file." };
    }
    std::string_view contents(buffer.data(), size_t(file.gcount()));
    if (contents.substr(0, 3) == "\xEF\xBB\xBF")
    {
        contents.remove_prefix(3);
    }
    if (contents.size() > maximumCommandLength)
    {
        return { false, fileLabel + ": file exceeds the " + std::to_string(maximumCommandLength)
            + "-byte console input limit." };
    }
    if (contents.find_first_not_of(" \t\r\n\v\f;") == std::string_view::npos)
    {
        return { true, "Executed '" + filePath.u8string() + "' (0 commands)." };
    }
    const auto parsed = Interpreter::Parse(contents);
    if (!parsed.status)
    {
        return { false, fileLabel + ": " + parsed.output };
    }

    if (m_executingFiles.empty())
    {
        m_remainingFileCommands = maximumCommandsPerSubmission;
    }
    if (parsed.commands.size() > m_remainingFileCommands)
    {
        return { false, fileLabel + ": the nested file command budget of "
            + std::to_string(maximumCommandsPerSubmission) + " commands would be exceeded." };
    }
    class FileExecutionGuard
    {
    public:
        std::vector<std::filesystem::path>& activeFiles;
        FileExecutionGuard(std::vector<std::filesystem::path>& paths, const std::filesystem::path& path)
            : activeFiles(paths)
        {
            activeFiles.push_back(path);
        }
        ~FileExecutionGuard()
        {
            activeFiles.pop_back();
        }
    } guard(m_executingFiles, filePath);
    m_remainingFileCommands -= parsed.commands.size();

    Command::Result result{ true, {} };
    const auto appendOutput = [&result](std::string_view output)
    {
        if (output.empty())
        {
            return;
        }
        if (!result.output.empty() && result.output.back() != '\n')
        {
            result.output += '\n';
        }
        result.output += output;
    };
    for (const auto& arguments : parsed.commands)
    {
        const auto executed = ExecuteArguments(arguments, origin);
        result.status = result.status && executed.status;
        appendOutput(executed.output);
    }
    appendOutput(result.status
        ? "Executed '" + filePath.u8string() + "' (" + std::to_string(parsed.commands.size()) + " commands)."
        : "Execution of '" + filePath.u8string() + "' completed with errors.");
    return result;
}

void ConsoleManager::ResetToDefaults(VariableState::SetBy origin)
{
    std::vector<std::string> names;
    for (Variable* variable : GetVariables())
    {
        names.push_back(variable->GetName());
    }
    for (const auto& name : names)
    {
        if (Variable* variable = FindVariable(name))
        {
            variable->ResetToDefault(origin);
        }
    }
}

void ConsoleManager::ResetRegistry()
{
    std::map<std::string, CommandRecord, std::less<>> removedCommands;
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        while (m_firstVariable)
        {
            UnregisterVariableLocked(*m_firstVariable);
        }
        for (auto command = m_commands.begin(); command != m_commands.end();)
        {
            if (command->second.deferred)
            {
                ++command;
            }
            else
            {
                m_objects.erase(command->first);
                removedCommands.insert(m_commands.extract(command++));
            }
        }
        ++m_registryRevision;
        RegisterVariableLocked(*m_executionModeVariable, "consoleExecutionMode", nullptr);
    }
    ClearQueuedCommands();
    RegisterBuiltInCommands();
}

Command::Result ConsoleManager::ExecuteHelp(const Command::Args& arguments, bool descriptionsOnly)
{
    if (arguments.size() <= 1)
    {
        return { true, "help [name]\nhelp --list [regular expression]" };
    }
    if (arguments[1] == "--list")
    {
        if (arguments.size() > 3)
        {
            return { false, "Usage: help --list [regular expression]" };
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
        std::string output;
        for (Object* object : GetObjects())
        {
            if (std::regex_match(object->GetName(), expression))
            {
                output += object->GetName() + '\n';
            }
        }
        return { true, output };
    }
    if (arguments.size() != 2)
    {
        return { false, "Usage: help [name]" };
    }
    if (Object* object = FindObject(arguments[1]))
    {
        if (descriptionsOnly)
        {
            return { true, object->GetDescription() };
        }
        return { true, object->AsVariable() ? DescribeVariable(*object->AsVariable()) : GetObjectDescription(*object) };
    }
    return { false, "no console object with name '" + arguments[1] + "' found" };
}

// Built-ins retain manager-owned registration independent of application callback scopes.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
void ConsoleManager::RegisterBuiltInCommands()
{
    {
        uint64_t registrationIdentifier = 0;
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        RegisterCommandLocked(m_helpCommand, nullptr, registrationIdentifier, false);
    }
    RegisterCommand({ "echo", "echo [text]: print text.",
        [](const Command::Args& arguments) -> Command::Result
        {
            return { true, JoinArguments(arguments, 1) };
        } });
    const auto executeFile = [this](const Command::Args& arguments) -> Command::Result
    {
        if (arguments.size() != 2 || arguments[1].empty())
        {
            return { false, "Usage: Execute filename" };
        }
        return ExecuteFile(arguments[1], m_executionOrigin);
    };
    RegisterCommand({ "execute", "execute filename: execute console commands from a text file. Quote filenames containing spaces.",
        executeFile });
    RegisterCommand({ "Execute", "Execute filename: compatibility alias for execute.", executeFile });
    RegisterCommand({ "set", "set name value: assign an existing variable.",
        [this](const Command::Args& arguments) -> Command::Result
        {
            if (arguments.size() < 3)
            {
                return { false, "Usage: set name value" };
            }
            if (!FindVariable(arguments[1]))
            {
                return { false, "Unknown console variable '" + arguments[1] + "'." };
            }
            return ExecuteArguments(Command::Args(arguments.begin() + 1, arguments.end()), m_executionOrigin);
        } });
    RegisterCommand({ "reset", "reset name: restore a variable's default value.",
        [this](const Command::Args& arguments) -> Command::Result
        {
            if (arguments.size() != 2)
            {
                return { false, "Usage: reset name" };
            }
            if (Variable* variable = FindVariable(arguments[1]))
            {
                if (variable->GetState().initializationOnly && m_executionOrigin != VariableState::DonutCommandLine)
                {
                    return { false, "Console variable '" + arguments[1] + "' is initialization-only and cannot be reset at runtime." };
                }
                const bool accepted = variable->ResetToDefault(m_executionOrigin);
                return { accepted, accepted ? "" : "Cannot reset protected variable '" + arguments[1] + "'." };
            }
            return { false, "Unknown console variable '" + arguments[1] + "'." };
        } });
    RegisterCommand({ "toggle", "toggle name: toggle a variable declared Boolean.",
        [this](const Command::Args& arguments) -> Command::Result
        {
            if (arguments.size() != 2)
            {
                return { false, "Usage: toggle name" };
            }
            Variable* variable = FindVariable(arguments[1]);
            if (!variable || variable->GetDeclaredType() != VariableType::TYPE_BOOL)
            {
                return { false, "toggle requires a variable declared Boolean." };
            }
            if (variable->GetState().initializationOnly && m_executionOrigin != VariableState::DonutCommandLine)
            {
                return { false, "Console variable '" + arguments[1] + "' is initialization-only and cannot be toggled at runtime." };
            }
            const bool accepted = variable->SetValueFromString(std::string_view(variable->GetBool() ? "0" : "1"), m_executionOrigin);
            return { accepted, accepted ? "" : "Cannot toggle protected variable '" + arguments[1] + "'." };
        } });
    RegisterCommand({ "listConsoleCommands", "listConsoleCommands [prefix]: list command descriptions.",
        [this](const Command::Args& arguments) -> Command::Result
        {
            if (arguments.size() > 2)
            {
                return { false, "Usage: listConsoleCommands [prefix]" };
            }
            std::string output;
            for (Object* object : GetObjects(arguments.size() == 2 ? arguments[1] : ""))
            {
                if (object->AsCommand())
                {
                    output += object->GetName() + " - " + GetObjectDescription(*object) + '\n';
                }
            }
            return { true, output };
        } });
    RegisterCommand({ "listConsoleVariables",
        "listConsoleVariables [prefix] [--type string|integer|uint|float|boolean|int2|int3|int4|uint2|uint3|uint4|float2|float3|float4]",
        [this](const Command::Args& arguments) -> Command::Result
        {
            std::string prefix;
            bool prefixPresent = false;
            ConsoleVariableFlags type = ConsoleVariableFlags::None;
            for (size_t index = 1; index < arguments.size(); ++index)
            {
                if (arguments[index] == "--type" && ++index < arguments.size())
                {
                    if (arguments[index] == "string")
                    {
                        type = ConsoleVariableFlags::String;
                    }
                    else if (arguments[index] == "integer")
                    {
                        type = ConsoleVariableFlags::Integer;
                    }
                    else if (arguments[index] == "uint")
                    {
                        type = ConsoleVariableFlags::UnsignedInteger;
                    }
                    else if (arguments[index] == "float")
                    {
                        type = ConsoleVariableFlags::Float;
                    }
                    else if (arguments[index] == "int2" || arguments[index] == "integer2")
                    {
                        type = ConsoleVariableFlags::Int2;
                    }
                    else if (arguments[index] == "int3" || arguments[index] == "integer3")
                    {
                        type = ConsoleVariableFlags::Int3;
                    }
                    else if (arguments[index] == "int4" || arguments[index] == "integer4")
                    {
                        type = ConsoleVariableFlags::Int4;
                    }
                    else if (arguments[index] == "uint2")
                    {
                        type = ConsoleVariableFlags::Uint2;
                    }
                    else if (arguments[index] == "uint3")
                    {
                        type = ConsoleVariableFlags::Uint3;
                    }
                    else if (arguments[index] == "uint4")
                    {
                        type = ConsoleVariableFlags::Uint4;
                    }
                    else if (arguments[index] == "float2")
                    {
                        type = ConsoleVariableFlags::Float2;
                    }
                    else if (arguments[index] == "float3")
                    {
                        type = ConsoleVariableFlags::Float3;
                    }
                    else if (arguments[index] == "float4")
                    {
                        type = ConsoleVariableFlags::Float4;
                    }
                    else if (arguments[index] == "boolean")
                    {
                        type = ConsoleVariableFlags::Boolean;
                    }
                    else
                    {
                        return { false, "Unknown console variable type '" + arguments[index] + "'." };
                    }
                }
                else if (index < arguments.size() && arguments[index] != "--type" && !prefixPresent)
                {
                    prefix = arguments[index];
                    prefixPresent = true;
                }
                else
                {
                    return { false, "Usage: listConsoleVariables [prefix] [--type "
                        "string|integer|uint|float|boolean|int2|int3|int4|uint2|uint3|uint4|float2|float3|float4]" };
                }
            }
            std::string output;
            for (Variable* variable : GetVariables(type, ConsoleVariableFlags::None, prefix))
            {
                output += variable->GetName() + " (" + std::string(GetVariableTypeName(variable->GetDeclaredType()))
                    + ") = " + Interpreter::EncodeArgument(variable->GetValueAsString())
                    + ", default " + Interpreter::EncodeArgument(variable->GetDefaultValueAsString());
                if (variable->GetState().read_only)
                {
                    output += " [read-only]";
                }
                if (variable->GetState().initializationOnly)
                {
                    output += " [initialization-only]";
                }
                output += '\n';
            }
            return { true, output };
        } });
}
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
}
