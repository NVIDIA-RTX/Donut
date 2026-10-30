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

#include <donut/core/math/math.h>

#include <functional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>
#include <string.h>

namespace donut::core
{
class CallbackLifecycle;
}

namespace donut::engine
{

namespace console {

class Command;
class Variable;
class ConsoleManager;
enum class ConsoleVariableFlags : uint32_t;
template <typename T> class AutoVariable;

//
// Base Console Object
//

class Object
{
public:

    virtual ~Object() {}

    const std::string& GetName() const;

    const std::string& GetDescription() const { return m_Description; }
    void SetDescription(const std::string& description);

    virtual Variable* AsVariable() { return nullptr; }
    virtual const Variable* AsVariable() const;
    virtual Command* AsCommand() { return nullptr; }

protected:
    friend class ConsoleManager;

    Object(const char* description) : m_Description(description ? description : "")
    {
    }

    // Deprecated legacy extension name, retained for source compatibility.
    std::string m_Description;
    std::string m_name;
};

//
// Console Commands
//

class Command : public Object
{
public:

    virtual Command* AsCommand() override { return this; }

    // execution callback

    struct Result
    {
        bool status = false;
        std::string output;
    };

    typedef std::vector<std::string> Args;
    typedef std::function<Result(const Args& args)> OnExecuteFunction;

    // Deprecated immediate API, available in consoleExecutionMode 0 and 2.
    // Runs with DonutConsole origin; prefer ConsoleManager's queued API.
    [[deprecated("Use ConsoleManager::Submit and ProcessQueuedCommands")]]
    Result Execute(const Args& args);

    // optional callback to suggest argument values

    typedef std::function<std::vector<std::string>(const std::string_view cmdline, size_t cursor_pos)> OnSuggestFunction;

    // Suggestion lifetime follows the registration. RegisterDeferredCommand preserves
    // the stored suggestion callable's state across calls in the new integration.
    std::vector<std::string> Suggest(const std::string_view cmdline, size_t cursor_pos);

private:

    friend class ConsoleManager;

    Command(const char* description, OnExecuteFunction on_exec, OnSuggestFunction on_suggest);

    OnExecuteFunction m_onExecute;
    OnSuggestFunction m_onSuggest;
    core::CallbackLifecycle* m_callbackLifecycle = nullptr;
};

//
// Console variables and deprecated compatibility APIs
//
// Use ConsoleVariable with the matching ConsoleVariableFlags for new scalar and vector declarations,
// and ConsoleManager::RegisterDeferredCommand with an owner scope for new commands.
// AutoVariable and the cvar* declaration handles remain supported for existing clients.
// Legacy scalar and vector handles have matching ConsoleVariable type flags.
// Variable and VariableState remain shared interfaces for typed access and permissions.
//
// Existing AutoVariable handles refer to one registered record and can be copied.
// Repeated legacy declarations reapply their value; aliases of modern variables do not.
// Explicit handle setters continue to follow the registered variable's permissions.
//
struct VariableType
{
    enum Type : uint8_t {
        TYPE_UNKNOWN = 0,
        TYPE_BOOL,
        TYPE_INT,
        TYPE_INT2,
        TYPE_INT3,
        TYPE_FLOAT,
        TYPE_FLOAT2,
        TYPE_FLOAT3,
        TYPE_FLOAT4,
        TYPE_STRING,
        TYPE_UINT,
        TYPE_INT4,
        TYPE_UINT2,
        TYPE_UINT3,
        TYPE_UINT4
    };
    template <typename T> static Type IsA() { return TYPE_UNKNOWN; }
};

class VariableState
{
public:
    // Tracks where the origin of the most recent change to the
    // value of a console variable.
    enum SetBy : uint8_t
    {
        DonutUnset = 0,
        DonutCode,
        DonutIni,
        DonutConsole,
        DonutCommandLine,
        // Deprecated legacy spellings; use the Donut-prefixed values in new code.
        UNSET [[deprecated("Use DonutUnset")]] = DonutUnset,
        CODE [[deprecated("Use DonutCode")]] = DonutCode,
        INI [[deprecated("Use DonutIni")]] = DonutIni,
        CONSOLE [[deprecated("Use DonutConsole")]] = DonutConsole
    };

    // XXXX mk: C++ 20 has in-line initialization for bit-fields...
    VariableState() { memset(this, 0, sizeof(VariableState)); }
    VariableState(VariableType::Type type, SetBy setby) : read_only(false), cheat(false), initializationOnly(false), type(type), setby(setby)
    {
    }
    VariableState(bool readOnly, VariableType::Type type, SetBy setby) : read_only(readOnly), cheat(false), initializationOnly(false), type(type), setby(setby)
    {
    }

    VariableState(bool readOnly, bool cheat, VariableType::Type type, SetBy setby);

