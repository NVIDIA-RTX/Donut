/*
* Copyright (c) 2014-2025, NVIDIA CORPORATION. All rights reserved.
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

// Mesh-shader renderer for 3D billboard strings.
// - 1 AS culls Text3D_StringsPerGroup strings and dispatches 1 MS per surviving string
// - Each MS emits up to Text3D_MaxChars glyph quads.

#pragma pack_matrix(row_major)

#include <donut/shaders/view_cb.h>
#include <donut/shaders/text3d_cb.h>

ConstantBuffer<PlanarViewConstants> g_View : register(b0);
ConstantBuffer<Text3DConstants> g_Const : register(b1);
ConstantBuffer<Text3DFontInfo> g_Font : register(b2);

StructuredBuffer<uint> g_StringPool : register(t0);
StructuredBuffer<float4> g_Positions : register(t1);

Texture2D g_FontAtlas : register(t2);
SamplerState g_Sampler : register(s0);

struct Payload
{
    uint baseStringId;
    uint cullMask;
};

struct Vertex
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

uint fetchChar(uint wordOffset, uint charIndex)
{
    uint w = g_StringPool[wordOffset + (charIndex >> 2u)];
    return (w >> ((charIndex & 3u) * 8u)) & 0xFFu;
}

uint decLength(uint v)
{
    uint len = 1u;
    if (v >= 10u) len = 2u;
    if (v >= 100u) len = 3u;
    if (v >= 1000u) len = 4u;
    if (v >= 10000u) len = 5u;
    if (v >= 100000u) len = 6u;
    if (v >= 1000000u) len = 7u;
    if (v >= 10000000u) len = 8u;
    if (v >= 100000000u) len = 9u;
    if (v >= 1000000000u) len = 10u;
    return len;
}

// digit at position tid (0 = most significant) of a value with `len` digits
uint decDigit(uint v, uint tid, uint len)
{
    const uint pow10[10] = { 1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u, 100000000u, 1000000000u };
    return (v / pow10[len - 1u - tid]) % 10u;
}

// %g-style formatter with 6 significant digits (mostly matching libc %g). pow(10, e10)
// is computed in fp32, so accuracy degrades near the edges of the range (|x| outside ~[1e-30, 1e30]).
struct Fp32Descriptor
{
    uint len;
    uint neg;
    uint mantissa; // 6-sig-digit mantissa in [100000, 999999]
    int  e10;
    uint kind; // 0 normal-fixed, 1 normal-sci, 2 nan, 3 inf, 4 zero
    uint intDigits;
    uint fracKept;
};

Fp32Descriptor fp32ComputeLayout(float v)
{
    Fp32Descriptor desc;
    desc.len = 0u;
    desc.mantissa = 0u;
    desc.e10 = 0;
    desc.kind = 0u;
    desc.neg = 0u;
    desc.intDigits = 0u;
    desc.fracKept = 0u;

    if (isnan(v))
    {
        desc.kind = 2u;
        desc.len = 3u;
        return desc;
    }
    if (isinf(v))
    {
        desc.kind = 3u;
        desc.neg = (v < 0.0) ? 1u : 0u;
        desc.len = 3u + desc.neg;
        return desc;
    }
    if (v == 0.0)
    {
        desc.kind = 4u;
        desc.len = 1u;
        return desc;
    }

    desc.neg = (v < 0.0) ? 1u : 0u;
    float av = abs(v);

    int e10 = int(floor(log2(av) * 0.30102999566));

    float p = pow(10.0, float(e10));

    if (av >= p * 10.0)
    {
        e10 += 1;
        p *= 10.0;
    }
    else if (av < p)
    {
        e10 -= 1;
        p *= 0.1;
    }

    float m = av / p; // [1, 10)

    uint mantissa = uint(m * 100000.0 + 0.5);
    if (mantissa >= 1000000u)
    {
        mantissa /= 10u;
        e10 += 1;
    }
    desc.mantissa = mantissa;
    desc.e10 = e10;

    // %g cutoff: fixed for e10 in [-4, 5] (6 sig digits), scientific otherwise.
    if (e10 >= -4 && e10 <= 5)
    {
        desc.kind = 0u;
        desc.intDigits = uint(e10 >= 0 ? e10 + 1 : 1); // "0.xxx" has 1 int digit
        uint totalSig = 6u;
        uint fracMax = (e10 >= 0) ? (totalSig - desc.intDigits) : (uint(-e10 - 1) + totalSig);

        // trim trailing zeros from the fractional digits
        uint trail = mantissa;
        uint zeros = 0u;
        for (uint i = 0u; i < 6u; ++i)
        {
            if (trail % 10u == 0u)
            {
                trail /= 10u;
                zeros += 1u;
            }
            else
                break;
        }

        uint drop = min(zeros, fracMax);
        uint fracKept = fracMax - drop;
        desc.fracKept = fracKept;
        desc.len = desc.neg + desc.intDigits + ((fracKept > 0u) ? (1u + fracKept) : 0u);
        return desc;
    }

    // scientific: trailing zeros in the mantissa are kept (matches %e, not %g)
    desc.kind = 1u;
    int absE = (e10 < 0) ? -e10 : e10;
    uint expDigits = (absE >= 100) ? 3u : 2u;
    desc.len = desc.neg + 1u /*M*/ + 1u /*.*/ + 5u /*frac*/ + 1u /*e*/ + 1u /*sign*/ + expDigits;
    return desc;
}

