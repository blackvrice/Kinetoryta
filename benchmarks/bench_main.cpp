// Kinetoryta 벤치마크 — 외부 라이브러리 없이 직접 잰다 (평균 · P50 · P95 · P99 · 처리량 · 할당 수 · CPU 사용률).
//
//   kinetoryta_bench                 # 전체 (수 분)
//   kinetoryta_bench --quick         # 작은 규모 (CI 연기 시험)
//   kinetoryta_bench --filter Skin   # 이름에 포함된 것만
//   kinetoryta_bench --json out.json # 결과 파일
//
// 결과는 이 실행 환경 (CPU · 컴파일러 · 빌드 설정) 의 실측값일 뿐이다. 다른 기계와 비교하지 않는다.
// 머리말에 CPU 기능 · SIMD 경로 · 빌드 설정을 함께 적는다.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <new>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  define NOMINMAX
#  include <windows.h>
#  include <psapi.h>
#else
#  include <sys/resource.h>
#  include <sys/time.h>
#endif

#include "SkeletalFixtures.hpp"

#include <kinetoryta/compression/Compression.hpp>
#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/core/Simd.hpp>
#include <kinetoryta/core/Version.hpp>
#include <kinetoryta/graph/AnimationGraph.hpp>
#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/skeletal/Lod.hpp>
#include <kinetoryta/skinning/Skinning.hpp>
#include <kinetoryta/timeline/Timeline.hpp>
#include <kinetoryta/tween/TweenManager.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;
using Clock = std::chrono::steady_clock;

// ---- 할당 계수 (전역 operator new 교체) ------------------------------------------------------------------------
namespace {
std::atomic<u64> g_allocs{0};
std::atomic<u64> g_allocBytes{0};
} // namespace
#if defined(__GNUC__) && !defined(__clang__)
// 교체한 new/delete 가 malloc/free 짝인데, GCC 는 한쪽만 인라인하면 짝이 다르다고 본다 (오탐)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif
void* operator new(std::size_t n) {
    g_allocs.fetch_add(1, std::memory_order_relaxed);
    g_allocBytes.fetch_add(n, std::memory_order_relaxed);
    if (void* p = std::malloc(n == 0 ? 1 : n)) {
        return p;
    }
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    return operator new(n);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

namespace {

// ---- 측정 -------------------------------------------------------------------------------------------------------
struct Options {
    bool quick = false;
    std::string filter;
    std::string json;
    f64 minSeconds = 0.3;
};
Options g_opt;

struct Row {
    std::string group;
    std::string name;
    std::string params;
    u64 samples = 0;
    f64 meanUs = 0, p50Us = 0, p95Us = 0, p99Us = 0;
    f64 itemsPerSecond = 0;   // items / 평균 시간
    f64 allocsPerCall = 0;    // 정상 상태 (예열 뒤)
    f64 cpuUtilization = -1;  // 프로세스 CPU 시간 / 벽시계 (멀티스레드 측정만)
    std::string note;
};
std::vector<Row> g_rows;

f64 processCpuSeconds() {
#if defined(_WIN32)
    FILETIME c, e, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) {
        return 0;
    }
    auto toS = [](FILETIME f) {
        ULARGE_INTEGER x;
        x.LowPart = f.dwLowDateTime;
        x.HighPart = f.dwHighDateTime;
        return static_cast<f64>(x.QuadPart) * 1e-7;
    };
    return toS(k) + toS(u);
#else
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
    return static_cast<f64>(r.ru_utime.tv_sec + r.ru_stime.tv_sec) +
           static_cast<f64>(r.ru_utime.tv_usec + r.ru_stime.tv_usec) * 1e-6;
#endif
}

u64 peakMemoryBytes() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return pmc.PeakWorkingSetSize;
    }
    return 0;
#else
    rusage r{};
    getrusage(RUSAGE_SELF, &r);
#  if defined(__APPLE__)
    return static_cast<u64>(r.ru_maxrss);
#  else
    return static_cast<u64>(r.ru_maxrss) * 1024u;
#  endif
#endif
}

bool selected(const std::string& group, const std::string& name) {
    return g_opt.filter.empty() || (group + "/" + name).find(g_opt.filter) != std::string::npos;
}

