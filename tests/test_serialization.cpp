#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/serialization/Document.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {

std::shared_ptr<const AnimationClip> makeDenseClip(const Skeleton& s) {
    ClipBuilder b("Dense");
    b.setDuration(1.f).setSampleRate(30.f).setLooping(true);
    b.setMetadata("author", "test");
    for (u32 i = 0; i <= 30; ++i) {
        const f32 t = static_cast<f32>(i) / 30.f;
        for (u32 bi = 0; bi < s.boneCount(); ++bi) {
            b.addRotationKey(std::string(s.boneName(bi)), t,
                             fromAxisAngle(normalize(Vec3{0.3f, 1.f, 0.1f}), 0.5f * std::sin(t * 4.f + static_cast<f32>(bi))));
        }
        b.addTranslationKey("hips", t, {0.f, 1.f, -t});
    }
    FloatTrack blink;
    blink.name = "blink";
    blink.id = NameId::of("blink");
    blink.keys.times = {0.f, 0.5f};
    blink.keys.values = {0.f, 1.f};
    b.addFloatTrack(std::move(blink));
    b.addEvent({NameId::of("Foot"), 0.25f, 0.1f});
    b.addMarker("mid", 0.5f);
    return *b.build();
}

std::shared_ptr<const AnimationClip> makePoseClip(const char* name, const char* bone, f32 angle) {
    ClipBuilder b(name);
    b.setDuration(1.f).setLooping(true);
    b.addRotationKey(bone, 0.f, fromAxisAngle({1, 0, 0}, angle));
    b.addRotationKey(bone, 1.f, fromAxisAngle({1, 0, 0}, angle));
    return *b.build();
}

StateMachineDef makeSm() {
    StateMachineDef sm;
    sm.name = "Loco";
    sm.states = {{"Idle", 0, 1.f}, {"Move", 1, 1.f}};
    TransitionDef go;
    go.from = "Idle";
    go.to = "Move";
    go.conditions = {{"move", ConditionOp::IsTrue}};
    go.duration = 0.2f;
    go.ease = Ease::cubicBezier(0.25f, 0.1f, 0.25f, 1.f);
    TransitionDef stop = go;
    stop.from = "Move";
    stop.to = "Idle";
    stop.conditions = {{"move", ConditionOp::IsFalse}};
    stop.ease = Easing::QuadOut;
    sm.transitions = {go, stop};
    StateMachineDef sub;
    sub.name = "Sub";
    sub.states = {{"A", 0, 1.f}};
    sm.subMachines.push_back(sub);
    return sm;
}

