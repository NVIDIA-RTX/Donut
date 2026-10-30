# Console execution and migration

Donut keeps one registry for legacy console variables, `ConsoleVariable` objects,
and commands. The integer startup setting `consoleExecutionMode` selects which
execution APIs are available:

| Value | Mode | Immediate APIs | Queued APIs |
| --- | --- | --- | --- |
| 0 | Legacy (Donut default) | Enabled | Rejected |
| 1 | Queued | Rejected | Enabled |
| 2 | Compatibility | Enabled | Enabled |

The immediate APIs are `Interpreter::Execute`, `Command::Execute`, and the public
`ConsoleManager::ExecuteArguments`. They carry `[[deprecated]]` attributes with
replacement guidance and remain available
for existing applications. Calls now produce compiler deprecation warnings.
New integrations should use `Submit` and `ProcessQueuedCommands`.
The public `ConsoleExecutionMode` declaration documents the rollout phases; the
legacy default remains unchanged in this phase.

Mode 2 chooses behavior per API call. Using a queued API does not disable immediate
execution, and using an immediate API does not disable queued execution. Both paths
access the same objects. Mode 3 and automatic installation of frame hooks are future
work; values outside 0, 1, and 2 are rejected rather than clamped.

## Frame-deferred callbacks for new integrations

New applications should use the explicit [deferred callback lifecycle](DeferredConsoleCallbacks.md)
for command execution, argument completion, result observation and console log capture.
It preserves each registered callable, publishes registrations at idle points, and removes
callbacks and retained owners at the next application tick. The three RTX Path Tracing
samples use this lifecycle in modes 1 and 2; an explicit mode 0 override keeps the legacy path.

The older immediate-lifetime console callback creation APIs carry `[[deprecated]]`
attributes but retain their existing removal and destruction timing. Applications
that treat deprecation warnings as errors must migrate affected calls or explicitly
allow those warnings while migrating. New integrations should use
`RegisterDeferredCommand`, `ObserveDeferredQueuedCommandResults`, and
`log::ObserveDeferred` with an initialized lifecycle and owner scopes.

Deprecation attributes are on creation and execution entry points, not shared
callback token types stored by the modern headers. Including those headers and
using the new APIs does not itself issue legacy-use warnings. The static
`DONUT_CONSOLE_COMMAND` macro warns through its registration constructor. Primary
logging configuration and the shared `Variable` and `VariableState` interfaces remain
supported. Legacy enum aliases and `cvar*` aliases warn when referenced.
The ImGui options select legacy or deferred behavior at runtime, so the shared
constructor and options type remain unannotated; leaving `deferredCallbacks` unset
still selects the deprecated integration. Protected compatibility member spellings
remain unannotated because the shared implementation also uses that storage.

Selecting a mode does not silently convert existing registrations to deferred ownership.
The new fixes apply only to explicit deferred registrations; the older callback-copy
and synchronous-removal implementations remain unchanged. Deprecation
does not imply those older implementation limitations have been fixed.

## Deprecated immediate-lifetime registration

`ConsoleManager::RegisterCommand`, `ConsoleManager::RegisterScopedCommand`, and
`ScopedCommandRegistration` are deprecated. Their registration entry points emit
compiler warnings while retaining their
existing behavior. A scoped token owns registration, and removal releases
the command and callback captures after any active invocation finishes. New integrations
should prefer `ConsoleManager::RegisterDeferredCommand` with an explicit lifecycle and
owner scope, as described above. `ConsoleManager::RegisterCommand` keeps registration
until explicit removal or `ResetRegistry`. Calling the deprecated free `FindCommand`
does not extend a modern command's lifetime.

The deprecated free `RegisterCommand` retains its command and captures for the lifetime
of the process. Its raw pointers remain usable after `UnregisterCommand` or `ResetAll`,
including when another command takes the same name. The historical built-in `help`
command also has stable ownership and is reused on reset. These exceptions preserve
legacy callers without retaining modern registrations. Duplicate names are rejected
without replacing the existing object; execution mode does not change registration rules.