// fn 하나 = 한 번 측정 (한 프레임). items = 한 번에 처리하는 항목 수 (처리량용)
Row& measure(const std::string& group, const std::string& name, const std::string& params, f64 items,
             const std::function<void()>& fn, bool trackCpu = false) {
    Row r;
    r.group = group;
    r.name = name;
    r.params = params;
    for (int i = 0; i < 3; ++i) {
        fn(); // 예열 (캐시 · 지연 할당)
    }
    std::vector<f64> us;
    us.reserve(4096);
    const u64 a0 = g_allocs.load();
    const f64 cpu0 = processCpuSeconds();
    const auto start = Clock::now();
    const f64 minS = g_opt.quick ? g_opt.minSeconds * 0.3 : g_opt.minSeconds;
    while (true) {
        const auto t0 = Clock::now();
        fn();
        const auto t1 = Clock::now();
        us.push_back(std::chrono::duration<f64, std::micro>(t1 - t0).count());
        const f64 elapsed = std::chrono::duration<f64>(t1 - start).count();
        if ((elapsed >= minS && us.size() >= 15) || us.size() >= 20000 || elapsed > minS * 20) {
            break;
        }
    }
    const f64 wall = std::chrono::duration<f64>(Clock::now() - start).count();
    const f64 cpu = processCpuSeconds() - cpu0;
    const u64 allocs = g_allocs.load() - a0;
    std::vector<f64> sorted = us;
    std::sort(sorted.begin(), sorted.end());
    auto pct = [&](f64 p) {
        const usize i = std::min(sorted.size() - 1, static_cast<usize>(p * static_cast<f64>(sorted.size() - 1) + 0.5));
        return sorted[i];
    };
    f64 sum = 0;
    for (f64 v : us) {
        sum += v;
    }
    r.samples = us.size();
    r.meanUs = sum / static_cast<f64>(us.size());
    r.p50Us = pct(0.5);
    r.p95Us = pct(0.95);
    r.p99Us = pct(0.99);
    r.itemsPerSecond = r.meanUs > 0 ? items / (r.meanUs * 1e-6) : 0;
    r.allocsPerCall = static_cast<f64>(allocs) / static_cast<f64>(us.size());
    if (trackCpu && wall > 0) {
        r.cpuUtilization = cpu / wall;
    }
    std::printf("  %-14s %-34s %-22s mean %10.3f us  p95 %10.3f  p99 %10.3f  %12.0f items/s  alloc/call %.2f%s\n",
                group.c_str(), name.c_str(), params.c_str(), r.meanUs, r.p95Us, r.p99Us, r.itemsPerSecond,
                r.allocsPerCall,
                r.cpuUtilization >= 0 ? (" cpu " + std::to_string(r.cpuUtilization).substr(0, 4)).c_str() : "");
    std::fflush(stdout);
    g_rows.push_back(std::move(r));
    return g_rows.back();
}

template <class T>
void doNotOptimize(const T& v) {
    static volatile const void* sink;
    sink = &v;
    (void)sink;
}

// ---- 자료 만들기 ---------------------------------------------------------------------------------------------------
// 사람형 17 뼈 + 손 · 가슴 아래 보조 뼈로 boneCount 까지
std::shared_ptr<const Skeleton> makeSkeleton(u32 boneCount) {
    auto base = makeHumanoid();
    SkeletonBuilder b;
    for (u32 i = 0; i < base->boneCount(); ++i) {
        const BoneIndex p = base->parent(i);
        b.addBone(std::string(base->boneName(i)), p == kNoParent ? std::string() : std::string(base->boneName(p)),
                  base->restPose()[i]);
    }
    const char* anchors[] = {"handL", "handR", "chest", "head", "footL", "footR"};
    u32 n = base->boneCount();
    u32 a = 0;
    while (n < boneCount) {
        // 3 마디 사슬 (손가락 · 장신구)
        std::string parent = anchors[a % 6];
        for (u32 k = 0; k < 3 && n < boneCount; ++k, ++n) {
            std::string name = "extra" + std::to_string(n);
            b.addBone(name, parent, Transform::fromTranslation({0.02f, 0.03f, 0.01f * static_cast<f32>(k)}));
            parent = name;
        }
        ++a;
    }
    return *b.build();
}

// 30 Hz · 2 초, 모든 뼈 회전 + 골반 이동 + 이벤트 (발소리)
std::shared_ptr<const AnimationClip> makeClip(const Skeleton& s, const char* name = "Loop", f32 phase = 0.f,
                                              u32 events = 4) {
    ClipBuilder b(name);
    b.setDuration(2.f).setSampleRate(30.f).setLooping(true);
    for (u32 f = 0; f <= 60; ++f) {
        const f32 t = static_cast<f32>(f) / 30.f;
        for (u32 i = 0; i < s.boneCount(); ++i) {
            const f32 ang = 0.3f * std::sin(t * 3.1f + static_cast<f32>(i) * 0.7f + phase);
            b.addRotationKey(std::string(s.boneName(i)), t,
                             s.restPose()[i].rotation * fromAxisAngle(normalize(Vec3{1.f, 0.3f * static_cast<f32>(i % 3), 0.2f}), ang));
        }
        b.addTranslationKey("hips", t, {0.05f * std::sin(t * 6.f), 1.f + 0.02f * std::sin(t * 12.f), -1.4f * t});
    }
    for (u32 e = 0; e < events; ++e) {
        b.addEvent({NameId::of("Foot"), 2.f * (static_cast<f32>(e) + 0.5f) / static_cast<f32>(events)});
    }
    b.setRootMotion({"hips"});
    return *b.build();
}

std::string bones(u32 n) {
    return std::to_string(n) + " bones";
}

