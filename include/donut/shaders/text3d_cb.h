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

#ifndef TEXT3D_CB_H
#define TEXT3D_CB_H

// Shader variants (see render::Text3DPass::Format)
#define TEXT3D_FORMAT_STRING 0
#define TEXT3D_FORMAT_UINT32 1
#define TEXT3D_FORMAT_INT32  2
#define TEXT3D_FORMAT_FP32   3

#ifdef __cplusplus
    constexpr int Text3D_StringsPerGroup = 32;
    constexpr int Text3D_MaxChars = 32;
    constexpr int Text3D_MaxVerts = Text3D_MaxChars * 4;
    constexpr int Text3D_MaxPrims = Text3D_MaxChars * 2;
    constexpr int Text3D_GlyphCount = 256;
    constexpr float Text3D_MinSeparationPx = 50.0f;
    constexpr int Text3DGlyphFlags_Visible = 1;
    constexpr int Text3DGlyphFlags_Colored = 2;
#else
    static const int Text3D_StringsPerGroup = 32;
    static const int Text3D_MaxChars = 32;
    static const int Text3D_MaxVerts = Text3D_MaxChars * 4;
    static const int Text3D_MaxPrims = Text3D_MaxChars * 2;
    static const int Text3D_GlyphCount = 256;
    static const float Text3D_MinSeparationPx = 50.0;
    static const int Text3DGlyphFlags_Visible = 1;
    static const int Text3DGlyphFlags_Colored = 2;
#endif

struct Text3DGlyph
{
    float u0, v0, u1, v1; // atlas UVs (normalized)
    float x0, y0, x1, y1; // pixel-space rect, baseline-left origin
    float advanceX;
    uint  flags;
    uint  pad0, pad1;
};

struct Text3DFontInfo
{
    float pixelSize;
    float ascent;
    float descent;
    float lineHeight;

    float maxAdvance; // conservative per-font extents used to build the per-string cull AABB
    float maxAscent;
    float maxDescent;
    float pad0;

    Text3DGlyph glyphs[Text3D_GlyphCount];
};

struct Text3DConstants
{
    float4 color;

    float scale;
    uint  numStrings;
    float separation;
    uint  pickPass;
};

#endif // TEXT3D_CB_H
