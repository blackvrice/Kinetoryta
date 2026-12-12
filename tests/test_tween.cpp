#include <doctest/doctest.h>

#include <memory>

#include <kinetoryta/core/Lifetime.hpp>
#include <kinetoryta/tween/PropertyAnimation.hpp>
#include <kinetoryta/tween/Spring.hpp>
#include <kinetoryta/tween/Tween.hpp>
#include <kinetoryta/tween/TweenGroup.hpp>
#include <kinetoryta/tween/TweenManager.hpp>

using namespace kinetoryta;

TEST_CASE("Tween: basic float tween with easing, delay and completion") {
    f32 value = -1.f;
    bool done = false;
    Tween<f32> t;
    t.from(0.f).to(1.f).duration(1.f).delay(0.5f).ease(Easing::Linear).onUpdate([&](f32 v) { value = v; }).onComplete([&] {
        done = true;
    });
    t.play();
    t.update(0.25f);
    CHECK(value == doctest::Approx(-1.f)); // 아직 지연 중 — 갱신 콜백 없음
    t.update(0.5f);
    CHECK(value == doctest::Approx(0.25f));
    t.update(1.f);
    CHECK(value == doctest::Approx(1.f));
    CHECK(done);
    CHECK(t.finished());
}

TEST_CASE("Tween: ping-pong, reverse, seek, pause and resume") {
    Tween<f32> t;
    t.from(0.f).to(10.f).duration(1.f).pingPong(2);
    t.play();
    t.update(1.5f);
    CHECK(t.value() == doctest::Approx(5.f)); // 되돌아오는 중
    t.pause();
    t.update(10.f);
    CHECK(t.value() == doctest::Approx(5.f));
    t.resume();
    t.update(0.5f);
    CHECK(t.value() == doctest::Approx(0.f));
    CHECK(t.finished());

    Tween<f32> r;
    r.from(0.f).to(10.f).duration(1.f).reversed();
    r.play();
    r.update(0.25f);
    CHECK(r.value() == doctest::Approx(7.5f));
    r.seek(0.5f);
    CHECK(r.value() == doctest::Approx(5.f));
}

TEST_CASE("Tween: vector, quaternion and color types") {
    Tween<Vec3> v;
    v.from({0, 0, 0}).to({2, 4, 6}).duration(2.f);
    v.play();
    v.update(1.f);
    CHECK(approxEqual(v.value(), Vec3{1, 2, 3}, 1e-5f));
    Tween<Quat> q;
    q.from(Quat{}).to(fromAxisAngle({0, 1, 0}, 1.f)).duration(1.f);
    q.play();
    q.update(0.5f);
    CHECK(angleBetween(q.value(), fromAxisAngle({0, 1, 0}, 0.5f)) < 1e-3f);
    Tween<Color> c;
    c.from({0, 0, 0, 0}).to({1, 1, 1, 1}).duration(1.f);
    c.play();
    c.update(0.5f);
    CHECK(c.value().a == doctest::Approx(0.5f));
}

TEST_CASE("Tween: lifetime token prevents callbacks after the target is destroyed") {
    int calls = 0;
    auto owner = std::make_unique<LifetimeOwner>();
    Tween<f32> t;
    t.from(0.f).to(1.f).duration(1.f).bind(owner->token(), [&](f32) { ++calls; });
    t.play(); // 시작 값을 한 번 적용한다
    t.update(0.1f);
    const int before = calls;
    CHECK(before >= 1);
    owner.reset(); // 위젯 제거
    t.update(0.1f);
    t.update(5.f);
    CHECK(calls == before);
}

TEST_CASE("TweenGroup: sequence and parallel composition") {
    f32 a = 0.f, b = 0.f;
    bool done = false;
    TweenGroup seq(TweenGroup::Mode::Sequence);
    seq.add(Tween<f32>().from(0.f).to(1.f).duration(1.f).onUpdate([&](f32 v) { a = v; }));
    seq.addInterval(0.5f);
    seq.add(Tween<f32>().from(0.f).to(2.f).duration(1.f).onUpdate([&](f32 v) { b = v; }));
    seq.onComplete([&] { done = true; });
    seq.play();
    seq.update(1.25f);
    CHECK(a == doctest::Approx(1.f));
    CHECK(b == doctest::Approx(0.f));
    seq.update(1.f);
    CHECK(b == doctest::Approx(1.5f));
    seq.update(1.f);
    CHECK(done);

    f32 c = 0.f, d = 0.f;
    TweenGroup par(TweenGroup::Mode::Parallel);
    par.add(Tween<f32>().from(0.f).to(1.f).duration(1.f).onUpdate([&](f32 v) { c = v; }));
    par.add(Tween<f32>().from(0.f).to(1.f).duration(2.f).onUpdate([&](f32 v) { d = v; }));
    par.play();
    par.update(1.f);
    CHECK(c == doctest::Approx(1.f));
    CHECK(d == doctest::Approx(0.5f));
}