// ---- 벤치마크 ------------------------------------------------------------------------------------------------------
void benchCurves() {
    const std::string g = "Curve";
    Curve<f32> c;
    for (int i = 0; i < 64; ++i) {
        c.addKey(static_cast<f32>(i) * 0.1f, std::sin(static_cast<f32>(i)));
    }
    std::vector<f32> times(1000);
    for (usize i = 0; i < times.size(); ++i) {
        times[i] = static_cast<f32>(i) * 0.0063f;
    }
    if (selected(g, "Evaluate (sequential cursor)")) {
        measure(g, "Evaluate (sequential cursor)", "64 keys x1000", 1000, [&] {
            CurveCursor cur;
            f32 acc = 0;
            for (f32 t : times) {
                acc += c.evaluate(t, cur);
            }
            doNotOptimize(acc);
        });
    }
    if (selected(g, "Evaluate (random, binary search)")) {
        std::vector<f32> rnd = times;
        std::reverse(rnd.begin(), rnd.end());
        std::rotate(rnd.begin(), rnd.begin() + 333, rnd.end());
        measure(g, "Evaluate (random, binary search)", "64 keys x1000", 1000, [&] {
            f32 acc = 0;
            for (f32 t : rnd) {
                acc += c.evaluate(t);
            }
            doNotOptimize(acc);
        });
    }
    QuatCurve q(QuatInterpolation::Slerp);
    QuatCurve sq(QuatInterpolation::Squad);
    for (int i = 0; i < 64; ++i) {
        const Quat v = fromAxisAngle(normalize(Vec3{1.f, 0.5f, 0.2f}), static_cast<f32>(i) * 0.3f);
        q.addKey(static_cast<f32>(i) * 0.1f, v);
        sq.addKey(static_cast<f32>(i) * 0.1f, v);
    }
    for (auto [label, curve] : {std::pair{"Quat Slerp curve", &q}, std::pair{"Quat Squad curve", &sq}}) {
        if (selected(g, label)) {
            measure(g, label, "64 keys x1000", 1000, [&, boundCurve = curve] {
                CurveCursor cur;
                Quat acc{};
                for (f32 t : times) {
                    acc = acc * boundCurve->evaluate(t, cur);
                }
                doNotOptimize(acc);
            });
        }
    }
}

void benchKernels() {
    const std::string g = "SIMD";
    constexpr usize n = 4096;
    std::vector<f32> a(n * 4), b(n * 4), out(n * 4);
    for (usize i = 0; i < n; ++i) {
        const Quat qa = fromAxisAngle(normalize(Vec3{1, 0.3f, static_cast<f32>(i % 7)}), 0.01f * static_cast<f32>(i));
        const Quat qb = fromAxisAngle(normalize(Vec3{0.2f, 1, 0.5f}), 0.02f * static_cast<f32>(i));
        std::memcpy(&a[i * 4], &qa, 16);
        std::memcpy(&b[i * 4], &qb, 16);
    }
    std::vector<f32> ma(256 * 16), mb(256 * 16), mo(256 * 16);
    for (usize i = 0; i < ma.size(); ++i) {
        ma[i] = static_cast<f32>(i % 13) * 0.1f;
        mb[i] = static_cast<f32>(i % 7) * 0.2f;
    }
    for (SimdPath p : availableSimdPaths()) {
        const SimdKernels& k = simdKernels(p);
        const std::string path(simdPathName(p));
        if (selected(g, "Quaternion nlerp " + path)) {
            measure(g, "Quaternion nlerp " + path, "4096 quats", n, [&] { k.nlerpQuats(a.data(), b.data(), 0.3f, out.data(), n); });
        }
        if (selected(g, "Float lerp " + path)) {
            measure(g, "Float lerp " + path, "16384 floats", n * 4.0,
                    [&] { k.lerpFloats(a.data(), b.data(), 0.3f, out.data(), n * 4); });
        }
        if (selected(g, "Matrix multiply " + path)) {
            measure(g, "Matrix multiply " + path, "256 mat4", 256, [&] { k.multiplyMatrices(ma.data(), mb.data(), mo.data(), 256); });
        }
    }
    // 스칼라 수학 라이브러리 slerp (참고)
    if (selected(g, "Quaternion slerp (math)")) {
        measure(g, "Quaternion slerp (math)", "4096 quats", n, [&] {
            for (usize i = 0; i < n; ++i) {
                Quat qa, qb;
                std::memcpy(static_cast<void*>(&qa), &a[i * 4], 16);
                std::memcpy(static_cast<void*>(&qb), &b[i * 4], 16);
                const Quat r = slerp(qa, qb, 0.3f);
                std::memcpy(&out[i * 4], &r, 16);
            }
        });
    }
}

