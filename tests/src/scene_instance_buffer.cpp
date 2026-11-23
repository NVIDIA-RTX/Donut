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
* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
* THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
* FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
* DEALINGS IN THE SOFTWARE.
*/

// Headless D3D12 (WARP) regression for Scene::RefreshBuffers' instance buffer: which records each refresh writes, and what
// it writes. Before every refresh the GPU buffer is filled with a poison pattern, and so is every buffer the refresh creates;
// a record that no longer holds it after the refresh was written. The records the buffer would hold without the poison (the
// written ones, the rest as the previous refreshes left them) must then all equal a full rewrite from the scene graph.
// Debug builds also check the assertion that catches a mesh edited in place without a structure change or a rewrite request.
#include <donut/core/vfs/VFS.h>
#include <donut/engine/Scene.h>
#include <donut/engine/SceneGraph.h>
#include <donut/engine/ShaderFactory.h>
#include <nvrhi/d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

using namespace donut::math;
#include <donut/shaders/bindless.h>

using namespace donut::engine;
using Microsoft::WRL::ComPtr;

namespace
{
    void check(bool value, const std::string& message)
    {
        if (!value)
            throw std::runtime_error(message);
    }

    struct Messages : nvrhi::IMessageCallback
    {
        unsigned errors = 0;
        void message(nvrhi::MessageSeverity severity, const char* text) override
        {
            if (severity == nvrhi::MessageSeverity::Error || severity == nvrhi::MessageSeverity::Fatal)
                ++errors;
            std::printf("NVRHI: %s\n", text);
        }
    };

    constexpr uint8_t kPoison = 0xcd;

    void Poison(nvrhi::ICommandList* commandList, nvrhi::IBuffer* buffer)
    {
        std::vector<uint8_t> poison(buffer->getDesc().byteSize, kPoison);
        commandList->writeBuffer(buffer, poison.data(), poison.size());
    }

    // Poisons each instance buffer it creates on the command list the refresh then writes it with.
    class PoisonedScene : public Scene
    {
    public:
        using Scene::Scene;
        using Scene::InstanceRecordsMatchMeshes;
        nvrhi::ICommandList* commandList = nullptr;
        unsigned createdBuffers = 0;

    protected:
        nvrhi::BufferHandle CreateInstanceBuffer() override
        {
            nvrhi::BufferHandle buffer = Scene::CreateInstanceBuffer();
            Poison(commandList, buffer);
            ++createdBuffers;
            return buffer;
        }
    };

    struct Fixture
    {
        nvrhi::IDevice* device;
        std::shared_ptr<donut::vfs::RootFileSystem> fs = std::make_shared<donut::vfs::RootFileSystem>();
        std::unique_ptr<ShaderFactory> shaders;
        std::unique_ptr<PoisonedScene> scene;
        std::shared_ptr<SceneGraph> graph;
        std::shared_ptr<SceneGraphNode> root = std::make_shared<SceneGraphNode>();
        std::shared_ptr<SceneGraphNode> empty = std::make_shared<SceneGraphNode>(); // no mesh instance under it
        std::shared_ptr<MeshInfo> mesh = std::make_shared<MeshInfo>();
        std::shared_ptr<MeshInfo> other = std::make_shared<MeshInfo>(); // two geometries sharing 'material'
        std::shared_ptr<Material> material = std::make_shared<Material>();
        std::vector<std::shared_ptr<SceneGraphNode>> nodes; // one mesh instance each, in instance order
        nvrhi::CommandListHandle commandList;
        std::vector<uint8_t> unpoisoned; // the buffer's contents had it not been poisoned
        uint32_t frame = 0;