    bool operator == (const VariableState& other) const
    {
        return read_only == other.read_only && cheat == other.cheat && initializationOnly == other.initializationOnly
            && type == other.type && setby == other.setby;
    }
    bool operator != (const VariableState& other) const { return !(*this==other); }

    bool IsInitalized() const;

    // Returns true if the setter is allowed to modify the value.
    // Initialization-only variables accept DonutCommandLine only while the
    // manager is applying startup arguments.
    bool CanSetValue(SetBy origin = DonutConsole) const;

    uint32_t read_only : 1;
    uint32_t cheat : 1;
    uint32_t initializationOnly : 1;
    uint32_t type      : 5;
    uint32_t setby     : 3;
};

class Variable : public Object
{
public:

    // state

    ~Variable() override;
    Variable* AsVariable() override
    {
        return this;
    }
    const Variable* AsVariable() const override;
    Variable* GetNextVariable() const;
    bool IsRegistered() const;
    bool WasSetFromCommandLine() const
    {
        return m_commandLineAssigned;
    }
    ConsoleVariableFlags GetFlags() const;
    VariableType::Type GetDeclaredType() const
    {
        return static_cast<VariableType::Type>(m_State.type);
    }
    const std::string& GetDefaultValueAsString() const
    {
        return m_defaultValue;
    }
    virtual bool ResetToDefault(VariableState::SetBy origin = VariableState::DonutCode);

    typedef VariableState::SetBy SetBy;

    VariableState GetState() const { return m_State; }

    void SetReadOnly(bool readOnly);
    void SetCheat();

public:

    // Value accessors for each type. Ex.
    //     bool IsInt() const;
    //     int GetInt() const;
    //     void SetInt(int value, SetBy setby=SetBy::DonutCode);

#define DEFINE_TYPED_ACCESSORS(name, type) \
    virtual bool Is##name() const = 0;   \
    virtual type Get##name() const = 0;  \
    virtual void Set##name(type value, SetBy setby=SetBy::DonutCode) = 0;

#define DEFINE_TYPED_REF_ACCESSORS(name, type)   \
    virtual bool Is##name() const = 0;         \
    virtual const type& Get##name() const = 0; \
    virtual void Set##name(const type& value, SetBy setby=SetBy::DonutCode) = 0;

    DEFINE_TYPED_ACCESSORS(Bool, bool);

    DEFINE_TYPED_ACCESSORS(Int, int);
    DEFINE_TYPED_ACCESSORS(Int2, dm::int2);
    DEFINE_TYPED_ACCESSORS(Int3, dm::int3);

    // Defaults keep existing subclasses source-compatible; supported types override these accessors.
    virtual bool IsUint() const;
    virtual uint32_t GetUint() const;
    virtual void SetUint(uint32_t value, SetBy origin = SetBy::DonutCode);
    virtual bool IsInt4() const;
    virtual dm::int4 GetInt4() const;
    virtual void SetInt4(dm::int4 value, SetBy origin = SetBy::DonutCode);
    virtual bool IsUint2() const;
    virtual dm::uint2 GetUint2() const;
    virtual void SetUint2(dm::uint2 value, SetBy origin = SetBy::DonutCode);
    virtual bool IsUint3() const;
    virtual dm::uint3 GetUint3() const;
    virtual void SetUint3(dm::uint3 value, SetBy origin = SetBy::DonutCode);
    virtual bool IsUint4() const;
    virtual dm::uint4 GetUint4() const;
    virtual void SetUint4(dm::uint4 value, SetBy origin = SetBy::DonutCode);

    DEFINE_TYPED_ACCESSORS(Float, float);
    DEFINE_TYPED_ACCESSORS(Float2, dm::float2);
    DEFINE_TYPED_ACCESSORS(Float3, dm::float3);
    DEFINE_TYPED_ACCESSORS(Float4, dm::float4);

    DEFINE_TYPED_REF_ACCESSORS(String, std::string);

    // attenmpt to parse value from string
    virtual bool SetValueFromString(std::string_view s, SetBy setby = SetBy::DonutCode) = 0;
    virtual bool SetValueFromString(const std::string& s, SetBy setby = SetBy::DonutCode) = 0;

    virtual std::string GetValueAsString() const = 0;

public:

    // callback

    typedef std::function<void(Variable & cvar)> Callback;

    void SetOnChangeCallback(Callback onChange);

    void ExecuteOnChangeCallback();

private:
    // Base copies retain the source address, distinguishing them from legacy implementation storage.
    Variable* m_legacyRecord = nullptr;
    Variable* m_nextVariable = nullptr;
    bool m_registered = false;
    bool m_commandLineAssigned = false;

protected:

    friend class ConsoleManager;

    Variable(const char* description, VariableState state) : Object(description), m_State(state) {}

    void RecordCommandLineAssignment(SetBy origin);

