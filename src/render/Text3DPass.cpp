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

#include <donut/render/Text3DPass.h>
#include <donut/engine/ShaderFactory.h>
#include <donut/engine/CommonRenderPasses.h>
#include <donut/engine/FramebufferFactory.h>
#include <donut/engine/View.h>

using namespace donut::math;
#include <donut/shaders/text3d_cb.h>
#include <donut/shaders/view_cb.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <string_view>

using namespace donut::engine;
using namespace donut::render;

Text3DPass::Text3DPass(nvrhi::IDevice* device, std::shared_ptr<ShaderFactory> shaderFactory)
    : m_device(device)
    , m_bindingCache(device)
{
    m_amplificationShader = shaderFactory->CreateShader("donut/text3d.hlsl", "main_as", nullptr, nvrhi::ShaderType::Amplification);
    m_pixelShader = shaderFactory->CreateShader("donut/text3d.hlsl", "main_ps", nullptr, nvrhi::ShaderType::Pixel);

    for (uint32_t fmt = 0; fmt < uint32_t(Format::Count); ++fmt)
    {
        std::vector<ShaderMacro> macros = { ShaderMacro("TEXT3D_FORMAT", std::to_string(fmt)) };
        m_meshShaders[fmt] = shaderFactory->CreateShader("donut/text3d.hlsl", "main_ms", &macros, nvrhi::ShaderType::Mesh);
    }

    nvrhi::BufferDesc cbDesc;
    cbDesc.byteSize = sizeof(Text3DConstants);
    cbDesc.isConstantBuffer = true;
    cbDesc.isVolatile = true;
    cbDesc.debugName = "Text3DPass/Constants";
    cbDesc.maxVersions = c_MaxRenderPassConstantBufferVersions;
    m_constantBuffer = m_device->createBuffer(cbDesc);

    nvrhi::BufferDesc viewCbDesc;
    viewCbDesc.byteSize = sizeof(PlanarViewConstants);
    viewCbDesc.isConstantBuffer = true;
    viewCbDesc.isVolatile = true;
    viewCbDesc.debugName = "Text3DPass/ViewConstants";
    viewCbDesc.maxVersions = c_MaxRenderPassConstantBufferVersions;
    m_viewConstants = m_device->createBuffer(viewCbDesc);

    m_sampler = m_device->createSampler(nvrhi::SamplerDesc()
        .setAllAddressModes(nvrhi::SamplerAddressMode::Clamp)
        .setAllFilters(true));

    nvrhi::BindingLayoutDesc layoutDesc;
    layoutDesc.visibility = nvrhi::ShaderType::All;
    layoutDesc.bindings = {
        nvrhi::BindingLayoutItem::VolatileConstantBuffer(0), // view
        nvrhi::BindingLayoutItem::VolatileConstantBuffer(1), // pass constants
        nvrhi::BindingLayoutItem::ConstantBuffer(2),         // font info
        nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0),   // string pool
        nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1),   // positions
        nvrhi::BindingLayoutItem::Texture_SRV(2),            // font atlas
        nvrhi::BindingLayoutItem::Sampler(0)
    };
    m_bindingLayout = m_device->createBindingLayout(layoutDesc);
}

template <typename string_t>
std::vector<uint32_t> Text3DPass::UpdateStringPool(nvrhi::ICommandList* commandList, const string_t* strings, size_t count)
{
    const uint32_t numStrings = uint32_t(count);
    std::vector<uint32_t> offsets(numStrings);

    if (numStrings == 0)
        return offsets;

    // start on a 4-byte boundary, NULL-terminated, 0-padded, truncated to (Text3D_MaxChars - 1)
    uint32_t offset = 0;
    for (uint32_t i = 0; i < numStrings; ++i)
    {
        offsets[i] = offset;
        uint32_t byteLen = std::min(uint32_t(strings[i].size()) + 1u, uint32_t(Text3D_MaxChars));
        offset += (byteLen + 3u) >> 2u;
    }

    uint32_t poolWords = (offset + 7u) & ~uint32_t(7);
    uint32_t poolBytes = poolWords * 4u;

    std::vector<uint8_t> pool(poolBytes, 0);
    for (uint32_t i = 0; i < numStrings; ++i)
    {
        const auto& s = strings[i];
        uint32_t len = std::min(uint32_t(s.size()), uint32_t(Text3D_MaxChars) - 1u);
        uint32_t start = offsets[i] * 4u;
        if (len)
            std::memcpy(pool.data() + start, s.data() + s.size() - len, len);
    }

    if (!m_stringPool || m_stringPool->getDesc().byteSize < pool.size())
    {
        nvrhi::BufferDesc desc;
        desc.byteSize = pool.size();
        desc.structStride = sizeof(uint32_t);
        desc.debugName = "Text3DPass/StringPool";
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        m_stringPool = m_device->createBuffer(desc);
    }
    commandList->writeBuffer(m_stringPool, pool.data(), pool.size());

    return offsets;
}