        // meshOnRoot: the root itself owns the only mesh instance and has no children.
        Fixture(nvrhi::IDevice* device, const char* shaderPath, size_t instanceCount, bool meshOnRoot = false) : device(device)
        {
            fs->mount("/donut", std::filesystem::path(shaderPath));
            shaders = std::make_unique<ShaderFactory>(device, fs, "/");
            scene = std::make_unique<PoisonedScene>(device, *shaders, fs, nullptr, nullptr, nullptr);
            graph = scene->CreateSceneGraph();
            if (meshOnRoot)
            {
                root->SetLeaf(std::make_shared<MeshInstance>(mesh));
                nodes.push_back(root);
            }
            graph->SetRootNode(root);
            mesh->buffers = std::make_shared<BufferGroup>(); // RefreshBuffers points every mesh's group at the instance buffer
            other->buffers = std::make_shared<BufferGroup>();
            for (int i = 0; i < 2; ++i)
                AddGeometry(other);
            for (size_t i = 0; i < instanceCount; ++i)
                Attach(root);
            if (!meshOnRoot)
                graph->Attach(root, empty);
            commandList = device->createCommandList();
            scene->commandList = commandList;
        }

        void AddGeometry(const std::shared_ptr<MeshInfo>& target)
        {
            auto geometry = std::make_shared<MeshGeometry>();
            geometry->material = material;
            target->geometries.push_back(geometry);
        }

        std::shared_ptr<SceneGraphNode> Attach(const std::shared_ptr<SceneGraphNode>& parent, bool place = true,
            const std::shared_ptr<MeshInfo>& instanceMesh = nullptr)
        {
            auto node = graph->AttachLeafNode(parent, std::make_shared<MeshInstance>(instanceMesh ? instanceMesh : mesh));
            if (place)
                node->SetTranslation(dm::double3(double(nodes.size()), 0.0, 0.0));
            nodes.push_back(node);
            return node;
        }

        // Refreshes the scene over a poisoned GPU instance buffer and returns which records the refresh wrote.
        std::vector<bool> Refresh(const std::string& step)
        {
            nvrhi::BufferHandle before = scene->GetInstanceBuffer();
            const unsigned createdBefore = scene->createdBuffers;
            commandList->open();
            if (before)
                Poison(commandList, before);
            scene->Refresh(commandList, frame++);
            nvrhi::IBuffer* buffer = scene->GetInstanceBuffer();
            check(buffer != nullptr, step + ": instance buffer");
            const bool created = buffer != before;
            check(scene->createdBuffers == createdBefore + (created ? 1 : 0), step + ": every new buffer was poisoned");
            const size_t bytes = buffer->getDesc().byteSize;
            // A new buffer holds nothing the previous refreshes wrote: an unwritten record there is poison.
            if (created)
                unpoisoned.assign(bytes, kPoison);
            auto readback = device->createBuffer(nvrhi::BufferDesc().setByteSize(bytes)
                .setCpuAccess(nvrhi::CpuAccessMode::Read).setInitialState(nvrhi::ResourceStates::CopyDest).setKeepInitialState(true));
            commandList->copyBuffer(readback, 0, buffer, 0, bytes);
            commandList->close();
            device->executeCommandList(commandList);
            device->waitForIdle();

            const auto* gpu = static_cast<const uint8_t*>(device->mapBuffer(readback, nvrhi::CpuAccessMode::Read));
            const size_t records = bytes / sizeof(InstanceData);
            std::vector<bool> written(records);
            std::vector<uint8_t> poisonRecord(sizeof(InstanceData), kPoison);
            unpoisoned.resize(bytes);
            for (size_t i = 0; i < records; ++i)
            {
                const uint8_t* record = gpu + i * sizeof(InstanceData);
                written[i] = std::memcmp(record, poisonRecord.data(), sizeof(InstanceData)) != 0;
                if (written[i])
                    std::memcpy(unpoisoned.data() + i * sizeof(InstanceData), record, sizeof(InstanceData));
            }
            device->unmapBuffer(readback);

            const auto& instances = graph->GetMeshInstances();
            for (size_t i = 0; i < instances.size(); ++i)
            {
                const auto& instance = instances[i];
                InstanceData expected = {};
                affineToColumnMajor(instance->GetNode()->GetLocalToWorldTransformFloat(), expected.transform);
                affineToColumnMajor(instance->GetNode()->GetPrevLocalToWorldTransformFloat(), expected.prevTransform);
                expected.firstGeometryInstanceIndex = instance->GetGeometryInstanceIndex();
                const auto& instanceMesh = *instance->GetMesh();
                expected.numGeometries = uint32_t(instanceMesh.geometries.size());
                expected.firstGeometryIndex = instanceMesh.geometries.empty() ? -1 : instanceMesh.geometries[0]->globalGeometryIndex;
                expected.flags = instanceMesh.type == MeshType::CurveDisjointOrthogonalTriangleStrips ? InstanceFlags_CurveDisjointOrthogonalTriangleStrips
                    : instanceMesh.type == MeshType::CurveLinearSweptSpheres ? InstanceFlags_CurveLinearSweptSpheres : 0u;
                const auto& actual = *reinterpret_cast<const InstanceData*>(unpoisoned.data() + i * sizeof(InstanceData));
                check(std::memcmp(actual.transform, expected.transform, sizeof(expected.transform)) == 0
                    && std::memcmp(actual.prevTransform, expected.prevTransform, sizeof(expected.prevTransform)) == 0
                    && actual.firstGeometryInstanceIndex == expected.firstGeometryInstanceIndex
                    && actual.firstGeometryIndex == expected.firstGeometryIndex && actual.numGeometries == expected.numGeometries
                    && actual.flags == expected.flags,
                    step + ": record " + std::to_string(i) + " differs from a full rewrite");
            }
            return written;
        }