uint fp32Char(Fp32Descriptor desc, uint tid)
{
    if (desc.kind == 2u) // "NaN"
    {
        const uint nanC[3] = { 78u, 97u, 78u };
        return (tid < 3u) ? nanC[tid] : 0u;
    }
    if (desc.kind == 3u) // "+/-Inf"
    {
        const uint infC[4] = { 45u, 73u, 110u, 102u };
        uint off = 1u - desc.neg;
        return (tid < desc.len) ? infC[tid + off] : 0u;
    }
    if (desc.kind == 4u) // "0"
        return (tid == 0u) ? 48u : 0u;

    if (desc.neg == 1u && tid == 0u)
        return 45u; // '-'

    uint pos = tid - desc.neg;

    if (desc.kind == 0u)
    {
        if (pos < desc.intDigits)
        {
            int e10Local = desc.e10;
            uint fracMax = (e10Local >= 0) ? (6u - desc.intDigits) : (uint(-e10Local - 1) + 6u);
            uint totalDigits = desc.intDigits + fracMax;

            if (e10Local < 0)
                return 48u; // "0" before the dot

            const uint pow10[10] = { 1u, 10u, 100u, 1000u, 10000u, 100000u, 1000000u, 10000000u, 100000000u, 1000000000u };
            return 48u + (desc.mantissa / pow10[totalDigits - 1u - pos]) % 10u;
        }
        if (pos == desc.intDigits)
            return (desc.fracKept > 0u) ? 46u /* '.' */ : 0u;

        // fractional digit
        uint fracPos = pos - desc.intDigits - 1u;
        if (fracPos >= desc.fracKept)
            return 0u;
        int e10Local = desc.e10;
        if (e10Local < 0)
        {
            uint leadingZeros = uint(-e10Local - 1);
            if (fracPos < leadingZeros)
                return 48u;
            uint mIdx = fracPos - leadingZeros;
            const uint pow10[6] = { 100000u, 10000u, 1000u, 100u, 10u, 1u };
            return 48u + (desc.mantissa / pow10[mIdx]) % 10u;
        }
        uint mIdx = desc.intDigits + fracPos;
        const uint pow10[6] = { 100000u, 10000u, 1000u, 100u, 10u, 1u };
        return 48u + (desc.mantissa / pow10[mIdx]) % 10u;
    }

    // scientific: M . DDDDD e [+/-] EE[E]
    if (pos == 0u)
        return 48u + (desc.mantissa / 100000u);
    if (pos == 1u)
        return 46u; // '.'
    if (pos >= 2u && pos <= 6u)
    {
        const uint pow10[5] = { 10000u, 1000u, 100u, 10u, 1u };
        return 48u + (desc.mantissa / pow10[pos - 2u]) % 10u;
    }
    if (pos == 7u)
        return 101u; // 'e'
    if (pos == 8u)
        return (desc.e10 < 0) ? 45u : 43u; // exponent sign
    uint absE = uint((desc.e10 < 0) ? -desc.e10 : desc.e10);
    uint ePos = pos - 9u;
    uint expDigits = desc.len - desc.neg - 9u;
    const uint pow10[3] = { 100u, 10u, 1u };
    return 48u + (absE / pow10[(3u - expDigits) + ePos]) % 10u;
}

// resolve the glyph code point and string length for `tid` from the payload
void resolveGlyph(float payloadW, uint tid, out uint cp, out uint len)
{
#if TEXT3D_FORMAT == TEXT3D_FORMAT_UINT32
    uint value = asuint(payloadW);
    len = decLength(value);
    cp = (tid < len) ? (48u + decDigit(value, tid, len)) : 0u;
#elif TEXT3D_FORMAT == TEXT3D_FORMAT_INT32
    int value = asint(payloadW);
    bool neg = (value < 0);
    uint mag = neg ? (0u - uint(value)) : uint(value);
    uint magLen = decLength(mag);
    len = magLen + (neg ? 1u : 0u);
    if (neg && tid == 0u)
        cp = 45u; // '-'
    else
    {
        uint pos = tid - (neg ? 1u : 0u);
        cp = (pos < magLen) ? (48u + decDigit(mag, pos, magLen)) : 0u;
    }
#elif TEXT3D_FORMAT == TEXT3D_FORMAT_FP32
    Fp32Descriptor desc = fp32ComputeLayout(payloadW);
    len = desc.len;
    cp = (tid < len) ? fp32Char(desc, tid) : 0u;
#else
    uint strOffset = asuint(payloadW);
    cp = fetchChar(strOffset, tid);
    uint4 nulMask = WaveActiveBallot(cp == 0u);
    len = firstbitlow(nulMask.x);
#endif
}

