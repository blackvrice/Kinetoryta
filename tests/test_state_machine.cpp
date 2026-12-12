#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <kinetoryta/state_machine/StateMachine.hpp>

using namespace kinetoryta;

namespace {

std::shared_ptr<const ParameterLayout> layout() {
    std::vector<ParameterDef> p(5);
    p[0] = {"speed", ParameterType::Float};
    p[1] = {"grounded", ParameterType::Bool};
    p[1].defaultBool = true;
    p[2] = {"jump", ParameterType::Trigger};
    p[3] = {"attack", ParameterType::Trigger};
    p[4] = {"hp", ParameterType::Int};
    p[4].defaultInt = 100;
    return *ParameterLayout::create(p);
}

TransitionDef tr(std::string from, std::string to, std::vector<TransitionConditionDef> c, f32 dur = 0.2f) {
    TransitionDef t;
    t.from = std::move(from);
    t.to = std::move(to);
    t.conditions = std::move(c);
    t.duration = dur;
    return t;
}

// 예시 계층: Idle → Walk → Run, Jump → Fall → Land, Attack, Hit, Death
StateMachineDef locomotion() {
    StateMachineDef d;
    d.name = "Character";
    const char* names[] = {"Idle", "Walk", "Run", "Jump", "Fall", "Land", "Attack", "Death"};
    for (u32 i = 0; i < 8; ++i) {
        StateDef s;
        s.name = names[i];
        s.motion = i;
        s.duration = 1.f;
        s.loop = i < 3;
        d.states.push_back(s);
    }
    d.entry = "Idle";
    d.transitions.push_back(tr("Idle", "Walk", {{"speed", ConditionOp::Greater, 0.1f}}));
    d.transitions.push_back(tr("Walk", "Idle", {{"speed", ConditionOp::LessEqual, 0.1f}}));
    d.transitions.push_back(tr("Walk", "Run", {{"speed", ConditionOp::Greater, 3.f}}));
    d.transitions.push_back(tr("Run", "Walk", {{"speed", ConditionOp::LessEqual, 3.f}}));
    d.transitions.push_back(tr("Idle", "Jump", {{"jump", ConditionOp::Triggered}}, 0.1f));
    d.transitions.push_back(tr("Walk", "Jump", {{"jump", ConditionOp::Triggered}}, 0.1f));
    TransitionDef fall = tr("Jump", "Fall", {}, 0.1f);
    fall.hasExitTime = true;
    fall.exitTime = 0.9f;
    d.transitions.push_back(fall);
    d.transitions.push_back(tr("Fall", "Land", {{"grounded", ConditionOp::IsTrue}}, 0.05f));
    TransitionDef land = tr("Land", "Idle", {}, 0.2f);
    land.hasExitTime = true;
    d.transitions.push_back(land);
    TransitionDef atk = tr("Any", "Attack", {{"attack", ConditionOp::Triggered}}, 0.1f);
    d.transitions.push_back(atk);
    TransitionDef atkEnd = tr("Attack", "Idle", {}, 0.2f);
    atkEnd.hasExitTime = true;
    d.transitions.push_back(atkEnd);
    TransitionDef death = tr("Any", "Death", {{"hp", ConditionOp::LessEqual, 0.f}}, 0.f);
    death.priority = 10;
    d.transitions.push_back(death);
    return d;
}

f32 weightOf(const StateMachineInstance& sm, u32 motion) {
    f32 w = 0.f;
    for (const ActiveMotion& m : sm.output().motions) {
        if (m.motion == motion) {
            w += m.weight;
        }
    }
    return w;
}

} // namespace

