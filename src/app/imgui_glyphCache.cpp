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

#include <donut/app/imgui_glyphCache.h>
#include <donut/render/Text3DPass.h>

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>

#include <donut/core/math/math.h>
using namespace donut::math;

#include <donut/shaders/text3d_cb.h>

using namespace donut::app;

// Use ImGui's atlas texture instead copying it ; ImGui / Donut generally do not re-rasterize
// fonts, so there should be no need to cache a copy in theory
static constexpr bool reuseImGuiAtlas = true;

namespace
{
    constexpr uint16_t c_firstChar = 32;
    constexpr uint16_t c_lastChar = 255;

    void copyGlyph(const ImFontGlyph& src, Text3DGlyph& dst)
    {
        dst.u0 = src.U0; dst.v0 = src.V0; dst.u1 = src.U1; dst.v1 = src.V1;
        dst.x0 = src.X0; dst.y0 = src.Y0; dst.x1 = src.X1; dst.y1 = src.Y1;
        dst.advanceX = src.AdvanceX;
        dst.flags = (src.Visible ? Text3DGlyphFlags_Visible : 0u)
                  | (src.Colored ? Text3DGlyphFlags_Colored : 0u);
    }
}

void ImGui_GlyphCache::Snapshot(ImFont* font, float pixelSize, const void* pixels, int width, int height, nvrhi::ICommandList* commandList)
{
    ImFontBaked* baked = font->GetFontBaked(pixelSize);
    if (!baked)
        return;

    // prevent GC of our baked size
    font->Flags |= ImFontFlags_LockBakedSizes;

    Text3DFontInfo info = {};
    info.pixelSize = pixelSize;
    info.ascent = baked->Ascent;
    info.descent = baked->Descent;
    info.lineHeight = baked->Size;

    // ImGui glyph convention: y grows down, y0 is the top edge (typically <= 0),
    // y1 the bottom edge (>= 0 for descenders). The mesh shader flips y to NDC-up,
    // so the extent above baseline is -y0 and below is y1.
    info.maxAdvance = 0.f;
    info.maxAscent = info.ascent;
    info.maxDescent = info.descent;
    for (uint16_t cp = c_firstChar; cp <= c_lastChar; ++cp)
    {
        if (const ImFontGlyph* glyph = baked->FindGlyphNoFallback((ImWchar)cp))
        {
            copyGlyph(*glyph, info.glyphs[cp]);
            info.maxAdvance = std::max(info.maxAdvance, glyph->AdvanceX);
            info.maxAscent = std::max(info.maxAscent, -glyph->Y0);
            info.maxDescent = std::max(info.maxDescent, glyph->Y1);
        }
    }

    // normally, we should not need to make a copy of ImGui's font texture, but
    // there is no explicit contract with ImGui
    if constexpr (!reuseImGuiAtlas)
    {
        if (!m_atlasTexture || m_texWidth != width || m_texHeight != height)
        {
            nvrhi::TextureDesc desc;
            desc.width = uint32_t(width);
            desc.height = uint32_t(height);
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.debugName = "ImGui_GlyphCache/Atlas";
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            m_atlasTexture = m_device->createTexture(desc);
        }
        commandList->writeTexture(m_atlasTexture, 0, 0, pixels, width * 4);
    }

    if (!m_constantBuffer)
    {
        nvrhi::BufferDesc desc;
        desc.byteSize = sizeof(Text3DFontInfo);
        desc.isConstantBuffer = true;
        desc.debugName = "ImGui_GlyphCache/FontInfo";
        desc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        desc.keepInitialState = true;
        m_constantBuffer = m_device->createBuffer(desc);
    }
    commandList->writeBuffer(m_constantBuffer, &info, sizeof(info));

    m_font = font;
    m_pixelSize = pixelSize;
    m_lastPixels = pixels;
    m_texWidth = width;
    m_texHeight = height;
}

bool ImGui_GlyphCache::Update(nvrhi::ICommandList* commandList, ImFont* font, float pixelSize)
{
    if (!font || pixelSize <= 0.f)
        return false;

    ImFontBaked* baked = font->GetFontBaked(pixelSize);
    if (!baked)
        return false;

    // force the whole printable Latin-1 range to be baked into the atlas
    for (uint16_t cp = c_firstChar; cp <= c_lastChar; ++cp)
        baked->FindGlyph((ImWchar)cp);

    // retrieve the atlas pixels now that all the glyphs have been rasterized
    unsigned char* pixels = nullptr; int width = 0, height = 0;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    if (!pixels || width <= 0 || height <= 0)
        return false;

    bool resnapshot = !m_constantBuffer
        || font != m_font
        || pixelSize != m_pixelSize
        || pixels != m_lastPixels
        || width != m_texWidth
        || height != m_texHeight;

    if (resnapshot)
        Snapshot(font, pixelSize, pixels, width, height, commandList);

    return m_constantBuffer != nullptr && AtlasTexture() != nullptr;
}

nvrhi::ITexture* ImGui_GlyphCache::AtlasTexture() const
{
    if constexpr (reuseImGuiAtlas)
        return (nvrhi::ITexture*)ImGui::GetIO().Fonts->TexRef.GetTexID();
    else
        return m_atlasTexture;
}

donut::render::Text3DGlyphResources ImGui_GlyphCache::GetGlyphResources() const
{
    donut::render::Text3DGlyphResources resources;
    resources.fontInfo = m_constantBuffer;
    resources.fontAtlas = AtlasTexture();
    return resources;
}
