// 9. Animation Graph — 노드 그래프 (클립 · 블렌드 스페이스 · 상태 머신 · 상체 레이어 · IK · 출력).
//    편집용 GraphDef (노드 메타데이터 · 연결 · 편집기 좌표) → compileGraph (검증 · 순서 · 버퍼 재사용) → GraphInstance.
//    노드 편집기 GUI 는 Sandbox Studio 몫 — 여기서는 nodeMetadata() 로 노드 정보를 출력해 본다.
#include "common/ExampleRig.hpp"

#include <kinetoryta/graph/AnimationGraph.hpp>

using namespace kinetoryta;

int main() {
    auto s = example::makeHumanoid();
    GraphDef g;
    g.name = "Character";
    g.parameters = {{"speed", ParameterType::Float}, {"attack", ParameterType::Float},
                    {"handTarget", ParameterType::Vector3}, {"move", ParameterType::Bool}};
    g.resources.clips = {example::makePoseClip("Idle", "legL", {1, 0, 0}, 0.f), example::makeWalk("Walk", 1.f, 1.5f, 0.4f),
                         example::makeWalk("Run", 0.7f, 4.f, 0.8f), example::makePoseClip("Swing", "armR", {1, 0, 0}, -1.f)};
    g.resources.masks = {BoneMask::fromBranch(*s, "chest")};
    StateMachineDef sm;
    sm.states = {{"Idle", 0, 1.f}, {"Move", 1, 1.f}};
    TransitionDef go;
    go.from = "Idle";
    go.to = "Move";
    go.conditions = {{"move", ConditionOp::IsTrue}};
    go.duration = 0.2f;
    TransitionDef stop = go;
    stop.from = "Move";
    stop.to = "Idle";
    stop.conditions = {{"move", ConditionOp::IsFalse}};
    sm.transitions = {go, stop};
    g.resources.stateMachines = {sm};

    const u32 idle = g.addNode(NodeType::ClipPlayer, "IdleClip");
    g.nodes[idle].set("clip", 0);
    const u32 loco = g.addNode(NodeType::BlendSpace1D, "Locomotion");
    g.nodes[loco].set("clip0", 1).set("position0", 1.5f).set("clip1", 2).set("position1", 4.f).set("xParam", std::string("speed"));
    const u32 states = g.addNode(NodeType::StateMachine, "States", {idle, loco});
    g.nodes[states].set("stateMachine", 0);
    const u32 swing = g.addNode(NodeType::ClipPlayer, "SwingClip");
    g.nodes[swing].set("clip", 3);
    const u32 layer = g.addNode(NodeType::LayerBlend, "UpperBody", {states, swing});
    g.nodes[layer].set("layerMask1", 0).set("layerWeightParam1", std::string("attack"));
    const u32 ik = g.addNode(NodeType::IK, "HandIK", {layer});
    g.nodes[ik].set("algorithm", 0).set("root", std::string("armL")).set("tip", std::string("handL")).set(
        "targetParam", std::string("handTarget"));
    g.output = g.addNode(NodeType::Output, "Out", {ik});

    for (const NodeDef& n : g.nodes) {
        const NodeMetadata& meta = nodeMetadata(n.type);
        std::printf("node %-11s type %-12s category %-10s inputs %zu\n", n.name.c_str(), nodeTypeName(n.type),
                    meta.category, n.inputs.size());
    }
    auto compiled = compileGraph(g, s);
    if (!compiled) {
        std::printf("compile failed: %s\n", compiled.error().message.c_str());
        return 1;
    }
    std::printf("compiled: %zu nodes, %u pose buffers, execution order:", (*compiled)->nodes().size(),
                (*compiled)->poseBufferCount());
    for (u32 n : (*compiled)->executionOrder()) {
        std::printf(" %u", n);
    }
    std::printf("\n");

    GraphInstance inst(*compiled);
    Pose pose(*s);
    EventQueue events;
    auto run = [&](const char* label, f32 seconds) {
        for (f32 t = 0.f; t < seconds; t += 1.f / 30.f) {
            events.clear();
            inst.update(1.f / 30.f, &events);
        }
        inst.evaluate(pose);
        std::printf("%-22s state %-4s legL x-rot %.3f armR x-rot %.3f, root motion z %.3f\n", label,
                    std::string(inst.stateMachine((*compiled)->compiledIndex(states))->currentStateName()).c_str(),
                    toAxisAngle(pose.rotations()[*s->findBone("legL")]).angle,
                    toAxisAngle(pose.rotations()[*s->findBone("armR")]).angle, inst.rootMotionDelta().translation.z);
    };
    run("idle", 0.5f);
    inst.parameters().setBool("move", true);
    inst.parameters().setFloat("speed", 3.f);
    run("move speed 3", 0.5f);
    inst.parameters().setFloat("attack", 1.f);
    run("move + attack layer", 0.3f);
    EXAMPLE_CHECK(std::abs(toAxisAngle(pose.rotations()[*s->findBone("armR")]).angle - 1.f) < 1e-3f);
    inst.parameters().setVector("handTarget", {0.5f, 1.2f, -0.3f});
    run("hand IK", 0.1f);

    std::printf("debug: %zu node records, last evaluate %llu ns\n", inst.debugInfo().size(),
                static_cast<unsigned long long>(inst.lastEvaluateNanoseconds()));
    return 0;
}
