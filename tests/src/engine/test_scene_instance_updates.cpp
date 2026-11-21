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

// The incremental instance-buffer update: SceneGraph::GetTransformChangedInstances (the instances whose record, current and
// previous transform, a refresh changes) and PlanRecordWrites (the buffer writes Scene::RefreshBuffers makes for them).

#include <donut/engine/Scene.h>
#include <donut/engine/SceneGraph.h>
#include <algorithm>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>

using namespace donut::engine;

namespace
{
    struct TestScene
    {
        std::shared_ptr<SceneGraph> graph = std::make_shared<SceneGraph>();
        std::shared_ptr<MeshInfo> mesh = std::make_shared<MeshInfo>();
        std::shared_ptr<SceneGraphNode> root = std::make_shared<SceneGraphNode>();
        std::shared_ptr<SceneGraphNode> group;
        std::vector<std::shared_ptr<SceneGraphNode>> leaves; // a, b under group; c under the root; a camera node last
        uint32_t frame = 0;

        TestScene()
        {
            graph->SetRootNode(root);
            group = graph->Attach(root, std::make_shared<SceneGraphNode>());
            leaves.push_back(graph->AttachLeafNode(group, std::make_shared<MeshInstance>(mesh)));
            leaves.push_back(graph->AttachLeafNode(group, std::make_shared<MeshInstance>(mesh)));
            leaves.push_back(graph->AttachLeafNode(root, std::make_shared<MeshInstance>(mesh)));
            leaves.push_back(graph->AttachLeafNode(root, std::make_shared<PerspectiveCamera>()));
        }

        int Index(size_t leaf) const { return static_cast<MeshInstance*>(leaves[leaf]->GetLeaf().get())->GetInstanceIndex(); }

        // The sorted instance indices the refresh reports, against the expected leaves.
        bool Refresh(std::vector<size_t> expectedLeaves, const char* step)
        {
            graph->Refresh(frame++);
            std::vector<uint32_t> reported = graph->GetTransformChangedInstances();
            std::vector<uint32_t> expected;
            for (size_t leaf : expectedLeaves)
                expected.push_back(uint32_t(Index(leaf)));
            std::sort(reported.begin(), reported.end());
            std::sort(expected.begin(), expected.end());
            if (reported == expected)
                return true;
            fprintf(stderr, "%s: reported %zu instances, expected %zu\n", step, reported.size(), expected.size());
            return false;
        }

        void Move(size_t leaf, double x) { leaves[leaf]->SetTranslation(dm::double3(x, 0.0, 0.0)); }
    };

    bool ReportTestResult(char const* name, bool pass)
    {
        printf("%s: %s\n", name, pass ? "PASS" : "FAIL");
        return pass;
    }

    bool TestLoadAndStill()
    {
        TestScene scene;
        bool pass = scene.Refresh({}, "first refresh applies the structure");
        pass &= scene.Refresh({}, "nothing moved");
        return pass;
    }

    bool TestTransformBeforeFirstRefresh()
    {
        TestScene scene;
        scene.Move(0, 1.0);
        bool pass = scene.Refresh({}, "structure refresh reports nothing");
        pass &= scene.Refresh({ 0 }, "previous transform catches up");
        pass &= scene.Refresh({}, "settled");
        return pass;
    }

    bool TestOneNodeMoves()
    {
        TestScene scene;
        bool pass = scene.Refresh({}, "load");
        scene.Move(2, 1.0);
        pass &= scene.Refresh({ 2 }, "moved");
        scene.Move(2, 2.0);
        pass &= scene.Refresh({ 2 }, "moved again");
        pass &= scene.Refresh({ 2 }, "previous transform catches up");
        pass &= scene.Refresh({}, "settled");
        scene.Move(2, 0.0);
        pass &= scene.Refresh({ 2 }, "moved back");
        pass &= scene.Refresh({ 2 }, "previous transform catches up after the reset");
        pass &= scene.Refresh({}, "settled after the reset");
        return pass;
    }

