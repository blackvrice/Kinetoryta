#include <doctest/doctest.h>

#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/graph/AnimationGraph.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {

std::shared_ptr<const AnimationClip> makePoseClip(const char* name, const char* bone, f32 angle, f32 duration = 1.f) {
    ClipBuilder b(name);
    b.setDuration(duration).setLooping(true);
    b.addRotationKey(bone, 0.f, fromAxisAngle({1, 0, 0}, angle));
    b.addRotationKey(bone, duration, fromAxisAngle({1, 0, 0}, angle));
    return *b.build();
}

f32 angleX(const Pose& p, BoneIndex b) {
    const AxisAngle aa = toAxisAngle(p.rotations()[b]);
    return aa.angle * (aa.axis.x < 0.f ? -1.f : 1.f);
}

// 걷기 (하체) + 공격 (상체) 레이어 + 블렌드 스페이스 + 상태 머신 + IK
GraphDef makeCharacterGraph(const std::shared_ptr<const Skeleton>& s) {
    GraphDef g;
    g.name = "Character";
    g.parameters = {{"speed", ParameterType::Float}, {"attack", ParameterType::Float},
                    {"handTarget", ParameterType::Vector3}, {"ikWeight", ParameterType::Float},
                    {"move", ParameterType::Bool}};
    g.resources.clips = {makePoseClip("Idle", "legL", 0.f), makePoseClip("Walk", "legL", 0.4f),
                         makePoseClip("Run", "legL", 0.8f), makePoseClip("Swing", "chest", 0.6f)};
    g.resources.masks = {BoneMask::fromBranch(*s, "chest")};
    StateMachineDef sm;
    sm.states = {{"Idle", 0, 1.f}, {"Move", 1, 1.f}};
    TransitionDef go;
    go.from = "Idle";
    go.to = "Move";
    go.conditions = {{"move", ConditionOp::IsTrue}};
    go.duration = 0.f;
    TransitionDef stop = go;
    stop.from = "Move";
    stop.to = "Idle";
    stop.conditions = {{"move", ConditionOp::IsFalse}};
    sm.transitions = {go, stop};
    g.resources.stateMachines = {sm};

    const u32 idle = g.addNode(NodeType::ClipPlayer, "IdleClip");
    g.nodes[idle].set("clip", 0);
    const u32 space = g.addNode(NodeType::BlendSpace1D, "Locomotion");
    g.nodes[space].set("clip0", 1).set("position0", 1.f).set("clip1", 2).set("position1", 4.f).set("xParam",
                                                                                                   std::string("speed"));
    const u32 smn = g.addNode(NodeType::StateMachine, "States", {idle, space});
    g.nodes[smn].set("stateMachine", 0);
    const u32 swing = g.addNode(NodeType::ClipPlayer, "SwingClip");
    g.nodes[swing].set("clip", 3);
    const u32 layer = g.addNode(NodeType::LayerBlend, "UpperBody", {smn, swing});
    g.nodes[layer].set("layerMask1", 0).set("layerWeightParam1", std::string("attack"));
    const u32 cache = g.addNode(NodeType::PoseCache, "Cache", {layer});
    const u32 ik = g.addNode(NodeType::IK, "HandIK", {cache});
    g.nodes[ik]
        .set("algorithm", 0)
        .set("root", std::string("armL"))
        .set("tip", std::string("handL"))
        .set("targetParam", std::string("handTarget"))
        .set("weightParam", std::string("ikWeight"));
    const u32 out = g.addNode(NodeType::Output, "Out", {ik});
    (void)out;
    return g;
}

} // namespace

TEST_CASE("Graph: metadata describes every node type") {
    for (u32 t = 0; t < static_cast<u32>(NodeType::Count); ++t) {
        const NodeMetadata& m = nodeMetadata(static_cast<NodeType>(t));
        CHECK(static_cast<u32>(m.type) == t);
        CHECK(m.name != nullptr);
        CHECK(std::string(nodeTypeName(m.type)) == m.name);
    }
    CHECK(nodeMetadata(NodeType::IK).properties.size() > 3);
}

