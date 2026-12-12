#include <doctest/doctest.h>

#include <vector>

#include "SkeletalFixtures.hpp"

#include <kinetoryta/constraint/Constraint.hpp>

using namespace kinetoryta;
using namespace kinetoryta::testing;

namespace {
Transform modelOf(const Skeleton& s, const Pose& p, const char* name) {
    return modelTransformOf(s, p, *s.findBone(name));
}
ConstraintTarget fixedAt(Vec3 p, f32 w = 1.f) {
    ConstraintTarget t;
    t.fixed = Transform::fromTranslation(p);
    t.weight = w;
    return t;
}
} // namespace

TEST_CASE("Constraint: aim and look-at point the axis at the target") {
    auto s = makeHumanoid();
    const BoneIndex head = *s->findBone("head");
    ConstraintStack stack;
    ConstraintDef aim;
    aim.type = ConstraintType::LookAt;
    aim.bone = head;
    aim.targets = {fixedAt({3, 1.7f, -3})};
    stack.add(aim);
    REQUIRE(stack.compile(*s).has_value());
    Pose p(*s);
    ConstraintStack::Scratch scratch;
    stack.evaluate(*s, p, scratch);
    const Transform h = modelOf(*s, p, "head");
    const Vec3 fwd = rotate(h.rotation, {0, 0, -1});
    const Vec3 want = normalize(Vec3{3, 1.7f, -3} - h.translation);
    CHECK(dot(fwd, want) == doctest::Approx(1.f).epsilon(1e-4));
    // 위 방향이 세계 위 쪽을 향한다 (roll 없음)
    CHECK(rotate(h.rotation, {0, 1, 0}).y > 0.9f);

    // 가중치 0.5: 절반만
    ConstraintStack half;
    aim.type = ConstraintType::Aim;
    aim.weight = 0.5f;
    aim.targets = {fixedAt(modelOf(*s, Pose(*s), "head").translation + Vec3{1, 0, 0})};
    half.add(aim);
    REQUIRE(half.compile(*s).has_value());
    Pose p2(*s);
    half.evaluate(*s, p2, scratch);
    const Vec3 f2 = rotate(modelOf(*s, p2, "head").rotation, {0, 0, -1});
    CHECK(std::acos(std::clamp(dot(f2, Vec3{0, 0, -1}), -1.f, 1.f)) == doctest::Approx(kHalfPi * 0.5f).epsilon(1e-3));
}

TEST_CASE("Constraint: parent, position, copy and multi-target weights") {
    auto s = makeHumanoid();
    const BoneIndex weapon = *s->findBone("footR");
    const BoneIndex handL = *s->findBone("handL");
    ConstraintStack stack;
    ConstraintDef par;
    par.type = ConstraintType::Parent;
    par.bone = weapon;
    ConstraintTarget t;
    t.bone = handL;
    par.targets = {t};
    par.offset = Transform::fromTranslation({0, 0.1f, 0});
    stack.add(par);
    REQUIRE(stack.compile(*s).has_value());
    Pose p(*s);
    p.rotations()[*s->findBone("armL")] = fromAxisAngle({0, 0, 1}, 0.7f);
    ConstraintStack::Scratch scratch;
    stack.evaluate(*s, p, scratch);
    const Transform hand = modelTransformOf(*s, p, handL);
    const Transform w = modelTransformOf(*s, p, weapon);
    CHECK(approxEqual(w.translation, transformPoint(hand, {0, 0.1f, 0}), 1e-4f));
    CHECK(sameRotation(w.rotation, hand.rotation, 1e-4f));

    // 다중 대상: 1:3 가중
    ConstraintStack multi;
    ConstraintDef pos;
    pos.type = ConstraintType::Position;
    pos.bone = weapon;
    pos.targets = {fixedAt({0, 0, 0}, 1.f), fixedAt({4, 0, 0}, 3.f)};
    multi.add(pos);
    REQUIRE(multi.compile(*s).has_value());
    Pose p2(*s);
    multi.evaluate(*s, p2, scratch);
    CHECK(approxEqual(modelTransformOf(*s, p2, weapon).translation, Vec3{3, 0, 0}, 1e-4f));

    // 축 마스크: X 만 복사
    ConstraintStack copy;
    ConstraintDef cp;
    cp.type = ConstraintType::CopyPosition;
    cp.bone = weapon;
    cp.targets = {fixedAt({5, 5, 5})};
    cp.axisMask = {1, 0, 0};
    copy.add(cp);
    REQUIRE(copy.compile(*s).has_value());
    Pose p3(*s);
    const Vec3 before = modelTransformOf(*s, p3, weapon).translation;
    copy.evaluate(*s, p3, scratch);
    const Vec3 after = modelTransformOf(*s, p3, weapon).translation;
    CHECK(after.x == doctest::Approx(5.f));
    CHECK(after.y == doctest::Approx(before.y));
}