        // The records the refresh wrote, as [first, end) runs, against the expected runs.
        void Expect(const std::string& step, std::vector<std::pair<size_t, size_t>> expected)
        {
            const std::vector<bool> written = Refresh(step);
            std::vector<std::pair<size_t, size_t>> runs;
            for (size_t i = 0; i < written.size(); ++i)
            {
                if (!written[i])
                    continue;
                if (!runs.empty() && runs.back().second == i)
                    runs.back().second = i + 1;
                else
                    runs.push_back({ i, i + 1 });
            }
            std::string text;
            for (const auto& run : runs)
                text += " [" + std::to_string(run.first) + ", " + std::to_string(run.second) + ")";
            check(runs == expected, step + ": wrote" + (text.empty() ? std::string(" nothing") : text));
            std::printf("PASS: %s\n", step.c_str());
        }

        // A graph refresh whose buffer refresh is skipped; the next Expect's refresh must write what it changed too.
        void GraphOnly() { scene->RefreshSceneGraph(frame++); }

        // Record 'index' as the buffer holds it after the last refresh.
        InstanceData Record(size_t index) const
        {
            InstanceData record;
            std::memcpy(&record, unpoisoned.data() + index * sizeof(InstanceData), sizeof(record));
            return record;
        }

        // Both transforms of record 'index' place it at 'position' with no rotation or scale: it is at rest there.
        void ExpectAtRest(const std::string& step, size_t index, const dm::double3& position) const
        {
            float3x4 expected;
            affineToColumnMajor(dm::affine3(dm::translation(position)), expected);
            const InstanceData record = Record(index);
            check(all(record.transform == expected) && all(record.prevTransform == expected),
                step + ": record " + std::to_string(index) + " is not at rest at its world position");
            std::printf("PASS: %s\n", step.c_str());
        }

        size_t Capacity() const { return scene->GetInstanceBuffer()->getDesc().byteSize / sizeof(InstanceData); }
        void Move(size_t node, double y) { nodes[node]->SetTranslation(dm::double3(double(node), y, 0.0)); }
    };