TEST_CASE("Graph: compile, execution order and buffer reuse") {
    auto s = makeHumanoid();
    GraphDef def = makeCharacterGraph(s);
    def.nodes[def.addNode(NodeType::ClipPlayer, "Orphan")].set("clip", 0); // 닿지 않는 노드: 경고
    auto g = compileGraph(def, s);
    REQUIRE(g.has_value());
    const CompiledGraph& cg = **g;
    CHECK(cg.nodes().size() == 8);
    CHECK(cg.compiledIndex(def.findNode("Orphan")) == kInvalidIndex);
    CHECK_FALSE(cg.report().issues().empty());
    // 실행 순서: 입력이 먼저
    std::vector<u32> pos(cg.nodes().size());
    for (u32 i = 0; i < cg.executionOrder().size(); ++i) {
        pos[cg.executionOrder()[i]] = i;
    }
    for (u32 v = 0; v < cg.nodes().size(); ++v) {
        for (u32 in : cg.nodes()[v].inputs) {
            CHECK(pos[in] < pos[v]);
        }
    }
    CHECK(cg.executionOrder().back() == cg.outputNode());
    CHECK(cg.poseBufferCount() < cg.nodes().size() - 1); // 재사용
    const u32 ikNode = cg.compiledIndex(def.findNode("HandIK"));
    CHECK(cg.dependencies(ikNode).size() == 6);
}

TEST_CASE("Graph: evaluation follows parameters (state machine, blend space, layers, IK)") {
    auto s = makeHumanoid();
    auto g = *compileGraph(makeCharacterGraph(s), s);
    GraphInstance inst(g);
    Pose pose(*s);
    const BoneIndex legL = *s->findBone("legL");
    const BoneIndex chest = *s->findBone("chest");
    inst.update(0.016f);
    inst.evaluate(pose);
    CHECK(angleX(pose, legL) == doctest::Approx(0.f).epsilon(1e-4));

    inst.parameters().setBool("move", true);
    inst.parameters().setFloat("speed", 2.5f); // Walk 와 Run 의 가운데
    inst.update(0.016f);
    inst.evaluate(pose);
    CHECK(angleX(pose, legL) == doctest::Approx(0.6f).epsilon(1e-3));
    CHECK(angleX(pose, chest) == doctest::Approx(0.f).epsilon(1e-4));

    inst.parameters().setFloat("attack", 1.f); // 상체 레이어
    inst.update(0.016f);
    inst.evaluate(pose);
    CHECK(angleX(pose, chest) == doctest::Approx(0.6f).epsilon(1e-3));
    CHECK(angleX(pose, legL) == doctest::Approx(0.6f).epsilon(1e-3)); // 하체는 그대로

    const Vec3 target{0.5f, 1.3f, 0.2f};
    inst.parameters().setVector("handTarget", target);
    inst.parameters().setFloat("ikWeight", 1.f);
    inst.update(0.016f);
    inst.evaluate(pose);
    const Vec3 hand = modelTransformOf(*s, pose, *s->findBone("handL")).translation;
    CHECK(length(hand - target) < 1e-2f);

    // 관련 없는 노드는 평가하지 않는다 (Idle 클립)
    const u32 idleNode = g->compiledIndex(0);
    CHECK_FALSE(inst.debugInfo()[idleNode].evaluated);
}

TEST_CASE("Graph: clip events and root motion flow through the graph") {
    auto s = makeHumanoid();
    GraphDef def;
    def.resources.clips = {makeWalk(1.f, 2.f)};
    const u32 c = def.addNode(NodeType::ClipPlayer, "Walk");
    def.nodes[c].set("clip", 0);
    def.addNode(NodeType::Output, "Out", {c});
    auto g = *compileGraph(def, s);
    GraphInstance inst(g);
    EventQueue q;
    f32 travelled = 0.f;
    for (int i = 0; i < 50; ++i) {
        inst.update(1.f / 60.f, &q);
        travelled += -inst.rootMotionDelta().translation.z;
    }
    CHECK(travelled == doctest::Approx(2.f * 50.f / 60.f).epsilon(1e-2));
    CHECK(q.size() == 2); // FootstepL (0 초) · FootstepR (0.5 초)
}