    bool TestGroupMoves()
    {
        TestScene scene;
        bool pass = scene.Refresh({}, "load");
        scene.group->SetTranslation(dm::double3(0.0, 1.0, 0.0));
        pass &= scene.Refresh({ 0, 1 }, "group moved");
        scene.Move(0, 3.0);
        pass &= scene.Refresh({ 0, 1 }, "child moved while the group catches up");
        pass &= scene.Refresh({ 0 }, "child catches up");
        pass &= scene.Refresh({}, "settled");
        return pass;
    }

    bool TestCameraOnlyMoves()
    {
        TestScene scene;
        bool pass = scene.Refresh({}, "load");
        scene.Move(3, 5.0);
        pass &= scene.Refresh({}, "camera moved");
        pass &= scene.Refresh({}, "camera catches up");
        return pass;
    }

    bool TestMoveWithStructureChange()
    {
        TestScene scene;
        bool pass = scene.Refresh({}, "load");
        scene.Move(0, 1.0);
        scene.Move(2, 1.0);
        scene.leaves.push_back(scene.graph->AttachLeafNode(scene.root, std::make_shared<MeshInstance>(scene.mesh)));
        pass &= scene.Refresh({}, "moved and attached: the structure refresh reports nothing");
        pass &= scene.Refresh({ 0, 2 }, "previous transforms catch up");
        scene.Move(4, 1.0);
        pass &= scene.Refresh({ 4 }, "the new instance moved");
        scene.Move(1, 1.0);
        scene.graph->Detach(scene.leaves[4]);
        scene.leaves.pop_back();
        pass &= scene.Refresh({}, "moved and detached: the structure refresh reports nothing");
        pass &= scene.Refresh({ 1 }, "previous transform catches up after the detach");
        pass &= scene.Refresh({}, "settled");
        return pass;
    }

    // A skinned instance's record holds its own node's transforms; joint moves change only the vertices skinning writes.
    bool TestSkinnedMesh()
    {
        TestScene scene;
        auto skinned = std::make_shared<SkinnedMeshInstance>(std::make_shared<SceneTypeFactory>(), std::make_shared<MeshInfo>());
        auto joint = scene.graph->Attach(scene.root, std::make_shared<SceneGraphNode>());
        joint->SetLeaf(std::make_shared<SkinnedMeshReference>(skinned));
        skinned->joints.push_back({ joint, dm::float4x4::identity() });
        scene.leaves.push_back(scene.graph->AttachLeafNode(scene.root, skinned));
        bool pass = scene.Refresh({}, "load");
        joint->SetTranslation(dm::double3(0.0, 1.0, 0.0));
        pass &= scene.Refresh({}, "a joint moved: no record changes");
        pass &= skinned->GetLastUpdateFrameIndex() == scene.frame - 1;
        pass &= scene.Refresh({}, "the joint catches up");
        scene.Move(4, 2.0);
        pass &= scene.Refresh({ 4 }, "the skinned instance's node moved");
        pass &= scene.Refresh({ 4 }, "the skinned instance catches up");
        pass &= scene.Refresh({}, "settled");
        return pass;
    }

    bool CheckPlan(const std::vector<uint32_t>& indices, size_t recordCount, uint32_t mergeGap, size_t maxWrites,
        const std::vector<RecordRange>& expected, const char* step)
    {
        std::vector<RecordRange> ranges;
        std::vector<uint32_t> gaps;
        PlanRecordWrites(indices, recordCount, mergeGap, maxWrites, ranges, gaps);
        bool same = ranges.size() == expected.size();
        for (size_t i = 0; same && i < ranges.size(); ++i)
            same = ranges[i].first == expected[i].first && ranges[i].count == expected[i].count;
        if (!same)
        {
            fprintf(stderr, "%s: planned", step);
            for (const auto& range : ranges)
                fprintf(stderr, " [%u, +%u)", range.first, range.count);
            fprintf(stderr, "\n");
        }
        return same;
    }