void benchSkeletal() {
    const std::string g = "Skeletal";
    for (u32 nb : {32u, 64u, 128u, 256u}) {
        auto s = makeSkeleton(nb);
        auto clip = makeClip(*s);
        auto clip2 = makeClip(*s, "Other", 1.f);
        auto binding = *ClipBinding::create(*s, *clip);
        auto binding2 = *ClipBinding::create(*s, *clip2);
        Pose pose(*s), pose2(*s), out(*s);
        std::vector<Mat4> model(nb), palette(nb);
        SamplingCache cache;
        f32 t = 0.f;
        if (selected(g, "Keyframe sampling")) {
            measure(g, "Keyframe sampling", bones(nb), nb, [&] {
                t = std::fmod(t + 1.f / 60.f, 2.f);
                sampleClip(*clip, *binding, t, pose, &cache);
            });
        }
        if (selected(g, "Local-to-model (FK)")) {
            measure(g, "Local-to-model (FK)", bones(nb), nb, [&] { computeModelMatrices(*s, pose, model); });
        }
        if (selected(g, "Skinning palette")) {
            measure(g, "Skinning palette", bones(nb), nb, [&] { computeSkinningPalette(*s, model, palette); });
        }
        sampleClip(*clip2, *binding2, 0.4f, pose2);
        if (selected(g, "Pose blend")) {
            measure(g, "Pose blend", bones(nb), nb, [&] { blendPoses(pose, pose2, 0.35f, out); });
        }
        if (selected(g, "Player update+evaluate")) {
            AnimationPlayer player(s);
            (void)player.play(clip);
            EventQueue q;
            measure(g, "Player update+evaluate", bones(nb), 1, [&] {
                q.clear();
                player.update(1.f / 60.f, &q);
                player.evaluate(out);
            });
        }
        if (selected(g, "Player cross-fade")) {
            AnimationPlayer player(s);
            (void)player.play(clip);
            int frame = 0;
            measure(g, "Player cross-fade", bones(nb), 1, [&] {
                if (frame++ % 30 == 0) {
                    (void)player.crossFade(frame % 60 == 1 ? clip2 : clip, 0.4f);
                }
                player.update(1.f / 60.f);
                player.evaluate(out);
            });
        }
    }
}

GraphDef makeGraph(const std::shared_ptr<const Skeleton>& s) {
    GraphDef g;
    g.parameters = {{"speed", ParameterType::Float}, {"attack", ParameterType::Float},
                    {"handTarget", ParameterType::Vector3}, {"move", ParameterType::Bool}};
    g.resources.clips = {makeClip(*s, "Idle", 0.f), makeClip(*s, "Walk", 0.5f), makeClip(*s, "Run", 1.f),
                         makeClip(*s, "Swing", 2.f)};
    g.resources.masks = {BoneMask::fromBranch(*s, "chest")};
    StateMachineDef sm;
    sm.states = {{"Idle", 0, 2.f}, {"Move", 1, 2.f}};
    TransitionDef go;
    go.from = "Idle";
    go.to = "Move";
    go.conditions = {{"move", ConditionOp::IsTrue}};
    go.duration = 0.25f;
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
    const u32 ik = g.addNode(NodeType::IK, "HandIK", {layer});
    g.nodes[ik].set("algorithm", 0).set("root", std::string("armL")).set("tip", std::string("handL")).set(
        "targetParam", std::string("handTarget"));
    g.output = g.addNode(NodeType::Output, "Out", {ik});
    return g;
}

void benchGraph() {
    const std::string g = "Graph";
    for (u32 nb : {32u, 64u, 128u}) {
        if (!selected(g, "Graph update+evaluate")) {
            return;
        }
        auto s = makeSkeleton(nb);
        auto cg = *compileGraph(makeGraph(s), s);
        GraphInstance inst(cg);
        inst.parameters().setBool("move", true);
        inst.parameters().setFloat("speed", 2.5f);
        inst.parameters().setFloat("attack", 0.6f);
        inst.parameters().setVector("handTarget", {0.5f, 1.4f, -0.3f});
        Pose out(*s);
        EventQueue q;
        measure(g, "Graph update+evaluate", bones(nb) + ", 7 nodes", 1, [&] {
            q.clear();
            inst.update(1.f / 60.f, &q);
            inst.evaluate(out);
        });
    }
}

void benchIk() {
    const std::string g = "Kinematics";
    auto human = makeHumanoid();
    Pose pose(*human);
    const BoneIndex arm = *human->findBone("armL"), fore = *human->findBone("foreArmL"),
                    hand = *human->findBone("handL");
    if (selected(g, "Two-bone IK")) {
        int i = 0;
        measure(g, "Two-bone IK", "arm", 1, [&] {
            pose.setRest(*human);
            const f32 a = static_cast<f32>(i++ % 100) * 0.01f;
            doNotOptimize(solveTwoBone(*human, pose, arm, fore, hand, {0.4f + 0.1f * a, 1.6f, -0.3f}, {0.3f, 1.4f, 0.5f}, true));
        });
    }
    auto chain = makeChain(12);
    const IkChain c = *makeIkChain(*chain, 0, 11);
    Pose cp(*chain);
    for (auto [label, algo] : {std::pair{"CCD IK", IkAlgorithm::Ccd}, std::pair{"FABRIK IK", IkAlgorithm::Fabrik},
                               std::pair{"Jacobian DLS IK", IkAlgorithm::JacobianDls}}) {
        if (!selected(g, label)) {
            continue;
        }
        IkSettings st;
        st.maxIterations = 16;
        u32 iters = 0;
        u32 calls = 0;
        // 주의: `measure(...).note = 식` 은 C++17 에서 오른쪽이 먼저 평가된다 — 측정 뒤에 따로 쓴다
        Row& row = measure(g, label, "12-bone chain, 16 it", 1, [&, algorithm = algo] {
            cp.setRest(*chain);
            const IkResult r = solveIk(algorithm, *chain, cp, c, {4.f, 6.f, 2.f}, st);
            iters += r.iterations;
            ++calls;
        });
        row.note = "avg iterations " + std::to_string(static_cast<f64>(iters) / std::max(1u, calls)).substr(0, 5);
    }
    if (selected(g, "Forward kinematics chain")) {
        std::vector<Transform> out(c.size());
        measure(g, "Forward kinematics chain", "12 bones", 12, [&] { chainModelTransforms(*chain, cp, c, out); });
    }
}