`Interpreter::RegisterCommands` is deprecated and retains its `texture_cache` command
and cache after interpreter destruction or removal. Existing integrations may use
`RegisterScopedCommands`, which owns that registration in the interpreter and releases the cache on removal or
interpreter destruction. Both helpers share the same command name and reject duplicates.
They use immediate-lifetime registration; a deferred `texture_cache` helper is not provided.

## Declaration errors

`ConsoleVariable`, legacy `AutoVariable` and `ScopedCommandRegistration` constructors
require valid declarations. Invalid names, conflicting declarations, unsupported flags,
invalid defaults or invalid bounds print the declaration name and reason directly to
standard error, flush it, and abort. This policy also applies to mandatory
`AdoptVariable` and `FindOrAdoptVariable` calls. It applies before `main` and during
normal execution; declaration validation does not throw or create placeholder values.
The failure path does not invoke application logging callbacks or open logging dialogs.

For recoverable registration failures, use `ConsoleManager::RegisterDeferredCommand`,
`ConsoleManager::RegisterCommand`, `ConsoleManager::RegisterScopedCommand` or
`ConsoleManager::RegisterVariable` and inspect
the returned status/token and diagnostic. Checked
variable registration requires an already valid variable object. Runtime value changes
remain recoverable through `Assign` and the existing assignment APIs.

## Select the mode at startup

Queued integrations first call `InitializeProcessingThread` on their designated
processing owner before startup commands, deferred registration or queue processing.
The samples use the main thread. Repeated initialization on that thread succeeds;
another thread is rejected with a diagnostic. Ownership lasts for the process and
survives registry resets or display/lifecycle recreation. `Get`, `Submit` and
`ProcessQueuedCommands` never select an owner implicitly. Initialization does not
select or lock the execution mode. Legacy-only integrations do not need this call;
their immediate execution and registration behavior is unchanged.

An application may call `SetExecutionModeDefault(ConsoleExecutionMode::Queued)`
before `ApplyStartupArguments`. Explicit startup assignments override that preference.
The RTX Path Tracing samples select mode 1; Donut itself defaults to mode 0.
For example, a sample accepts `+consoleExecutionMode 0` or
`+consoleExecutionMode 2` on its command line. A startup configuration file can use
`consoleExecutionMode 2` at the corresponding point in the startup sequence.

`ApplyStartupArguments` accepts extracted `+name value` / `-name value` and
`+execute filename` pairs, without the executable name or native application options.
Call it once before initializing application systems, even when the list is empty.
Invalid entries produce warnings and later entries continue; a completed pass returns
`true`. Repeated or reentrant startup calls return `false`.

The mode locks when the startup pass exits, or on the first runtime submission,
owner-thread processing or immediate-execution attempt, even if rejected by the mode
or parser. A processing call from an uninitialized or wrong thread does not lock
the mode. An explicit `LockExecutionMode` also locks it. Runtime calls from startup
callbacks follow this
same rule, so select the mode before a startup command that invokes a runtime API.
Public calls from those callbacks retain `DonutConsole` origin and do not inherit
startup permission to change initialization-only variables. Internal startup-file
execution still supports those assignments. Construction, completion and mode queries
do not lock the mode. Registry clearing does not reopen startup or unlock it.

## Execute command files

Use `execute "settings/commands.cfg"` to run a console command file. `Execute` remains
a compatible, case-sensitive alias with the same file parsing, nested execution,
ordering, output and failure behavior. Existing files may keep the capitalized spelling.
Help and completion expose both names, identify the alias, and prefer lowercase
`execute` in completion ordering. Other spellings such as `EXECUTE` are not registered;
command lookup remains case-sensitive.

The startup directive `+execute filename` is separate from runtime command lookup and
continues accepting any ASCII letter case. Its startup assignment permissions and
reserved-name handling are unchanged.

## Existing queued display integration

This section and its example describe the deprecated, supported integration that leaves
`ImGui_Console::Options::deferredCallbacks` unset. New integrations should follow
[Deferred console callback ownership](DeferredConsoleCallbacks.md), which adds
explicit frame maintenance and owner retirement. With a deferred scope, detaching
changes presentation only; `ImGui_Console::Retire` requests callback removal at the
next boundary and retains the display until then.