    void RunScenarios(nvrhi::IDevice* device, const char* shaderPath)
    {
        Fixture f(device, shaderPath, 100);
        f.Expect("load: a structure change writes the whole array", { { 0, 1024 } });
        const size_t capacity = f.Capacity();
        check(capacity == 1024, "the instance array is padded to 1024 records");
        f.Expect("catch-up after load: every node set its transform before the first refresh", { { 0, 100 } });
        f.Expect("nothing moved: nothing written", {});

        f.Move(40, 1.0);
        f.Expect("one node moved: its record only", { { 40, 41 } });
        f.Expect("previous transform catches up", { { 40, 41 } });
        f.Expect("settled", {});

        f.Move(40, 0.0);
        f.Expect("moved back to the old pose", { { 40, 41 } });
        f.Expect("previous transform catches up after the reset", { { 40, 41 } });

        f.Move(10, 1.0);
        f.Move(13, 1.0);
        f.Move(70, 1.0);
        f.Expect("a gap of two records is copied, a wider one is not", { { 10, 14 }, { 70, 71 } });
        f.Expect("both catch up", { { 10, 14 }, { 70, 71 } });

        for (size_t i = 0; i < 50; ++i)
            f.Move(i * 2, 2.0);
        f.Expect("half the records changed: one write of every instance", { { 0, 100 } });
        f.Expect("half the records catch up: one write again", { { 0, 100 } });
        f.Expect("settled after the large change", {});

        for (size_t i = 0; i < 10; ++i)
            f.Move(i, 3.0);
        f.Move(99, 3.0);
        f.Attach(f.root);
        f.Expect("moves with an attach: the structure change writes the whole array", { { 0, 1024 } });
        f.Expect("the moved nodes and the placed new one catch up after the attach", { { 0, 10 }, { 99, 101 } });

        f.Move(100, 1.0);
        f.Expect("the attached instance moves", { { 100, 101 } });
        f.Expect("the attached instance catches up", { { 100, 101 } });

        // Instance indices follow attach order and the change list follows the walk: a child attached to node 3 now is
        // walked right after it but takes the last index.
        f.Attach(f.nodes[3]);
        f.Expect("attaching a child to an early node writes the whole array", { { 0, 1024 } });
        f.Expect("the placed child catches up", { { 101, 102 } });
        f.Move(3, 5.0);
        f.Move(60, 5.0);
        f.Expect("a parent, its later-indexed child and a later node: written in index order", { { 3, 4 }, { 60, 61 }, { 101, 102 } });
        f.Expect("all three catch up", { { 3, 4 }, { 60, 61 }, { 101, 102 } });

        f.Move(20, 6.0);
        f.Attach(f.nodes[20]);
        f.Expect("a parent moved in the refresh that attaches a child to it: the whole array", { { 0, 1024 } });
        f.Expect("the parent and its new child catch up", { { 20, 21 }, { 102, 103 } });
        f.Move(20, 7.0);
        f.Expect("the parent moves again: its record and its child's", { { 20, 21 }, { 102, 103 } });
        f.Expect("both catch up again", { { 20, 21 }, { 102, 103 } });

        f.empty->SetTranslation(dm::double3(0.0, 1.0, 0.0));
        f.Expect("a node with no instance under it moved: nothing written", {});
        f.Expect("its catch-up writes nothing either", {});

        // Records also hold fields from the instance's mesh: geometry count, first geometry index and curve flags.
        f.Attach(f.root, true, f.other);
        f.Expect("attaching an instance of a mesh with geometries writes the whole array", { { 0, 1024 } });
        f.Expect("that instance catches up", { { 103, 104 } });
        check(!f.material->dirty, "the material was written");

        // A material edit reaches the material constants on its own path; no record holds material data.
        f.material->roughness = 0.25f;
        f.material->dirty = true;
        f.Move(30, 8.0);
        f.Expect("a material edited in a refresh that moves one instance: that record only", { { 30, 31 } });
        check(!f.material->dirty, "the edited material was written");
        f.Expect("the moved instance catches up after the material edit", { { 30, 31 } });

        f.other->type = MeshType::CurveLinearSweptSpheres;
        f.scene->RequestInstanceRewrite();
        f.Move(30, 9.0);
        f.Expect("a mesh type edit with a rewrite request in a refresh that moves another mesh's instance: the whole array", { { 0, 1024 } });
        f.Expect("the moved instance catches up after the request", { { 30, 31 } });
        f.mesh->type = MeshType::CurveDisjointOrthogonalTriangleStrips;
        f.scene->RequestInstanceRewrite();
        f.Expect("a mesh type edit with a rewrite request and nothing moved: the whole array", { { 0, 1024 } });
        f.Expect("the request is consumed", {});

        // The graph counts a mesh's geometries and materials when its first instance registers, so a geometry list changes
        // while the mesh has no instance in the graph.
        f.graph->Detach(f.nodes[103]);
        f.nodes.pop_back();
        f.AddGeometry(f.other);
        f.Attach(f.root, true, f.other);
        f.Expect("a geometry added while the mesh was out of the graph: the whole array", { { 0, 1024 } });
        f.Expect("the re-attached instance catches up", { { 103, 104 } });
        f.Expect("settled after the geometry edit", {});

#ifndef NDEBUG
        // Debug builds assert in RefreshBuffers when a mesh's record fields changed without either. The check is called
        // directly here, and the edit is then announced, so the refresh does not abort the test.
        check(f.scene->InstanceRecordsMatchMeshes(), "the records match the meshes after the full writes");
        f.mesh->type = MeshType::Triangles;
        check(!f.scene->InstanceRecordsMatchMeshes(), "an unannounced mesh type edit is caught");
        f.scene->RequestInstanceRewrite();
        f.Move(40, 9.0);
        f.Expect("the announced type edit with a move: the whole array", { { 0, 1024 } });
        check(f.scene->InstanceRecordsMatchMeshes(), "the records match the meshes after the requested rewrite");
        f.Expect("the moved instance catches up after the announced edit", { { 40, 41 } });
        f.Expect("settled after the announced edit", {});
        check(f.scene->InstanceRecordsMatchMeshes(), "the records still match the meshes");
        std::printf("PASS: debug mesh record checks\n");
#endif

        // Graph refreshes without a buffer refresh between them: the next buffer refresh writes what all of them changed.
        f.Move(10, 10.0);
        f.Expect("one node moved", { { 10, 11 } });
        f.GraphOnly(); // its previous transform catches up, unwritten
        f.Move(60, 10.0);
        f.Expect("a catch-up in a skipped buffer refresh, then another node moved: both records", { { 10, 11 }, { 60, 61 } });
        f.Expect("the second node catches up", { { 60, 61 } });
        f.Move(10, 11.0);
        f.Expect("one node moved again", { { 10, 11 } });
        f.GraphOnly();
        f.Expect("its catch-up in a skipped buffer refresh, then a refresh with nothing moved: that record", { { 10, 11 } });
        f.Expect("settled after the skipped catch-up", {});
        f.Move(10, 12.0);
        f.GraphOnly();
        f.GraphOnly();
        f.Move(70, 12.0);
        f.GraphOnly();
        f.Expect("a move, its catch-up and another move over four graph refreshes: both records", { { 10, 11 }, { 70, 71 } });
        f.Expect("settled after the four graph refreshes", {});
        f.Attach(f.root, false);
        f.GraphOnly(); // the structure change
        f.Move(25, 12.0);
        f.Expect("a structure change in a skipped buffer refresh, then a move: the whole array", { { 0, 1024 } });
        f.Expect("the moved node catches up after the skipped structure change", { { 25, 26 } });
        f.Move(25, 13.0);
        f.GraphOnly();
        f.Attach(f.root, false);
        f.Expect("a move in a skipped buffer refresh, then a structure change: the whole array", { { 0, 1024 } });
        f.Expect("settled after the structure change", {});
        for (int i = 0; i < 120; ++i)
        {
            f.Move(30, 20.0 + i);
            f.GraphOnly();
        }
        f.Expect("more changes than instances over skipped buffer refreshes: the whole array", { { 0, 1024 } });
        f.Expect("settled after the bounded list", {});

        while (f.nodes.size() <= capacity)
            f.Attach(f.root, false);
        f.Move(5, 4.0);
        f.Expect("growing past the array reallocates and writes everything", { { 0, 2048 } });
        check(f.Capacity() == 2048, "the instance array grows by 1024 records");
        f.Expect("catch-up after the reallocation", { { 5, 6 } });
        f.Expect("settled after the reallocation", {});
    }