void benchSkinning() {
    const std::string g = "Skinning";
    auto s = makeSkeleton(64);
    const usize nv = g_opt.quick ? 5000 : 50000;
    std::vector<Vec3> pos(nv), nrm(nv), outP(nv), outN(nv);
    SkinInfluences4 inf;
    inf.joints.resize(nv * 4);
    inf.weights.resize(nv * 4);
    for (usize i = 0; i < nv; ++i) {
        pos[i] = {static_cast<f32>(i % 100) * 0.01f, static_cast<f32>(i / 100) * 0.01f, 0.1f};
        nrm[i] = {0, 0, 1};
        for (usize k = 0; k < 4; ++k) {
            inf.joints[i * 4 + k] = static_cast<u16>((i * 7 + k * 13) % 64);
        }
        inf.weights[i * 4 + 0] = 0.5f;
        inf.weights[i * 4 + 1] = 0.25f;
        inf.weights[i * 4 + 2] = 0.15f;
        inf.weights[i * 4 + 3] = 0.1f;
    }
    Pose pose(*s);
    sampleClip(*makeClip(*s), **ClipBinding::create(*s, *makeClip(*s)), 0.5f, pose);
    std::vector<Mat4> model(64), palette(64);
    computeModelMatrices(*s, pose, model);
    computeSkinningPalette(*s, model, palette);
    const SkinMeshInput in{pos, nrm, {}};
    const SkinMeshOutput out{outP, outN, {}};
    const std::string params = std::to_string(nv) + " verts, 4 inf";
    std::vector<Vec3> reference;
    for (SimdPath p : availableSimdPaths()) {
        const std::string label = "LBS " + std::string(simdPathName(p));
        if (!selected(g, label)) {
            continue;
        }
        SkinOptions o;
        o.useActivePath = false;
        o.forcePath = p;
        Row& r = measure(g, label, params, static_cast<f64>(nv), [&] { skinLinear(in, inf, palette, out, o); });
        if (reference.empty()) {
            reference = outP;
        } else {
            f32 maxDiff = 0;
            for (usize i = 0; i < nv; ++i) {
                maxDiff = std::max(maxDiff, length(outP[i] - reference[i]));
            }
            r.note = "max |diff| vs scalar " + std::to_string(maxDiff);
        }
    }
    if (selected(g, "DQS scalar")) {
        DualQuatPalette dq;
        buildDualQuatPalette(palette, dq);
        measure(g, "DQS scalar", params, static_cast<f64>(nv), [&] { skinDualQuat(in, inf, dq, palette, out); });
    }
    if (selected(g, "LBS parallel")) {
        JobSystemExecutor jobs(JobSystemExecutor::defaultWorkerCount());
        measure(g, "LBS parallel", params + ", " + std::to_string(jobs.slotCount()) + " slots", static_cast<f64>(nv),
                [&] { skinLinearParallel(jobs, in, inf, palette, out); }, true);
    }
}

void benchCompression() {
    const std::string g = "Compression";
    for (u32 nb : {64u, 128u}) {
        auto s = makeSkeleton(nb);
        auto clip = makeClip(*s);
        CompressionSettings st;
        CompressionStats stats;
        std::shared_ptr<const CompressedClip> cc;
        if (selected(g, "Compress")) {
            Row& r = measure(g, "Compress", bones(nb) + ", 2 s @30Hz", 1,
                             [&] { cc = *CompressedClip::compress(*clip, *s, st, &stats); });
            r.note = "ratio " + std::to_string(stats.ratio).substr(0, 5) + " (" + std::to_string(stats.originalBytes) +
                     " -> " + std::to_string(stats.compressedBytes) + " B), max pose err " +
                     std::to_string(stats.maxPoseError * 1000.f).substr(0, 6) + " mm";
        }
        if (!cc) {
            cc = *CompressedClip::compress(*clip, *s, st, &stats);
        }
        if (selected(g, "Decompress (full clip)")) {
            measure(g, "Decompress (full clip)", bones(nb), 1, [&] { doNotOptimize(cc->decompress(*s)); });
        }
        const auto bind = cc->bind(*s);
        auto cbind = *ClipBinding::create(*s, *clip);
        Pose pose(*s);
        f32 t = 0;
        if (selected(g, "Sample compressed (sequential)")) {
            CompressedSamplingCache cache;
            measure(g, "Sample compressed (sequential)", bones(nb), nb, [&] {
                t = std::fmod(t + 1.f / 60.f, 2.f);
                cc->sample(bind, t, pose, &cache);
            });
        }
        if (selected(g, "Sample compressed (random access)")) {
            u32 i = 0;
            measure(g, "Sample compressed (random access)", bones(nb), nb, [&] {
                cc->sample(bind, static_cast<f32>((i++ * 7919u) % 2000u) * 0.001f, pose);
            });
        }
        if (selected(g, "Sample uncompressed (sequential)")) {
            SamplingCache cache;
            measure(g, "Sample uncompressed (sequential)", bones(nb), nb, [&] {
                t = std::fmod(t + 1.f / 60.f, 2.f);
                sampleClip(*clip, *cbind, t, pose, &cache);
            });
        }
        if (selected(g, "Memory")) {
            Row r;
            r.group = g;
            r.name = "Memory";
            r.params = bones(nb);
            r.note = "clip keys " + std::to_string(clipKeyBytes(*clip)) + " B, compressed runtime " +
                     std::to_string(cc->memoryBytes()) + " B";
            std::printf("  %-14s %-34s %-22s %s\n", g.c_str(), r.name.c_str(), r.params.c_str(), r.note.c_str());
            g_rows.push_back(r);
        }
    }
}

