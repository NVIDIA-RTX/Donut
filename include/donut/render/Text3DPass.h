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

#include <donut/core/math/math.h>
#include <donut/engine/BindingCache.h>
#include <nvrhi/nvrhi.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace donut::engine
{
    class ShaderFactory;
    class ICompositeView;
    class FramebufferFactory;
}

namespace donut::render
{
    struct Text3DGlyphResources
    {
        nvrhi::ITexture* fontAtlas = nullptr; // Rasterized font texture
        nvrhi::IBuffer* fontInfo = nullptr; // Text3DFontInfo
    };

    // Renders very large numbers of 3D-billboard strings using a mesh-shader pipeline
    // The font's glyph atlas is supplied externally (see donut::app::ImGui_GlyphCache)
    class Text3DPass
    {
    public:

        // note: the numeric formats are generated on the GPU (no string pool required)
        // fp32 numbers are approximations (not IEEE), so last digit may be off by -/+ 1
        enum class Format : uint32_t
        {
            String = 0, // asuint(w) = word offset into the string pool
            Uint32 = 1, // asuint(w) = unsigned integer, printed in decimal
            Int32 = 2,  // asint(w) = signed integer, printed in decimal
            Fp32 = 3,   // w = float, printed %g-style with 6 significant digits
            Count = 4
        };

        struct Text3DParameters
        {
            engine::FramebufferFactory* framebufferFactory = nullptr;

            Text3DGlyphResources glyphs;
            nvrhi::IBuffer* positions = nullptr; // float4: xyz = world positions, w = payload (see Format)

            uint32_t numStrings = 0;
            Format format = Format::String;
            dm::float4 color = dm::float4(1.f);
            float scale = 1.f;
            float separation = 1.f; // min world-space spacing before density cull
        };

        Text3DPass(nvrhi::IDevice* device, std::shared_ptr<engine::ShaderFactory> shaderFactory);

        // Packs and uploads the strings pool
        // - string_t is one of (std::string_view, std::string, std::pmr::string)
        // - strings longer than (Text3D_MaxChars - 1) bytes are truncated from the head.
        // - returns per-string offsets (4-bytes aligned)
        // - the offsets are the .w payload of the float4 positions buffer
        template <typename string_t> std::vector<uint32_t> UpdateStringPool(nvrhi::ICommandList* commandList, const string_t* strings, size_t count);

        void ClearStringPool() { m_stringPool = nullptr; }

        // Iterates over compositeView and rasterize the strings
        // notes:
        // - cubemap rasterization of billboards does not work
        // - there is currently no code path for alpha-tested depth passes
        void Render(nvrhi::ICommandList* commandList, const engine::ICompositeView& compositeView, const Text3DParameters& params);

    private:
        nvrhi::DeviceHandle m_device;

        nvrhi::ShaderHandle m_amplificationShader;
        nvrhi::ShaderHandle m_meshShaders[size_t(Format::Count)];
        nvrhi::ShaderHandle m_pixelShader;

        nvrhi::BufferHandle m_constantBuffer;
        nvrhi::BufferHandle m_viewConstants; // PlanarViewConstants, filled per child view
        nvrhi::SamplerHandle m_sampler;

        nvrhi::BindingLayoutHandle m_bindingLayout;
        nvrhi::MeshletPipelineHandle m_pipelines[size_t(Format::Count)];
        nvrhi::FramebufferInfo m_pipelineFramebufferInfo;

        nvrhi::BufferHandle m_stringPool;

        engine::BindingCache m_bindingCache;
    };
}
