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

#pragma once

#include <nvrhi/nvrhi.h>

struct ImFont;

namespace donut::render
{
    struct Text3DGlyphResources;
}

namespace donut::app
{
    // Snapshots an ImGui font (all printable Latin-1 characters)
    // - captures the rasterized texture
    // - populates Text3DFontInfo with glyphs info (constant buffer)
    // (see donut::render::Text3DPass)
    class ImGui_GlyphCache
    {
    public:

        ImGui_GlyphCache() = default;

        void Init(nvrhi::IDevice* device) { m_device = device; }

        // Must be called every frame with the same (font, pixelSize). 
        // Returns false until the atlas is ready to be used.
        bool Update(nvrhi::ICommandList* commandList, ImFont* font, float pixelSize);

        bool Empty() const { return m_constantBuffer == nullptr || AtlasTexture() == nullptr; }

        nvrhi::IBuffer* GetFontConstants() const { return m_constantBuffer; }
        nvrhi::ITexture* GetFontAtlas() const { return AtlasTexture(); }

        // bundled resources for donut::render::Text3DPass::Text3DParameters
        render::Text3DGlyphResources GetGlyphResources() const;

    private:
        void Snapshot(ImFont* font, float pixelSize, const void* pixels, int width, int height, nvrhi::ICommandList* commandList);

        nvrhi::ITexture* AtlasTexture() const;

        nvrhi::DeviceHandle m_device;
        nvrhi::BufferHandle m_constantBuffer;
        nvrhi::TextureHandle m_atlasTexture;

        ImFont* m_font = nullptr;
        float m_pixelSize = 0.f;
        const void* m_lastPixels = nullptr;
        int m_texWidth = 0;
        int m_texHeight = 0;
    };
}