    // A settled subtree detached and attached under another settled node moves without a transform edit: the structure
    // refresh writes its new world transforms, all three levels of it, and the next refresh catches their previous
    // transforms up, however much else moves.
    void RunReparentScenario(nvrhi::IDevice* device, const char* shaderPath)
    {
        Fixture f(device, shaderPath, 4);
        auto parent = f.graph->Attach(f.root, std::make_shared<SceneGraphNode>());
        parent->SetTranslation(dm::double3(0.0, 50.0, 0.0));
        f.Attach(parent); // a sibling of the subtree under its new parent, instance 4, at (4, 50, 0)
        // The subtree: top at (10, 0, 0) under the root, its child one up in z, that child's child one further.
        std::shared_ptr<SceneGraphNode> subtree[3];
        for (int level = 0; level < 3; ++level)
        {
            subtree[level] = std::make_shared<SceneGraphNode>();
            subtree[level]->SetLeaf(std::make_shared<MeshInstance>(f.mesh));
            subtree[level]->SetTranslation(level == 0 ? dm::double3(10.0, 0.0, 0.0) : dm::double3(0.0, 0.0, 1.0));
            if (level > 0)
                f.graph->Attach(subtree[level - 1], subtree[level]);
        }
        f.graph->Attach(f.root, subtree[0]); // instances 5, 6 and 7
        for (const auto& node : subtree)
            f.nodes.push_back(node);
        f.Expect("re-parent: load", { { 0, 1024 } });
        f.Expect("re-parent: catch-up after load", { { 0, 8 } });
        f.Expect("re-parent: settled", {});
        f.ExpectAtRest("re-parent: the subtree's lowest node at rest before it moves", 7, dm::double3(10.0, 0.0, 2.0));

        f.graph->Detach(subtree[0]);
        f.graph->Attach(parent, subtree[0]); // re-registered at the end: instances 5, 6 and 7 again
        f.Expect("re-parent: the attach writes the whole array", { { 0, 1024 } });
        f.Expect("re-parent: the subtree's previous transforms catch up", { { 5, 8 } });
        for (int level = 0; level < 3; ++level)
            f.ExpectAtRest("re-parent: subtree level " + std::to_string(level) + " at rest under its new parent", 5 + level,
                dm::double3(10.0, 50.0, double(level)));

        f.Move(4, 1.0);
        f.Expect("re-parent: a sibling moves, its record only", { { 4, 5 } });
        for (int level = 0; level < 3; ++level)
            f.ExpectAtRest("re-parent: subtree level " + std::to_string(level) + " still at rest", 5 + level,
                dm::double3(10.0, 50.0, double(level)));
        f.Expect("re-parent: the sibling catches up", { { 4, 5 } });
        f.Expect("re-parent: settled after the sibling", {});
    }