    // Deprecated legacy extension names, retained for source compatibility.
    Callback m_OnChange;
    VariableState m_State;
    std::string m_defaultValue;
};

template <typename TVar> class VariableImpl;

template <typename T> class AutoVariable
{
public:

    // Deprecated declaration API; prefer ConsoleVariable with the matching ConsoleVariableFlags.
    // Repeated legacy declarations reapply the value; aliases of modern variables do not modify them.
    // Invalid names and conflicting declarations print a diagnostic to stderr and abort.
    [[deprecated("Use ConsoleVariable with the matching ConsoleVariableFlags type")]]
    AutoVariable(const char* name, const char* description, const T& defaultValue, bool readOnly=false, bool cheat=false);

    const std::string& GetName() const;

    void SetDescription(const std::string& description);

    const std::string& GetDescription() const;

    VariableState GetState() const;

    T GetValue() const;

    void SetValue(const T& value);

    void SetOnChangeCallback(Variable::Callback onChange);

    void ExecuteOnChangeCallback();

    Variable* operator & ();

    operator T() const;

    AutoVariable<T>& operator =(const T& value);

private:
    friend class VariableImpl<T>;

    Variable& m_variable;
};

//
// Object functions
//

struct CommandDesc
{
    const char* name = nullptr;
    const char* description = nullptr;
    Command::OnExecuteFunction on_execute;
    Command::OnSuggestFunction on_suggest;
};

// Deprecated registration API. Prefer ConsoleManager::RegisterDeferredCommand for new integrations.
// Retains the command and its captures after removal for the lifetime of the process.
[[deprecated("Use ConsoleManager::RegisterDeferredCommand with a DeferredCallbackScope")]]
bool RegisterCommand(const CommandDesc& desc);

// Deprecated alias. Prefer ConsoleManager::UnregisterCommand.
[[deprecated("Use ConsoleManager::UnregisterCommand")]]
bool UnregisterCommand(std::string_view name);

// Deprecated alias. Prefer ConsoleManager::FindObject; lookup does not extend object lifetime.
[[deprecated("Use ConsoleManager::FindObject")]]
Object* FindObject(std::string_view name);

// Deprecated regex enumeration. Prefer ConsoleManager::GetObjects(prefix) and explicit filtering.
[[deprecated("Use ConsoleManager::GetObjects and explicit filtering")]]
std::vector<std::string_view> MatchObjectNames(const char* regex = ".*");

// Deprecated regex enumeration. Prefer ConsoleManager::GetObjects(prefix) and explicit filtering.
[[deprecated("Use ConsoleManager::GetObjects and explicit filtering")]]
std::vector<Object*> MatchObjects(const char* regex = ".*");

// Deprecated alias. Prefer ConsoleManager::FindCommand; lookup does not extend object lifetime.
[[deprecated("Use ConsoleManager::FindCommand")]]
Command* FindCommand(std::string_view name);

// Deprecated alias. Prefer ConsoleManager::FindVariable; lookup does not extend object lifetime.
[[deprecated("Use ConsoleManager::FindVariable")]]
Variable* FindVariable(std::string_view name);

// Deprecated INI loader; retained behavior assigns existing variables with DonutIni origin.
// For new startup configuration, use ApplyStartupArguments with +execute command files.
// Command files use console command syntax, not INI assignment syntax.
[[deprecated("Use ConsoleManager::ApplyStartupArguments with +execute console command files, not INI syntax")]]
void ParseIniFile(const char* inidata, const char* filename);

// Deprecated reset alias. Prefer ConsoleManager::ResetRegistry; retained legacy pointers remain valid.
[[deprecated("Use ConsoleManager::ResetRegistry")]]
void ResetAll();

} // end namespace console

// Deprecated alias; use console::Variable for type-erased access.
typedef console::Variable cvar [[deprecated("Use console::Variable")]];

// Deprecated declaration handles; prefer console::ConsoleVariable for scalar and vector declarations.
// Legacy handles remain supported; use ConsoleVariable with the matching type flag in new code.
typedef console::AutoVariable<bool> cvarBool [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Boolean")]];
typedef console::AutoVariable<int> cvarInt [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Integer")]];
typedef console::AutoVariable<float> cvarFloat [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Float")]];
typedef console::AutoVariable<dm::int2> cvarInt2 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Int2")]];
typedef console::AutoVariable<dm::int3> cvarInt3 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Int3")]];
typedef console::AutoVariable<dm::uint2> cvarUint2 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Uint2")]];
typedef console::AutoVariable<dm::uint3> cvarUint3 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Uint3")]];
typedef console::AutoVariable<dm::float2> cvarFloat2 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Float2")]];
typedef console::AutoVariable<dm::float3> cvarFloat3 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Float3")]];
typedef console::AutoVariable<dm::float4> cvarFloat4 [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::Float4")]];
typedef console::AutoVariable<std::string> cvarString [[deprecated("Use console::ConsoleVariable with console::ConsoleVariableFlags::String")]];

} // end namespace donut::engine