template std::vector<uint32_t> Text3DPass::UpdateStringPool(nvrhi::ICommandList*, const std::string*, size_t);
template std::vector<uint32_t> Text3DPass::UpdateStringPool(nvrhi::ICommandList*, const std::string_view*, size_t);
template std::vector<uint32_t> Text3DPass::UpdateStringPool(nvrhi::ICommandList*, const std::pmr::string*, size_t);

void Text3DPass::Render(nvrhi::ICommandList* commandList, const engine::ICompositeView& compositeView, const Text3DParameters& params)
{
    if (params.numStrings == 0 || !params.framebufferFactory)
        return;

    if ((params.format == Format::String) && !m_stringPool)
        return;

    if (!params.positions || !params.glyphs.fontInfo || !params.glyphs.fontAtlas)
        return;

    const uint32_t fmt = uint32_t(params.format);

    const nvrhi::FramebufferInfo fbInfo = params.framebufferFactory->GetFramebufferInfo();
    if (m_pipelineFramebufferInfo != fbInfo)
    {
        for (auto& pipeline : m_pipelines)
            pipeline = nullptr;
    }

    if (!m_pipelines[fmt])
    {
        nvrhi::MeshletPipelineDesc psoDesc;
        psoDesc.AS = m_amplificationShader;
        psoDesc.MS = m_meshShaders[fmt];
        psoDesc.PS = m_pixelShader;
        psoDesc.primType = nvrhi::PrimitiveType::TriangleList;
        psoDesc.bindingLayouts = { m_bindingLayout };

        psoDesc.renderState.rasterState.setCullNone();
        psoDesc.renderState.depthStencilState.disableDepthTest().disableDepthWrite().disableStencil();
        psoDesc.renderState.blendState.targets[0].setBlendEnable(true)
            .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
            .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
            .setSrcBlendAlpha(nvrhi::BlendFactor::One)
            .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha);

        m_pipelines[fmt] = m_device->createMeshletPipeline(psoDesc, fbInfo);
        m_pipelineFramebufferInfo = fbInfo;
    }

    // positions buffer bound as a dummy slot for numeric formats (no stringpool buffer)
    nvrhi::IBuffer* stringPool = m_stringPool ? m_stringPool.Get() : params.positions;

    Text3DConstants constants = {};
    constants.color = params.color;
    constants.scale = params.scale;
    constants.numStrings = params.numStrings;
    constants.separation = params.separation;
    constants.pickPass = 0;
    commandList->writeBuffer(m_constantBuffer, &constants, sizeof(constants));

    const uint32_t groupCount = (params.numStrings + Text3D_StringsPerGroup - 1) / Text3D_StringsPerGroup;

    commandList->beginMarker("Text3D");

    for (uint32_t viewIndex = 0; viewIndex < compositeView.GetNumChildViews(engine::ViewType::PLANAR); ++viewIndex)
    {
        const engine::IView* view = compositeView.GetChildView(engine::ViewType::PLANAR, viewIndex);

        PlanarViewConstants viewConstants;
        view->FillPlanarViewConstants(viewConstants);
        commandList->writeBuffer(m_viewConstants, &viewConstants, sizeof(viewConstants));

        nvrhi::BindingSetDesc setDesc;
        setDesc.bindings = {
            nvrhi::BindingSetItem::ConstantBuffer(0, m_viewConstants),
            nvrhi::BindingSetItem::ConstantBuffer(1, m_constantBuffer),
            nvrhi::BindingSetItem::ConstantBuffer(2, params.glyphs.fontInfo),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(0, stringPool),
            nvrhi::BindingSetItem::StructuredBuffer_SRV(1, params.positions),
            nvrhi::BindingSetItem::Texture_SRV(2, params.glyphs.fontAtlas),
            nvrhi::BindingSetItem::Sampler(0, m_sampler)
        };
        nvrhi::BindingSetHandle bindingSet = m_bindingCache.GetOrCreateBindingSet(setDesc, m_bindingLayout);

        nvrhi::MeshletState state;
        state.pipeline = m_pipelines[fmt];
        state.framebuffer = params.framebufferFactory->GetFramebuffer(*view);
        state.viewport = view->GetViewportState();
        state.bindings = { bindingSet };

        commandList->setMeshletState(state);
        commandList->dispatchMesh(groupCount);
    }

    commandList->endMarker();
}
