# Deferred console callback ownership

New console integrations can use `donut::core::CallbackLifecycle` and a
`DeferredCallbackScope` for each callback owner. These APIs are the recommended path
for new integrations. The older immediate-lifetime console callback creation APIs carry
`[[deprecated]]` attributes with replacement guidance. Their runtime behavior remains
supported and unchanged for existing applications and samples. The legacy execution
path remains available in modes 0 and 2; new applications should use deferred
registrations with
queued execution in modes 1 or 2.

Use `RegisterDeferredCommand` instead of `RegisterCommand`, `RegisterScopedCommand`,
`ScopedCommandRegistration`, or the static `DONUT_CONSOLE_COMMAND` registration macro
when creating a new integration. Initialize the processing owner and lifecycle before registration;
existing static initialization behavior stays unchanged.
Use `ObserveDeferredQueuedCommandResults` instead of the immediate-lifetime
`ObserveQueuedCommandResults` / `CommandResultSubscription` pair, and `log::ObserveDeferred`
instead of `log::Observe` / `log::Subscription` for new console log capture.

The existing callback-copy and synchronous-removal implementations have not been
changed. The deferred fixes apply only to the new APIs; deprecation does not resolve
the older implementations' limitations.

## Timing and ownership

Call `ConsoleManager::InitializeProcessingThread` on the application's designated
processing owner during startup, then initialize each console callback lifecycle on
that same thread. The samples use the main thread. Check both initialization results
before registering callbacks. All registration, completion, queued command execution,
result delivery, maintenance and retirement for those lifecycles belong to that thread.
The manager retains the owner for the process, without retaining a lifecycle pointer;
recreating a lifecycle on the same thread is supported. Another thread cannot take
over ownership, including after registry reset or shutdown of a display.

Deferred command and result-observer registration requires both the manager and its
scope lifecycle to have that same initialized owner. `ProcessQueuedCommands` rejects
uninitialized or wrong-thread calls without consuming commands, locking the mode,
changing execution state, notifying observers or writing logs. Worker threads can
submit console commands and write log messages, but do not process commands or execute
deferred observers. Legacy-only integrations do not need processing-thread initialization.

- Registration while idle is immediately visible. Registration requested during
  a deferred callback becomes visible after the outermost dispatch completes, so
  it can be used later in the same frame without changing an active iteration.
- A removal request in frame N leaves active callbacks available through frame N.
  Call `BeginFrame` with the next logical tick before input handling or callback
  execution to apply removals. Repeating the same tick does not advance retirement.
- Every registered callable keeps the same identity and mutable state. Invocation
  does not copy or move the callable. Lifetime handles may retain the registration.
- `scope.RetireOwner(owner)` retains a shared owner until all registrations in that
  scope have been removed. Call it before releasing application ownership. Use
  `scope.Retire()` when the owner will remain alive through maintenance.
- A scope belongs to one owner. Once retirement is requested, it cannot accept new
  registrations or be reused. A replacement command may reuse its name after the
  next boundary has removed the previous registration.

Retirement cannot postpone a destructor that has already started. Objects captured
by raw pointer or reference must remain alive until maintenance finishes. Request
retirement while they are still owned; do not delete them and then reset a token.
The same obligation applies to any external resources the callback borrows.

## Register callbacks

Use `ConsoleManager::RegisterDeferredCommand(scope, description)` for command
execution and argument suggestions. Both functions stored in the description keep
their state across calls. Use `ObserveDeferredQueuedCommandResults(scope, callback)`
to receive queued command results. The scope owns these registrations; there is no
separate registration token to reset during callback execution. Check each returned
`bool` and any supplied diagnostic when registration can fail.

Use `log::ObserveDeferred(scope, callback)` for console log capture. Producers copy
message data into a bounded queue, and `log::ProcessDeferredMessages(lifecycle)`
invokes observers on the owner thread. Its default budget is 1024 deliveries per
call; each observer retains up to 4096 messages and drops its oldest pending message
on overflow. Retirement removes the observer and its queued messages before any
further delivery. Existing primary logging, fatal handling and `log::Observe`
remain synchronous and retain their existing contracts. `SetCallback`, `GetCallback`,
and `ResetCallback` remain supported primary-sink APIs, including fatal handling.
For new console capture, supplement that sink with `ObserveDeferred` instead of
replacing it; the deferred observer is not a replacement for primary or fatal logging.

## Frame integration and shutdown

At the beginning of every application tick:

1. Call `lifecycle.BeginFrame(tick)` with a monotonically increasing logical tick.
2. Call `log::ProcessDeferredMessages(lifecycle)` to deliver pending console logs.
3. Handle input, then call `ConsoleManager::ProcessQueuedCommands` at the application's
   chosen point before animation.

Multiple command-processing calls within one tick do not apply pending removals.
Run the maintenance phase even when the window is minimized or rendering is paused.
The three RTX Path Tracing samples compose maintenance into `beforeFrame`, before
GLFW input processing, and keep command processing in `beforeAnimate`. They use a
separate logical tick counter and restore the previous hooks during shutdown.

A headless host uses the same explicit maintenance and processing sequence. During
shutdown, stop command producers, clear pending commands, retire all scopes/owners,
and call `lifecycle.Flush()` while idle before destroying callback resources. There
is no need to render another frame. Keep the lifecycle alive until its scopes have
been retired and cleanup has completed. Do not call maintenance recursively from
a callback. Check the maintenance return value; it rejects the wrong thread and
active-dispatch contexts.

## ImGui display

Set both `ImGui_Console::Options::queuedExecution` and `Options::deferredCallbacks`.
Pass a dedicated shared `DeferredCallbackScope` using the application's lifecycle.
The display registers result/log observers once, and registers `clear` on its first
renderer attachment. Repeated attachment does not duplicate those registrations.
The clear command retains only shared log state and preserves the order of clear
requests and delivered output. It clears messages already delivered to the display;
logs still waiting in the producer queue can appear after the clear when delivered.
This is delivery order, not a guarantee of ordering across producer threads.

For this explicit integration, renderer attachment and detachment affect presentation
only; callbacks remain registered until retirement. Before releasing a display:

```cpp
if (!donut::app::ImGui_Console::Retire(display))
{
    // Handle an invalid scope or lifecycle call before releasing the owner.
    return;
}
renderer.DetachConsole();
display.reset();
```

The next `BeginFrame` removes its callbacks before releasing the retained display.
Use `Flush` instead at shutdown. A retired display cannot resume observation; create
a new display with a new scope after cleanup. Omitting `deferredCallbacks` preserves
the existing display behavior, including immediate observation removal on detach.