TEST_CASE("StateMachine: locomotion transitions with blending") {
    auto m = compileStateMachine(locomotion(), layout());
    REQUIRE(m.has_value());
    StateMachineInstance sm(*m);
    ParameterSet p(layout());
    EventQueue q;
    sm.update(0.f, p, &q);
    CHECK(sm.currentStateName() == "Idle");
    p.setFloat("speed", 2.f);
    sm.update(0.1f, p, &q);
    CHECK(sm.currentStateName() == "Walk");
    CHECK(sm.inTransition());
    sm.update(0.1f, p, &q);
    CHECK(weightOf(sm, 1) == doctest::Approx(0.5f));
    CHECK(weightOf(sm, 0) == doctest::Approx(0.5f));
    sm.update(0.15f, p, &q);
    CHECK_FALSE(sm.inTransition());
    CHECK(weightOf(sm, 1) == doctest::Approx(1.f));
    p.setFloat("speed", 5.f);
    sm.update(0.016f, p, &q);
    CHECK(sm.currentStateName() == "Run");
    bool sawEnter = false;
    for (const EventRecord& r : q.records()) {
        sawEnter = sawEnter || (r.name == kStateEnterEvent && r.payload.tag == NameId::of("Run"));
    }
    CHECK(sawEnter);
}

TEST_CASE("StateMachine: triggers, exit time and any-state priority") {
    auto m = *compileStateMachine(locomotion(), layout());
    StateMachineInstance sm(m);
    ParameterSet p(layout());
    sm.update(0.f, p);
    p.setTrigger("jump");
    sm.update(0.016f, p);
    CHECK(sm.currentStateName() == "Jump");
    CHECK_FALSE(p.getBool("jump")); // 소비됨
    p.setBool("grounded", false);
    sm.update(0.5f, p);
    CHECK(sm.currentStateName() == "Jump"); // 정규화 0.5 < 0.9
    sm.update(0.45f, p);
    CHECK(sm.currentStateName() == "Fall");
    sm.update(0.5f, p);
    CHECK(sm.currentStateName() == "Fall");
    p.setBool("grounded", true);
    sm.update(0.016f, p);
    CHECK(sm.currentStateName() == "Land");
    sm.update(1.1f, p);
    CHECK(sm.currentStateName() == "Idle");

    p.setTrigger("attack");
    p.setInt("hp", 0); // Death 가 우선순위가 높다
    sm.update(0.016f, p);
    CHECK(sm.currentStateName() == "Death");
    CHECK_FALSE(sm.inTransition()); // 0 초 전환
}

TEST_CASE("StateMachine: looping exit time fires once per cycle crossing") {
    StateMachineDef d;
    d.states = {{"A", 0, 1.f}, {"B", 1, 1.f}};
    TransitionDef t;
    t.from = "A";
    t.to = "B";
    t.hasExitTime = true;
    t.exitTime = 0.5f;
    t.duration = 0.f;
    t.conditions = {{"go", ConditionOp::IsTrue}};
    d.transitions.push_back(t);
    std::vector<ParameterDef> pd(1);
    pd[0] = {"go", ParameterType::Bool};
    auto lay = *ParameterLayout::create(pd);
    StateMachineInstance sm(*compileStateMachine(d, lay));
    ParameterSet p(lay);
    sm.update(0.f, p);
    sm.update(0.6f, p); // 0.5 를 지났지만 go = false
    CHECK(sm.currentStateName() == "A");
    p.setBool("go", true);
    sm.update(0.2f, p); // 0.8: 지점을 이번에 지나지 않았다
    CHECK(sm.currentStateName() == "A");
    sm.update(0.8f, p); // 1.6: 다음 주기의 0.5 를 지났다
    CHECK(sm.currentStateName() == "B");
}