TEST_CASE("TweenManager: handles are invalidated after completion and cancel") {
    TweenManager m;
    f32 v = 0.f;
    const TweenHandle h = m.add(Tween<f32>().from(0.f).to(1.f).duration(1.f).onUpdate([&](f32 x) { v = x; }));
    m.update(0.5f);
    CHECK(v == doctest::Approx(0.5f));
    CHECK(m.cancel(h));
    CHECK_FALSE(m.cancel(h)); // 이미 지워짐
    const TweenHandle h2 = m.add(Tween<f32>().from(0.f).to(1.f).duration(0.1f));
    CHECK_FALSE(h2 == h);
    m.update(1.f);
    CHECK_FALSE(m.pause(h2));
}

TEST_CASE("FloatTweenBatch: SoA batch with loops") {
    FloatTweenBatch batch;
    const u32 i0 = batch.add(0.f, 1.f, 1.f);
    const u32 i1 = batch.add(0.f, 10.f, 1.f, Easing::Linear, 0.f, FloatTweenBatch::kInfinite);
    batch.update(0.5f);
    CHECK(batch.values()[i0] == doctest::Approx(0.5f));
    batch.update(0.75f);
    CHECK(batch.finished(i0));
    CHECK(batch.values()[i1] == doctest::Approx(2.5f));
    CHECK_FALSE(batch.finished(i1));
}

TEST_CASE("Spring: critically damped spring settles at the target without overshoot") {
    Spring<f32> s(SpringParams::fromDampingRatio(1.f, 8.f), 0.f);
    s.setTarget(1.f);
    f32 maxV = 0.f;
    for (int i = 0; i < 240; ++i) {
        s.update(1.f / 60.f);
        maxV = std::max(maxV, s.value());
    }
    CHECK(s.value() == doctest::Approx(1.f).epsilon(1e-3));
    CHECK(maxV <= 1.f + 1e-3f);
    CHECK(s.settled());
}

TEST_CASE("PropertyAnimator: CSS-like transition and keyframes") {
    PropertyAnimator anim;
    const PropertyId opacity = NameId::of("opacity");
    LifetimeOwner widget;
    anim.addTarget(1, widget.token());
    TransitionSpec spec;
    spec.property = opacity;
    spec.duration = 1.f;
    spec.ease = Easing::Linear;
    anim.setTransition(1, spec);
    anim.setValue(1, opacity, 0.f, false);
    anim.setValue(1, opacity, 1.f);
    anim.update(0.5f);
    auto v = anim.value(1, opacity);
    REQUIRE(v.has_value());
    CHECK(std::get<f32>(*v) == doctest::Approx(0.5f));
    CHECK(!anim.changes().empty());
    anim.update(1.f);
    CHECK(std::get<f32>(*anim.value(1, opacity)) == doctest::Approx(1.f));

    KeyframeAnimationSpec ks;
    ks.name = NameId::of("pulse");
    ks.duration = 1.f;
    ks.stops.push_back({0.f, {{opacity, PropertyValue{0.f}}}});
    ks.stops.push_back({1.f, {{opacity, PropertyValue{1.f}}}});
    ks.fillMode = FillMode::Forwards;
    anim.play(1, ks);
    anim.update(0.25f);
    CHECK(std::get<f32>(*anim.value(1, opacity)) == doctest::Approx(0.25f));
    anim.update(1.f);
    CHECK(std::get<f32>(*anim.value(1, opacity)) == doctest::Approx(1.f));
}

TEST_CASE("PropertyAnimator: destroyed target is dropped without callbacks") {
    PropertyAnimator anim;
    const PropertyId x = NameId::of("x");
    auto widget = std::make_unique<LifetimeOwner>();
    anim.addTarget(9, widget->token());
    TransitionSpec spec;
    spec.property = x;
    spec.duration = 1.f;
    anim.setTransition(9, spec);
    anim.setValue(9, x, 0.f, false);
    anim.setValue(9, x, 5.f);
    widget.reset();
    anim.update(0.5f);
    CHECK(anim.changes().empty());
    CHECK_FALSE(anim.hasTarget(9));
}