AnimationDocument makeDocument() {
    AnimationDocument doc;
    doc.metadata = {{"tool", "kinetoryta-test"}};
    auto s = makeHumanoid();
    doc.skeletons.push_back(s);
    doc.clips = {makePoseClip("Idle", "legL", 0.f), makePoseClip("Walk", "legL", 0.4f), makeDenseClip(*s)};
    CompressionSettings cs;
    doc.compressedClips.push_back(*CompressedClip::compress(*doc.clips[2], *s, cs));
    doc.stateMachines.push_back(makeSm());

    GraphDef g;
    g.name = "Graph";
    g.parameters = {{"move", ParameterType::Bool}};
    g.resources.clips = {doc.clips[0], doc.clips[1]};
    g.resources.masks = {BoneMask::fromBranch(*s, "chest")};
    g.resources.stateMachines = {makeSm()};
    auto stack = std::make_shared<ConstraintStack>();
    ConstraintDef look;
    look.type = ConstraintType::LookAt;
    look.bone = *s->findBone("head");
    look.targets = {ConstraintTarget{kInvalidIndex, Transform{{0, 2, -5}, {}, {1, 1, 1}}, 1.f}};
    stack->add(look);
    REQUIRE(stack->compile(*s).has_value());
    g.resources.constraints = {stack};
    const u32 idle = g.addNode(NodeType::ClipPlayer, "IdleClip");
    g.nodes[idle].set("clip", 0);
    const u32 walk = g.addNode(NodeType::ClipPlayer, "WalkClip");
    g.nodes[walk].set("clip", 1);
    const u32 smn = g.addNode(NodeType::StateMachine, "States", {idle, walk});
    g.nodes[smn].set("stateMachine", 0);
    const u32 con = g.addNode(NodeType::Constraint, "Look", {smn});
    g.nodes[con].set("constraint", 0);
    g.nodes[con].editorPosition = {120.f, 40.f};
    g.output = g.addNode(NodeType::Output, "Out", {con});
    doc.graphs.push_back(std::move(g));

    TimelineDef tl;
    tl.name = "Cutscene";
    tl.duration = 4.f;
    tl.loopRange = {1.f, 3.f};
    const u32 grp = tl.addGroup("Camera");
    auto& pos = tl.addTrack("camPos", TrackKind::Position, grp);
    pos.vec3Curve.addKey(0.f, Vec3{0, 1, 5});
    pos.vec3Curve.addKey(4.f, Vec3{2, 1, 3});
    auto& rot = tl.addTrack("camRot", TrackKind::Rotation, grp);
    rot.rotationCurve.addKey(0.f, Quat{});
    rot.rotationCurve.addKey(4.f, fromAxisAngle({0, 1, 0}, 1.f));
    auto& fade = tl.addTrack("fade", TrackKind::Float);
    fade.floatCurve.addKey(0.f, 0.f);
    fade.floatCurve.addKey(1.f, 1.f, KeyInterpolation::Linear);
    fade.floatCurve.postExtrapolation = Extrapolation::Oscillate;
    auto& ev = tl.addTrack("sfx", TrackKind::AudioCue);
    ev.events = EventTrack({{NameId::of("Boom"), 2.f}});
    auto& nested = tl.addTrack("inner", TrackKind::Nested);
    TimelineSegment seg;
    seg.start = 1.f;
    seg.duration = 2.f;
    seg.refId = 0;
    seg.label = "child";
    nested.segments.push_back(seg);
    TimelineDef child;
    child.name = "Child";
    child.addTrack("x", TrackKind::Float).floatCurve.addKey(0.f, 3.f);
    tl.children.push_back(child);
    tl.addMarker("cut", 2.5f);
    doc.timelines.push_back(std::move(tl));

    auto big = makeHumanoid(1.3f);
    RetargetMap map = RetargetMap::byName(*s, *big);
    map.setRotationOffset(*big->findBone("head"), fromAxisAngle({0, 1, 0}, 0.2f));
    map.setTranslationMode(*big->findBone("hips"), TranslationMode::AnimationScaled);
    doc.retargetMaps.push_back(toRetargetMapDef(map, *s, *big, "toBig"));

    NamedCurve c;
    c.name = "falloff";
    c.curve.addKey(0.f, 1.f);
    c.curve.addKey(2.f, 0.f);
    doc.curves.push_back(std::move(c));
    return doc;
}

std::vector<u8> validBytes() {
    static const std::vector<u8> bytes = *writeDocument(makeDocument());
    return bytes;
}

} // namespace

TEST_CASE("Serialization: byte codec, varint and CRC") {
    CHECK(crc32(std::span<const u8>(reinterpret_cast<const u8*>("123456789"), 9)) == 0xCBF43926u);
    ByteWriter w;
    w.varint(0);
    w.varint(300);
    w.varint(~u64{0});
    w.zigzag(-5);
    w.f32v(1.5f);
    w.str("bone");
    ByteReader r(w.view());
    CHECK(r.varint() == 0);
    CHECK(r.varint() == 300);
    CHECK(r.varint() == ~u64{0});
    CHECK(r.zigzag() == -5);
    CHECK(r.f32v() == 1.5f);
    CHECK(r.str() == "bone");
    CHECK(r.ok());
    CHECK(r.u8v() == 0); // 범위 밖
    CHECK_FALSE(r.ok());

    ByteWriter bad;
    bad.f32v(std::nanf(""));
    bad.varint(1000); // 남은 바이트보다 많은 원소 수
    ByteReader rb(bad.view());
    (void)rb.f32v();
    CHECK_FALSE(rb.ok());
    ByteReader rc(bad.view().subspan(4));
    CHECK(rc.count(1) == 0);
    CHECK_FALSE(rc.ok());
}