TEST_CASE("StateMachine: sub state machines and exit") {
    StateMachineDef combo;
    combo.name = "Combo";
    combo.states = {{"Hit1", 10, 0.5f}, {"Hit2", 11, 0.5f}};
    combo.states[0].loop = false;
    combo.states[1].loop = false;
    TransitionDef a;
    a.from = "Hit1";
    a.to = "Hit2";
    a.hasExitTime = true;
    a.duration = 0.f;
    TransitionDef b = a;
    b.from = "Hit2";
    b.to = "Exit";
    combo.transitions = {a, b};

    StateMachineDef root;
    StateDef idle{"Idle", 0, 1.f};
    StateDef attack{"Attack"};
    attack.subMachine = 0;
    root.states = {idle, attack};
    root.subMachines = {combo};
    TransitionDef in;
    in.from = "Idle";
    in.to = "Attack";
    in.conditions = {{"attack", ConditionOp::Triggered}};
    in.duration = 0.f;
    TransitionDef out;
    out.from = "Attack";
    out.to = "Idle";
    out.hasExitTime = true;
    out.duration = 0.f;
    root.transitions = {in, out};
    auto lay = layout();
    auto m = compileStateMachine(root, lay);
    REQUIRE(m.has_value());
    CHECK((*m)->motionCount() == 12);
    StateMachineInstance sm(*m);
    ParameterSet p(lay);
    sm.update(0.f, p);
    p.setTrigger("attack");
    sm.update(0.01f, p);
    CHECK(sm.currentStateName() == "Attack");
    CHECK(weightOf(sm, 10) == doctest::Approx(1.f));
    sm.update(0.6f, p);
    CHECK(weightOf(sm, 11) == doctest::Approx(1.f));
    sm.update(0.6f, p); // Hit2 끝 → Exit → 부모 Attack 완료
    sm.update(0.01f, p);
    CHECK(sm.currentStateName() == "Idle");
}

TEST_CASE("StateMachine: callbacks and transition cap") {
    auto m = *compileStateMachine(locomotion(), layout());
    StateMachineInstance sm(m);
    std::vector<std::string> log;
    StateMachineCallbacks cb;
    cb.onEnter = [&](u32, u32, std::string_view n) { log.push_back("+" + std::string(n)); };
    cb.onExit = [&](u32, u32, std::string_view n) { log.push_back("-" + std::string(n)); };
    sm.setCallbacks(cb);
    ParameterSet p(layout());
    sm.update(0.f, p);
    p.setFloat("speed", 2.f);
    sm.update(0.016f, p);
    sm.update(0.5f, p);
    REQUIRE(log.size() >= 3);
    CHECK(log[0] == "+Idle");
    CHECK(log[1] == "+Walk");
    CHECK(log[2] == "-Idle");
    CHECK(sm.transitionsLastUpdate() <= 4);
}

TEST_CASE("StateMachine: invalid definitions are rejected") {
    auto lay = layout();
    StateMachineDef a = locomotion();
    a.transitions.push_back(tr("Idle", "Nowhere", {}));
    CHECK_FALSE(compileStateMachine(a, lay).has_value());
    StateMachineDef b = locomotion();
    b.transitions.push_back(tr("Any", "Idle", {}));
    CHECK_FALSE(compileStateMachine(b, lay).has_value()); // 매 갱신 발생
    StateMachineDef c = locomotion();
    c.transitions.push_back(tr("Death", "Idle", {}));
    c.transitions.push_back(tr("Idle", "Death", {}));
    CHECK_FALSE(compileStateMachine(c, lay).has_value()); // 자동 전환 순환
    StateMachineDef d = locomotion();
    d.transitions.push_back(tr("Idle", "Walk", {{"jump", ConditionOp::Greater, 1.f}}));
    CHECK_FALSE(compileStateMachine(d, lay).has_value()); // 트리거에 비교 연산
    StateMachineDef e = locomotion();
    e.states.push_back(e.states[0]);
    CHECK_FALSE(compileStateMachine(e, lay).has_value()); // 중복 이름
    StateMachineDef f = locomotion();
    f.entry = "Swim";
    CHECK_FALSE(compileStateMachine(f, lay).has_value());
    StateMachineDef g;
    g.states = {{"A"}};
    g.states[0].subMachine = 3;
    CHECK_FALSE(compileStateMachine(g, lay).has_value());
    CHECK_FALSE(ParameterLayout::create({{"x"}, {"x"}}).has_value());
}