`ImGui_Console::Options::queuedExecution` defaults to `false`. Existing callers can
continue constructing a console and calling `Render`: commands execute immediately
and returned output is displayed automatically, without `AttachConsole` or a queue
pump. Set the option to `true` to submit queued commands and automatically display
queued results. Result observation starts at construction, including for standalone
`Render` users, and is independent of `capture_log`. Attaching a display to a renderer
does not change the execution choice or add a second observer. Detaching or destroying
the display stops observation; reattaching restores it. A display using an API disabled
by the selected mode reports the rejection without executing the command.

An attached floating console starts visible and provides a close button. `Open`,
`Close`, and the toggle key control its visibility, which survives detach/reattach.
Attaching it does not take keyboard focus or enable exclusive input capture.
Standalone `Render()` remains visible whenever called; `Render(&open)` retains the
caller's visibility control. Overlay consoles still start closed and animate.

`Options::toggleKey` is a physical GLFW key token; its text depends on the active
keyboard layout. A consumed printable toggle press or repeat suppresses consecutive
Unicode text callbacks until another key event or the next input frame. Release,
focus loss and detach also clear suppression; nonprinting toggle keys do not arm it.
The `toggleCharacters` field is deprecated and ignored, retained for source
compatibility. Applications no longer need to list layout-specific characters.
GLFW text callbacks do not identify their source key. This event-order policy
cannot distinguish unrelated IME text within the same sequence or attribute
delayed dead-key or IME composition after another key or frame to the toggle.

The following functions show the existing immediate-lifetime integration's startup,
display creation, processing and shutdown. They deliberately omit `deferredCallbacks`
and do not provide the deferred ownership lifecycle recommended for new integrations.
Call `ConfigureConsoleStartup` before systems initialize, then `CreateConsole` after
the existing ImGui renderer is ready. Compose `ProcessConsoleFrame` into the host's
`DeviceManager::m_callbacks.beforeAnimate` callback, before scene animation, preserving
any previous callback. Restore that callback and stop command producers before
`ShutdownConsole`; destroy scoped command registrations before their owners.

```cpp
#include <donut/app/imgui_console.h>
#include <donut/app/imgui_renderer.h>
#include <donut/core/log.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <memory>
#include <string>
#include <utility>

namespace console = donut::engine::console;

bool ConfigureConsoleStartup(const console::Command::Args& startupArguments)
{
    auto& manager = console::ConsoleManager::Get();
    std::string diagnostic;
    if (!manager.InitializeProcessingThread(&diagnostic))
    {
        donut::log::error("%s", diagnostic.c_str());
        return false;
    }
    if (!manager.SetExecutionModeDefault(console::ConsoleExecutionMode::Queued, &diagnostic))
    {
        donut::log::error("%s", diagnostic.c_str());
        return false;
    }
    std::string output;
    const bool accepted = manager.ApplyStartupArguments(startupArguments, &diagnostic, &output);
    if (!diagnostic.empty())
    {
        donut::log::warning("%s", diagnostic.c_str());
    }
    if (!output.empty())
    {
        donut::log::info("%s", output.c_str());
    }
    return accepted;
}

std::shared_ptr<donut::app::ImGui_Console> CreateConsole(donut::app::ImGui_Renderer& renderer,
    std::shared_ptr<console::Interpreter> interpreter)
{
    donut::app::ImGui_Console::Options options;
    options.overlayEnabled = true;
    options.show_info = true;
    options.queuedExecution = console::ConsoleManager::Get().GetExecutionMode()
        != console::ConsoleExecutionMode::Legacy;
    auto display = std::make_shared<donut::app::ImGui_Console>(std::move(interpreter), options);
    renderer.AttachConsole(display);
    return display;
}

console::CommandResultSubscription ObserveHeadlessConsoleOutput()
{
    auto& manager = console::ConsoleManager::Get();
    if (manager.GetExecutionMode() == console::ConsoleExecutionMode::Legacy)
    {
        return {};
    }
    return manager.ObserveQueuedCommandResults([](const console::Command::Result& result)
        {
            if (!result.output.empty())
            {
                const auto severity = result.status ? donut::log::Severity::Info : donut::log::Severity::Warning;
                donut::log::message(severity, "%s", result.output.c_str());
            }
        });
}

void ProcessConsoleFrame()
{
    auto& manager = console::ConsoleManager::Get();
    if (manager.GetExecutionMode() != console::ConsoleExecutionMode::Legacy)
    {
        // The display or scoped headless observer receives results during processing.
        static_cast<void>(manager.ProcessQueuedCommands());
    }
}

void ShutdownConsole(donut::app::ImGui_Renderer& renderer,
    std::shared_ptr<donut::app::ImGui_Console>& display)
{
    console::ConsoleManager::Get().ClearQueuedCommands();
    renderer.DetachConsole();
    display.reset();
}
```