TEST_CASE("Serialization: document round trip preserves every object") {
    const AnimationDocument doc = makeDocument();
    auto bytes = writeDocument(doc);
    REQUIRE(bytes.has_value());
    MESSAGE("document size " << bytes->size() << " B");
    ReadReport rep;
    auto back = readDocument(*bytes, {}, &rep);
    REQUIRE(back.has_value());
    CHECK(rep.formatMajor == kFormatVersionMajor);
    CHECK(rep.warnings.empty());
    CHECK(back->metadata == doc.metadata);

    // 골격
    REQUIRE(back->skeletons.size() == 1);
    const Skeleton& a = *doc.skeletons[0];
    const Skeleton& b = *back->skeletons[0];
    REQUIRE(b.boneCount() == a.boneCount());
    CHECK(b.structureHash() == a.structureHash());
    for (u32 i = 0; i < a.boneCount(); ++i) {
        CHECK(b.boneName(i) == a.boneName(i));
        CHECK(b.parent(i) == a.parent(i));
        CHECK(b.restPose()[i].translation == a.restPose()[i].translation);
        CHECK(b.inverseBindMatrices()[i] == a.inverseBindMatrices()[i]);
    }
    CHECK(b.sockets().size() == a.sockets().size());

    // 클립: 같은 시각에서 같은 포즈 (비트 단위)
    REQUIRE(back->clips.size() == 3);
    for (usize c = 0; c < 3; ++c) {
        const AnimationClip& ca = *doc.clips[c];
        const AnimationClip& cb = *back->clips[c];
        CHECK(cb.name() == ca.name());
        CHECK(cb.duration() == ca.duration());
        CHECK(cb.events().size() == ca.events().size());
        CHECK(cb.markers().size() == ca.markers().size());
        CHECK(cb.floatTracks().size() == ca.floatTracks().size());
        auto ba = *ClipBinding::create(a, ca);
        auto bb = *ClipBinding::create(b, cb);
        for (f32 t = 0.f; t <= ca.duration(); t += 0.037f) {
            Pose pa(a), pb(b);
            sampleClip(ca, *ba, t, pa);
            sampleClip(cb, *bb, t, pb);
            for (u32 i = 0; i < a.boneCount(); ++i) {
                CHECK(pa.rotations()[i] == pb.rotations()[i]);
                CHECK(pa.translations()[i] == pb.translations()[i]);
            }
        }
    }
    CHECK(back->clips[2]->metadata().size() == 1);

    // 압축 클립: 같은 비트열 · 같은 샘플
    REQUIRE(back->compressedClips.size() == 1);
    const CompressedClip& za = *doc.compressedClips[0];
    const CompressedClip& zb = *back->compressedClips[0];
    CHECK(zb.data().bitstream == za.data().bitstream);
    CHECK(zb.data().keyFrames == za.data().keyFrames);
    const auto bindA = za.bind(a);
    const auto bindB = zb.bind(b);
    for (f32 t = 0.f; t <= 1.f; t += 0.05f) {
        Pose pa(a), pb(b);
        za.sample(bindA, t, pa);
        zb.sample(bindB, t, pb);
        for (u32 i = 0; i < a.boneCount(); ++i) {
            CHECK(pa.rotations()[i] == pb.rotations()[i]);
        }
    }

    // 상태 머신 (하위 포함) 은 다시 컴파일된다
    REQUIRE(back->stateMachines.size() == 1);
    const StateMachineDef& sm = back->stateMachines[0];
    CHECK(sm.transitions.size() == 2);
    CHECK(sm.transitions[0].ease.isBezier());
    CHECK(sm.transitions[1].ease.isPreset());
    CHECK(sm.transitions[1].ease.preset() == Easing::QuadOut);
    CHECK(sm.subMachines.size() == 1);

    // 그래프: 클립은 문서의 같은 객체를 가리키고, 컴파일 · 평가가 원본과 같다
    REQUIRE(back->graphs.size() == 1);
    const GraphDef& gb = back->graphs[0];
    CHECK(gb.resources.clips[1] == back->clips[1]);
    CHECK(gb.nodes[gb.findNode("Look")].editorPosition.x == 120.f);
    REQUIRE(gb.resources.constraints.size() == 1);
    CHECK(gb.resources.constraints[0]->compiled());
    auto ga = compileGraph(doc.graphs[0], doc.skeletons[0]);
    auto gc = compileGraph(gb, back->skeletons[0]);
    if (!ga) {
        MESSAGE(ga.error().message);
    }
    REQUIRE(ga.has_value());
    REQUIRE(gc.has_value());
    GraphInstance ia(*ga), ib(*gc);
    ia.parameters().setBool("move", true);
    ib.parameters().setBool("move", true);
    Pose pa(a), pb(b);
    for (int i = 0; i < 10; ++i) {
        ia.update(0.05f);
        ib.update(0.05f);
    }
    ia.evaluate(pa);
    ib.evaluate(pb);
    for (u32 i = 0; i < a.boneCount(); ++i) {
        CHECK(pa.rotations()[i] == pb.rotations()[i]);
    }

    // 타임라인: 컴파일된 평가 결과가 같다
    REQUIRE(back->timelines.size() == 1);
    const TimelineDef& ta = doc.timelines[0];
    const TimelineDef& tb = back->timelines[0];
    CHECK(tb.tracks.size() == ta.tracks.size());
    CHECK(tb.children.size() == 1);
    CHECK(tb.markers.size() == 1);
    CHECK(tb.loopRange.end == 3.f);
    CHECK(tb.tracks[3].events.size() == 1);
    CHECK(tb.tracks[2].floatCurve.postExtrapolation == Extrapolation::Oscillate);
    for (f32 t = 0.f; t <= 4.f; t += 0.3f) {
        CHECK(tb.tracks[0].vec3Curve.evaluate(t) == ta.tracks[0].vec3Curve.evaluate(t));
        CHECK(tb.tracks[1].rotationCurve.evaluate(t) == ta.tracks[1].rotationCurve.evaluate(t));
        CHECK(tb.tracks[2].floatCurve.evaluate(t + 2.f) == ta.tracks[2].floatCurve.evaluate(t + 2.f));
    }
    CHECK(compileTimeline(tb).has_value());

    // 리타깃 사상: 이름으로 다시 만든 사상이 원본과 같다
    REQUIRE(back->retargetMaps.size() == 1);
    auto big = makeHumanoid(1.3f);
    auto m = fromRetargetMapDef(back->retargetMaps[0], b, *big);
    REQUIRE(m.has_value());
    RetargetMap orig = RetargetMap::byName(a, *big);
    CHECK(m->mappedCount() == orig.mappedCount());
    CHECK(m->translationMode(*big->findBone("hips")) == TranslationMode::AnimationScaled);
    CHECK(sameRotation(m->rotationOffset(*big->findBone("head")), fromAxisAngle({0, 1, 0}, 0.2f), 1e-6f));

    REQUIRE(back->curves.size() == 1);
    CHECK(back->curves[0].curve.evaluate(1.f) == doc.curves[0].curve.evaluate(1.f));
}

