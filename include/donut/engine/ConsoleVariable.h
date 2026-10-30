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

#include <donut/engine/ConsoleObjects.h>

#include <optional>

namespace donut::engine::console
{
enum class ConsoleVariableFlags : uint32_t
{
    None = 0,
    String = 1 << 0,
    Integer = 1 << 1,
    Float = 1 << 2,
    Boolean = 1 << 3,
    ReadOnly = 1 << 4,
    InitializationOnly = 1 << 6,
    UnsignedInteger = 1 << 7,
    Float2 = 1 << 8,
    Float3 = 1 << 9,
    Float4 = 1 << 10,
    Int2 = 1 << 11,
    Int3 = 1 << 12,
    Int4 = 1 << 13,
    Uint2 = 1 << 14,
    Uint3 = 1 << 15,
    Uint4 = 1 << 16
};

constexpr ConsoleVariableFlags operator|(ConsoleVariableFlags first, ConsoleVariableFlags second)
{
    return static_cast<ConsoleVariableFlags>(static_cast<uint32_t>(first) | static_cast<uint32_t>(second));
}

constexpr ConsoleVariableFlags operator&(ConsoleVariableFlags first, ConsoleVariableFlags second)
{
    return static_cast<ConsoleVariableFlags>(static_cast<uint32_t>(first) & static_cast<uint32_t>(second));
}

constexpr bool HasConsoleVariableFlags(ConsoleVariableFlags value, ConsoleVariableFlags required)
{
    return (value & required) == required;
}

class ConsoleVariable final : public Variable
{
public:
    // Invalid declarations print a diagnostic to stderr and abort; runtime assignments return failure.
    ConsoleVariable(const char* name, const char* defaultValue, ConsoleVariableFlags flags,
        const char* description = "");
    // Optional inclusive numeric bounds clamp the default and subsequent valid assignments.
    ConsoleVariable(const char* name, const char* defaultValue, ConsoleVariableFlags flags,
        const char* description, std::optional<double> minimumValue,
        std::optional<double> maximumValue = std::nullopt);
    ~ConsoleVariable() override = default;
    ConsoleVariable(const ConsoleVariable&) = delete;
    ConsoleVariable& operator=(const ConsoleVariable&) = delete;
    ConsoleVariable(ConsoleVariable&&) = delete;
    ConsoleVariable& operator=(ConsoleVariable&&) = delete;

    bool Assign(std::string_view value, SetBy origin = SetBy::DonutCode, std::string* diagnostic = nullptr);
    bool AssignInteger(int value, SetBy origin = SetBy::DonutCode);
    bool AssignUnsignedInteger(uint32_t value, SetBy origin = SetBy::DonutCode);
    bool AssignFloat(float value, SetBy origin = SetBy::DonutCode);
    bool AssignBoolean(bool value, SetBy origin = SetBy::DonutCode);

    // Typed vector access requires the exact declared family and dimension.
    bool AssignInt2(dm::int2 value, SetBy origin = SetBy::DonutCode);
    bool AssignInt3(dm::int3 value, SetBy origin = SetBy::DonutCode);
    bool AssignInt4(dm::int4 value, SetBy origin = SetBy::DonutCode);
    bool AssignUint2(dm::uint2 value, SetBy origin = SetBy::DonutCode);
    bool AssignUint3(dm::uint3 value, SetBy origin = SetBy::DonutCode);
    bool AssignUint4(dm::uint4 value, SetBy origin = SetBy::DonutCode);
    bool AssignFloat2(dm::float2 value, SetBy origin = SetBy::DonutCode);
    bool AssignFloat3(dm::float3 value, SetBy origin = SetBy::DonutCode);
    bool AssignFloat4(dm::float4 value, SetBy origin = SetBy::DonutCode);

    int GetInteger() const
    {
        return m_conversions.integerValue;
    }
    uint32_t GetUnsignedInteger() const
    {
        return m_conversions.unsignedIntegerValue;
    }
    bool GetBoolean() const
    {
        return m_conversions.booleanValue;
    }
    bool HasIntegerValue() const
    {
        return m_conversions.integerValid;
    }
    bool HasUnsignedIntegerValue() const
    {
        return m_conversions.unsignedIntegerValid;
    }
    bool HasFloatValue() const
    {
        return m_conversions.floatValid;
    }
    bool HasBooleanValue() const
    {
        return m_conversions.booleanValid;
    }
    bool IsModified() const
    {
        return m_modified;
    }
    void ClearModified()
    {
        m_modified = false;
    }

