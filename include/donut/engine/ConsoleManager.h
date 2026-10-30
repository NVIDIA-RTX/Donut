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

#pragma once

#include <donut/engine/CommandResultSubscription.h>
#include <donut/engine/ConsoleVariable.h>
#include <donut/core/CallbackLifecycle.h>

#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace donut::engine::console
{
class ConsoleManager;
class ConsoleExecutionModeVariable;

// Deprecation rollout:
// Phase 1: keep Legacy as the default and mark legacy APIs [[deprecated]].
// Phase 2: make Compatibility the default and warn when legacy APIs are used.
// Phase 3: remove legacy APIs and require queued execution with deferred callbacks.
// Phases 2 and 3 are future changes; no removal date is scheduled.
enum class ConsoleExecutionMode
{
    Legacy = 0,
    Queued = 1,
    Compatibility = 2
};

// Deprecated immediate-lifetime registration retained for existing integrations.
// New integrations should use RegisterDeferredCommand with a DeferredCallbackScope.
class ScopedCommandRegistration
{
public:
    ScopedCommandRegistration() = default;
    // Invalid declarations print a diagnostic to stderr and abort; use RegisterDeferredCommand for checked registration.
    [[deprecated("Use ConsoleManager::RegisterDeferredCommand with a DeferredCallbackScope")]]
    ScopedCommandRegistration(const char* name, const char* description,
        Command::OnExecuteFunction execute, Command::OnSuggestFunction suggest = {});
    ~ScopedCommandRegistration();
    ScopedCommandRegistration(const ScopedCommandRegistration&) = delete;
    ScopedCommandRegistration& operator=(const ScopedCommandRegistration&) = delete;
    ScopedCommandRegistration(ScopedCommandRegistration&& other) noexcept;
    ScopedCommandRegistration& operator=(ScopedCommandRegistration&& other) noexcept;
    void Reset();
    explicit operator bool() const;

private:
    friend class ConsoleManager;
    ConsoleManager* m_manager = nullptr;
    std::string m_name;
    uint64_t m_registrationIdentifier = 0;
};

// Registry operations are synchronized; callers must preserve the lifetime of returned raw pointers.
// Queued execution and its variable state belong to the processing owner; samples use the main thread.
// Submit is safe from worker threads.
class ConsoleManager
{
public:
    static ConsoleManager& Get();
    static constexpr size_t maximumCommandLength = 16384;
    static constexpr size_t maximumCommandsPerSubmission = 128;
    static constexpr size_t maximumQueuedCommands = 1024;
    static constexpr size_t maximumFileExecutionDepth = 8;

    ConsoleManager(const ConsoleManager&) = delete;
    ConsoleManager& operator=(const ConsoleManager&) = delete;

    Object* FindObject(std::string_view name) const;
    Variable* FindVariable(std::string_view name) const;
    Command* FindCommand(std::string_view name) const;
    std::vector<Object*> GetObjects(std::string_view prefix = {}) const;
    std::vector<Variable*> GetVariables(ConsoleVariableFlags declaredType = ConsoleVariableFlags::None,
        ConsoleVariableFlags requiredFlags = ConsoleVariableFlags::None, std::string_view prefix = {}) const;
    // Individual link reads are synchronized; traversal is not a snapshot and does not retain variables.
    Variable* GetFirstVariable() const;
    uint64_t GetRegistryRevision() const;

    // Deprecated immediate-lifetime API; use RegisterDeferredCommand for new integrations.
    [[deprecated("Use RegisterDeferredCommand with a DeferredCallbackScope")]]
    bool RegisterCommand(const CommandDesc& description, std::string* diagnostic = nullptr);
    // Deprecated immediate-lifetime API, retained with its existing removal timing.
    // New integrations should use RegisterDeferredCommand with an owner scope.
    [[deprecated("Use RegisterDeferredCommand with a DeferredCallbackScope")]]
    ScopedCommandRegistration RegisterScopedCommand(const CommandDesc& description,
        std::string* diagnostic = nullptr);
    // Explicit frame-managed registration. The scope owns one stable callable; retire
    // its captured owner before destruction and pump its lifecycle at frame boundaries.
    // The scope lifecycle and this manager must be initialized on the same processing owner thread.
    // Names are reserved immediately. Registration during dispatch is published when
    // the outermost dispatch finishes, unless the scope has already been retired.
    bool RegisterDeferredCommand(core::DeferredCallbackScope& scope, const CommandDesc& description,
        std::string* diagnostic = nullptr);
    // Deferred commands remain callable until the next lifecycle maintenance boundary.
    bool UnregisterCommand(std::string_view name);
    bool RegisterVariable(Variable& variable, std::string_view name, std::string* diagnostic = nullptr);
    void UnregisterVariable(Variable& variable);
    // Mandatory adoption reports an invalid name or conflict to stderr and aborts.
    Variable& AdoptVariable(std::unique_ptr<Variable> variable, std::string_view name);
    // Atomically reuse a same-type variable without changing it, or adopt the supplied record.
    Variable& FindOrAdoptVariable(std::unique_ptr<Variable> variable, std::string_view name);
    void NotifyMetadataChanged();

    // Set the application's preference before ApplyStartupArguments; explicit startup values override it.
    // The built-in consoleExecutionMode variable defaults to 0 and accepts only 0, 1, or 2.
    bool SetExecutionModeDefault(ConsoleExecutionMode mode, std::string* diagnostic = nullptr);
    // These queries and LockExecutionMode are safe from worker threads.
    ConsoleExecutionMode GetExecutionMode() const;
    bool IsExecutionModeLocked() const;
    // First runtime execution/submission locks the mode, including calls from startup callbacks.
    void LockExecutionMode();

    // Explicitly select the processing owner during startup, before deferred registration or processing.
    // Repeated calls on that thread succeed; other threads are rejected. The owner lasts for the process.
    // Does not select or lock the execution mode; ResetRegistry does not release ownership.
    // Legacy-only integrations do not need this call.
    bool InitializeProcessingThread(std::string* diagnostic = nullptr);
    // Available in modes 1 and 2; mode 0 rejects submissions without changing the queue.
    bool Submit(std::string text, std::string* diagnostic = nullptr);
    // Call on the initialized processing owner at a safe point outside UI drawing.
    // Use that same thread for deferred lifecycle initialization, registration, maintenance and retirement.
    // An uninitialized or wrong-thread call returns a failure without locking the mode, consuming commands,
    // changing execution state, or notifying observers. Submission never chooses the processing owner.
    // Command execution and callbacks run synchronously on the processing owner in modes 1 and 2.
    // Mode 0 returns one failed result explaining how to enable the queued API.
    // Notifies result observers before returning; do not print returned output again when a sink handles it.
    [[nodiscard]] std::vector<Command::Result> ProcessQueuedCommands(size_t maximumCommands = 64);
    // Deprecated immediate-lifetime observer; use ObserveDeferredQueuedCommandResults for new integrations.
    // Keep the returned token alive to receive each completed queued command's result on the processing owner.
    // Observers run in registration order, including for empty output and failure; no other APIs notify them.
    // Changes made during notification affect subsequent results; removed observers are skipped immediately.
    // Prefer ObserveDeferredQueuedCommandResults when using an explicit callback lifecycle.
    [[deprecated("Use ObserveDeferredQueuedCommandResults with a DeferredCallbackScope")]]
    [[nodiscard]] CommandResultSubscription ObserveQueuedCommandResults(CommandResultCallback callback);
    // Explicit frame-managed observer. Publication/removal follows the supplied scope;
    // a retirement request does not suppress remaining results in the current frame.
    // Register on the initialized processing owner using a lifecycle owned by that same thread.
    bool ObserveDeferredQueuedCommandResults(core::DeferredCallbackScope& scope, CommandResultCallback callback);
    size_t GetQueuedCommandCount() const;
    void ClearQueuedCommands();
    // Deprecated immediate API, available in modes 0 and 2. Prefer Submit and ProcessQueuedCommands.
    // Uses legacy output/logging and DonutConsole origin, including calls made from startup callbacks.
    [[deprecated("Use Submit and ProcessQueuedCommands")]]
    Command::Result ExecuteArguments(const Command::Args& arguments);
    // Supply +/-name, value pairs and +execute, filename pairs, omitting the executable and application options.
    // This one-shot operation must run before initializing application systems, even with no pairs.
    // Locks the execution mode on exit. Select the mode before commands that call runtime APIs.
    // Invalid items are skipped; diagnostic collects warnings and output retains successful file output.
    // Returns true after processing all items, or false if startup was already applied (including reentry).
    // Missing non-String values do not consume a following registered variable or +execute directive.
    bool ApplyStartupArguments(const Command::Args& arguments, std::string* diagnostic = nullptr,
        std::string* output = nullptr);
    bool IsApplyingStartupArguments() const
    {
        return m_applyingStartupArguments;
    }
    void ResetToDefaults(VariableState::SetBy origin = VariableState::DonutCode);

    // Legacy ResetAll invalidates lookup but retains legacy records so existing handles remain safe.
    // Explicit deferred commands and reserved names remain owned by their lifecycle scopes.
    void ResetRegistry();

private:
    friend class Command;
    friend class Variable;
    friend class Interpreter;
    friend class ScopedCommandRegistration;
    friend class ConsoleExecutionModeVariable;
    template <typename T> friend class AutoVariable;
    friend bool RegisterCommand(const CommandDesc& description);
    enum class ExecutionStyle
    {
        Legacy,
        Structured
    };

    ConsoleManager();
    static std::mutex& GetRegistryMutex();
    // The caller holds GetRegistryMutex() for the Locked helpers.
    bool RegisterVariableLocked(Variable& variable, std::string_view name, std::string* diagnostic);
    void UnregisterVariableLocked(Variable& variable);
    Variable& AdoptVariable(std::unique_ptr<Variable> variable, std::string_view name, bool reuseExisting);
    template <typename T> Variable& RegisterLegacyVariable(const char* name, const char* description,
        const T& value, VariableState state);
    bool RegisterCommand(const CommandDesc& description, std::string* diagnostic, uint64_t& registrationIdentifier,
        bool legacyRegistration = false);
    bool RegisterCommandLocked(const std::shared_ptr<Command>& command, std::string* diagnostic,
        uint64_t& registrationIdentifier, bool legacyRegistration);
    bool IsProcessingThread() const;
    bool BeginRuntimeExecution(ExecutionStyle style, std::string* diagnostic);
    Command::Result ExecuteCommand(Command& command, const Command::Args& arguments);
    Command::Result InvokeCommand(Command& command, const Command::Args& arguments, ExecutionStyle style);
    Command::Result ReportExecutionFailure(std::string message, ExecutionStyle style);
    Command::Result ExecuteHelp(const Command::Args& arguments, bool descriptionsOnly);
    bool SetExecutionModeValue(int value, VariableState::SetBy origin, bool startupDefault,
        std::string* diagnostic = nullptr);
    bool SetExecutionModeFromString(std::string_view value, VariableState::SetBy origin,
        std::string* diagnostic = nullptr);
    void PruneQueuedCommandResultObservers();
    void NotifyQueuedCommandResult(const Command::Result& result);
    void RegisterBuiltInCommands();
    Command::Result ExecuteArguments(const Command::Args& arguments, VariableState::SetBy origin,
        ExecutionStyle style = ExecutionStyle::Structured);
    Command::Result ExecuteFile(std::string_view filename, VariableState::SetBy origin);
    bool UnregisterCommand(std::string_view name, uint64_t registrationIdentifier);
    uint64_t GetCommandRegistrationIdentifier(std::string_view name) const;

    struct DeferredCommandState
    {
        std::shared_ptr<Command> command;
        std::string name;
        uint64_t registrationIdentifier = 0;
        bool removalRequested = false;
        core::CallbackLifecycle* lifecycle = nullptr;
    };

    void PublishDeferredCommand(const std::shared_ptr<DeferredCommandState>& state);
    void RemoveDeferredCommand(const std::shared_ptr<DeferredCommandState>& state);

    struct CommandRecord
    {
        std::shared_ptr<Command> command;
        uint64_t registrationIdentifier = 0;
        std::shared_ptr<DeferredCommandState> deferred;
    };

    std::map<std::string, Object*, std::less<>> m_objects;
    std::map<std::string, CommandRecord, std::less<>> m_commands;
    std::map<std::string, std::shared_ptr<DeferredCommandState>, std::less<>> m_pendingCommands;
    std::vector<std::unique_ptr<Variable>> m_ownedVariables;
    std::vector<std::shared_ptr<Command>> m_legacyCommands;
    const std::shared_ptr<Command> m_helpCommand;
    Variable* m_firstVariable = nullptr;
    uint64_t m_registryRevision = 0;
    uint64_t m_nextRegistrationIdentifier = 1;
    mutable std::mutex m_queueMutex;
    std::thread::id m_processingThreadId;
    std::deque<Command::Args> m_queuedCommands;
    std::vector<std::weak_ptr<CommandResultSubscription::State>> m_queuedCommandResultObservers;
    ConsoleExecutionMode m_executionMode = ConsoleExecutionMode::Legacy;
    bool m_executionModeLocked = false;
    Variable* m_executionModeVariable = nullptr;
    bool m_draining = false;
    bool m_startupArgumentsApplied = false;
    bool m_applyingStartupArguments = false;
    VariableState::SetBy m_executionOrigin = VariableState::DonutConsole;
    std::vector<std::filesystem::path> m_executingFiles;
    size_t m_remainingFileCommands = 0;
};

bool IsStartupExecuteArgument(std::string_view argument);
std::string_view GetVariableTypeName(VariableType::Type type);
std::string GetObjectDescription(const Object& object);
}