TEST_CASE("Constraint: distance and joint limit") {
    auto s = makeHumanoid();
    const BoneIndex hand = *s->findBone("handL");
    ConstraintStack stack;
    ConstraintDef d;
    d.type = ConstraintType::Distance;
    d.bone = hand;
    d.targets = {fixedAt({0, 1.4f, 0})};
    d.maxDistance = 0.3f;
    stack.add(d);
    ConstraintDef lim;
    lim.type = ConstraintType::JointLimit;
    lim.bone = *s->findBone("foreArmL");
    lim.limit.type = JointLimitType::Hinge;
    lim.limit.axis = {0, 0, 1};
    lim.limit.minAngle = 0.f;
    lim.limit.maxAngle = 0.2f;
    stack.add(lim);
    REQUIRE(stack.compile(*s).has_value());
    Pose p(*s);
    p.rotations()[lim.bone] = fromAxisAngle({0, 0, 1}, 1.f);
    ConstraintStack::Scratch scratch;
    stack.evaluate(*s, p, scratch);
    CHECK(toAxisAngle(p.rotations()[lim.bone]).angle == doctest::Approx(0.2f).epsilon(1e-3));
    CHECK(length(modelTransformOf(*s, p, hand).translation - Vec3{0, 1.4f, 0}) <= 0.3f + 1e-4f);
}

TEST_CASE("Constraint: evaluation order follows dependencies; cycles are rejected") {
    auto s = makeHumanoid();
    const BoneIndex head = *s->findBone("head");
    const BoneIndex weapon = *s->findBone("footR");
    const BoneIndex handL = *s->findBone("handL");
    ConstraintStack stack;
    // 0: 머리가 무기를 본다 (무기는 제약 1 로 움직이므로 1 이 먼저)
    ConstraintDef look;
    look.type = ConstraintType::Aim;
    look.bone = head;
    ConstraintTarget tw;
    tw.bone = weapon;
    look.targets = {tw};
    stack.add(look);
    ConstraintDef move;
    move.type = ConstraintType::Position;
    move.bone = weapon;
    move.targets = {fixedAt({0, 1.6f, -2})};
    stack.add(move);
    REQUIRE(stack.compile(*s).has_value());
    REQUIRE(stack.order().size() == 2);
    CHECK(stack.order()[0] == 1);
    Pose p(*s);
    ConstraintStack::Scratch scratch;
    stack.evaluate(*s, p, scratch);
    const Transform h = modelTransformOf(*s, p, head);
    CHECK(dot(rotate(h.rotation, {0, 0, -1}), normalize(Vec3{0, 1.6f, -2} - h.translation)) ==
          doctest::Approx(1.f).epsilon(1e-3));

    // 자기 자손을 대상으로: 순환
    ConstraintStack bad;
    ConstraintDef self;
    self.type = ConstraintType::Aim;
    self.bone = *s->findBone("armL");
    ConstraintTarget th;
    th.bone = handL;
    self.targets = {th};
    bad.add(self);
    CHECK_FALSE(bad.compile(*s).has_value());

    // 서로를 대상으로 하는 두 제약: 순환
    ConstraintStack cyc;
    ConstraintDef a;
    a.type = ConstraintType::Position;
    a.bone = *s->findBone("handL");
    ConstraintTarget tr;
    tr.bone = *s->findBone("handR");
    a.targets = {tr};
    ConstraintDef b = a;
    b.bone = *s->findBone("handR");
    b.targets[0].bone = *s->findBone("handL");
    cyc.add(a);
    cyc.add(b);
    CHECK_FALSE(cyc.compile(*s).has_value());

    ConstraintStack noTarget;
    ConstraintDef nt;
    nt.bone = head;
    noTarget.add(nt);
    CHECK_FALSE(noTarget.compile(*s).has_value());
}
