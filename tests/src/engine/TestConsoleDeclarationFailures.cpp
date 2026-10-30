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

#include <cstdio>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

using namespace donut::engine;
using namespace donut::engine::console;

namespace
{
ConsoleVariable g_validVariable("testDeclarationVariable", "7", ConsoleVariableFlags::Integer);
ScopedCommandRegistration g_validCommand("testDeclarationCommand", "Valid static command.",
    [](const Command::Args&)
    {
        return Command::Result{ true, "valid" };
    });
cvarInt g_validLegacy("testDeclarationLegacy", "Valid static legacy variable.", 3);

struct RangeDeclaration
{
    const char* scenario;
    ConsoleVariableFlags flags;
    std::optional<double> minimum;
    std::optional<double> maximum;
    const char* value;
};

void RunDeclaration(std::string_view scenario)
{
    if (scenario == "valid")
    {
        return;
    }
    if (scenario == "duplicate-variable")
    {
        ConsoleVariable invalid("testDeclarationVariable", "0", ConsoleVariableFlags::Integer);
    }
    else if (scenario == "no-type")
    {
        ConsoleVariable invalid("testInvalidDeclaration", "0", ConsoleVariableFlags::None);
    }
    else if (scenario == "multiple-types")
    {
        ConsoleVariable invalid("testInvalidDeclaration", "0", ConsoleVariableFlags::Integer | ConsoleVariableFlags::Float);
    }
    else if (scenario == "unsupported-flags")
    {
        ConsoleVariable invalid("testInvalidDeclaration", "0", ConsoleVariableFlags::Integer | static_cast<ConsoleVariableFlags>(1u << 31));
    }
    else if (scenario == "invalid-default")
    {
        ConsoleVariable invalid("testInvalidDeclaration", "invalid", ConsoleVariableFlags::Integer);
    }
    else if (scenario == "null-default")
    {
        ConsoleVariable invalid("testInvalidDeclaration", nullptr, ConsoleVariableFlags::Integer);
    }
    else if (scenario == "invalid-name")
    {
        ConsoleVariable invalid("name with spaces", "0", ConsoleVariableFlags::Integer);
    }
    else if (scenario == "empty-name" || scenario == "null-name")
    {
        ConsoleVariable invalid(scenario == "null-name" ? nullptr : "", "0", ConsoleVariableFlags::Integer);
    }
    else if (scenario == "built-in-name")
    {
        ConsoleVariable invalid("help", "0", ConsoleVariableFlags::Integer);
    }
    else if (scenario == "legacy-type")
    {
        cvarFloat invalid("testDeclarationVariable", "", 1.0f);
    }
    else if (scenario == "legacy-command")
    {
        cvarInt invalid("testDeclarationCommand", "", 1);
    }
    else if (scenario == "legacy-invalid-name")
    {
        cvarInt invalid("name with spaces", "", 1);
    }
    else if (scenario == "legacy-empty-name" || scenario == "legacy-null-name")
    {
        cvarInt invalid(scenario == "legacy-null-name" ? nullptr : "", "", 1);
    }
    else if (scenario == "duplicate-command" || scenario == "invalid-command")
    {
        ScopedCommandRegistration invalid(scenario == "duplicate-command" ? "testDeclarationCommand" : "name with spaces", "",
            [](const Command::Args&)
            {
                return Command::Result{ true, {} };
            });
    }
    else if (scenario == "missing-callback")
    {
        ScopedCommandRegistration invalid("testInvalidDeclaration", "", {});
    }
    else if (scenario == "adopt-conflict")
    {
        auto variable = std::make_unique<ConsoleVariable>("testAdoptDeclaration", "1", ConsoleVariableFlags::Integer);
        ConsoleManager::Get().UnregisterVariable(*variable);
        ConsoleManager::Get().AdoptVariable(std::move(variable), "help");
    }
    else
    {
        const double infinity = std::numeric_limits<double>::infinity();
        const double notANumber = std::numeric_limits<double>::quiet_NaN();
        const double integerMinimum = std::numeric_limits<int>::min();
        const double integerMaximum = std::numeric_limits<int>::max();
        const double unsignedMaximum = std::numeric_limits<uint32_t>::max();
        const double floatMaximum = std::numeric_limits<float>::max();
        const double smallestDouble = std::numeric_limits<double>::denorm_min();
        const RangeDeclaration ranges[] =
        {
            { "range-integer-reversed", ConsoleVariableFlags::Integer, 1, -1, "0" },
            { "range-int2-invalid-value", ConsoleVariableFlags::Int2, std::nullopt, std::nullopt, "1,2,3" },
            { "range-int3-invalid-value", ConsoleVariableFlags::Int3, std::nullopt, std::nullopt, "1,,3" },
            { "range-int4-invalid-value", ConsoleVariableFlags::Int4, std::nullopt, std::nullopt, "1 2 3 2147483648" },
            { "range-uint2-invalid-value", ConsoleVariableFlags::Uint2, std::nullopt, std::nullopt, "1,-1" },
            { "range-uint3-invalid-value", ConsoleVariableFlags::Uint3, std::nullopt, std::nullopt, "1,2,4294967296" },
            { "range-uint4-invalid-value", ConsoleVariableFlags::Uint4, std::nullopt, std::nullopt, "1,2,3,4.5" },
            { "range-float2-invalid-value", ConsoleVariableFlags::Float2, std::nullopt, std::nullopt, "1,nan" },
            { "range-float3-invalid-value", ConsoleVariableFlags::Float3, std::nullopt, std::nullopt, "1,2,inf" },
            { "range-float4-invalid-value", ConsoleVariableFlags::Float4, std::nullopt, std::nullopt, "1,2,3,1e999" },
            { "range-int2-fractional-min", ConsoleVariableFlags::Int2, 0.5, std::nullopt, "0,0" },
            { "range-int4-overflow-max", ConsoleVariableFlags::Int4, std::nullopt, integerMaximum + 1, "" },
            { "range-uint2-negative-min", ConsoleVariableFlags::Uint2, -1, std::nullopt, "0,0" },
            { "range-uint4-fractional-max", ConsoleVariableFlags::Uint4, std::nullopt, 1.5, "" },
            { "range-float2-overflow-min", ConsoleVariableFlags::Float2, -floatMaximum * 2, std::nullopt, "0,0" },
            { "range-float4-underflow-max", ConsoleVariableFlags::Float4, std::nullopt, smallestDouble, "" },
            { "range-uint-reversed", ConsoleVariableFlags::UnsignedInteger, 2, 1, "1" },
            { "range-uint-negative-min", ConsoleVariableFlags::UnsignedInteger, -1, std::nullopt, "0" },
            { "range-uint-negative-max", ConsoleVariableFlags::UnsignedInteger, std::nullopt, -1, "0" },
            { "range-uint-fractional-min", ConsoleVariableFlags::UnsignedInteger, 0.5, std::nullopt, "0" },
            { "range-uint-fractional-max", ConsoleVariableFlags::UnsignedInteger, std::nullopt, 1.5, "0" },
            { "range-uint-overflow-min", ConsoleVariableFlags::UnsignedInteger, unsignedMaximum + 1, std::nullopt, "0" },
            { "range-uint-overflow-max", ConsoleVariableFlags::UnsignedInteger, std::nullopt, unsignedMaximum + 1, "0" },
            { "range-uint-infinite-min", ConsoleVariableFlags::UnsignedInteger, infinity, std::nullopt, "0" },
            { "range-uint-infinite-max", ConsoleVariableFlags::UnsignedInteger, std::nullopt, infinity, "0" },
            { "range-uint-nan-min", ConsoleVariableFlags::UnsignedInteger, notANumber, std::nullopt, "0" },
            { "range-uint-nan-max", ConsoleVariableFlags::UnsignedInteger, std::nullopt, notANumber, "0" },
            { "range-uint-negative-value", ConsoleVariableFlags::UnsignedInteger, 0, 10, "-1" },
            { "range-uint-overflow-value", ConsoleVariableFlags::UnsignedInteger, 0, 10, "4294967296" },
            { "range-uint-fractional-value", ConsoleVariableFlags::UnsignedInteger, 0, 10, "1.5" },
            { "range-integer-infinite-min", ConsoleVariableFlags::Integer, -infinity, 1, "0" },
            { "range-integer-infinite-max", ConsoleVariableFlags::Integer, 0, infinity, "0" },
            { "range-integer-nan-min", ConsoleVariableFlags::Integer, notANumber, 1, "0" },
            { "range-integer-nan-max", ConsoleVariableFlags::Integer, 0, notANumber, "0" },
            { "range-integer-invalid-value", ConsoleVariableFlags::Integer, -1, 1, "invalid" },
            { "range-float-reversed", ConsoleVariableFlags::Float, 1, -1, "0" },
            { "range-float-infinite-min", ConsoleVariableFlags::Float, -infinity, 1, "0" },
            { "range-float-infinite-max", ConsoleVariableFlags::Float, 0, infinity, "0" },
            { "range-float-nan-min", ConsoleVariableFlags::Float, notANumber, 1, "0" },
            { "range-float-nan-max", ConsoleVariableFlags::Float, 0, notANumber, "0" },
            { "range-float-invalid-value", ConsoleVariableFlags::Float, -1, 1, "invalid" },
            { "range-string-bounds", ConsoleVariableFlags::String, 0, 1, "0" },
            { "range-boolean-bounds", ConsoleVariableFlags::Boolean, 0, 1, "0" },
            { "range-integer-fractional-min", ConsoleVariableFlags::Integer, -0.5, 1, "0" },
            { "range-integer-fractional-max", ConsoleVariableFlags::Integer, 0, 1.5, "0" },
            { "range-integer-overflow-min", ConsoleVariableFlags::Integer, integerMinimum - 1, 0, "0" },
            { "range-integer-overflow-max", ConsoleVariableFlags::Integer, 0, integerMaximum + 1, "0" },
            { "range-integer-overflow-value", ConsoleVariableFlags::Integer, -1, 1, "2147483648" },
            { "range-float-overflow-min", ConsoleVariableFlags::Float, -floatMaximum * 2, 0, "0" },
            { "range-float-overflow-max", ConsoleVariableFlags::Float, 0, floatMaximum * 2, "0" },
            { "range-float-reversed-rounded", ConsoleVariableFlags::Float, 1.0 + std::numeric_limits<double>::epsilon(), 1.0, "0" },
            { "range-float-underflow-min", ConsoleVariableFlags::Float, -smallestDouble, 1, "0" },
            { "range-float-underflow-max", ConsoleVariableFlags::Float, 0, smallestDouble, "0" },
            { "range-float-overflow-value", ConsoleVariableFlags::Float, -1, 1, "1e999" },
            { "range-integer-only-min-negative-infinity", ConsoleVariableFlags::Integer, -infinity, std::nullopt, "0" },
            { "range-integer-only-max-negative-infinity", ConsoleVariableFlags::Integer, std::nullopt, -infinity, "0" },
            { "range-integer-only-min-infinity", ConsoleVariableFlags::Integer, infinity, std::nullopt, "0" },
            { "range-integer-only-max-infinity", ConsoleVariableFlags::Integer, std::nullopt, infinity, "0" },
            { "range-integer-only-min-nan", ConsoleVariableFlags::Integer, notANumber, std::nullopt, "0" },
            { "range-integer-only-max-nan", ConsoleVariableFlags::Integer, std::nullopt, notANumber, "0" },
            { "range-float-only-min-negative-infinity", ConsoleVariableFlags::Float, -infinity, std::nullopt, "0" },
            { "range-float-only-max-negative-infinity", ConsoleVariableFlags::Float, std::nullopt, -infinity, "0" },
            { "range-float-only-min-infinity", ConsoleVariableFlags::Float, infinity, std::nullopt, "0" },
            { "range-float-only-max-infinity", ConsoleVariableFlags::Float, std::nullopt, infinity, "0" },
            { "range-float-only-min-nan", ConsoleVariableFlags::Float, notANumber, std::nullopt, "0" },
            { "range-float-only-max-nan", ConsoleVariableFlags::Float, std::nullopt, notANumber, "0" },
            { "range-integer-only-min-negative-fraction", ConsoleVariableFlags::Integer, -0.5, std::nullopt, "0" },
            { "range-integer-only-max-negative-fraction", ConsoleVariableFlags::Integer, std::nullopt, -0.5, "0" },
            { "range-integer-only-min-fraction", ConsoleVariableFlags::Integer, 0.5, std::nullopt, "0" },
            { "range-integer-only-max-fraction", ConsoleVariableFlags::Integer, std::nullopt, 0.5, "0" },
            { "range-integer-only-min-underflow", ConsoleVariableFlags::Integer, integerMinimum - 1, std::nullopt, "0" },
            { "range-integer-only-max-underflow", ConsoleVariableFlags::Integer, std::nullopt, integerMinimum - 1, "0" },
            { "range-integer-only-min-overflow", ConsoleVariableFlags::Integer, integerMaximum + 1, std::nullopt, "0" },
            { "range-integer-only-max-overflow", ConsoleVariableFlags::Integer, std::nullopt, integerMaximum + 1, "0" },
            { "range-float-only-min-negative-overflow", ConsoleVariableFlags::Float, -floatMaximum * 2, std::nullopt, "0" },
            { "range-float-only-max-negative-overflow", ConsoleVariableFlags::Float, std::nullopt, -floatMaximum * 2, "0" },
            { "range-float-only-min-overflow", ConsoleVariableFlags::Float, floatMaximum * 2, std::nullopt, "0" },
            { "range-float-only-max-overflow", ConsoleVariableFlags::Float, std::nullopt, floatMaximum * 2, "0" },
            { "range-float-only-min-negative-underflow", ConsoleVariableFlags::Float, -smallestDouble, std::nullopt, "0" },
            { "range-float-only-max-negative-underflow", ConsoleVariableFlags::Float, std::nullopt, -smallestDouble, "0" },
            { "range-float-only-min-underflow", ConsoleVariableFlags::Float, smallestDouble, std::nullopt, "0" },
            { "range-float-only-max-underflow", ConsoleVariableFlags::Float, std::nullopt, smallestDouble, "0" },
            { "range-string-only-min", ConsoleVariableFlags::String, 0, std::nullopt, "0" },
            { "range-string-only-max", ConsoleVariableFlags::String, std::nullopt, 0, "0" },
            { "range-boolean-only-min", ConsoleVariableFlags::Boolean, 0, std::nullopt, "0" },
            { "range-boolean-only-max", ConsoleVariableFlags::Boolean, std::nullopt, 0, "0" },
            { "range-integer-one-bound-overflow-value", ConsoleVariableFlags::Integer, std::nullopt, 10, "2147483648" },
            { "range-float-one-bound-overflow-value", ConsoleVariableFlags::Float, 0, std::nullopt, "1e999" },
        };
        for (const auto& range : ranges)
        {
            if (scenario == range.scenario)
            {
                ConsoleVariable invalid("testInvalidRangeDeclaration", range.value, range.flags, "", range.minimum, range.maximum);
                return;
            }
        }
        std::fprintf(stderr, "Unknown declaration test scenario: %.*s\n", static_cast<int>(scenario.size()), scenario.data());
    }
}

class StaticDeclarationProbe
{
public:
    StaticDeclarationProbe()
    {
#ifdef _WIN32
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
#ifdef _MSC_VER
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
        const char* selected = std::getenv("DONUT_CONSOLE_DECLARATION_CASE");
        RunDeclaration(selected ? selected : "valid");
    }
};

StaticDeclarationProbe g_staticDeclarationProbe;
}

int main()
{
    std::puts("declaration fixture reached main");
    std::fflush(stdout);
    auto& manager = ConsoleManager::Get();
    if (!g_validVariable.IsRegistered() || g_validVariable.GetInteger() != 7 || !g_validCommand
        || g_validLegacy.GetValue() != 3)
    {
        return 1;
    }
    const auto revision = manager.GetRegistryRevision();
    std::string diagnostic;
    if (manager.RegisterCommand({ "checkedMissingCallback", "", {} }, &diagnostic) || diagnostic.empty())
    {
        return 1;
    }
    auto rejected = manager.RegisterScopedCommand({ "testDeclarationCommand", "",
        [](const Command::Args&)
        {
            return Command::Result{ true, {} };
        } }, &diagnostic);
    if (rejected || diagnostic.empty())
    {
        return 1;
    }
    if (manager.RegisterVariable(g_validVariable, "checkedDuplicateVariable", &diagnostic) || diagnostic.empty())
    {
        return 1;
    }
    return manager.GetRegistryRevision() == revision && manager.FindVariable("testDeclarationVariable") == &g_validVariable ? 0 : 1;
}