For an existing immediate-lifetime host without a display, retain the token returned by
`ObserveHeadlessConsoleOutput` and call `ProcessConsoleFrame` at the same safe point.
After stopping producers, call the token's `Reset` and `ClearQueuedCommands` before
destroying any callback state. Use the headless logger only when there is no queued
display, to avoid displaying both its logs and the directly observed results.
The renderer handles attached display drawing and input; it does not process commands.
Keep settings synchronization or other frame work active when mode 0 skips the queue.

## Threading, syntax and results

Existing immediate-lifetime registry registration, lookup, removal, reset and revision
bookkeeping are synchronized. Deferred registration and lifecycle maintenance belong
to their initialized owner thread; see the deferred lifecycle guide for that contract.
Legacy variable declarations atomically find or create a record. Lookup and enumeration
return raw pointers: callers must prevent destruction while using them. Individual linked
list reads are synchronized, but traversal is not a snapshot. Registry locking does not
protect variable values, metadata access or callback state, and callbacks run outside it.

Queued integrations use the owner selected by `InitializeProcessingThread` for
ordinary variable mutation, mode configuration, command execution and result callbacks.
Register, move, reset and destroy command-result subscriptions on that thread as well.
Initialize deferred lifecycles on that same thread, and use it for their registration,
completion, maintenance, retirement and retained-owner destruction. Deferred command
and result-observer registration rejects an uninitialized manager or a scope owned by
a different thread. Legacy-only integrations retain their existing main-thread contract.

`ProcessQueuedCommands` executes synchronously on the initialized processing owner,
outside UI drawing. A call from an uninitialized or wrong thread returns one failed
result before touching execution state, locking the mode or consuming queued commands.
It does not invoke commands, variable callbacks or result observers, and does not log.
The owner can process those commands later exactly once. Worker threads may call
`Submit`, the queue count and clearing methods, and the mode query/locking methods.

`Submit` validates syntax and copies the complete batch before enqueuing it. Command
lookup and variable-value validation happen during processing. Its `bool` reports
admission, not execution success; a rejected submission leaves the queue unchanged and
returns a diagnostic through the optional pointer. Processing takes a bounded snapshot
(64 commands by default). Commands submitted by callbacks wait for a later call, and
reentrant processing returns no results. Mode 0 rejects processing with one failed
result; hosts should skip that call in mode 0.

Queued and file syntax supports quoted/escaped arguments and semicolon or newline
command separators. `Interpreter::Parse` parses that syntax without executing or
logging. Immediate interpreter execution handles one command: semicolons are literal
and unquoted newlines separate arguments.

Queued variable queries return the value, type and description. Each processed command
returns its status and output; failures are returned as diagnostics instead of being
logged by the dispatcher. `ProcessQueuedCommands` is `[[nodiscard]]`: inspect its returned
vector, or explicitly discard it when an observer handles the results. There is no
fallback logging when a display or observer is absent.

Command handlers should return `{ false, diagnostic }` for expected failures. Parsing,
validation and file I/O failures use explicit results; exception handlers remain around
external callbacks, virtual variable operations and library calls without a status-based
alternative. A throwing command or variable callback produces a failed result and later
queued commands still run.

`ObserveQueuedCommandResults` and its `CommandResultSubscription` are deprecated;
the observer creation function emits a compiler warning. Use
`ObserveDeferredQueuedCommandResults` with an owner scope.
The existing API adds a callback without changing the returned vector.
Each completed queued command notifies active observers once, including failures and
empty output. All queued displays receive the same results and show nonempty output
as Info on success or Warning on failure, subject to their severity filters.
`Options::show_info` defaults to `false`; enable it to show successful queued output.
Startup execution, immediate execution, rejected submissions and mode-rejected
processing do not notify these observers. Startup and immediate callers continue
handling their returned output.

