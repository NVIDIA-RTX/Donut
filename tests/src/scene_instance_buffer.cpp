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
        std::vector<std::shared_ptr<SceneGraphNode>> nodes; // one mesh instance each, in instance order
        nvrhi::CommandListHandle commandList;
        std::vector<uint8_t> unpoisoned; // the buffer's contents had it not been poisoned
        uint32_t frame = 0;

        Fixture(nvrhi::IDevice* device, const char* shaderPath, size_t instanceCount) : device(device)
        {
            fs->mount("/donut", std::filesystem::path(shaderPath));
            shaders = std::make_unique<ShaderFactory>(device, fs, "/");
            scene = std::make_unique<PoisonedScene>(device, *shaders, fs, nullptr, nullptr, nullptr);
            graph = scene->CreateSceneGraph();
            graph->SetRootNode(root);
            mesh->buffers = std::make_shared<BufferGroup>(); // RefreshBuffers points every mesh's group at the instance buffer
            for (size_t i = 0; i < instanceCount; ++i)
                Attach(root);
            graph->Attach(root, empty);
            commandList = device->createCommandList();
            scene->commandList = commandList;
        }

        std::shared_ptr<SceneGraphNode> Attach(const std::shared_ptr<SceneGraphNode>& parent, bool place = true)
        {
            auto node = graph->AttachLeafNode(parent, std::make_shared<MeshInstance>(mesh));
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
                expected.firstGeometryIndex = -1;
                const auto& actual = *reinterpret_cast<const InstanceData*>(unpoisoned.data() + i * sizeof(InstanceData));
                check(std::memcmp(actual.transform, expected.transform, sizeof(expected.transform)) == 0
                    && std::memcmp(actual.prevTransform, expected.prevTransform, sizeof(expected.prevTransform)) == 0
                    && actual.firstGeometryInstanceIndex == expected.firstGeometryInstanceIndex
                    && actual.firstGeometryIndex == expected.firstGeometryIndex && actual.numGeometries == 0 && actual.flags == 0,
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

        while (f.nodes.size() <= capacity)
            f.Attach(f.root, false);
        f.Move(5, 4.0);
        f.Expect("growing past the array reallocates and writes everything", { { 0, 2048 } });
        check(f.Capacity() == 2048, "the instance array grows by 1024 records");
        f.Expect("catch-up after the reallocation", { { 5, 6 } });
        f.Expect("settled after the reallocation", {});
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
