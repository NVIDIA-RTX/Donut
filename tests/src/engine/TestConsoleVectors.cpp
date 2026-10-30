/*
* Copyright (c) 2026, NVIDIA CORPORATION. All rights reserved.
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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

#include <donut/core/log.h>
#include <donut/engine/ConsoleInterpreter.h>
#include <donut/tests/ConsoleTestUtils.h>
#include <donut/tests/utils.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

using namespace donut::engine;
using namespace donut::engine::console;
namespace dm = donut::math;

namespace
{
template<typename T>
struct VectorSpecification
{
    const char* typeName;
    ConsoleVariableFlags flags;
    VariableType::Type declaredType;
    bool (ConsoleVariable::*assign)(T, VariableState::SetBy);
    T (Variable::*get)() const;
    void (Variable::*set)(T, VariableState::SetBy);
    bool (Variable::*is)() const;
};

template<typename T>
class VectorSnapshot
{
public:
    VectorSnapshot(const ConsoleVariable& variable, T (Variable::*get)() const)
        : m_text(variable.GetString())
        , m_default(variable.GetDefaultValueAsString())
        , m_state(variable.GetState())
        , m_value((variable.*get)())
        , m_get(get)
        , m_modified(variable.IsModified())
        , m_commandLineAssigned(variable.WasSetFromCommandLine())
        , m_revision(ConsoleManager::Get().GetRegistryRevision())
    {
    }

    void CheckUnchanged(const ConsoleVariable& variable) const
    {
        CHECK(variable.GetString() == m_text);
        CHECK(variable.GetDefaultValueAsString() == m_default);
        CHECK(variable.GetState() == m_state);
        CHECK(dm::all((variable.*m_get)() == m_value));
        CHECK(variable.IsModified() == m_modified);
        CHECK(variable.WasSetFromCommandLine() == m_commandLineAssigned);
        CHECK(ConsoleManager::Get().GetRegistryRevision() == m_revision);
    }

private:
    std::string m_text;
    std::string m_default;
    VariableState m_state;
    T m_value;
    T (Variable::*m_get)() const;
    bool m_modified;
    bool m_commandLineAssigned;
    uint64_t m_revision;
};

class TemporaryCommandFile
{
public:
    explicit TemporaryCommandFile(const std::string& contents)
    {
        std::error_code error;
        const auto parent = std::filesystem::temp_directory_path(error);
        CHECK(!error);
        const auto timestamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (size_t attempt = 0; attempt < 100; ++attempt)
        {
            const auto candidate = parent / ("donut-vectors-" + std::to_string(timestamp) + "-" + std::to_string(attempt));
            if (std::filesystem::create_directory(candidate, error))
            {
                m_directory = candidate;
                break;
            }
            CHECK(!error);
        }
        CHECK(!m_directory.empty());
        m_file = m_directory / "vector commands.cfg";
        std::ofstream output(m_file, std::ios::binary);
        CHECK(output.is_open());
        output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
        output.close();
        CHECK(output.good());
    }

    ~TemporaryCommandFile()
    {
        std::error_code error;
        std::filesystem::remove(m_file, error);
        std::filesystem::remove(m_directory, error);
    }

    TemporaryCommandFile(const TemporaryCommandFile&) = delete;
    TemporaryCommandFile& operator=(const TemporaryCommandFile&) = delete;

    std::string GetPath() const
    {
        return m_file.string();
    }

private:
    std::filesystem::path m_directory;
    std::filesystem::path m_file;
};

std::string RepeatComponent(const char* component, unsigned count, const char* separator = ",")
{
    std::string result;
    for (unsigned index = 0; index < count; ++index)
    {
        if (index != 0)
        {
            result += separator;
        }
        result += component;
    }
    return result;
}

void CheckOtherTypedAccessors(ConsoleVariable& variable)
{
    CHECK(!variable.HasIntegerValue() && variable.GetInteger() == 0);
    CHECK(!variable.HasUnsignedIntegerValue() && variable.GetUnsignedInteger() == 0);
    CHECK(!variable.HasFloatValue() && variable.GetFloat() == 0.0f);
    CHECK(!variable.HasBooleanValue() && !variable.GetBoolean());
    CHECK(!variable.AssignInteger(1));
    CHECK(!variable.AssignUnsignedInteger(1));
    CHECK(!variable.AssignFloat(1.0f));
    CHECK(!variable.AssignBoolean(true));
    if (!variable.IsFloat2())
    {
        CHECK(dm::all(variable.GetFloat2() == dm::float2::zero()));
        CHECK(!variable.AssignFloat2(dm::float2(1.0f)));
        variable.SetFloat2(dm::float2(1.0f), VariableState::DonutConsole);
    }
    if (!variable.IsFloat3())
    {
        CHECK(dm::all(variable.GetFloat3() == dm::float3::zero()));
        CHECK(!variable.AssignFloat3(dm::float3(1.0f)));
        variable.SetFloat3(dm::float3(1.0f), VariableState::DonutConsole);
    }
    if (!variable.IsFloat4())
    {
        CHECK(dm::all(variable.GetFloat4() == dm::float4::zero()));
        CHECK(!variable.AssignFloat4(dm::float4(1.0f)));
        variable.SetFloat4(dm::float4(1.0f), VariableState::DonutConsole);
    }
    if (!variable.IsInt2())
    {
        CHECK(dm::all(variable.GetInt2() == dm::int2::zero()));
        CHECK(!variable.AssignInt2(dm::int2(1)));
        variable.SetInt2(dm::int2(1), VariableState::DonutConsole);
    }
    if (!variable.IsInt3())
    {
        CHECK(dm::all(variable.GetInt3() == dm::int3::zero()));
        CHECK(!variable.AssignInt3(dm::int3(1)));
        variable.SetInt3(dm::int3(1), VariableState::DonutConsole);
    }
    if (!variable.IsInt4())
    {
        CHECK(dm::all(variable.GetInt4() == dm::int4::zero()));
        CHECK(!variable.AssignInt4(dm::int4(1)));
        variable.SetInt4(dm::int4(1), VariableState::DonutConsole);
    }
    if (!variable.IsUint2())
    {
        CHECK(dm::all(variable.GetUint2() == dm::uint2::zero()));
        CHECK(!variable.AssignUint2(dm::uint2(1u)));
        variable.SetUint2(dm::uint2(1u), VariableState::DonutConsole);
    }
    if (!variable.IsUint3())
    {
        CHECK(dm::all(variable.GetUint3() == dm::uint3::zero()));
        CHECK(!variable.AssignUint3(dm::uint3(1u)));
        variable.SetUint3(dm::uint3(1u), VariableState::DonutConsole);
    }
    if (!variable.IsUint4())
    {
        CHECK(dm::all(variable.GetUint4() == dm::uint4::zero()));
        CHECK(!variable.AssignUint4(dm::uint4(1u)));
        variable.SetUint4(dm::uint4(1u), VariableState::DonutConsole);
    }
}

template<typename T>
void TestTextAndTypedAssignments(const VectorSpecification<T>& specification)
{
    using Component = std::remove_reference_t<decltype(T::zero()[0])>;
    const auto name = std::string("testVectorValues_") + specification.typeName;
    const auto defaultText = RepeatComponent("5", T::DIM);
    const auto declarationText = RepeatComponent("+005", T::DIM, " , ");
    ConsoleVariable variable(name.c_str(), declarationText.c_str(), specification.flags);
    Variable& base = variable;
    CHECK(variable.GetDeclaredType() == specification.declaredType);
    CHECK(variable.GetFlags() == specification.flags);
    CHECK((base.*specification.is)());
    CHECK(!base.IsInt() && !base.IsFloat() && !base.IsUint() && !base.IsBool() && !base.IsString());
    CHECK(variable.GetString() == defaultText && variable.GetDefaultValueAsString() == defaultText);
    CHECK(dm::all((base.*specification.get)() == T(static_cast<Component>(5))));
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable& changed)
    {
        CHECK(&changed == &variable && variable.IsModified());
        ++callbacks;
    });
    const VectorSnapshot<T> initial(variable, specification.get);
    CheckOtherTypedAccessors(variable);
    initial.CheckUnchanged(variable);
    CHECK(callbacks == 0);

    CHECK((variable.*specification.assign)(T(static_cast<Component>(7)), VariableState::DonutCode));
    (base.*specification.set)(T(static_cast<Component>(8)), VariableState::DonutIni);
    CHECK(dm::all((base.*specification.get)() == T(static_cast<Component>(8))));
    CHECK(variable.GetState().setby == VariableState::DonutIni && callbacks == 2);
    for (unsigned supplied = 0; supplied < T::DIM; ++supplied)
    {
        for (const char* separator : { ",", " " })
        {
            CHECK((variable.*specification.assign)(T(static_cast<Component>(9)), VariableState::DonutCode));
            const auto text = supplied == 0 ? std::string(separator[0] == ',' ? "" : " \t\r\n ")
                : RepeatComponent("10", supplied, separator);
            CHECK(variable.Assign(text));
            const auto value = (base.*specification.get)();
            for (unsigned index = 0; index < T::DIM; ++index)
            {
                CHECK(value[static_cast<int>(index)] == static_cast<Component>(index < supplied ? 10 : 0));
            }
        }
    }
    CHECK(variable.Assign(RepeatComponent("5", T::DIM)));
    variable.ClearModified();
    for (auto origin : { VariableState::DonutCode, VariableState::DonutIni, VariableState::DonutConsole })
    {
        const VectorSnapshot<T> snapshot(variable, specification.get);
        const auto previousCallbacks = callbacks;
        CHECK(variable.Assign(declarationText, origin));
        CHECK(variable.Assign(RepeatComponent("5", T::DIM, "\t"), origin));
        CHECK((variable.*specification.assign)(T(static_cast<Component>(5)), origin));
        CHECK(variable.Assign(std::string_view(variable.GetString()), origin));
        snapshot.CheckUnchanged(variable);
        CHECK(callbacks == previousCallbacks);
    }
    // The source view may alias the current text while its replacement is shorter.
    const std::string_view currentText(variable.GetString());
    CHECK(variable.Assign(currentText.substr(0, currentText.find(','))));
    const auto shortened = (base.*specification.get)();
    CHECK(shortened[0] == static_cast<Component>(5));
    for (unsigned index = 1; index < T::DIM; ++index)
    {
        CHECK(shortened[static_cast<int>(index)] == 0);
    }
    CHECK(variable.ResetToDefault());
    CHECK(variable.GetString() == defaultText);
    const VectorSnapshot<T> modifiedSnapshot(variable, specification.get);
    const auto previousCallbacks = callbacks;
    CHECK(variable.Assign(declarationText));
    modifiedSnapshot.CheckUnchanged(variable);
    CHECK(callbacks == previousCallbacks);
}

template<typename T>
void TestInvalidAssignmentsAndBoundaries(const VectorSpecification<T>& specification)
{
    using Component = std::remove_reference_t<decltype(T::zero()[0])>;
    const auto name = std::string("testVectorInvalid_") + specification.typeName;
    ConsoleVariable variable(name.c_str(), "7", specification.flags);
    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    std::vector<std::string> invalid = { ",", ",1", "1,", "1,,2", "1, ,2", "1 2,3", "1,2 3",
        "1|2", "1:2", "1;2", "1,invalid", "1,nan", "1,inf", "1,-inf", "1,++2", "1,+",
        RepeatComponent("1", T::DIM + 1), RepeatComponent("1", T::DIM + 1, " "), std::string("1,2\0tail", 8) };
    if constexpr (std::is_floating_point_v<Component>)
    {
        invalid.insert(invalid.end(), { "1,1e999", "1,1e-999", "1,0x1p2", "1,2tail" });
    }
    else if constexpr (std::is_unsigned_v<Component>)
    {
        invalid.insert(invalid.end(), { "1,-1", "1,-0", "1,4294967296", "1,1.0", "1,1e2", "1,0x10" });
    }
    else
    {
        invalid.insert(invalid.end(), { "1,-2147483649", "1,2147483648", "1,1.0", "1,1e2", "1,0x10" });
    }
    for (const auto& text : invalid)
    {
        const VectorSnapshot<T> snapshot(variable, specification.get);
        std::string diagnostic;
        CHECK(!variable.Assign(text, VariableState::DonutConsole, &diagnostic));
        CHECK(!diagnostic.empty());
        snapshot.CheckUnchanged(variable);
        CHECK(callbacks == 0);
    }

    ConsoleVariable roundTrip((name + "RoundTrip").c_str(), "", specification.flags);
    std::vector<Component> components = { std::numeric_limits<Component>::lowest(),
        std::numeric_limits<Component>::max(), static_cast<Component>(0), static_cast<Component>(1) };
    if constexpr (std::is_floating_point_v<Component>)
    {
        components.insert(components.end(), { 0.1f, std::nextafter(1.0f, 2.0f),
            std::numeric_limits<float>::denorm_min(), -0.0f });
        const VectorSnapshot<T> snapshot(variable, specification.get);
        T nonfinite = T::zero();
        nonfinite[static_cast<int>(T::DIM - 1)] = std::numeric_limits<float>::infinity();
        CHECK(!(variable.*specification.assign)(nonfinite, VariableState::DonutCode));
        nonfinite[static_cast<int>(T::DIM - 1)] = std::numeric_limits<float>::quiet_NaN();
        CHECK(!(variable.*specification.assign)(nonfinite, VariableState::DonutCode));
        snapshot.CheckUnchanged(variable);
        CHECK(callbacks == 0);
        CHECK(variable.Assign("+1e+2, -2.5e-1"));
        CHECK((variable.*specification.get)()[0] == 100.0f);
        CHECK((variable.*specification.get)()[1] == -0.25f);
    }
    for (size_t offset = 0; offset < components.size(); ++offset)
    {
        T value = T::zero();
        for (unsigned index = 0; index < T::DIM; ++index)
        {
            value[static_cast<int>(index)] = components[(offset + index) % components.size()];
        }
        CHECK((variable.*specification.assign)(value, VariableState::DonutCode));
        CHECK(dm::all((variable.*specification.get)() == value));
        CHECK(static_cast<unsigned>(std::count(variable.GetString().begin(), variable.GetString().end(), ',')) == T::DIM - 1);
        CHECK(variable.GetString().find_first_of(" \t\r\n") == std::string::npos);
        CHECK(roundTrip.Assign(variable.GetString()));
        CHECK(dm::all((roundTrip.*specification.get)() == value));
    }
    // A change to the final component must not be mistaken for a scalar-view no-op.
    T value = T::zero();
    CHECK((variable.*specification.assign)(value, VariableState::DonutCode));
    variable.ClearModified();
    const auto previousCallbacks = callbacks;
    value[static_cast<int>(T::DIM - 1)] = static_cast<Component>(1);
    CHECK((variable.*specification.assign)(value, VariableState::DonutIni));
    CHECK(dm::all((variable.*specification.get)() == value));
    CHECK(variable.IsModified() && callbacks == previousCallbacks + 1);
}

template<typename T>
void TestBoundsAndPermissions(const VectorSpecification<T>& specification)
{
    using Component = std::remove_reference_t<decltype(T::zero()[0])>;
    const auto name = std::string("testVectorBounds_") + specification.typeName;
    ConsoleVariable variable(name.c_str(), "99", specification.flags, "Common component bounds.", 2, 6);
    const auto expectedDefault = std::string("6,") + RepeatComponent("2", T::DIM - 1);
    CHECK(variable.GetDefaultValueAsString() == expectedDefault);
    CHECK(variable.GetString() == expectedDefault && !variable.IsModified());
    CHECK(variable.Assign("4"));
    CHECK((variable.*specification.get)()[0] == 4);
    for (unsigned index = 1; index < T::DIM; ++index)
    {
        CHECK((variable.*specification.get)()[static_cast<int>(index)] == 2);
    }
    CHECK(variable.Assign(""));
    CHECK(dm::all((variable.*specification.get)() == T(static_cast<Component>(2))));
    variable.ClearModified();
    const VectorSnapshot<T> clamped(variable, specification.get);
    CHECK(variable.Assign("0", VariableState::DonutIni));
    clamped.CheckUnchanged(variable);
    CHECK(variable.Assign(RepeatComponent("99", T::DIM)));
    CHECK(dm::all((variable.*specification.get)() == T(static_cast<Component>(6))));
    CHECK(variable.ResetToDefault());
    CHECK(variable.GetString() == expectedDefault);

    ConsoleVariable protectedValue((name + "ReadOnly").c_str(), "7",
        specification.flags | ConsoleVariableFlags::ReadOnly);
    const VectorSnapshot<T> protectedSnapshot(protectedValue, specification.get);
    for (auto origin : { VariableState::DonutCode, VariableState::DonutIni, VariableState::DonutConsole })
    {
        std::string diagnostic;
        CHECK(!protectedValue.Assign("", origin, &diagnostic));
        CHECK(diagnostic.find("read-only") != std::string::npos);
        CHECK(!(protectedValue.*specification.assign)(T::zero(), origin));
        protectedSnapshot.CheckUnchanged(protectedValue);
    }
    CHECK(!protectedValue.ResetToDefault(VariableState::DonutConsole));
    protectedSnapshot.CheckUnchanged(protectedValue);
}

template<typename T>
void TestConsoleIntegration(const VectorSpecification<T>& specification, bool compatibility)
{
    auto& manager = ConsoleManager::Get();
    const auto name = std::string("testVectorConsole_") + specification.typeName;
    ConsoleVariable variable(name.c_str(), "5", specification.flags, "A vector integration test.");
    ConsoleVariable scalar((name + "Scalar").c_str(), "3", ConsoleVariableFlags::Integer);
    const auto variables = manager.GetVariables(specification.flags, ConsoleVariableFlags::None, name);
    CHECK(variables.size() == 1 && variables.front() == &variable);
    const std::string typeLabel(GetVariableTypeName(specification.declaredType));
    const std::string expectedLabel = std::string(specification.typeName).find("int") == 0
        ? "integer" + std::to_string(T::DIM) : specification.typeName;
    CHECK(typeLabel == expectedLabel);
    CHECK(donut::tests::ExecuteQueued("set " + name + " 10 10").status);
    const auto expected = std::string("10,10") + (T::DIM > 2 ? "," + RepeatComponent("0", T::DIM - 2) : "");
    CHECK(variable.GetString() == expected);
    const VectorSnapshot<T> querySnapshot(variable, specification.get);
    const auto query = donut::tests::ExecuteQueued(name);
    CHECK(query.status && query.output.find(expected + " (" + typeLabel + ")") != std::string::npos);
    querySnapshot.CheckUnchanged(variable);
    const auto help = donut::tests::ExecuteQueued("help " + name);
    CHECK(help.status && help.output.find("A vector integration test.") != std::string::npos);
    const auto listed = donut::tests::ExecuteQueued("listConsoleVariables " + name + " --type " + specification.typeName);
    CHECK(listed.status && listed.output.find(name + " (" + typeLabel + ")") != std::string::npos);
    CHECK(listed.output.find(scalar.GetName()) == std::string::npos);
    CHECK(listed.output.find("default " + variable.GetDefaultValueAsString()) != std::string::npos);
    if (typeLabel != specification.typeName)
    {
        CHECK(donut::tests::ExecuteQueued("listConsoleVariables " + name + " --type " + typeLabel).output == listed.output);
    }
    Interpreter interpreter;
    const std::string prefix = "listConsoleVariables --type " + std::string(specification.typeName);
    const auto completion = interpreter.Complete(prefix, prefix.size());
    CHECK(std::any_of(completion.candidates.begin(), completion.candidates.end(), [&](const auto& entry)
    {
        return entry.text == specification.typeName;
    }));
    const auto invalid = donut::tests::ExecuteQueued(name + " 1,invalid");
    CHECK(!invalid.status && invalid.output.find("declared type: " + typeLabel) != std::string::npos);
    querySnapshot.CheckUnchanged(variable);
    CHECK(donut::tests::ExecuteQueued(name + " \"\"").status);
    CHECK(dm::all((variable.*specification.get)() == T::zero()));
    CHECK(donut::tests::ExecuteQueued("reset " + name).status);
    CHECK(variable.GetString() == variable.GetDefaultValueAsString());

    size_t callbacks = 0;
    variable.SetOnChangeCallback([&](Variable&)
    {
        ++callbacks;
    });
    TemporaryCommandFile file(name + " 9,9\n" + name + " \" \"\nset " + name + " 10 10\n" + name + "\n");
    const auto fromFile = donut::tests::ExecuteQueued("execute " + Interpreter::EncodeArgument(file.GetPath()));
    CHECK(fromFile.status && variable.GetString() == expected && callbacks == 3);
    CHECK(fromFile.output.find(expected + " (" + typeLabel + ")") != std::string::npos);
    CHECK(variable.GetState().setby == VariableState::DonutConsole && !variable.WasSetFromCommandLine());
    if (compatibility)
    {
        // Exercise the deprecated immediate API only in its supported compatibility mode.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
        CHECK(interpreter.Execute(name + " 3,4").status);
        CHECK(variable.GetString() == std::string("3,4") + (T::DIM > 2 ? "," + RepeatComponent("0", T::DIM - 2) : ""));
        CHECK(interpreter.Execute(name).output == variable.GetString());
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
    }
}

template<typename T>
void TestVectorType(const VectorSpecification<T>& specification, bool compatibility)
{
    TestTextAndTypedAssignments(specification);
    TestInvalidAssignmentsAndBoundaries(specification);
    TestBoundsAndPermissions(specification);
    TestConsoleIntegration(specification, compatibility);
}

void TestAllVectorTypes(bool compatibility)
{
    TestVectorType<dm::float2>({ "float2", ConsoleVariableFlags::Float2, VariableType::TYPE_FLOAT2,
        &ConsoleVariable::AssignFloat2, &Variable::GetFloat2, &Variable::SetFloat2, &Variable::IsFloat2 }, compatibility);
    TestVectorType<dm::float3>({ "float3", ConsoleVariableFlags::Float3, VariableType::TYPE_FLOAT3,
        &ConsoleVariable::AssignFloat3, &Variable::GetFloat3, &Variable::SetFloat3, &Variable::IsFloat3 }, compatibility);
    TestVectorType<dm::float4>({ "float4", ConsoleVariableFlags::Float4, VariableType::TYPE_FLOAT4,
        &ConsoleVariable::AssignFloat4, &Variable::GetFloat4, &Variable::SetFloat4, &Variable::IsFloat4 }, compatibility);
    TestVectorType<dm::int2>({ "int2", ConsoleVariableFlags::Int2, VariableType::TYPE_INT2,
        &ConsoleVariable::AssignInt2, &Variable::GetInt2, &Variable::SetInt2, &Variable::IsInt2 }, compatibility);
    TestVectorType<dm::int3>({ "int3", ConsoleVariableFlags::Int3, VariableType::TYPE_INT3,
        &ConsoleVariable::AssignInt3, &Variable::GetInt3, &Variable::SetInt3, &Variable::IsInt3 }, compatibility);
    TestVectorType<dm::int4>({ "int4", ConsoleVariableFlags::Int4, VariableType::TYPE_INT4,
        &ConsoleVariable::AssignInt4, &Variable::GetInt4, &Variable::SetInt4, &Variable::IsInt4 }, compatibility);
    TestVectorType<dm::uint2>({ "uint2", ConsoleVariableFlags::Uint2, VariableType::TYPE_UINT2,
        &ConsoleVariable::AssignUint2, &Variable::GetUint2, &Variable::SetUint2, &Variable::IsUint2 }, compatibility);
    TestVectorType<dm::uint3>({ "uint3", ConsoleVariableFlags::Uint3, VariableType::TYPE_UINT3,
        &ConsoleVariable::AssignUint3, &Variable::GetUint3, &Variable::SetUint3, &Variable::IsUint3 }, compatibility);
    TestVectorType<dm::uint4>({ "uint4", ConsoleVariableFlags::Uint4, VariableType::TYPE_UINT4,
        &ConsoleVariable::AssignUint4, &Variable::GetUint4, &Variable::SetUint4, &Variable::IsUint4 }, compatibility);
}

void TestRangeEndpoints()
{
    ConsoleVariable floating("testVectorFractionalRange", "0.5", ConsoleVariableFlags::Float4, "", 0.25, 0.75);
    CHECK(dm::all(floating.GetFloat4() == dm::float4(0.5f, 0.25f, 0.25f, 0.25f)));
    CHECK(floating.AssignFloat4(dm::float4(-1.0f, 0.5f, 1.0f, 0.25f)));
    CHECK(dm::all(floating.GetFloat4() == dm::float4(0.25f, 0.5f, 0.75f, 0.25f)));
    CHECK(floating.ResetToDefault());
    CHECK(dm::all(floating.GetFloat4() == dm::float4(0.5f, 0.25f, 0.25f, 0.25f)));

    ConsoleVariable unsignedValue("testVectorUnsignedRange", "", ConsoleVariableFlags::Uint4, "", 2147483648.0, 4294967294.0);
    CHECK(dm::all(unsignedValue.GetUint4() == dm::uint4(2147483648u)));
    CHECK(unsignedValue.AssignUint4(dm::uint4(0u, 2147483648u, 4294967294u, 4294967295u)));
    CHECK(dm::all(unsignedValue.GetUint4() == dm::uint4(2147483648u, 2147483648u, 4294967294u, 4294967294u)));
    const VectorSnapshot<dm::uint4> snapshot(unsignedValue, &Variable::GetUint4);
    CHECK(!unsignedValue.Assign("0,1,2,4294967296"));
    snapshot.CheckUnchanged(unsignedValue);
}

void TestLegacyCoexistence(bool compatibility)
{
    auto& manager = ConsoleManager::Get();
    ConsoleVariable floating("testVectorSharedFloat", "1,2,3", ConsoleVariableFlags::Float3,
        "Modern float vector.", 0, 10);
    ConsoleVariable integer("testVectorSharedInt", "4,5", ConsoleVariableFlags::Int2,
        "Modern integer vector.", 0, 10);
    const auto originalRevision = manager.GetRegistryRevision();
    // Legacy handles can alias modern storage without replacing its declaration or default.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable: 4996)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
#endif
    cvarFloat3 floatAlias(floating.GetName().c_str(), "Ignored alias description.", dm::float3(99.0f), true);
    cvarInt2 intAlias(integer.GetName().c_str(), "Ignored alias description.", dm::int2(99), true);
    CHECK(&floatAlias == &floating && &intAlias == &integer);
    CHECK(manager.GetRegistryRevision() == originalRevision);
    CHECK(dm::all(floatAlias.GetValue() == dm::float3(1.0f, 2.0f, 3.0f)));
    CHECK(dm::all(intAlias.GetValue() == dm::int2(4, 5)));
    CHECK(!floating.GetState().read_only && !integer.GetState().read_only);
    CHECK(floating.GetDescription() == "Modern float vector." && integer.GetDescription() == "Modern integer vector.");
    floatAlias = dm::float3(-1.0f, 6.0f, 99.0f);
    intAlias = dm::int2(-1, 99);
    CHECK(dm::all(floating.GetFloat3() == dm::float3(0.0f, 6.0f, 10.0f)));
    CHECK(dm::all(integer.GetInt2() == dm::int2(0, 10)));
    CHECK(floating.GetDefaultValueAsString() == "1,2,3" && integer.GetDefaultValueAsString() == "4,5");
    CHECK(donut::tests::ExecuteQueued("testVectorSharedFloat 7").status);
    CHECK(dm::all(floatAlias.GetValue() == dm::float3(7.0f, 0.0f, 0.0f)));
    CHECK(donut::tests::ExecuteQueued("reset testVectorSharedInt").status);
    CHECK(dm::all(intAlias.GetValue() == dm::int2(4, 5)));
    cvarFloat3 legacyFloat("testVectorLegacyFloat", "Existing float declaration.", dm::float3(1.0f));
    cvarInt2 legacyInt("testVectorLegacyInt", "Existing signed declaration.", dm::int2(1));
    CHECK(donut::tests::ExecuteQueued("testVectorLegacyFloat 2 3 4").status);
    CHECK(donut::tests::ExecuteQueued("testVectorLegacyInt 5 6").status);
    CHECK(dm::all(legacyFloat.GetValue() == dm::float3(2.0f, 3.0f, 4.0f)));
    CHECK(dm::all(legacyInt.GetValue() == dm::int2(5, 6)));
    if (compatibility)
    {
        CHECK(Interpreter().Execute("testVectorSharedFloat 8,9").status);
        CHECK(dm::all(floatAlias.GetValue() == dm::float3(8.0f, 9.0f, 0.0f)));
        CHECK(Interpreter().Execute("testVectorLegacyFloat 3 4 5").status);
        CHECK(dm::all(legacyFloat.GetValue() == dm::float3(3.0f, 4.0f, 5.0f)));
    }
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
}

void TestStartupAssignments()
{
    struct StartupCase
    {
        const char* name;
        ConsoleVariableFlags flags;
        const char* input;
        const char* expected;
    };
    const std::array<StartupCase, 9> cases =
    {{
        { "testVectorStartupFloat2", ConsoleVariableFlags::Float2, "10 10", "10,10" },
        { "testVectorStartupFloat3", ConsoleVariableFlags::Float3, "10,10", "10,10,0" },
        { "testVectorStartupFloat4", ConsoleVariableFlags::Float4, "10 10", "10,10,0,0" },
        { "testVectorStartupInt2", ConsoleVariableFlags::Int2, "-2147483648", "-2147483648,0" },
        { "testVectorStartupInt3", ConsoleVariableFlags::Int3, "10,10", "10,10,0" },
        { "testVectorStartupInt4", ConsoleVariableFlags::Int4, "", "0,0,0,0" },
        { "testVectorStartupUint2", ConsoleVariableFlags::Uint2, "4294967295", "4294967295,0" },
        { "testVectorStartupUint3", ConsoleVariableFlags::Uint3, " \t ", "0,0,0" },
        { "testVectorStartupUint4", ConsoleVariableFlags::Uint4, "10,10", "10,10,0,0" }
    }};
    auto& manager = ConsoleManager::Get();
    std::vector<std::unique_ptr<ConsoleVariable>> variables;
    std::vector<std::string> arguments;
    size_t callbacks = 0;
    for (const auto& entry : cases)
    {
        auto variable = std::make_unique<ConsoleVariable>(entry.name, "9",
            entry.flags | ConsoleVariableFlags::InitializationOnly);
        variable->SetOnChangeCallback([&](Variable& changed)
        {
            CHECK(manager.IsApplyingStartupArguments());
            CHECK(changed.WasSetFromCommandLine() && changed.GetState().setby == VariableState::DonutCommandLine);
            ++callbacks;
        });
        variables.push_back(std::move(variable));
        arguments.push_back("+" + std::string(entry.name));
        arguments.push_back(entry.input);
    }
    const auto flags = ConsoleVariableFlags::Float4 | ConsoleVariableFlags::InitializationOnly;
    ConsoleVariable noOp("testVectorStartupNoOp", "1,2", flags);
    ConsoleVariable clamped("testVectorStartupClamped", "2", flags, "", 2, 6);
    ConsoleVariable invalid("testVectorStartupInvalid", "3", flags);
    ConsoleVariable missing("testVectorStartupMissing", "4", flags);
    ConsoleVariable protectedValue("testVectorStartupProtected", "5", flags | ConsoleVariableFlags::ReadOnly);
    ConsoleVariable following("testVectorStartupFollowing", "0", ConsoleVariableFlags::Integer);
    ConsoleVariable fromFile("testVectorStartupFile", "1", ConsoleVariableFlags::Uint4 | ConsoleVariableFlags::InitializationOnly);
    size_t noOpCallbacks = 0;
    noOp.SetOnChangeCallback([&](Variable&)
    {
        ++noOpCallbacks;
    });
    clamped.SetOnChangeCallback([&](Variable&)
    {
        ++noOpCallbacks;
    });
    TemporaryCommandFile file("set testVectorStartupFile 4294967295 8\ntestVectorStartupFile\n");
    arguments.insert(arguments.end(), { "+testVectorStartupNoOp", "+01, 2",
        "+testVectorStartupClamped", "", "+testVectorStartupInvalid", "1,invalid",
        "+testVectorStartupProtected", "", "+testVectorStartupMissing",
        "+testVectorStartupFollowing", "12", "+execute", file.GetPath() });
    std::string diagnostic;
    std::string output;
    CHECK(manager.ApplyStartupArguments(arguments, &diagnostic, &output));
    CHECK(callbacks == cases.size());
    for (size_t index = 0; index < cases.size(); ++index)
    {
        CHECK(variables[index]->GetString() == cases[index].expected);
        CHECK(variables[index]->WasSetFromCommandLine() && variables[index]->IsModified());
        CHECK(variables[index]->GetState().setby == VariableState::DonutCommandLine);
    }
    CHECK(noOp.GetString() == "1,2,0,0" && clamped.GetString() == "2,2,2,2");
    CHECK(noOp.WasSetFromCommandLine() && clamped.WasSetFromCommandLine());
    CHECK(!noOp.IsModified() && !clamped.IsModified() && noOpCallbacks == 0);
    CHECK(noOp.GetState().setby == VariableState::DonutCode && clamped.GetState().setby == VariableState::DonutCode);
    CHECK(invalid.GetString() == "3,0,0,0" && !invalid.WasSetFromCommandLine());
    CHECK(missing.GetString() == "4,0,0,0" && !missing.WasSetFromCommandLine());
    CHECK(protectedValue.GetString() == "5,0,0,0" && !protectedValue.WasSetFromCommandLine());
    CHECK(diagnostic.find(invalid.GetName()) != std::string::npos);
    CHECK(diagnostic.find(missing.GetName()) != std::string::npos);
    CHECK(diagnostic.find(protectedValue.GetName()) != std::string::npos);
    CHECK(following.GetInteger() == 12 && following.WasSetFromCommandLine());
    CHECK(fromFile.GetString() == "4294967295,8,0,0" && fromFile.WasSetFromCommandLine());
    CHECK(output.find("4294967295,8,0,0 (uint4)") != std::string::npos);
    const VectorSnapshot<dm::float4> snapshot(noOp, &Variable::GetFloat4);
    CHECK(!noOp.Assign(""));
    CHECK(!noOp.AssignFloat4(dm::float4::zero(), VariableState::DonutCommandLine));
    CHECK(!noOp.ResetToDefault(VariableState::DonutConsole));
    const auto rejected = donut::tests::ExecuteQueued("testVectorStartupNoOp 9");
    CHECK(!rejected.status && rejected.output.find("initialization-only") != std::string::npos);
    snapshot.CheckUnchanged(noOp);
}
}

int main(int argumentCount, char** arguments)
{
    std::vector<std::string> logs;
    donut::log::SetCallback([&](donut::log::Severity, const char* text)
    {
        logs.emplace_back(text);
    });
    int exitCode = 0;
    try
    {
        CHECK(argumentCount <= 2);
        const std::string scenario = argumentCount == 2 ? arguments[1] : "queued";
        CHECK(scenario == "queued" || scenario == "compatibility"
            || scenario == "startup" || scenario == "startup-compatibility");
        const bool compatibility = scenario == "compatibility" || scenario == "startup-compatibility";
        auto& manager = ConsoleManager::Get();
        CHECK(manager.InitializeProcessingThread());
        CHECK(manager.SetExecutionModeDefault(compatibility ? ConsoleExecutionMode::Compatibility : ConsoleExecutionMode::Queued));
        if (scenario == "startup" || scenario == "startup-compatibility")
        {
            TestStartupAssignments();
        }
        else
        {
            TestAllVectorTypes(compatibility);
            TestRangeEndpoints();
            TestLegacyCoexistence(compatibility);
        }
        CHECK(logs.empty());
    }
    catch (const std::exception& error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        exitCode = 1;
    }
    donut::log::ResetCallback();
    return exitCode;
}