TEST_CASE("Serialization: graph clips must belong to the document") {
    AnimationDocument doc = makeDocument();
    doc.graphs[0].resources.clips[0] = makePoseClip("Stray", "legL", 0.1f);
    CHECK_FALSE(writeDocument(doc).has_value());
}

TEST_CASE("Serialization: header and version checks") {
    std::vector<u8> bytes = validBytes();
    SUBCASE("bad magic") {
        bytes[0] = 'X';
        CHECK(readDocument(bytes).error().code == ErrorCode::ParseError);
    }
    SUBCASE("newer major version") {
        bytes[4] = 2;
        CHECK_FALSE(readDocument(bytes).has_value());
        ReadOptions noCrc;
        noCrc.verifyCrc = false;
        CHECK(readDocument(bytes, noCrc).error().code == ErrorCode::VersionMismatch);
    }
    SUBCASE("newer minor version warns") {
        bytes[6] = 7;
        ReadOptions noCrc;
        noCrc.verifyCrc = false;
        ReadReport rep;
        CHECK(readDocument(bytes, noCrc, &rep).has_value());
        CHECK_FALSE(rep.warnings.empty());
    }
    SUBCASE("truncated") {
        bytes.resize(bytes.size() - 1);
        CHECK_FALSE(readDocument(bytes).has_value());
        bytes.resize(30);
        CHECK_FALSE(readDocument(bytes).has_value());
    }
    SUBCASE("size limit") {
        ReadOptions o;
        o.limits.maxFileBytes = 100;
        CHECK(readDocument(bytes, o).error().code == ErrorCode::OutOfRange);
    }
    SUBCASE("payload bit flip is caught by CRC") {
        bytes[bytes.size() / 2] ^= 0x10;
        CHECK(readDocument(bytes).error().code == ErrorCode::ValidationFailed);
    }
}