For `ObserveQueuedCommandResults`, keep the move-only `CommandResultSubscription` token
alive while observing. `Reset` or
destruction disconnects it, including from within its own callback. The callback's
result reference is valid only during that call; copy data that must outlive it.
Observers added while notifying a result begin with the next result, and disconnected
observers are skipped. Observer exceptions are isolated so other observers and queued
commands can continue. Callback submissions wait for a later processing call;
reentrant `ProcessQueuedCommands` returns an empty vector. In contrast,
`ObserveDeferredQueuedCommandResults` belongs to its `DeferredCallbackScope`: retirement
leaves active observers available through the current tick and removes them at the next
maintenance boundary. It does not use `CommandResultSubscription` or its immediate reset.

When migrating a queued display, remove any manual loop that prints the returned
results; the display now receives them automatically. Command callback logging remains
independent and `capture_log` controls only that log observation. Logging a result and
also delivering it directly to a display that captures logs would duplicate it.

Legacy variable queries return the bare value, and built-in `help name` returns the
description. Parser, unknown-name and assignment failures log an error and return empty
output. Command callbacks retain their own status/output, including empty failed results;
mode rejection and caught callback exceptions return diagnostic output. The legacy display
prints nonempty returned output and observes logged errors when `capture_log` is enabled.

## Unsigned scalar variables

Use `ConsoleVariableFlags::UnsignedInteger` for a 32-bit unsigned scalar. Its type
name in help, `listConsoleVariables --type`, and completion is `uint`. Decimal
values from `0` through `4294967295` are accepted, with optional leading `+` and
surrounding whitespace. Negative values (including `-0`), fractions, exponent
notation, trailing characters, and overflow are rejected before changing state.

```cpp
ConsoleVariable sampleCount("sampleCount", "16", ConsoleVariableFlags::UnsignedInteger,
    "Samples per pixel.", 1, 4096);
sampleCount.AssignUnsignedInteger(64);
uint32_t samples = sampleCount.GetUnsignedInteger();
```

`Variable*` callers can use `IsUint`, `GetUint`, and `SetUint`. The new base
accessors have defaults so existing custom subclasses do not require additional
overrides. Optional bounds must be finite, integral, and within the unsigned range;
valid assignments and defaults are clamped before semantic change detection.
Equivalent assignments preserve the stored representation, origin and modified
state and do not call change handlers; startup assignment tracking still occurs.

A uint's float view may round, while its unsigned view remains exact. Its integer
view is valid only through `INT_MAX`; otherwise `HasIntegerValue` is false and
`GetInteger` returns zero. `HasUnsignedIntegerValue` also reports checked unsigned
views of existing scalar types: Boolean values map to zero or one, nonnegative
Integers convert directly, Float values are truncated before range checking, and
Strings must parse as complete unsigned decimal values. An unavailable unsigned
view returns zero. Existing signed, float and Boolean views are unchanged.

## Vector variables

Use `ConsoleVariableFlags::Float2`, `Float3`, `Float4`, `Int2`, `Int3`, `Int4`,
`Uint2`, `Uint3`, or `Uint4` for vectors of two, three, or four components.
Components use the corresponding scalar's strict finite float, signed integer,
or unsigned integer syntax and range. Supply comma-separated components or
whitespace-separated components. Empty comma components, mixed separators within
a component, excess components, overflow, and trailing junk are rejected without
changing any value, metadata, or callbacks.

Missing trailing components are zero-filled on every assignment. For example,
`10 10` or `10,10` assigned to a float4 produces `10,10,0,0`, replacing any previous
z and w values. An explicitly empty or whitespace-only value zeroes every component;
a console command containing only the variable name still queries its current value.
Optional scalar bounds apply to each component after zero-filling, so a positive
minimum raises omitted components to that minimum. Integer bounds must be integral
and representable in the declared component type.

```cpp
ConsoleVariable lightColor("lightColor", "1,1,1", ConsoleVariableFlags::Float3,
    "Linear light color.", 0, 16);
lightColor.AssignFloat3(dm::float3(0.5f, 1.0f, 2.0f));
dm::float3 color = lightColor.GetFloat3();
```