void benchEventsTweensTimeline() {
    {
        const std::string g = "Event";
        if (selected(g, "Event dispatch")) {
            auto s = makeSkeleton(32);
            auto clip = makeClip(*s, "Events", 0.f, 200);
            AnimationPlayer p(s);
            (void)p.play(clip);
            EventQueue q(512);
            u64 fired = 0;
            u64 frames = 0;
            Row& row = measure(g, "Event dispatch", "200 events/2 s, 1 frame", 1, [&] {
                q.clear();
                p.update(1.f / 60.f, &q);
                fired += q.size();
                ++frames;
            });
            row.note = "avg events/frame " + std::to_string(static_cast<f64>(fired) / static_cast<f64>(std::max<u64>(1, frames))).substr(0, 5);
        }
    }
    {
        const std::string g = "Tween";
        std::vector<u32> sizes = {100, 1000, 10000, 100000};
        if (g_opt.quick) {
            sizes = {100, 1000, 10000};
        }
        for (u32 n : sizes) {
            if (!selected(g, "Tween update (manager)")) {
                break;
            }
            TweenManager m;
            std::vector<f32> values(n);
            for (u32 i = 0; i < n; ++i) {
                Tween<f32> t;
                t.from(0.f).to(1.f).duration(0.5f + static_cast<f32>(i % 10) * 0.1f).ease(Easing::CubicOut).pingPong();
                f32* dst = &values[i];
                t.onUpdate([dst](const f32& v) { *dst = v; });
                (void)m.add(std::move(t));
            }
            measure(g, "Tween update (manager)", std::to_string(n) + " tweens", n, [&] { m.update(1.f / 60.f); });
        }
        for (u32 n : sizes) {
            if (!selected(g, "Tween update (Vec4 color)")) {
                break;
            }
            std::vector<Tween<Vec4>> ts(n);
            std::vector<Vec4> out(n);
            for (u32 i = 0; i < n; ++i) {
                Vec4* dst = &out[i];
                ts[i].from({0, 0, 0, 1}).to({1, 0.5f, 0.2f, 1}).duration(1.f).ease(Easing::SineInOut).loop();
                ts[i].onUpdate([dst](const Vec4& v) { *dst = v; });
                ts[i].play();
            }
            measure(g, "Tween update (Vec4 color)", std::to_string(n) + " tweens", n, [&] {
                for (auto& t : ts) {
                    t.update(1.f / 60.f);
                }
            });
        }
    }
    {
        const std::string g = "Timeline";
        if (selected(g, "Timeline advance+evaluate")) {
            TimelineDef d;
            d.duration = 10.f;
            for (int i = 0; i < 50; ++i) {
                auto& tr = d.addTrack("f" + std::to_string(i), TrackKind::Float);
                for (int k = 0; k < 20; ++k) {
                    tr.floatCurve.addKey(static_cast<f32>(k) * 0.5f, std::sin(static_cast<f32>(k + i)));
                }
            }
            for (int i = 0; i < 20; ++i) {
                auto& tr = d.addTrack("p" + std::to_string(i), TrackKind::Transform);
                for (int k = 0; k < 20; ++k) {
                    tr.vec3Curve.addKey(static_cast<f32>(k) * 0.5f, Vec3{static_cast<f32>(k), 0, 1});
                    tr.rotationCurve.addKey(static_cast<f32>(k) * 0.5f, fromAxisAngle({0, 1, 0}, static_cast<f32>(k) * 0.1f));
                }
            }
            auto& ev = d.addTrack("events", TrackKind::Event);
            std::vector<AnimationEvent> evs;
            for (int k = 0; k < 100; ++k) {
                evs.push_back({NameId::of("Cue"), static_cast<f32>(k) * 0.1f});
            }
            ev.events = EventTrack(std::move(evs));
            auto tl = *compileTimeline(d);
            TimelineInstance inst(tl);
            inst.setLooping(true);
            inst.play();
            EventQueue q(64);
            measure(g, "Timeline advance+evaluate", "70 tracks, 100 events", 70, [&] {
                q.clear();
                inst.advance(1.f / 60.f, &q);
                inst.evaluate();
            });
        }
    }
}

