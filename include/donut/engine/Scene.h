/*
* Copyright (c) 2014-2021, NVIDIA CORPORATION. All rights reserved.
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

#include <donut/engine/MemoryStats.h>
#include <donut/engine/SceneGraph.h>
#include <nvrhi/nvrhi.h>
#include <vector>
#include <memory>
#include <mutex>
#include <filesystem>

namespace Json
{
    class Value;
}

namespace donut::vfs
{
    class IFileSystem;
}

struct GeometryData;

namespace donut::engine
{
    class ShaderFactory;
    struct SceneImportResult;
    class TextureCache;
    class ThreadPool;
    class DescriptorTableManager;
    class GltfImporter;
    
    struct RecordRange
    {
        uint32_t first = 0;
        uint32_t count = 0;
    };

    // Plans the buffer writes for the records at 'sortedIndices' (ascending, unique, each below 'recordCount'): runs of
    // records joined across gaps of up to 'mergeGap' records, at most 'maxWrites' of them (the narrowest gaps are closed
    // first), or a single write of all 'recordCount' records when the runs would cover half of them or more.
    void PlanRecordWrites(const std::vector<uint32_t>& sortedIndices, size_t recordCount, uint32_t mergeGap, size_t maxWrites,
        std::vector<RecordRange>& ranges, std::vector<uint32_t>& gapScratch);

    class Scene
    {
    protected:
        std::shared_ptr<vfs::IFileSystem> m_fs;
        std::shared_ptr<SceneTypeFactory> m_SceneTypeFactory;
        std::shared_ptr<TextureCache> m_TextureCache;
        std::shared_ptr<DescriptorTableManager> m_DescriptorTable;
        std::shared_ptr<SceneGraph> m_SceneGraph;
        std::shared_ptr<GltfImporter> m_GltfImporter;
        std::vector<SceneImportResult> m_Models;
        bool m_EnableBindlessResources = false;
        bool m_UseResourceDescriptorHeapBindless = false;
        
        nvrhi::BufferHandle m_MaterialBuffer;
        nvrhi::BufferHandle m_GeometryBuffer;
        nvrhi::BufferHandle m_InstanceBuffer;

        nvrhi::DeviceHandle m_Device;
        nvrhi::ShaderHandle m_SkinningShader;
        nvrhi::ComputePipelineHandle m_SkinningPipeline;
        nvrhi::BindingLayoutHandle m_SkinningBindingLayout;

        bool m_RayTracingSupported = false;
        // What the graph refreshes since the last RefreshBuffers changed: RefreshSceneGraph accumulates, and the first one
        // after a RefreshBuffers starts over.
        bool m_SceneTransformsChanged = false;
        bool m_SceneStructureChanged = false;
        bool m_BuffersRefreshed = true;

        struct Resources; // Hide the implementation to avoid including <material_cb.h> and <bindless.h> here
        std::shared_ptr<Resources> m_Resources;

        // The instances whose transforms those graph refreshes changed, possibly repeated; empty after a structure change.
        std::vector<uint32_t> m_ChangedInstances;
        // WriteChangedInstances scratch, kept to reuse its capacity.
        std::vector<RecordRange> m_InstanceWriteRanges;
        std::vector<uint32_t> m_InstanceWriteGaps;
        bool m_InstanceRewriteRequested = false;

        // The instance record fields that come from the mesh rather than the node.
        struct MeshRecordFields
        {
            const MeshInfo* mesh = nullptr; // identifies the entry; never dereferenced
            uint32_t numGeometries = 0;
            uint32_t firstGeometryIndex = 0;
            uint32_t flags = 0;

            bool operator==(const MeshRecordFields& other) const
            {
                return mesh == other.mesh && numGeometries == other.numGeometries
                    && firstGeometryIndex == other.firstGeometryIndex && flags == other.flags;
            }
        };
        // Debug builds: each mesh's fields as of the last full instance write. Empty in release builds.
        std::vector<MeshRecordFields> m_MeshRecordFields;

        void LoadModelAsync(
            uint32_t index,
            const std::filesystem::path& fileName,
            ThreadPool* threadPool);

        void LoadModels(
            const Json::Value& modelList, 
            const std::filesystem::path& scenePath, 
            ThreadPool* threadPool);

        void LoadSceneGraph(const Json::Value& nodeList, const std::shared_ptr<SceneGraphNode>& parent);
        void LoadAnimations(const Json::Value& nodeList);
        
        void UpdateMaterial(const std::shared_ptr<Material>& material);
        void UpdateGeometry(const std::shared_ptr<MeshInfo>& mesh);
        void UpdateInstance(const std::shared_ptr<MeshInstance>& instance);

        void UpdateSkinnedMeshes(nvrhi::ICommandList* commandList, uint32_t frameIndex);

        void WriteMaterialBuffer(nvrhi::ICommandList* commandList) const;
        void WriteGeometryBuffer(nvrhi::ICommandList* commandList) const;
        void WriteInstanceBuffer(nvrhi::ICommandList* commandList) const;
        void WriteChangedInstances(nvrhi::ICommandList* commandList);
        static MeshRecordFields GetMeshRecordFields(const MeshInfo& mesh);
        // Debug builds: whether every mesh's record fields still match the last full instance write; logs the first mesh
        // that differs. Release builds keep no copy and return true.
        bool InstanceRecordsMatchMeshes() const;

        virtual void CreateMeshBuffers(nvrhi::ICommandList* commandList);
        virtual nvrhi::BufferHandle CreateMaterialBuffer();
        virtual nvrhi::BufferHandle CreateGeometryBuffer();
        virtual nvrhi::BufferHandle CreateInstanceBuffer();
        virtual nvrhi::BufferHandle CreateMaterialConstantBuffer(const std::string& debugName);

        virtual bool LoadCustomData(Json::Value& rootNode, const std::filesystem::path& scenePath, ThreadPool* threadPool);
    public:
        virtual ~Scene() = default;

        Scene(
            nvrhi::IDevice* device,
            ShaderFactory& shaderFactory,
            std::shared_ptr<vfs::IFileSystem> fs,
            std::shared_ptr<TextureCache> textureCache,
            std::shared_ptr<DescriptorTableManager> descriptorTable,
            std::shared_ptr<SceneTypeFactory> sceneTypeFactory);
        
        void FinishedLoading(uint32_t frameIndex);

        // Affects subsequent model imports only. Call before Load/LoadWithThreadPool.
        // Existing BufferGroups can be configured individually before their first GPU upload.
        void SetDefaultTexCoordFormat(TexCoordFormat format);

        // Processes animations, transforms, bounding boxes etc.
        void RefreshSceneGraph(uint32_t frameIndex);

        // Creates missing buffers, uploads vertex buffers, instance data, materials, etc.
        void RefreshBuffers(nvrhi::ICommandList* commandList, uint32_t frameIndex);

        // Makes the next RefreshBuffers rewrite every instance record. A record copies its mesh's curve flags (from
        // MeshInfo::type), geometry count and first geometry index, and only a structure change or this call rewrites the
        // records of instances that did not move. Call it after changing a mesh's type in place. A mesh's geometry list can
        // change only while none of its instances is in the graph, which counts its geometries and materials, so that
        // change always comes with a structure change. Debug builds assert when a refresh finds a mesh's record fields
        // changed without either.
        void RequestInstanceRewrite() { m_InstanceRewriteRequested = true; }

        // A combination of RefreshSceneGraph and RefreshBuffers
        void Refresh(nvrhi::ICommandList* commandList, uint32_t frameIndex);

        bool Load(const std::filesystem::path& jsonFileName);

        virtual bool LoadWithThreadPool(const std::filesystem::path& sceneFileName, ThreadPool* threadPool);

        static const SceneLoadingStats& GetLoadingStats();

        // Creates an empty scene graph for hand-built scenes
        std::shared_ptr<SceneGraph> CreateSceneGraph();

        [[nodiscard]] std::shared_ptr<SceneGraph> GetSceneGraph() const { return m_SceneGraph; }
        [[nodiscard]] nvrhi::IDescriptorTable* GetDescriptorTable() const { return m_DescriptorTable ? m_DescriptorTable->GetDescriptorTable() : nullptr; }
        [[nodiscard]] nvrhi::IBuffer* GetMaterialBuffer() const { return m_MaterialBuffer; }
        [[nodiscard]] nvrhi::IBuffer* GetGeometryBuffer() const { return m_GeometryBuffer; }
        [[nodiscard]] nvrhi::IBuffer* GetInstanceBuffer() const { return m_InstanceBuffer; }
        [[nodiscard]] SceneGeometryMemoryStats getGeometryMemoryStats() const;

        // Can return nullptr if not yet created (by Scene::RefreshBuffers)
        GeometryData* GetGeometryData(const MeshGeometry& geometry) const;

    };
}