`AssignFloat2`/`AssignInt2`/`AssignUint2` and their three- and four-component variants
return success or failure. The matching `Is`, `Get`, and `Set` methods also work
through `Variable*`. Typed vector access requires the exact family and dimension;
there is no implicit scalar broadcast, truncation, or signed/unsigned conversion.
A mismatched getter returns an explicitly zero-initialized vector, and a mismatched
typed assignment fails without changing state. Scalar conversion availability is
false for vector declarations. Use `Assign` or `SetValueFromString` for text input.
The additional base accessors have defaults, preserving existing custom subclasses.

Stored vector text always contains every component, separated by commas. Floats use
round-trip precision. Assignments compare every constrained component before changing
origin, modified state, metadata, or invoking callbacks. Equivalent spelling and
assignments that clamp to the existing vector are semantic no-ops; startup assignment
tracking still occurs. Reset restores the complete constrained default vector.

`listConsoleVariables --type` and completion support `int2`/`int3`/`int4`,
`uint2`/`uint3`/`uint4`, and `float2`/`float3`/`float4`. Signed-vector display labels
retain `integer2`/`integer3` and use `integer4`; these names are also accepted as
filter aliases. Runtime commands accept separated components directly, such as
`lightColor 1 0.5 0.25`. Startup arguments consume one value argument, so use compact
`+lightColor 1,0.5,0.25` or quote a spaced value as `+lightColor "1 0.5 0.25"`.
Explicit zero-fill is available as `lightColor ""` or `+lightColor ""`.

## Existing source compatibility

The legacy `cvar*` handles, registration functions, `VariableState` constructor overload,
`UNSET`/`CODE`/`INI`/`CONSOLE` aliases, and protected extension member names remain available.
Rebuild applications against the updated headers and libraries; binary ABI compatibility
is not guaranteed.

The `cvar*` declaration aliases and `AutoVariable` declaration constructor carry
`[[deprecated]]` attributes naming the matching `ConsoleVariableFlags` replacement.
Prefer `ConsoleVariable` for scalar and vector declarations and the explicit
[deferred queued integration](DeferredConsoleCallbacks.md) for new console clients.
Legacy vector handles remain supported with their existing behavior. For example,
replace a `cvarFloat3` declaration with `ConsoleVariableFlags::Float3`, and a
`cvarInt2` declaration with `ConsoleVariableFlags::Int2`. `Variable` and
`VariableState` remain shared interfaces.
Declaring an existing legacy-created variable reapplies the supplied typed value with
`DonutCode` permissions and fills an empty description. Its original default and flags
remain intact; unchanged values do not change origin or notify callbacks.
Declaring an alias of a modern variable, custom subclass, or `consoleExecutionMode`
does not change any value or metadata, including an empty description. Later explicit
setters through that alias still obey the underlying variable's permissions and bounds.
These declaration rules apply in all three execution modes.

Legacy declarations serialize lookup and value replacement under the registry lock.
Their logging and callbacks run after unlocking, synchronously on the declaring thread.
Concurrent declarations do not guarantee callback order or that a callback observes the
value assigned by its own declaration.
Applications must still serialize ordinary value access, metadata changes and callback
state against competing assignments. `FindOrAdoptVariable` only returns a same-type
existing record unchanged; it does not perform legacy value reapplication.

The free legacy lookup and enumeration helpers are deprecated; use the corresponding
`ConsoleManager` lookup methods and `GetObjects` or `GetVariables`. The legacy matching
helpers use regular expressions; manager enumeration uses prefixes, so preserve any
additional filtering explicitly. The deprecated `ParseIniFile` continues assigning
existing variables with INI origin. For new startup configuration, use
`ApplyStartupArguments` with `+execute` command files. Those files use console commands
such as `name value`, rather than INI assignments such as `name = value`.
The legacy `cheat` flag and `SetCheat` retain their permission behavior independently of
`initializationOnly`: a cheat variable last assigned from code rejects later INI, console
and startup-origin writes. Code can still assign it unless another restriction applies;
read-only forbids all assignments. `InitializationOnly` permits assignments only during
the startup pass with `DonutCommandLine` origin. These variable permissions are separate
from execution-mode routing, which does not disable ordinary typed code setters.
