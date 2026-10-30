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

#include <donut/engine/ConsoleObjects.h>
#include <donut/core/CallbackLifecycle.h>
#include <donut/engine/ConsoleManager.h>
#include <donut/core/log.h>
#include <donut/core/string_utils.h>

#include "ConsoleDeclaration.h"

#include <cassert>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>

using namespace donut::math;

namespace donut::engine::console
{

static const std::string g_emptyString;

// helper : compile regex safely & catch user errors
inline std::optional<std::regex> regex_from_char(const char* s)
{
    std::regex rx;
    if (s)
    {
        try
        {
            rx = s;
        }
        catch (const std::regex_error& err)
        {
            donut::log::error("%s", err.what());
            return std::nullopt;
        }
    }
    return rx;
}

// Variable types conversions
template <> inline VariableType::Type VariableType::IsA<bool>() { return TYPE_BOOL; }
template <> inline VariableType::Type VariableType::IsA<int>() { return TYPE_INT; }
template <> inline VariableType::Type VariableType::IsA<float>() { return TYPE_FLOAT; }
template <> inline VariableType::Type VariableType::IsA<dm::int2>() { return TYPE_INT2; }
template <> inline VariableType::Type VariableType::IsA<dm::int3>() { return TYPE_INT3; }
template <> inline VariableType::Type VariableType::IsA<dm::float2>() { return TYPE_FLOAT2; }
template <> inline VariableType::Type VariableType::IsA<dm::float3>() { return TYPE_FLOAT3; }
template <> inline VariableType::Type VariableType::IsA<dm::float4>() { return TYPE_FLOAT4; }
template <> inline VariableType::Type VariableType::IsA<std::string>() { return TYPE_STRING; }

static const char* AsString(VariableType::Type type)
{
    switch (type)
    {
    case VariableType::TYPE_BOOL: return "bool";
    case VariableType::TYPE_INT: return "int";
    case VariableType::TYPE_INT2: return "int2";
    case VariableType::TYPE_INT3: return "int3";
    case VariableType::TYPE_FLOAT: return "float";
    case VariableType::TYPE_FLOAT2: return "float2";
    case VariableType::TYPE_FLOAT3: return "float3";
    case VariableType::TYPE_FLOAT4: return "float4";
    case VariableType::TYPE_STRING: return "string";
    default:
        return "unknown";
    }
}

static const char* AsString(VariableState::SetBy setby)
{
    switch (setby)
    {
    case VariableState::DonutCode:
        return "CODE";
    case VariableState::DonutConsole:
        return "CONSOLE";
    case VariableState::DonutIni:
        return "INI";
    case VariableState::DonutCommandLine:
        return "COMMAND_LINE";
    default:
        return "UNSET";
    }
}

VariableState::VariableState(bool readOnly, bool cheat, VariableType::Type type, SetBy setby)
    : read_only(readOnly), cheat(cheat), initializationOnly(false), type(type), setby(setby)
{
}

bool VariableState::IsInitalized() const
{
    return type != VariableType::TYPE_UNKNOWN && setby != DonutUnset;
}

bool VariableState::CanSetValue(SetBy origin) const
{
    if (!IsInitalized() || read_only)
    {
        return false;
    }
    if (origin == DonutCommandLine && !ConsoleManager::Get().IsApplyingStartupArguments())
    {
        return false;
    }
    if (initializationOnly && origin != DonutCommandLine)
    {
        return false;
    }
    if (cheat && setby <= DonutCode && origin > DonutCode)
    {
        return false;
    }
    return true;
}

//
// Implementation
//


//
// Console Object
//

const std::string& Object::GetName() const
{
    return m_name;
}

const Variable* Object::AsVariable() const
{
    return nullptr;
}

void Object::SetDescription(const std::string& description)
{
    if (m_Description != description)
    {
        m_Description = description;
        ConsoleManager::Get().NotifyMetadataChanged();
    }
}

//
// Console Command
//

Command::Command(const char* description, OnExecuteFunction onexec, OnSuggestFunction onsuggest)
    : Object(description), m_onExecute(onexec), m_onSuggest(onsuggest)
{
}

Command::Result Command::Execute(const Args& args)
{
    return ConsoleManager::Get().ExecuteCommand(*this, args);
}

std::vector<std::string> Command::Suggest(std::string_view cmdline, size_t cursor_pos)
{
    if (m_callbackLifecycle)
    {
        core::CallbackLifecycle::DispatchScope dispatch(*m_callbackLifecycle);
        if (!dispatch || !m_onSuggest)
        {
            return {};
        }
        return m_onSuggest(cmdline, cursor_pos);
    }
    const auto callback = m_onSuggest;
    if (callback)
    {
        return callback(cmdline, cursor_pos);
    }
    else
    {
        return {};
    }
}

//
// Console Variable
//

const Variable* Variable::AsVariable() const
{
    return this;
}

void Variable::SetOnChangeCallback(Callback onChange)
{
    m_OnChange = onChange;
}

void Variable::ExecuteOnChangeCallback()
{
    const auto callback = m_OnChange;
    if (callback)
    {
        callback(*this);
    }
    else
    {
        donut::log::error("no callback set for CVar '%s'", this->GetName().c_str());
    }
}

//
// Console Variable Implementation
//

template <typename T> class AutoVariable;

template <typename T> class VariableImpl : public Variable
{
public:

    VariableImpl(const T& data, const char* description, VariableState state)
        : Variable(description, state), m_data(data), m_defaultData(data)
    {
    }

    inline T GetData() const
    {
        return m_data;
    }

    inline const T& GetDataRef() const
    {
        return m_data;
    }

    bool ResetToDefault(SetBy origin = SetBy::DonutCode) override
    {
        return SetData(m_defaultData, origin);
    }

    inline bool SetData(const T& value, SetBy setby)
    {
        const VariableState state = this->GetState();
        const auto result = PrepareAssignment(value, setby, state);
        if (result == AssignmentResult::Changed)
        {
            ConsoleManager::Get().NotifyMetadataChanged();
        }
        FinishAssignment(result, setby, state);
        return result != AssignmentResult::Rejected;
    }

    virtual bool SetValueFromString(std::string_view s, SetBy setby) override
    {
        if constexpr (std::is_same_v<T, std::string>)
        {
            if (s.empty())
            {
                return this->SetData(std::string(), setby);
            }
        }
        if (!s.empty())
        {
            if (auto value = ds::parse<T>(s))
            {
                return this->SetData(*value, setby);
            }
        }

        if (setby != SetBy::DonutConsole && setby != SetBy::DonutCommandLine)
        {
            donut::log::error("cvar '%s' failed parsing value string '%s' (expected a %s) - value not set",
                this->GetName().c_str(), std::string(s).c_str(), AsString((VariableType::Type)m_State.type));
        }
        return false;
    }

    virtual bool SetValueFromString(const std::string& s, SetBy setby) override
    {
        return SetValueFromString(std::string_view(s), setby);
    }

    virtual std::string GetValueAsString() const override
    {
        char buff[16] = { 0 };
        if (auto [p, ec] = std::to_chars(buff, buff+16, m_data); ec == std::errc())
        {
            return std::string(buff);
        }
        return std::string();
    }

    // default accessors

    #define DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(name, type) \
        virtual bool Is##name() const override \
        { \
            return false; \
        } \
        virtual type Get##name() const override \
        { \
            donut::log::error("cvar '%s' is not a "#type" (cannot get)", this->GetName().c_str()); \
            return type(); \
        } \
        virtual void Set##name(type value, SetBy origin) override \
        { \
            if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine) \
            { \
                donut::log::error("cvar '%s' is not a "#type" (cannot set)", this->GetName().c_str()); \
            } \
        }

    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Bool, bool);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Int, int);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Int2, int2);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Int3, int3);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Float, float);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Float2, float2);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Float3, float3);
    DEFINE_TYPED_ACCESSORS_IMPLEMENTATION(Float4, float4);


    #define DEFINE_TYPED_REF_ACCESSORS_IMPLEMENTATION(name, type) \
        virtual bool Is##name() const override \
        { \
            return false; \
        } \
        virtual const type& Get##name() const override \
        { \
            donut::log::error("cvar '%s' is not a "#type" (cannot get)", this->GetName().c_str()); \
            return g_emptyString; \
        } \
        virtual void Set##name(const type& value, SetBy origin) override \
        { \
            if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine) \
            { \
                donut::log::error("cvar '%s' is not a "#type" (cannot set)", this->GetName().c_str()); \
            } \
        }

    DEFINE_TYPED_REF_ACCESSORS_IMPLEMENTATION(String, std::string);

private:
    friend class AutoVariable<T>;
    friend class ConsoleManager;

    enum class AssignmentResult
    {
        Rejected,
        Unchanged,
        Changed
    };

    AssignmentResult PrepareAssignment(const T& value, SetBy origin, VariableState state)
    {
        if (!state.CanSetValue(origin))
        {
            return AssignmentResult::Rejected;
        }
        bool changed;
        if constexpr (std::is_arithmetic_v<T> || std::is_same_v<T, std::string>)
        {
            changed = m_data != value;
        }
        else
        {
            changed = any(m_data != value);
        }
        if (!changed)
        {
            RecordCommandLineAssignment(origin);
            return AssignmentResult::Unchanged;
        }
        m_data = value;
        this->m_State.setby = origin;
        RecordCommandLineAssignment(origin);
        return AssignmentResult::Changed;
    }

    void FinishAssignment(AssignmentResult result, SetBy origin, VariableState state)
    {
        if (result == AssignmentResult::Changed)
        {
            const auto callback = m_OnChange;
            if (callback)
            {
                callback(*this);
            }
        }
        else if (result == AssignmentResult::Rejected
            && origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
        {
            if (state.initializationOnly)
            {
                donut::log::error("Console variable '%s' is initialization-only; use its startup command-line argument.", this->GetName().c_str());
            }
            else if (state.read_only)
            {
                donut::log::error("cvar '%s' is read-only - value not set", this->GetName().c_str());
            }
            else
            {
                donut::log::error("cvar '%s' not enough privilege with '%s' to override '%s' - value not set",
                    this->GetName().c_str(), AsString(origin), AsString((SetBy)state.setby));
            }
        }
    }

    T m_data;
    T m_defaultData;
};

// specialisations

template<> bool VariableImpl<bool>::IsBool() const
{
    return true;
}
template<> bool VariableImpl<int>::IsInt() const
{
    return true;
}
template<> bool VariableImpl<int2>::IsInt2() const
{
    return true;
}
template<> bool VariableImpl<int3>::IsInt3() const
{
    return true;
}
template<> bool VariableImpl<float>::IsFloat() const
{
    return true;
}
template<> bool VariableImpl<float2>::IsFloat2() const
{
    return true;
}
template<> bool VariableImpl<float3>::IsFloat3() const
{
    return true;
}
template<> bool VariableImpl<float4>::IsFloat4() const { return true; }
template<> bool VariableImpl<std::string>::IsString() const { return true; }

template<> bool VariableImpl<bool>::GetBool() const { return GetData(); }
template<> int VariableImpl<bool>::GetInt() const { return GetData()==true ? 1 : 0; }
template<> float VariableImpl<bool>::GetFloat() const { return GetData()==true ? 1.f : 0.f; }
template<> const std::string& VariableImpl<bool>::GetString() const
{
    static const std::string _true = "true", _false = "false";
    return GetData()==true ? _true : _false;
}

template<> bool VariableImpl<int>::GetBool() const { return GetData() != 0; }
template<> int VariableImpl<int>::GetInt() const { return GetData(); }
template<> float VariableImpl<int>::GetFloat() const { return (float)GetData(); }

template<> int2 VariableImpl<int2>::GetInt2() const { return GetData(); }
template<> int3 VariableImpl<int3>::GetInt3() const { return GetData(); }

template<> bool VariableImpl<float>::GetBool() const { return GetData() != 0.f; }
template<> int VariableImpl<float> ::GetInt() const { return (int)GetData(); }
template<> float VariableImpl<float>::GetFloat() const { return GetData(); }

template<> float2 VariableImpl<float2>::GetFloat2() const { return GetData(); }
template<> float3 VariableImpl<float3>::GetFloat3() const { return GetData(); }
template<> float4 VariableImpl<float4>::GetFloat4() const { return GetData(); }

template<> int VariableImpl<std::string>::GetInt() const { return std::atoi(GetDataRef().c_str()); }
template<> float VariableImpl<std::string>::GetFloat() const { return (float)std::atof(GetDataRef().c_str()); }
template<> const std::string& VariableImpl<std::string>::GetString() const { return GetDataRef(); }

template<> void VariableImpl<bool>::SetBool(bool value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<int>::SetInt(int value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<int2>::SetInt2(int2 value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<int3>::SetInt3(int3 value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<float>::SetFloat(float value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<float2>::SetFloat2(float2 value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<float3>::SetFloat3(float3 value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<float4>::SetFloat4(float4 value, SetBy setby) { SetData(value, setby); }
template<> void VariableImpl<std::string>::SetString(const std::string& value, SetBy setby) { SetData(value, setby); }

template <typename T> std::string vector_to_string(T v)
{
    std::string result;
    for (int i = 0; i < T::DIM; ++i)
    {
        char buff[16] = { 0 };
        if (auto [p, ec] = std::to_chars(buff, buff + 16, v[i]); ec == std::errc())
        {
            if (i < (T::DIM - 1))
                *p = ' ';

            result += buff;
        }
    }
    return result;
}

// A specialization of vector_to_string to work around std::to_chars being unavailable for float on clang
template <int N> std::string float_vector_to_string(dm::vector<float, N> v)
{
    std::string result;
    for (int i = 0; i < N; ++i)
    {
        char buff[16] = { 0 };
        int c = snprintf(buff, sizeof(buff), "%f", v[i]);

        if (c < sizeof(buff))
        {
            if (i < (N - 1))
                buff[strlen(buff)] = ' ';

            result += buff;
        }
    }
    return result;
}

std::string float_to_string(float v)
{
    char buff[16] = { 0 };
    snprintf(buff, sizeof(buff), "%f", v);
    return buff;
}

template <> std::string VariableImpl<bool>::GetValueAsString() const { return m_data ? "true" : "false"; }
template <> std::string VariableImpl<int2>::GetValueAsString() const { return vector_to_string(m_data); }
template <> std::string VariableImpl<int3>::GetValueAsString() const { return vector_to_string(m_data); }
template <> std::string VariableImpl<float>::GetValueAsString() const { return float_to_string(m_data); }
template <> std::string VariableImpl<float2>::GetValueAsString() const { return float_vector_to_string(m_data); }
template <> std::string VariableImpl<float3>::GetValueAsString() const { return float_vector_to_string(m_data); }
template <> std::string VariableImpl<float4>::GetValueAsString() const { return float_vector_to_string(m_data); }
template <> std::string VariableImpl<std::string>::GetValueAsString() const { return m_data; }

// The manager owns the mode; the registry record provides the shared legacy and modern cvar surface.
class ConsoleExecutionModeVariable final : public VariableImpl<int>
{
public:
    explicit ConsoleExecutionModeVariable(ConsoleManager& manager);
    bool GetBool() const override;
    int GetInt() const override;
    float GetFloat() const override;
    const std::string& GetString() const override;
    std::string GetValueAsString() const override;
    void SetInt(int value, SetBy origin) override;
    void SetString(const std::string& value, SetBy origin) override;
    bool SetValueFromString(std::string_view value, SetBy origin) override;
    bool SetValueFromString(const std::string& value, SetBy origin) override;
    bool ResetToDefault(SetBy origin) override;

private:
    ConsoleManager& m_manager;
};

ConsoleExecutionModeVariable::ConsoleExecutionModeVariable(ConsoleManager& manager)
    : VariableImpl<int>(static_cast<int>(ConsoleExecutionMode::Legacy),
        "Console execution: 0 = legacy (default), 1 = queued only, 2 = compatibility. Startup only.",
        VariableState(VariableType::TYPE_INT, VariableState::DonutCode))
    , m_manager(manager)
{
    m_State.initializationOnly = true;
}

bool ConsoleExecutionModeVariable::GetBool() const
{
    return GetInt() != 0;
}

int ConsoleExecutionModeVariable::GetInt() const
{
    return static_cast<int>(m_manager.GetExecutionMode());
}

float ConsoleExecutionModeVariable::GetFloat() const
{
    return static_cast<float>(GetInt());
}

const std::string& ConsoleExecutionModeVariable::GetString() const
{
    static const std::string values[] = { "0", "1", "2" };
    return values[GetInt()];
}

std::string ConsoleExecutionModeVariable::GetValueAsString() const
{
    return GetString();
}

void ConsoleExecutionModeVariable::SetInt(int value, SetBy origin)
{
    m_manager.SetExecutionModeValue(value, origin, false);
}

void ConsoleExecutionModeVariable::SetString(const std::string& value, SetBy origin)
{
    SetValueFromString(value, origin);
}

bool ConsoleExecutionModeVariable::SetValueFromString(std::string_view value, SetBy origin)
{
    return m_manager.SetExecutionModeFromString(value, origin);
}

bool ConsoleExecutionModeVariable::SetValueFromString(const std::string& value, SetBy origin)
{
    return SetValueFromString(std::string_view(value), origin);
}

bool ConsoleExecutionModeVariable::ResetToDefault(SetBy origin)
{
    return m_manager.SetExecutionModeValue(static_cast<int>(ConsoleExecutionMode::Legacy), origin, false);
}

std::unique_ptr<Variable> CreateExecutionModeVariable(ConsoleManager& manager)
{
    return std::make_unique<ConsoleExecutionModeVariable>(manager);
}

//
// Console Variable Reference
//

template <typename T> Variable& ConsoleManager::RegisterLegacyVariable(const char* name, const char* description,
    const T& value, VariableState state)
{
    auto candidate = std::make_unique<VariableImpl<T>>(value, description, state);
    candidate->m_legacyRecord = candidate.get();
    candidate->m_defaultValue = candidate->GetValueAsString();
    const std::string_view variableName = name ? name : "";
    VariableImpl<T>* legacy = nullptr;
    using AssignmentResult = typename VariableImpl<T>::AssignmentResult;
    AssignmentResult result = AssignmentResult::Unchanged;
    VariableState existingState = state;
    {
        std::lock_guard<std::mutex> lock(GetRegistryMutex());
        const auto existing = m_objects.find(variableName);
        if (existing == m_objects.end())
        {
            std::string diagnostic;
            if (!RegisterVariableLocked(*candidate, variableName, &diagnostic))
            {
                detail::FailDeclaration(variableName, diagnostic);
            }
            Variable& registered = *candidate;
            m_ownedVariables.push_back(std::move(candidate));
            return registered;
        }
        auto* registered = m_commands.find(variableName) == m_commands.end()
            ? static_cast<Variable*>(existing->second) : nullptr;
        if (!registered || registered->GetDeclaredType() != VariableType::IsA<T>())
        {
            detail::FailDeclaration(variableName,
                "Console object '" + std::string(variableName) + "' has a conflicting declared type.");
        }
        if (registered->m_legacyRecord != registered)
        {
            return *registered;
        }
        legacy = static_cast<VariableImpl<T>*>(registered);
        if (legacy->m_Description.empty() && description && *description)
        {
            legacy->m_Description = description;
            ++m_registryRevision;
        }
        existingState = legacy->GetState();
        result = legacy->PrepareAssignment(value, VariableState::DonutCode, existingState);
        if (result == AssignmentResult::Changed)
        {
            ++m_registryRevision;
        }
    }
    legacy->FinishAssignment(result, VariableState::DonutCode, existingState);
    return *legacy;
}

#define DEFINE_CVARREF_IMPLEMENTATION(type, accessor) \
    template <> AutoVariable<type>::AutoVariable(const char* name, const char* description, const type& value, bool readOnly, bool cheat) \
    : m_variable(ConsoleManager::Get().RegisterLegacyVariable<type>(name, description, value, \
        VariableState(readOnly, cheat, VariableType::IsA<type>(), VariableState::DonutCode))) \
    { \
    } \
    template <> const std::string& AutoVariable<type>::GetName() const \
    { \
        return m_variable.GetName(); \
    } \
    template <> const std::string& AutoVariable<type>::GetDescription() const \
    { \
        return m_variable.GetDescription(); \
    } \
    template <> void AutoVariable<type>::SetDescription(const std::string& description) \
    { \
        m_variable.SetDescription(description); \
    } \
    template <> VariableState AutoVariable<type>::GetState() const \
    { \
        return m_variable.GetState(); \
    } \
    template <> type AutoVariable<type>::GetValue() const \
    { \
        return m_variable.Get##accessor(); \
    } \
    template <> void AutoVariable<type>::SetValue(const type& value) \
    { \
        m_variable.Set##accessor(value, VariableState::DonutCode); \
    } \
    template <> void AutoVariable<type>::SetOnChangeCallback(Variable::Callback onChange) \
    { \
        m_variable.SetOnChangeCallback(onChange); \
    } \
    template <> void AutoVariable<type>::ExecuteOnChangeCallback() \
    { \
        m_variable.ExecuteOnChangeCallback(); \
    } \
    template <> Variable* AutoVariable<type>::operator &() \
    { \
        return &m_variable; \
    } \
    template <> AutoVariable<type>::operator type() const \
    { \
        return GetValue(); \
    } \
    template <> AutoVariable<type>& AutoVariable<type>::operator=(const type& value) \
    { \
        SetValue(value); \
        return *this; \
    }

DEFINE_CVARREF_IMPLEMENTATION(bool, Bool);
DEFINE_CVARREF_IMPLEMENTATION(int, Int);
DEFINE_CVARREF_IMPLEMENTATION(int2, Int2);
DEFINE_CVARREF_IMPLEMENTATION(int3, Int3);
DEFINE_CVARREF_IMPLEMENTATION(float, Float);
DEFINE_CVARREF_IMPLEMENTATION(float2, Float2);
DEFINE_CVARREF_IMPLEMENTATION(float3, Float3);
DEFINE_CVARREF_IMPLEMENTATION(float4, Float4);
DEFINE_CVARREF_IMPLEMENTATION(std::string, String);

//
// Dictionary implementation
//

bool RegisterCommand(const CommandDesc& desc)
{
    std::string diagnostic;
    uint64_t registrationIdentifier = 0;
    if (ConsoleManager::Get().RegisterCommand(desc, &diagnostic, registrationIdentifier, true))
    {
        return true;
    }
    log::error("%s", diagnostic.c_str());
    return false;
}

bool UnregisterCommand(std::string_view name)
{
    return ConsoleManager::Get().UnregisterCommand(name);
}

Object* FindObject(std::string_view name)
{
    return ConsoleManager::Get().FindObject(name);
}

// Preserve the legacy regex matching contract for this compatibility wrapper.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
std::vector<std::string_view> MatchObjectNames(const char* regex)
{
    std::vector<std::string_view> result;
    for (Object* object : MatchObjects(regex))
    {
        result.push_back(object->GetName());
    }
    return result;
}

#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

std::vector<Object*> MatchObjects(const char* regex)
{
    std::vector<Object*> result;
    if (auto expression = regex_from_char(regex))
    {
        for (Object* object : ConsoleManager::Get().GetObjects())
        {
            if (std::regex_match(object->GetName(), *expression))
            {
                result.push_back(object);
            }
        }
    }
    return result;
}

Command* FindCommand(std::string_view name)
{
    if (Object* cobj = ConsoleManager::Get().FindObject(name))
    {
        return cobj->AsCommand();
    }
    return nullptr;
}

Variable* FindVariable(std::string_view name)
{
    if (Object* cobj = ConsoleManager::Get().FindObject(name))
    {
        return cobj->AsVariable();
    }
    return nullptr;
}

void ResetAll()
{
    ConsoleManager::Get().ResetRegistry();
}

void ParseIniFile(const char* inidata, const char* filename)
{
    if (!filename)
        filename = "<nullptr name>";

    std::stringstream inifile(inidata);

    uint32_t lineno = 0;
    for (std::string linestr; std::getline(inifile, linestr); ++lineno)
    {
        std::string_view line(linestr);

        // trim comments
        if (size_t pos = line.find('#'); pos != std::string::npos)
            line.remove_suffix(line.length() - pos);
        ds::trim(line);

        if (line.length() == 0)
            continue;

        auto tokens = ds::split(line, "[=]");
        if (tokens.size() == 0)
        {
            donut::log::error(" % s: % d parse error : cannot find '=' - skipped line", filename, lineno);
            continue;
        }
        if (tokens.size() != 2)
        {
            donut::log::error(" % s: % d parse error : invalid '<token> = <value>' format - skipped line", filename, lineno);
            continue;
        }

        std::string cvarname(tokens[0]);
        ds::trim(cvarname);

        std::string_view cvarvalue = tokens[1];
        ds::trim(cvarvalue);

        assert(cvarname.length() > 0 && cvarvalue.length() > 0);

        if (Variable* var = ConsoleManager::Get().FindVariable(cvarname.data()))
        {
            if (!var->SetValueFromString(cvarvalue, VariableState::DonutIni))
            {
                donut::log::error("%s:%d parse error : cannot set value for variable '%s'", filename, lineno, cvarname.data());
            }
        }
        else
        {
            donut::log::error("%s:%d parse error : unknown console variable name '%s'", filename, lineno, cvarname.data());
        }
    }
}
} // end namespace donut::engine::console