    bool TestPlanCases()
    {
        bool pass = CheckPlan({}, 100, 2, 64, {}, "nothing changed");
        pass &= CheckPlan({ 5 }, 100, 2, 64, { { 5, 1 } }, "one record");
        pass &= CheckPlan({ 10, 11, 12 }, 100, 2, 64, { { 10, 3 } }, "adjacent records");
        pass &= CheckPlan({ 10, 13 }, 100, 2, 64, { { 10, 4 } }, "a gap of two is copied");
        pass &= CheckPlan({ 10, 14 }, 100, 2, 64, { { 10, 1 }, { 14, 1 } }, "a gap of three is not");
        pass &= CheckPlan({ 99 }, 100, 2, 64, { { 99, 1 } }, "the last record");
        std::vector<uint32_t> half, lessThanHalf;
        for (uint32_t i = 0; i < 50; ++i) half.push_back(i * 2);
        for (uint32_t i = 0; i < 49; ++i) lessThanHalf.push_back(i);
        pass &= CheckPlan(half, 100, 2, 64, { { 0, 100 } }, "half the records: one write of all");
        pass &= CheckPlan(lessThanHalf, 100, 2, 64, { { 0, 49 } }, "under half: only the run");
        pass &= CheckPlan({ 0, 100, 150, 300, 1000 }, 10000, 0, 3, { { 0, 151 }, { 300, 1 }, { 1000, 1 } },
            "over the cap: the narrowest gaps close");
        pass &= CheckPlan({ 0, 10, 20, 30 }, 1000, 0, 2, { { 0, 1 }, { 10, 21 } }, "equal gaps: the first stays open");
        pass &= CheckPlan({ 0, 50 }, 1000, 0, 1, { { 0, 51 } }, "one write");
        pass &= CheckPlan({ 0 }, 1, 2, 64, { { 0, 1 } }, "a single record");
        return pass;
    }

    // Every changed record written, ranges ordered and disjoint inside the buffer, within the cap, and one write of all
    // records whenever the plan covers half of them.
    bool TestPlanProperties()
    {
        std::mt19937 random(1234);
        std::vector<RecordRange> ranges;
        std::vector<uint32_t> gaps;
        for (int trial = 0; trial < 2000; ++trial)
        {
            const size_t recordCount = 1 + random() % 5000;
            const size_t maxWrites = 1 + random() % 70;
            const uint32_t mergeGap = random() % 4;
            std::vector<uint32_t> indices;
            const uint32_t density = 1 + random() % 1000;
            for (uint32_t i = 0; i < recordCount; ++i)
                if (random() % density == 0)
                    indices.push_back(i);
            PlanRecordWrites(indices, recordCount, mergeGap, maxWrites, ranges, gaps);
            size_t covered = 0, next = 0;
            bool ok = indices.empty() == ranges.empty();
            for (const auto& range : ranges)
            {
                ok &= range.count != 0 && range.first >= next && size_t(range.first) + range.count <= recordCount;
                next = size_t(range.first) + range.count + 1;
                covered += range.count;
            }
            const bool all = ranges.size() == 1 && ranges[0].first == 0 && ranges[0].count == recordCount;
            ok &= ranges.size() <= maxWrites || all;
            ok &= all || covered * 2 < recordCount;
            for (uint32_t index : indices)
                ok &= std::any_of(ranges.begin(), ranges.end(),
                    [index](const RecordRange& range) { return index >= range.first && index < range.first + range.count; });
            if (!ok)
            {
                fprintf(stderr, "trial %d: records %zu, changed %zu, cap %zu, gap %u\n", trial, recordCount, indices.size(), maxWrites, mergeGap);
                return false;
            }
        }
        return true;
    }
}

int main(int, char**)
{
    bool pass = true;
    pass &= ReportTestResult("Load and still", TestLoadAndStill());
    pass &= ReportTestResult("Transform before the first refresh", TestTransformBeforeFirstRefresh());
    pass &= ReportTestResult("One node moves", TestOneNodeMoves());
    pass &= ReportTestResult("Group moves", TestGroupMoves());
    pass &= ReportTestResult("Camera only moves", TestCameraOnlyMoves());
    pass &= ReportTestResult("Move with a structure change", TestMoveWithStructureChange());
    pass &= ReportTestResult("Skinned mesh", TestSkinnedMesh());
    pass &= ReportTestResult("Write plan cases", TestPlanCases());
    pass &= ReportTestResult("Write plan properties", TestPlanProperties());
    return pass ? 0 : 1;
}
