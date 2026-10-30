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
#include <donut/core/log.h>

#include "ConsoleDeclaration.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <type_traits>

namespace donut::engine::console
{
namespace
{
constexpr ConsoleVariableFlags g_typeFlags = ConsoleVariableFlags::String | ConsoleVariableFlags::Integer
    | ConsoleVariableFlags::Float | ConsoleVariableFlags::Boolean | ConsoleVariableFlags::UnsignedInteger
    | ConsoleVariableFlags::Int2 | ConsoleVariableFlags::Int3 | ConsoleVariableFlags::Int4
    | ConsoleVariableFlags::Uint2 | ConsoleVariableFlags::Uint3 | ConsoleVariableFlags::Uint4
    | ConsoleVariableFlags::Float2 | ConsoleVariableFlags::Float3 | ConsoleVariableFlags::Float4;

std::string_view TrimValue(std::string_view value)
{
    constexpr std::string_view whitespace = " \t\n\r\f\v";
    const size_t beginning = value.find_first_not_of(whitespace);
    if (beginning == std::string_view::npos)
    {
        return {};
    }
    const size_t ending = value.find_last_not_of(whitespace);
    return value.substr(beginning, ending - beginning + 1);
}

template <typename T>
bool ParseInteger(std::string_view value, T& result)
{
    if (!value.empty() && value.front() == '+')
    {
        value.remove_prefix(1);
        if (value.empty() || value.front() == '-' || value.front() == '+')
        {
            return false;
        }
    }
    if (value.empty())
    {
        return false;
    }
    T parsed = 0;
    const auto conversion = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (conversion.ec != std::errc() || conversion.ptr != value.data() + value.size())
    {
        return false;
    }
    result = parsed;
    return true;
}

bool ParseFloat(std::string_view value, float& result)
{
    if (!value.empty() && value.front() == '+')
    {
        value.remove_prefix(1);
        if (value.empty() || value.front() == '-' || value.front() == '+')
        {
            return false;
        }
    }
    if (value.empty())
    {
        return false;
    }
    float parsed = 0.0f;
    const auto conversion = std::from_chars(value.data(), value.data() + value.size(), parsed,
        std::chars_format::general);
    if (conversion.ec != std::errc() || conversion.ptr != value.data() + value.size() || !std::isfinite(parsed))
    {
        return false;
    }
    result = parsed;
    return true;
}

bool ParseBoolean(std::string_view value, bool& result)
{
    std::string normalized(value);
    for (char& character : normalized)
    {
        if (character >= 'A' && character <= 'Z')
        {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    if (normalized == "true" || normalized == "on" || normalized == "1")
    {
        result = true;
    }
    else if (normalized == "false" || normalized == "off" || normalized == "0")
    {
        result = false;
    }
    else
    {
        return false;
    }
    return true;
}

int GetVectorSize(VariableType::Type type)
{
    switch (type)
    {
    case VariableType::TYPE_INT2:
    case VariableType::TYPE_UINT2:
    case VariableType::TYPE_FLOAT2:
        return 2;
    case VariableType::TYPE_INT3:
    case VariableType::TYPE_UINT3:
    case VariableType::TYPE_FLOAT3:
        return 3;
    case VariableType::TYPE_INT4:
    case VariableType::TYPE_UINT4:
    case VariableType::TYPE_FLOAT4:
        return 4;
    default:
        return 0;
    }
}

VariableType::Type GetComponentType(VariableType::Type type)
{
    switch (type)
    {
    case VariableType::TYPE_INT2:
    case VariableType::TYPE_INT3:
    case VariableType::TYPE_INT4:
        return VariableType::TYPE_INT;
    case VariableType::TYPE_UINT2:
    case VariableType::TYPE_UINT3:
    case VariableType::TYPE_UINT4:
        return VariableType::TYPE_UINT;
    case VariableType::TYPE_FLOAT2:
    case VariableType::TYPE_FLOAT3:
    case VariableType::TYPE_FLOAT4:
        return VariableType::TYPE_FLOAT;
    default:
        return type;
    }
}

template <typename T, typename ParseComponent>
bool ParseVector(std::string_view value, int componentCount, dm::vector<T, 4>& result, ParseComponent parseComponent)
{
    result = dm::vector<T, 4>(static_cast<T>(0));
    value = TrimValue(value);
    if (value.empty())
    {
        return true;
    }
    const bool commaSeparated = value.find(',') != std::string_view::npos;
    for (int component = 0; component < componentCount; ++component)
    {
        const size_t delimiter = commaSeparated ? value.find(',') : value.find_first_of(" \t\n\r\f\v");
        const std::string_view token = TrimValue(value.substr(0, delimiter));
        if (!parseComponent(token, result[component]))
        {
            return false;
        }
        if (delimiter == std::string_view::npos)
        {
            return true;
        }
        value.remove_prefix(delimiter + 1);
        value = TrimValue(value);
        if (value.empty())
        {
            return !commaSeparated;
        }
    }
    return false;
}

template <typename T, int Size>
bool FormatVector(const dm::vector<T, Size>& value, int componentCount, std::string& result)
{
    result.clear();
    for (int component = 0; component < componentCount; ++component)
    {
        char buffer[64];
        std::to_chars_result conversion;
        if constexpr (std::is_floating_point_v<T>)
        {
            if (!std::isfinite(value[component]))
            {
                return false;
            }
            conversion = std::to_chars(buffer, buffer + sizeof(buffer), value[component],
                std::chars_format::general, std::numeric_limits<T>::max_digits10);
        }
        else
        {
            conversion = std::to_chars(buffer, buffer + sizeof(buffer), value[component]);
        }
        if (conversion.ec != std::errc())
        {
            return false;
        }
        if (component != 0)
        {
            result += ',';
        }
        result.append(buffer, conversion.ptr);
    }
    return true;
}

template <typename T>
bool ClampVector(dm::vector<T, 4>& value, int componentCount, std::optional<double> minimum,
    std::optional<double> maximum, std::string& formatted)
{
    for (int component = 0; component < componentCount; ++component)
    {
        double clamped = static_cast<double>(value[component]);
        if (minimum)
        {
            clamped = std::max(clamped, *minimum);
        }
        if (maximum)
        {
            clamped = std::min(clamped, *maximum);
        }
        value[component] = static_cast<T>(clamped);
    }
    return FormatVector(value, componentCount, formatted);
}

VariableState MakeState(const char* name, ConsoleVariableFlags flags)
{
    const auto selectedType = flags & g_typeFlags;
    VariableType::Type type = VariableType::TYPE_UNKNOWN;
    switch (selectedType)
    {
    case ConsoleVariableFlags::Int2:
        type = VariableType::TYPE_INT2;
        break;
    case ConsoleVariableFlags::Int3:
        type = VariableType::TYPE_INT3;
        break;
    case ConsoleVariableFlags::Int4:
        type = VariableType::TYPE_INT4;
        break;
    case ConsoleVariableFlags::Uint2:
        type = VariableType::TYPE_UINT2;
        break;
    case ConsoleVariableFlags::Uint3:
        type = VariableType::TYPE_UINT3;
        break;
    case ConsoleVariableFlags::Uint4:
        type = VariableType::TYPE_UINT4;
        break;
    case ConsoleVariableFlags::Float2:
        type = VariableType::TYPE_FLOAT2;
        break;
    case ConsoleVariableFlags::Float3:
        type = VariableType::TYPE_FLOAT3;
        break;
    case ConsoleVariableFlags::Float4:
        type = VariableType::TYPE_FLOAT4;
        break;
    case ConsoleVariableFlags::String:
        type = VariableType::TYPE_STRING;
        break;
    case ConsoleVariableFlags::Integer:
        type = VariableType::TYPE_INT;
        break;
    case ConsoleVariableFlags::UnsignedInteger:
        type = VariableType::TYPE_UINT;
        break;
    case ConsoleVariableFlags::Float:
        type = VariableType::TYPE_FLOAT;
        break;
    case ConsoleVariableFlags::Boolean:
        type = VariableType::TYPE_BOOL;
        break;
    default:
        detail::FailDeclaration(name ? name : "", "A console variable requires exactly one declared type flag.");
    }
    const auto supported = g_typeFlags | ConsoleVariableFlags::ReadOnly
        | ConsoleVariableFlags::InitializationOnly;
    if ((static_cast<uint32_t>(flags) & ~static_cast<uint32_t>(supported)) != 0)
    {
        detail::FailDeclaration(name ? name : "", "Unsupported console variable flags.");
    }
    VariableState state(HasConsoleVariableFlags(flags, ConsoleVariableFlags::ReadOnly), type, VariableState::DonutCode);
    state.initializationOnly = HasConsoleVariableFlags(flags, ConsoleVariableFlags::InitializationOnly);
    return state;
}

void RejectVectorAssignment(const Variable& variable, VariableState::SetBy origin)
{
    if (origin != VariableState::DonutConsole && origin != VariableState::DonutCommandLine)
    {
        log::error("Console variable '%s' does not accept this vector assignment type.", variable.GetName().c_str());
    }
}
}

Variable::~Variable()
{
    if (IsRegistered())
    {
        ConsoleManager::Get().UnregisterVariable(*this);
    }
}

Variable* Variable::GetNextVariable() const
{
    std::lock_guard<std::mutex> lock(ConsoleManager::GetRegistryMutex());
    return m_nextVariable;
}

bool Variable::IsRegistered() const
{
    std::lock_guard<std::mutex> lock(ConsoleManager::GetRegistryMutex());
    return m_registered;
}

ConsoleVariableFlags Variable::GetFlags() const
{
    ConsoleVariableFlags flags = ConsoleVariableFlags::None;
    switch (GetDeclaredType())
    {
    case VariableType::TYPE_INT2:
        flags = ConsoleVariableFlags::Int2;
        break;
    case VariableType::TYPE_INT3:
        flags = ConsoleVariableFlags::Int3;
        break;
    case VariableType::TYPE_INT4:
        flags = ConsoleVariableFlags::Int4;
        break;
    case VariableType::TYPE_UINT2:
        flags = ConsoleVariableFlags::Uint2;
        break;
    case VariableType::TYPE_UINT3:
        flags = ConsoleVariableFlags::Uint3;
        break;
    case VariableType::TYPE_UINT4:
        flags = ConsoleVariableFlags::Uint4;
        break;
    case VariableType::TYPE_FLOAT2:
        flags = ConsoleVariableFlags::Float2;
        break;
    case VariableType::TYPE_FLOAT3:
        flags = ConsoleVariableFlags::Float3;
        break;
    case VariableType::TYPE_FLOAT4:
        flags = ConsoleVariableFlags::Float4;
        break;
    case VariableType::TYPE_STRING:
        flags = ConsoleVariableFlags::String;
        break;
    case VariableType::TYPE_INT:
        flags = ConsoleVariableFlags::Integer;
        break;
    case VariableType::TYPE_UINT:
        flags = ConsoleVariableFlags::UnsignedInteger;
        break;
    case VariableType::TYPE_FLOAT:
        flags = ConsoleVariableFlags::Float;
        break;
    case VariableType::TYPE_BOOL:
        flags = ConsoleVariableFlags::Boolean;
        break;
    default:
        break;
    }
    if (m_State.read_only)
    {
        flags = flags | ConsoleVariableFlags::ReadOnly;
    }
    if (m_State.initializationOnly)
    {
        flags = flags | ConsoleVariableFlags::InitializationOnly;
    }
    return flags;
}

bool Variable::IsUint() const
{
    return false;
}

uint32_t Variable::GetUint() const
{
    return 0;
}

void Variable::SetUint(uint32_t, SetBy origin)
{
    if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Console variable '%s' does not accept unsigned integer assignments.", GetName().c_str());
    }
}

bool Variable::IsInt4() const
{
    return false;
}

dm::int4 Variable::GetInt4() const
{
    return dm::int4(0);
}

void Variable::SetInt4(dm::int4, SetBy origin)
{
    RejectVectorAssignment(*this, origin);
}

bool Variable::IsUint2() const
{
    return false;
}

dm::uint2 Variable::GetUint2() const
{
    return dm::uint2(0u);
}

void Variable::SetUint2(dm::uint2, SetBy origin)
{
    RejectVectorAssignment(*this, origin);
}

bool Variable::IsUint3() const
{
    return false;
}

dm::uint3 Variable::GetUint3() const
{
    return dm::uint3(0u);
}

void Variable::SetUint3(dm::uint3, SetBy origin)
{
    RejectVectorAssignment(*this, origin);
}

bool Variable::IsUint4() const
{
    return false;
}

dm::uint4 Variable::GetUint4() const
{
    return dm::uint4(0u);
}

void Variable::SetUint4(dm::uint4, SetBy origin)
{
    RejectVectorAssignment(*this, origin);
}

void Variable::RecordCommandLineAssignment(SetBy origin)
{
    if (origin == SetBy::DonutCommandLine && !m_commandLineAssigned)
    {
        m_commandLineAssigned = true;
        ConsoleManager::Get().NotifyMetadataChanged();
    }
}

void Variable::SetReadOnly(bool readOnly)
{
    if (m_State.read_only != readOnly)
    {
        m_State.read_only = readOnly;
        ConsoleManager::Get().NotifyMetadataChanged();
    }
}

void Variable::SetCheat()
{
    if (!m_State.cheat)
    {
        m_State.cheat = true;
        ConsoleManager::Get().NotifyMetadataChanged();
    }
}

bool Variable::ResetToDefault(VariableState::SetBy origin)
{
    return SetValueFromString(std::string_view(m_defaultValue), origin);
}

ConsoleVariable::ConsoleVariable(const char* name, const char* defaultValue, ConsoleVariableFlags flags,
    const char* description)
    : ConsoleVariable(name, defaultValue, flags, description, std::nullopt)
{
}

ConsoleVariable::ConsoleVariable(const char* name, const char* defaultValue, ConsoleVariableFlags flags,
    const char* description, std::optional<double> minimumValue, std::optional<double> maximumValue)
    : Variable(description, MakeState(name, flags))
    , m_minimumValue(minimumValue)
    , m_maximumValue(maximumValue)
    , m_value(defaultValue ? defaultValue : "")
{
    ValidateRange(name);
    if (!defaultValue || !ParseValue(m_value, m_conversions) || !ClampValue(m_value, m_conversions))
    {
        detail::FailDeclaration(name ? name : "", "Invalid default for console variable '" + std::string(name ? name : "") + "'.");
    }
    m_defaultValue = m_value;
    std::string diagnostic;
    if (!ConsoleManager::Get().RegisterVariable(*this, name ? name : "", &diagnostic))
    {
        detail::FailDeclaration(name ? name : "", diagnostic);
    }
}

void ConsoleVariable::ValidateRange(const char* name)
{
    if (!m_minimumValue && !m_maximumValue)
    {
        return;
    }
    const auto componentType = GetComponentType(GetDeclaredType());
    if (componentType != VariableType::TYPE_INT && componentType != VariableType::TYPE_UINT
        && componentType != VariableType::TYPE_FLOAT)
    {
        detail::FailDeclaration(name ? name : "", "Console variable ranges require an Integer, UnsignedInteger or Float scalar or vector declaration.");
    }
    if (m_minimumValue && m_maximumValue && *m_minimumValue > *m_maximumValue)
    {
        detail::FailDeclaration(name ? name : "", "Console variable minimum must not exceed the maximum.");
    }
    for (std::optional<double>* bound : { &m_minimumValue, &m_maximumValue })
    {
        if (!bound->has_value())
        {
            continue;
        }
        double& numericBound = bound->value();
        if (!std::isfinite(numericBound))
        {
            detail::FailDeclaration(name ? name : "", "Console variable bounds must be finite.");
        }
        if (componentType == VariableType::TYPE_INT)
        {
            if (std::trunc(numericBound) != numericBound || numericBound < std::numeric_limits<int>::min()
                || numericBound > std::numeric_limits<int>::max())
            {
                detail::FailDeclaration(name ? name : "", "Integer console variable bounds must be representable integers.");
            }
        }
        else if (componentType == VariableType::TYPE_UINT)
        {
            if (std::trunc(numericBound) != numericBound || numericBound < 0
                || numericBound > std::numeric_limits<uint32_t>::max())
            {
                detail::FailDeclaration(name ? name : "", "Unsigned integer console variable bounds must be representable unsigned integers.");
            }
        }
        else
        {
            if (numericBound < -std::numeric_limits<float>::max() || numericBound > std::numeric_limits<float>::max())
            {
                detail::FailDeclaration(name ? name : "", "Float console variable bounds must be within float range.");
            }
            const float floatBound = static_cast<float>(numericBound);
            if (numericBound != 0.0 && floatBound == 0.0f)
            {
                detail::FailDeclaration(name ? name : "", "Float console variable bounds must not underflow to zero.");
            }
            numericBound = floatBound;
        }
    }
}

bool ConsoleVariable::ParseValue(std::string_view value, Conversions& conversions) const
{
    value = TrimValue(value);
    conversions = {};
    const int vectorSize = GetVectorSize(GetDeclaredType());
    if (vectorSize != 0)
    {
        switch (GetComponentType(GetDeclaredType()))
        {
        case VariableType::TYPE_INT:
            return ParseVector(value, vectorSize, conversions.integerVector, ParseInteger<int>);
        case VariableType::TYPE_UINT:
            return ParseVector(value, vectorSize, conversions.unsignedIntegerVector, ParseInteger<uint32_t>);
        case VariableType::TYPE_FLOAT:
            return ParseVector(value, vectorSize, conversions.floatVector, ParseFloat);
        default:
            return false;
        }
    }
    if (IsBool())
    {
        if (!ParseBoolean(value, conversions.booleanValue))
        {
            return false;
        }
        conversions.integerValue = conversions.booleanValue ? 1 : 0;
        conversions.unsignedIntegerValue = conversions.booleanValue ? 1u : 0u;
        conversions.floatValue = conversions.booleanValue ? 1.0f : 0.0f;
        conversions.integerValid = conversions.unsignedIntegerValid = conversions.floatValid = conversions.booleanValid = true;
        return true;
    }
    if (IsInt())
    {
        if (!ParseInteger(value, conversions.integerValue))
        {
            return false;
        }
        if (conversions.integerValue >= 0)
        {
            conversions.unsignedIntegerValue = static_cast<uint32_t>(conversions.integerValue);
            conversions.unsignedIntegerValid = true;
        }
        conversions.floatValue = static_cast<float>(conversions.integerValue);
        conversions.booleanValue = conversions.integerValue != 0;
        conversions.integerValid = conversions.floatValid = conversions.booleanValid = true;
        return true;
    }
    if (IsUint())
    {
        if (!ParseInteger(value, conversions.unsignedIntegerValue))
        {
            return false;
        }
        if (conversions.unsignedIntegerValue <= static_cast<uint32_t>(std::numeric_limits<int>::max()))
        {
            conversions.integerValue = static_cast<int>(conversions.unsignedIntegerValue);
            conversions.integerValid = true;
        }
        conversions.floatValue = static_cast<float>(conversions.unsignedIntegerValue);
        conversions.booleanValue = conversions.unsignedIntegerValue != 0;
        conversions.unsignedIntegerValid = conversions.floatValid = conversions.booleanValid = true;
        return true;
    }
    conversions.floatValid = ParseFloat(value, conversions.floatValue);
    if (IsFloat())
    {
        if (!conversions.floatValid)
        {
            return false;
        }
        const double truncated = std::trunc(static_cast<double>(conversions.floatValue));
        if (truncated >= std::numeric_limits<int>::min() && truncated <= std::numeric_limits<int>::max())
        {
            conversions.integerValue = static_cast<int>(truncated);
            conversions.integerValid = true;
        }
        if (truncated >= 0 && truncated <= std::numeric_limits<uint32_t>::max())
        {
            conversions.unsignedIntegerValue = static_cast<uint32_t>(truncated);
            conversions.unsignedIntegerValid = true;
        }
        conversions.booleanValue = conversions.floatValue != 0.0f;
        conversions.booleanValid = true;
        return true;
    }
    conversions.integerValid = ParseInteger(value, conversions.integerValue);
    conversions.unsignedIntegerValid = ParseInteger(value, conversions.unsignedIntegerValue);
    conversions.booleanValid = ParseBoolean(value, conversions.booleanValue);
    if (!conversions.booleanValid && conversions.floatValid)
    {
        conversions.booleanValue = conversions.floatValue != 0.0f;
        conversions.booleanValid = true;
    }
    return true;
}

bool ConsoleVariable::ClampValue(std::string& value, Conversions& conversions) const
{
    const int vectorSize = GetVectorSize(GetDeclaredType());
    if (vectorSize != 0)
    {
        switch (GetComponentType(GetDeclaredType()))
        {
        case VariableType::TYPE_INT:
            return ClampVector(conversions.integerVector, vectorSize, m_minimumValue, m_maximumValue, value);
        case VariableType::TYPE_UINT:
            return ClampVector(conversions.unsignedIntegerVector, vectorSize, m_minimumValue, m_maximumValue, value);
        case VariableType::TYPE_FLOAT:
            return ClampVector(conversions.floatVector, vectorSize, m_minimumValue, m_maximumValue, value);
        default:
            return false;
        }
    }
    if (!m_minimumValue && !m_maximumValue)
    {
        return true;
    }
    const double numericValue = IsInt() ? static_cast<double>(conversions.integerValue)
        : IsUint() ? static_cast<double>(conversions.unsignedIntegerValue) : conversions.floatValue;
    double clampedValue = numericValue;
    if (m_minimumValue)
    {
        clampedValue = std::max(clampedValue, *m_minimumValue);
    }
    if (m_maximumValue)
    {
        clampedValue = std::min(clampedValue, *m_maximumValue);
    }
    if (clampedValue == numericValue)
    {
        return true;
    }
    if (IsInt())
    {
        value = std::to_string(static_cast<int>(clampedValue));
    }
    else if (IsUint())
    {
        value = std::to_string(static_cast<uint32_t>(clampedValue));
    }
    else
    {
        char buffer[64];
        const auto conversion = std::to_chars(buffer, buffer + sizeof(buffer), static_cast<float>(clampedValue),
            std::chars_format::general, std::numeric_limits<float>::max_digits10);
        if (conversion.ec != std::errc())
        {
            return false;
        }
        value.assign(buffer, conversion.ptr);
    }
    return ParseValue(value, conversions);
}

bool ConsoleVariable::Assign(std::string_view value, SetBy origin, std::string* diagnostic)
{
    if (diagnostic)
    {
        diagnostic->clear();
    }
    Conversions conversions;
    if (!m_State.CanSetValue(origin))
    {
        if (diagnostic)
        {
            if (m_State.initializationOnly)
            {
                *diagnostic = "Console variable '" + GetName() + "' is initialization-only; use its startup command-line argument.";
            }
            else if (origin == SetBy::DonutCommandLine && !ConsoleManager::Get().IsApplyingStartupArguments())
            {
                *diagnostic = "Console variable '" + GetName() + "': command-line assignments are only allowed during startup.";
            }
            else
            {
                *diagnostic = "Console variable '" + GetName() + "' is read-only or protected for this change origin.";
            }
        }
        return false;
    }
    if (!ParseValue(value, conversions))
    {
        if (diagnostic)
        {
            *diagnostic = "Invalid " + std::string(GetVariableTypeName(GetDeclaredType())) + " value for '" + GetName() + "'.";
        }
        return false;
    }
    if (value == m_value)
    {
        RecordCommandLineAssignment(origin);
        return true;
    }
    // Copy before replacing storage: callers may assign a substring of GetString().
    std::string replacement(value);
    if (!ClampValue(replacement, conversions))
    {
        if (diagnostic)
        {
            *diagnostic = "Unable to normalize the range endpoint for console variable '" + GetName() + "'.";
        }
        return false;
    }
    const bool vectorUnchanged = GetVectorSize(GetDeclaredType()) != 0
        && dm::all(conversions.integerVector == m_conversions.integerVector)
        && dm::all(conversions.unsignedIntegerVector == m_conversions.unsignedIntegerVector)
        && dm::all(conversions.floatVector == m_conversions.floatVector);
    if (vectorUnchanged || (IsInt() && conversions.integerValue == m_conversions.integerValue)
        || (IsUint() && conversions.unsignedIntegerValue == m_conversions.unsignedIntegerValue)
        || (IsFloat() && conversions.floatValue == m_conversions.floatValue)
        || (IsBool() && conversions.booleanValue == m_conversions.booleanValue)
        || (IsString() && replacement == m_value))
    {
        RecordCommandLineAssignment(origin);
        return true;
    }
    m_value = std::move(replacement);
    m_conversions = conversions;
    m_State.setby = origin;
    m_modified = true;
    ConsoleManager::Get().NotifyMetadataChanged();
    RecordCommandLineAssignment(origin);
    const auto callback = m_OnChange;
    if (callback)
    {
        callback(*this);
    }
    return true;
}

bool ConsoleVariable::AssignInteger(int value, SetBy origin)
{
    return GetVectorSize(GetDeclaredType()) == 0 && Assign(std::to_string(value), origin);
}

bool ConsoleVariable::AssignUnsignedInteger(uint32_t value, SetBy origin)
{
    return GetVectorSize(GetDeclaredType()) == 0 && Assign(std::to_string(value), origin);
}

bool ConsoleVariable::AssignFloat(float value, SetBy origin)
{
    if (GetVectorSize(GetDeclaredType()) != 0)
    {
        return false;
    }
    char buffer[64];
    const auto conversion = std::to_chars(buffer, buffer + sizeof(buffer), value,
        std::chars_format::general, std::numeric_limits<float>::max_digits10);
    return conversion.ec == std::errc() && Assign(std::string_view(buffer, conversion.ptr - buffer), origin);
}

bool ConsoleVariable::AssignBoolean(bool value, SetBy origin)
{
    return GetVectorSize(GetDeclaredType()) == 0 && Assign(value ? "1" : "0", origin);
}

bool ConsoleVariable::SetValueFromString(std::string_view value, SetBy origin)
{
    std::string diagnostic;
    const bool accepted = Assign(value, origin, &diagnostic);
    if (!accepted && origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("%s", diagnostic.c_str());
    }
    return accepted;
}

bool ConsoleVariable::AssignInt2(dm::int2 value, SetBy origin)
{
    if (!IsInt2())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 2, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetInt2(dm::int2 value, SetBy origin)
{
    if (!IsInt2())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 2, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid int2 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignInt3(dm::int3 value, SetBy origin)
{
    if (!IsInt3())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 3, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetInt3(dm::int3 value, SetBy origin)
{
    if (!IsInt3())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 3, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid int3 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignInt4(dm::int4 value, SetBy origin)
{
    if (!IsInt4())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 4, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetInt4(dm::int4 value, SetBy origin)
{
    if (!IsInt4())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 4, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid int4 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignUint2(dm::uint2 value, SetBy origin)
{
    if (!IsUint2())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 2, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetUint2(dm::uint2 value, SetBy origin)
{
    if (!IsUint2())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 2, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid uint2 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignUint3(dm::uint3 value, SetBy origin)
{
    if (!IsUint3())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 3, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetUint3(dm::uint3 value, SetBy origin)
{
    if (!IsUint3())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 3, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid uint3 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignUint4(dm::uint4 value, SetBy origin)
{
    if (!IsUint4())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 4, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetUint4(dm::uint4 value, SetBy origin)
{
    if (!IsUint4())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 4, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid uint4 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignFloat2(dm::float2 value, SetBy origin)
{
    if (!IsFloat2())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 2, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetFloat2(dm::float2 value, SetBy origin)
{
    if (!IsFloat2())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 2, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid float2 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignFloat3(dm::float3 value, SetBy origin)
{
    if (!IsFloat3())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 3, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetFloat3(dm::float3 value, SetBy origin)
{
    if (!IsFloat3())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 3, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid float3 value for '%s'.", GetName().c_str());
    }
}

bool ConsoleVariable::AssignFloat4(dm::float4 value, SetBy origin)
{
    if (!IsFloat4())
    {
        return false;
    }
    std::string formatted;
    return FormatVector(value, 4, formatted) && Assign(formatted, origin);
}

void ConsoleVariable::SetFloat4(dm::float4 value, SetBy origin)
{
    if (!IsFloat4())
    {
        RejectVectorAssignment(*this, origin);
        return;
    }
    std::string formatted;
    if (FormatVector(value, 4, formatted))
    {
        SetValueFromString(formatted, origin);
    }
    else if (origin != SetBy::DonutConsole && origin != SetBy::DonutCommandLine)
    {
        log::error("Invalid float4 value for '%s'.", GetName().c_str());
    }
}
}