    bool IsBool() const override
    {
        return m_State.type == VariableType::TYPE_BOOL;
    }
    bool IsInt() const override
    {
        return m_State.type == VariableType::TYPE_INT;
    }
    bool IsUint() const override
    {
        return m_State.type == VariableType::TYPE_UINT;
    }
    bool IsFloat() const override
    {
        return m_State.type == VariableType::TYPE_FLOAT;
    }
    bool IsString() const override
    {
        return m_State.type == VariableType::TYPE_STRING;
    }
    bool GetBool() const override
    {
        return GetBoolean();
    }
    int GetInt() const override
    {
        return GetInteger();
    }
    uint32_t GetUint() const override
    {
        return GetUnsignedInteger();
    }
    float GetFloat() const override
    {
        return m_conversions.floatValue;
    }
    const std::string& GetString() const override
    {
        return m_value;
    }
    std::string GetValueAsString() const override
    {
        return m_value;
    }
    void SetBool(bool value, SetBy origin = SetBy::DonutCode) override
    {
        AssignBoolean(value, origin);
    }
    void SetInt(int value, SetBy origin = SetBy::DonutCode) override
    {
        AssignInteger(value, origin);
    }
    void SetUint(uint32_t value, SetBy origin = SetBy::DonutCode) override
    {
        AssignUnsignedInteger(value, origin);
    }
    void SetFloat(float value, SetBy origin = SetBy::DonutCode) override
    {
        AssignFloat(value, origin);
    }
    void SetString(const std::string& value, SetBy origin = SetBy::DonutCode) override
    {
        Assign(value, origin);
    }
    bool SetValueFromString(std::string_view value, SetBy origin = SetBy::DonutCode) override;
    bool SetValueFromString(const std::string& value, SetBy origin = SetBy::DonutCode) override
    {
        return SetValueFromString(std::string_view(value), origin);
    }

    bool IsInt2() const override
    {
        return m_State.type == VariableType::TYPE_INT2;
    }
    dm::int2 GetInt2() const override
    {
        return IsInt2() ? dm::int2(m_conversions.integerVector) : dm::int2(0);
    }
    void SetInt2(dm::int2 value, SetBy origin = SetBy::DonutCode) override;
    bool IsInt3() const override
    {
        return m_State.type == VariableType::TYPE_INT3;
    }
    dm::int3 GetInt3() const override
    {
        return IsInt3() ? dm::int3(m_conversions.integerVector) : dm::int3(0);
    }
    void SetInt3(dm::int3 value, SetBy origin = SetBy::DonutCode) override;
    bool IsInt4() const override
    {
        return m_State.type == VariableType::TYPE_INT4;
    }
    dm::int4 GetInt4() const override
    {
        return IsInt4() ? dm::int4(m_conversions.integerVector) : dm::int4(0);
    }
    void SetInt4(dm::int4 value, SetBy origin = SetBy::DonutCode) override;
    bool IsUint2() const override
    {
        return m_State.type == VariableType::TYPE_UINT2;
    }
    dm::uint2 GetUint2() const override
    {
        return IsUint2() ? dm::uint2(m_conversions.unsignedIntegerVector) : dm::uint2(0u);
    }
    void SetUint2(dm::uint2 value, SetBy origin = SetBy::DonutCode) override;
    bool IsUint3() const override
    {
        return m_State.type == VariableType::TYPE_UINT3;
    }
    dm::uint3 GetUint3() const override
    {
        return IsUint3() ? dm::uint3(m_conversions.unsignedIntegerVector) : dm::uint3(0u);
    }
    void SetUint3(dm::uint3 value, SetBy origin = SetBy::DonutCode) override;
    bool IsUint4() const override
    {
        return m_State.type == VariableType::TYPE_UINT4;
    }
    dm::uint4 GetUint4() const override
    {
        return IsUint4() ? dm::uint4(m_conversions.unsignedIntegerVector) : dm::uint4(0u);
    }
    void SetUint4(dm::uint4 value, SetBy origin = SetBy::DonutCode) override;
    bool IsFloat2() const override
    {
        return m_State.type == VariableType::TYPE_FLOAT2;
    }
    dm::float2 GetFloat2() const override
    {
        return IsFloat2() ? dm::float2(m_conversions.floatVector) : dm::float2(0.0f);
    }
    void SetFloat2(dm::float2 value, SetBy origin = SetBy::DonutCode) override;
    bool IsFloat3() const override
    {
        return m_State.type == VariableType::TYPE_FLOAT3;
    }
    dm::float3 GetFloat3() const override
    {
        return IsFloat3() ? dm::float3(m_conversions.floatVector) : dm::float3(0.0f);
    }
    void SetFloat3(dm::float3 value, SetBy origin = SetBy::DonutCode) override;
    bool IsFloat4() const override
    {
        return m_State.type == VariableType::TYPE_FLOAT4;
    }
    dm::float4 GetFloat4() const override
    {
        return IsFloat4() ? dm::float4(m_conversions.floatVector) : dm::float4(0.0f);
    }
    void SetFloat4(dm::float4 value, SetBy origin = SetBy::DonutCode) override;

private:
    struct Conversions
    {
        int integerValue = 0;
        uint32_t unsignedIntegerValue = 0;
        float floatValue = 0.0f;
        bool booleanValue = false;
        dm::int4 integerVector = dm::int4(0);
        dm::uint4 unsignedIntegerVector = dm::uint4(0u);
        dm::float4 floatVector = dm::float4(0.0f);
        bool integerValid = false;
        bool unsignedIntegerValid = false;
        bool floatValid = false;
        bool booleanValid = false;
    };

    void ValidateRange(const char* name);
    bool ParseValue(std::string_view value, Conversions& conversions) const;
    // Succeeds if unchanged or clamped; rejects an endpoint that cannot be formatted or parsed.
    bool ClampValue(std::string& value, Conversions& conversions) const;
    std::optional<double> m_minimumValue;
    std::optional<double> m_maximumValue;
    std::string m_value;
    Conversions m_conversions;
    bool m_modified = false;
};
}