    // The root owns the only mesh and has no children, so no parent turns its PrevTransform into SubgraphPrevTransforms.
    void RunMeshOnRootScenario(nvrhi::IDevice* device, const char* shaderPath)
    {
        Fixture f(device, shaderPath, 0, true);
        f.Expect("mesh on a childless root: load", { { 0, 1024 } });
        f.Expect("mesh on a childless root: nothing to catch up", {});
        f.Move(0, 1.0);
        f.Expect("mesh on a childless root: the root moves", { { 0, 1 } });
        f.Expect("mesh on a childless root: the root catches up", { { 0, 1 } });
        f.ExpectAtRest("mesh on a childless root: at rest after the catch-up", 0, dm::double3(0.0, 1.0, 0.0));
        f.Expect("mesh on a childless root: settled", {});
    }
}

int main(int argc, char** argv)
{
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    std::setvbuf(stdout, nullptr, _IONBF, 0); // keep the steps that passed when a later one crashes
#ifdef _MSC_VER
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    try
    {
        check(argc == 3 && std::string(argv[1]) == "d3d12", "usage: test_scene_instance_buffer d3d12 shader-directory");
        Messages messages;
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> adapter;
        check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "DXGI factory");
        check(SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&adapter))), "WARP adapter");
        ComPtr<ID3D12Device> native;
        check(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&native))), "D3D12 WARP device");
        ComPtr<ID3D12CommandQueue> queue;
        D3D12_COMMAND_QUEUE_DESC queueDesc = {};
        check(SUCCEEDED(native->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue))), "D3D12 queue");
        nvrhi::d3d12::DeviceDesc desc;
        desc.pDevice = native.Get();
        desc.pGraphicsCommandQueue = queue.Get();
        desc.errorCB = &messages;
        nvrhi::DeviceHandle device = nvrhi::d3d12::createDevice(desc);
        RunScenarios(device, argv[2]);
        RunReparentScenario(device, argv[2]);
        RunMeshOnRootScenario(device, argv[2]);
        device->waitForIdle();
        device->runGarbageCollection();
        check(messages.errors == 0, "no backend errors");
        std::puts("PASS: all instance buffer scenarios");
        return 0;
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "FAIL: %s\n", e.what());
        return 1;
    }
}