bool stringVisible(float3 posWS)
{
    float4 clip = mul(float4(posWS, 1.0), g_View.matWorldToClip);

    if (clip.w <= 0.0)
        return false;

    // density cull: screen-space separation between strings
    float pxPerWorld = g_View.matViewToClip[1][1] * abs(g_View.clipToWindowScale.y);
    float sepPx = g_Const.separation * pxPerWorld / clip.w;
    if (sepPx < Text3D_MinSeparationPx)
        return false;

    // frustum cull against a conservative per-string box (pixel space, y-down)
    float2 boxMin = float2(0.0, -g_Font.maxAscent);
    float2 boxMax = float2(float(Text3D_MaxChars) * g_Font.maxAdvance, g_Font.maxDescent);

    float2 pxToClip = g_View.windowToClipScale * g_Const.scale * clip.w;

    float2 ext0 = boxMin * pxToClip;
    float2 ext1 = boxMax * pxToClip;
    float2 lo = clip.xy + min(ext0, ext1);
    float2 hi = clip.xy + max(ext0, ext1);

    return (hi.x >= -clip.w) && (lo.x <= clip.w) && (hi.y >= -clip.w) && (lo.y <= clip.w);
}

groupshared Payload s_payload;

[numthreads(Text3D_StringsPerGroup, 1, 1)]
void main_as(uint groupId : SV_GroupID, uint lane : SV_GroupThreadID)
{
    uint strIdx = groupId * Text3D_StringsPerGroup + lane;

    bool valid = strIdx < g_Const.numStrings;
    bool visible = valid && stringVisible(g_Positions[strIdx].xyz);

    uint4 ballot = WaveActiveBallot(visible);
    uint count = countbits(ballot.x);

    if (WaveIsFirstLane())
    {
        s_payload.baseStringId = groupId * Text3D_StringsPerGroup;
        s_payload.cullMask = ballot.x; // group size <= 32
    }

    GroupMemoryBarrierWithGroupSync();

    DispatchMesh(count, 1, 1, s_payload);
}

[numthreads(Text3D_MaxChars, 1, 1)]
[outputtopology("triangle")]
void main_ms(
    uint slot : SV_GroupID,
    uint tid : SV_GroupThreadID,
    in payload Payload payload,
    out vertices Vertex o_verts[Text3D_MaxVerts],
    out indices uint3 o_tris[Text3D_MaxPrims])
{
    // map this mesh group (slot-th surviving string) back to its source lane
    uint bit = (payload.cullMask >> tid) & 1u;
    uint rank = WavePrefixSum(bit);
    uint4 winner = WaveActiveBallot((bit == 1u) && (rank == slot));
    uint srcLane = firstbitlow(winner.x);
    uint stringId = payload.baseStringId + srcLane;

    float4 posAndOff = g_Positions[stringId];
    float3 posWS = posAndOff.xyz;

    uint cp, len;
    resolveGlyph(posAndOff.w, tid, cp, len);

    Text3DGlyph g = g_Font.glyphs[cp];

    float myAdvance = (tid < len) ? g.advanceX : 0.0;
    float cursor = WavePrefixSum(myAdvance);

    float4 clipAnchor = mul(float4(posWS, 1.0), g_View.matWorldToClip);
    float2 pxToClip = g_View.windowToClipScale * g_Const.scale * clipAnchor.w;

    SetMeshOutputCounts(len * 4u, len * 2u);

    if (tid < len)
    {
        // glyph rect in pixel space relative to the baseline-left origin; ImGui y is
        // down-positive (y0 = top, y1 = bottom). windowToClipScale.y is negative, so
        // multiplying by pxToClip maps down-positive pixels to NDC y-down correctly.
        float xLeft = cursor + g.x0;
        float xRight = cursor + g.x1;
        float yTop = g.y0;
        float yBottom = g.y1;

        uint vbase = tid * 4u;

        o_verts[vbase + 0].position = clipAnchor + float4(float2(xLeft, yBottom) * pxToClip, 0.0, 0.0);
        o_verts[vbase + 1].position = clipAnchor + float4(float2(xRight, yBottom) * pxToClip, 0.0, 0.0);
        o_verts[vbase + 2].position = clipAnchor + float4(float2(xLeft, yTop) * pxToClip, 0.0, 0.0);
        o_verts[vbase + 3].position = clipAnchor + float4(float2(xRight, yTop) * pxToClip, 0.0, 0.0);

        o_verts[vbase + 0].uv = float2(g.u0, g.v1);
        o_verts[vbase + 1].uv = float2(g.u1, g.v1);
        o_verts[vbase + 2].uv = float2(g.u0, g.v0);
        o_verts[vbase + 3].uv = float2(g.u1, g.v0);

        uint pbase = tid * 2u;
        o_tris[pbase + 0] = uint3(vbase + 0, vbase + 1, vbase + 2);
        o_tris[pbase + 1] = uint3(vbase + 2, vbase + 1, vbase + 3);
    }
}

void main_ps(in Vertex i_vertex, out float4 o_color : SV_Target0)
{
    float alpha = g_FontAtlas.Sample(g_Sampler, i_vertex.uv).a;
    o_color = float4(g_Const.color.rgb, g_Const.color.a * alpha);
}