struct Crowd {
    std::vector<AnimationPlayer> players;
    std::vector<Pose> poses;
    std::vector<std::vector<Mat4>> model, palette;
    std::vector<CharacterInstance> chars;
    std::vector<EventQueue> queues;
};
void buildCrowd(Crowd& w, const std::shared_ptr<const Skeleton>& s, const std::shared_ptr<const AnimationClip>& clip, u32 n) {
    w.players.reserve(n);
    w.poses.reserve(n);
    for (u32 i = 0; i < n; ++i) {
        w.players.emplace_back(s);
        PlayOptions o;
        o.startTime = static_cast<f32>(i % 97) * 0.02f;
        (void)w.players.back().play(clip, o);
        w.poses.emplace_back(*s);
        w.model.emplace_back(s->boneCount());
        w.palette.emplace_back(s->boneCount());
    }
    w.queues.resize(n);
    for (u32 i = 0; i < n; ++i) {
        CharacterInstance c;
        c.player = &w.players[i];
        c.pose = &w.poses[i];
        c.modelMatrices = w.model[i];
        c.skinningPalette = w.palette[i];
        w.chars.push_back(c);
    }
}

void benchCrowds() {
    const std::string g = "Crowd";
    auto s = makeSkeleton(64);
    auto clip = makeClip(*s); // 모든 캐릭터가 공유 (복사 없음)
    std::vector<u32> counts = {1, 10, 100, 1000, 10000};
    if (g_opt.quick) {
        counts = {1, 10, 100, 1000};
    }
    SerialExecutor serial;
    for (u32 n : counts) {
        if (!selected(g, "Serial update+pose+palette")) {
            break;
        }
        Crowd w;
        buildCrowd(w, s, clip, n);
        const u64 mem0 = g_allocBytes.load();
        (void)mem0;
        measure(g, "Serial update+pose+palette", std::to_string(n) + " chars, 64 bones", n,
                [&] { (void)evaluateBatch(serial, w.chars, 1.f / 60.f, w.queues, 8); });
    }
    // 스레드 확장성 (같은 입력)
    const u32 hw = std::max(1u, std::thread::hardware_concurrency());
    const u32 n = g_opt.quick ? 1000 : 10000;
    std::vector<u32> threads = {1, 2, 4, 8, 16};
    threads.erase(std::remove_if(threads.begin(), threads.end(), [&](u32 t) { return t > hw; }), threads.end());
    if (std::find(threads.begin(), threads.end(), hw) == threads.end()) {
        threads.push_back(hw);
    }
    f64 base = 0;
    for (u32 t : threads) {
        if (!selected(g, "Parallel update+pose+palette")) {
            break;
        }
        Crowd w;
        buildCrowd(w, s, clip, n);
        JobSystemExecutor jobs(t - 1); // 호출 스레드 + (t - 1) 일꾼
        Row& r = measure(g, "Parallel update+pose+palette", std::to_string(n) + " chars, " + std::to_string(t) + " thr", n,
                         [&] { (void)evaluateBatch(jobs, w.chars, 1.f / 60.f, w.queues, 16); }, true);
        if (t == 1) {
            base = r.meanUs;
        }
        if (base > 0) {
            r.note = "speedup x" + std::to_string(base / r.meanUs).substr(0, 5);
        }
    }
    // LOD: 멀리 있는 캐릭터는 4 · 8 프레임마다
    if (selected(g, "Serial with LOD intervals")) {
        Crowd w;
        buildCrowd(w, s, clip, g_opt.quick ? 1000 : 10000);
        LodSettings lod;
        lod.levels = {{10.f, 1}, {30.f, 2}, {80.f, 4}, {1e9f, 8}};
        u64 frame = 0;
        measure(g, "Serial with LOD intervals", std::to_string(w.chars.size()) + " chars, 4 levels",
                static_cast<f64>(w.chars.size()), [&] {
                    for (u32 i = 0; i < w.chars.size(); ++i) {
                        LodInput in;
                        in.distance = static_cast<f32>(i % 100);
                        w.chars[i].evaluatePose = decideLod(lod, in, frame, i).evaluatePose;
                    }
                    ++frame;
                    (void)evaluateBatch(serial, w.chars, 1.f / 60.f, w.queues, 8);
                });
    }
}