TEST_CASE("Graph: selector, sequence, procedural and custom nodes") {
    auto s = makeHumanoid();
    const BoneIndex legL = *s->findBone("legL");
    struct Mirror final : AnimNode {
        void update(const GraphContext&) override {}
        void evaluate(const GraphContext&, std::span<const Pose* const> in, Pose& out) override {
            out.copyFrom(*in[0]);
            for (u32 b = 0; b < out.boneCount(); ++b) {
                out.rotations()[b] = inverse(out.rotations()[b]);
            }
        }
    };
    GraphDef def;
    def.parameters = {{"pick", ParameterType::Int}};
    def.resources.clips = {makePoseClip("A", "legL", 0.2f, 0.5f), makePoseClip("B", "legL", 0.4f, 0.5f)};
    def.resources.procedurals = {[](const GraphContext&, f32, Pose& p) { p.translations()[0].y += 1.f; }};
    def.resources.customNodes = {[] { return std::make_unique<Mirror>(); }};
    const u32 a = def.addNode(NodeType::ClipPlayer, "A");
    def.nodes[a].set("clip", 0);
    const u32 b = def.addNode(NodeType::ClipPlayer, "B");
    def.nodes[b].set("clip", 1);
    const u32 seq = def.addNode(NodeType::Sequence, "Seq", {a, b});
    def.nodes[seq].set("loop", true);
    const u32 sel = def.addNode(NodeType::Selector, "Sel", {a, seq});
    def.nodes[sel].set("indexParam", std::string("pick")).set("fade", 0.2f);
    const u32 proc = def.addNode(NodeType::Procedural, "Lift", {sel});
    def.nodes[proc].set("procedural", 0);
    const u32 cust = def.addNode(NodeType::Custom, "Mirror", {proc});
    def.nodes[cust].set("factory", 0);
    def.addNode(NodeType::Output, "Out", {cust});
    auto g = compileGraph(def, s);
    REQUIRE(g.has_value());
    CHECK((*g)->nodes()[(*g)->compiledIndex(seq)].duration == doctest::Approx(1.f));
    GraphInstance inst(*g);
    Pose pose(*s);
    inst.update(0.01f);
    inst.evaluate(pose);
    CHECK(angleX(pose, legL) == doctest::Approx(-0.2f).epsilon(1e-3)); // 반전
    CHECK(pose.translations()[0].y == doctest::Approx(1.f));
    inst.parameters().setInt("pick", 1); // 시퀀스로 0.2 초 페이드
    inst.update(0.1f);
    inst.evaluate(pose);
    CHECK(angleX(pose, legL) == doctest::Approx(-0.2f).epsilon(1e-3)); // 둘 다 A 자세 (시퀀스 처음)
    inst.update(0.6f); // 시퀀스 0.6 초 → B
    inst.evaluate(pose);
    CHECK(angleX(pose, legL) == doctest::Approx(-0.4f).epsilon(1e-3));
}

TEST_CASE("Graph: invalid graphs are rejected") {
    auto s = makeHumanoid();
    auto expectFail = [&](GraphDef d) { CHECK_FALSE(compileGraph(d, s).has_value()); };
    {
        GraphDef d;
        d.addNode(NodeType::ClipPlayer, "X");
        expectFail(d); // 출력 없음
    }
    {
        GraphDef d;
        const u32 b1 = d.addNode(NodeType::PoseCache, "B1", {1});
        d.addNode(NodeType::PoseCache, "B2", {b1});
        d.addNode(NodeType::Output, "Out", {b1});
        expectFail(d); // 순환
    }
    {
        GraphDef d;
        const u32 c = d.addNode(NodeType::ClipPlayer, "C");
        d.nodes[c].set("clip", 5);
        d.addNode(NodeType::Output, "Out", {c});
        expectFail(d); // 자원 없음
    }
    {
        GraphDef d = makeCharacterGraph(s);
        d.nodes[d.findNode("HandIK")].set("tip", std::string("nope"));
        expectFail(d); // 뼈 없음
    }
    {
        GraphDef d = makeCharacterGraph(s);
        d.nodes[d.findNode("HandIK")].set("targetParam", std::string("speed"));
        expectFail(d); // 매개변수 타입
    }
    {
        GraphDef d = makeCharacterGraph(s);
        d.nodes[d.findNode("UpperBody")].inputs.clear();
        expectFail(d); // 입력 수
    }
    {
        GraphDef d = makeCharacterGraph(s);
        d.nodes[d.findNode("States")].inputs.pop_back();
        expectFail(d); // 상태 머신 동작 번호가 입력보다 크다
    }
}