TEST_CASE("Serialization: corrupted data never crashes (deterministic fuzz)") {
    const std::vector<u8> base = validBytes();
    ReadOptions noCrc;
    noCrc.verifyCrc = false; // 구조 검사까지 내려가게 한다
    u64 state = 0x9E3779B97F4A7C15ull;
    auto next = [&] {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    };
    u32 accepted = 0;
    u32 rejected = 0;
    for (int iter = 0; iter < 3000; ++iter) {
        std::vector<u8> bytes = base;
        const int flips = 1 + static_cast<int>(next() % 8);
        for (int f = 0; f < flips; ++f) {
            const usize at = 64 + static_cast<usize>(next() % (bytes.size() - 64)); // 머리는 위에서 검사
            switch (next() % 3) {
            case 0: bytes[at] ^= static_cast<u8>(1u << (next() % 8)); break;
            case 1: bytes[at] = 0xFF; break;
            default: bytes[at] = static_cast<u8>(next()); break;
            }
        }
        if (next() % 5 == 0) {
            bytes.resize(64 + static_cast<usize>(next() % (bytes.size() - 64)));
        }
        auto r = readDocument(bytes, noCrc);
        if (r) {
            ++accepted; // 뜻이 바뀐 값 (실수 · 이름) 은 통과할 수 있다 — 단, 결과는 검증을 통과한 객체다
            for (const auto& c : r->clips) {
                CHECK(std::isfinite(c->duration()));
            }
        } else {
            ++rejected;
        }
    }
    MESSAGE("fuzz: accepted " << accepted << ", rejected " << rejected);
    CHECK(rejected > 0);
}

TEST_CASE("Serialization: save and load file") {
    const auto path = std::filesystem::temp_directory_path() / "kinetoryta_test_doc.knta";
    REQUIRE(saveDocument(path, makeDocument()).has_value());
    auto doc = loadDocument(path);
    REQUIRE(doc.has_value());
    CHECK(doc->clips.size() == 3);
    std::filesystem::remove(path);
    CHECK(loadDocument(path).error().code == ErrorCode::IoError);
}