void benchAllocation() {
    const std::string g = "Memory";
    if (!selected(g, "Allocation")) {
        return;
    }
    auto s = makeSkeleton(64);
    auto clip = makeClip(*s);
    const u64 a0 = g_allocs.load();
    const u64 b0 = g_allocBytes.load();
    AnimationPlayer p(s);
    (void)p.play(clip);
    Pose pose(*s);
    EventQueue q;
    const u64 setupAllocs = g_allocs.load() - a0;
    const u64 setupBytes = g_allocBytes.load() - b0;
    for (int i = 0; i < 10; ++i) {
        q.clear();
        p.update(1.f / 60.f, &q);
        p.evaluate(pose);
    }
    const u64 a1 = g_allocs.load();
    for (int i = 0; i < 6000; ++i) {
        q.clear();
        p.update(1.f / 60.f, &q);
        p.evaluate(pose);
    }
    const u64 steady = g_allocs.load() - a1;
    Row r;
    r.group = g;
    r.name = "Allocation";
    r.params = "player 64 bones";
    r.allocsPerCall = static_cast<f64>(steady) / 6000.0;
    r.note = "setup " + std::to_string(setupAllocs) + " allocs / " + std::to_string(setupBytes) +
             " B; steady-state allocs over 6000 frames: " + std::to_string(steady) + "; player " +
             std::to_string(p.memoryBytes()) + " B, pose " + std::to_string(pose.boneCount() * 40u) +
             " B (trs), clip keys " + std::to_string(clipKeyBytes(*clip)) + " B (shared)";
    std::printf("  %-14s %-34s %-22s %s\n", g.c_str(), r.name.c_str(), r.params.c_str(), r.note.c_str());
    g_rows.push_back(r);
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
        }
        o += c;
    }
    return o;
}

std::string buildConfig() {
#if defined(NDEBUG)
    std::string cfg = "Release";
#else
    std::string cfg = "Debug";
#endif
#if defined(_MSC_VER) && !defined(__clang__)
    cfg += ", MSVC " + std::to_string(_MSC_VER);
#elif defined(__clang__)
    cfg += ", Clang " + std::to_string(__clang_major__);
#elif defined(__GNUC__)
    cfg += ", GCC " + std::to_string(__GNUC__);
#endif
#if defined(_M_ARM64) || defined(__aarch64__)
    cfg += ", arm64";
#else
    cfg += ", x64";
#endif
    return cfg;
}

void writeJson(const std::string& path) {
    std::ofstream f(path);
    const CpuFeatures& cf = cpuFeatures();
    f << "{\n  \"sdk\": \"" << KINETORYTA_VERSION_STRING << "\",\n  \"build\": \"" << jsonEscape(buildConfig())
      << "\",\n  \"simd\": \"" << simdPathName(activeSimdPath()) << "\",\n  \"avx2\": " << (cf.avx2 ? "true" : "false")
      << ",\n  \"hardwareThreads\": " << std::thread::hardware_concurrency() << ",\n  \"peakMemoryBytes\": "
      << peakMemoryBytes() << ",\n  \"results\": [\n";
    for (usize i = 0; i < g_rows.size(); ++i) {
        const Row& r = g_rows[i];
        f << "    {\"group\": \"" << jsonEscape(r.group) << "\", \"name\": \"" << jsonEscape(r.name) << "\", \"params\": \""
          << jsonEscape(r.params) << "\", \"samples\": " << r.samples << ", \"meanUs\": " << r.meanUs
          << ", \"p50Us\": " << r.p50Us << ", \"p95Us\": " << r.p95Us << ", \"p99Us\": " << r.p99Us
          << ", \"itemsPerSecond\": " << r.itemsPerSecond << ", \"allocsPerCall\": " << r.allocsPerCall
          << ", \"cpuUtilization\": " << r.cpuUtilization << ", \"note\": \"" << jsonEscape(r.note) << "\"}"
          << (i + 1 < g_rows.size() ? "," : "") << "\n";
    }
    f << "  ]\n}\n";
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--quick") {
            g_opt.quick = true;
        } else if (a == "--filter" && i + 1 < argc) {
            g_opt.filter = argv[++i];
        } else if (a == "--json" && i + 1 < argc) {
            g_opt.json = argv[++i];
        } else if (a == "--min-time" && i + 1 < argc) {
            g_opt.minSeconds = std::atof(argv[++i]);
        } else {
            std::printf("usage: kinetoryta_bench [--quick] [--filter text] [--json file] [--min-time seconds]\n");
            return 2;
        }
    }
    const CpuFeatures& cf = cpuFeatures();
    std::printf("Kinetoryta %s benchmark — %s, active SIMD %s (sse2 %d, avx2 %d, avx512f %d, neon %d), %u hw threads%s\n",
                KINETORYTA_VERSION_STRING, buildConfig().c_str(), std::string(simdPathName(activeSimdPath())).c_str(),
                cf.sse2, cf.avx2, cf.avx512f, cf.neon, std::thread::hardware_concurrency(),
                g_opt.quick ? " [quick]" : "");
#if !defined(NDEBUG)
    std::printf("WARNING: Debug build — numbers are not representative\n");
#endif
    benchCurves();
    benchKernels();
    benchSkeletal();
    benchGraph();
    benchIk();
    benchSkinning();
    benchCompression();
    benchEventsTweensTimeline();
    benchCrowds();
    benchAllocation();
    std::printf("peak working set %.1f MiB\n", static_cast<f64>(peakMemoryBytes()) / (1024.0 * 1024.0));
    if (!g_opt.json.empty()) {
        writeJson(g_opt.json);
        std::printf("wrote %s\n", g_opt.json.c_str());
    }
    return 0;
}
