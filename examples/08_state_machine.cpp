// 8. Animation State Machine — Idle / Walk / Run / Jump / Fall / Land / Attack / Hit / Death.
//    조건 · 트리거 · Exit Time · Any State · 우선순위 · 전환 혼합 · 상태 콜백 · 전환 이벤트.
#include "common/ExampleRig.hpp"

#include <kinetoryta/state_machine/StateMachine.hpp>

using namespace kinetoryta;

int main() {
    auto layout = ParameterLayout::create({{"speed", ParameterType::Float},
                                           {"grounded", ParameterType::Bool, 0.f, 0, true},
                                           {"jump", ParameterType::Trigger},
                                           {"attack", ParameterType::Trigger},
                                           {"hit", ParameterType::Trigger},
                                           {"health", ParameterType::Float, 100.f}});
    EXAMPLE_CHECK(layout.has_value());

    StateMachineDef d;
    d.name = "Locomotion";
    d.states = {{"Idle", 0, 2.f}, {"Walk", 1, 1.f}, {"Run", 2, 0.7f}, {"Jump", 3, 0.5f, 1.f, "", false},
                {"Fall", 4, 1.f}, {"Land", 5, 0.3f, 1.f, "", false}, {"Attack", 6, 0.6f, 1.f, "", false},
                {"Hit", 7, 0.4f, 1.f, "", false}, {"Death", 8, 1.5f, 1.f, "", false}};
    d.entry = "Idle";
    auto tr = [&](const char* from, const char* to, std::vector<TransitionConditionDef> c, f32 dur = 0.15f) -> TransitionDef& {
        TransitionDef t;
        t.from = from;
        t.to = to;
        t.conditions = std::move(c);
        t.duration = dur;
        d.transitions.push_back(t);
        return d.transitions.back();
    };
    tr("Idle", "Walk", {{"speed", ConditionOp::Greater, 0.1f}});
    tr("Walk", "Idle", {{"speed", ConditionOp::LessEqual, 0.1f}});
    tr("Walk", "Run", {{"speed", ConditionOp::Greater, 3.f}});
    tr("Run", "Walk", {{"speed", ConditionOp::LessEqual, 3.f}});
    tr("Idle", "Jump", {{"jump", ConditionOp::Triggered}}, 0.05f);
    tr("Walk", "Jump", {{"jump", ConditionOp::Triggered}}, 0.05f);
    tr("Run", "Jump", {{"jump", ConditionOp::Triggered}}, 0.05f);
    auto& jf = tr("Jump", "Fall", {});
    jf.hasExitTime = true;
    jf.exitTime = 0.9f;
    tr("Fall", "Land", {{"grounded", ConditionOp::IsTrue}}, 0.05f);
    auto& li = tr("Land", "Idle", {});
    li.hasExitTime = true;
    li.exitTime = 1.f;
    tr("Idle", "Attack", {{"attack", ConditionOp::Triggered}}, 0.1f);
    auto& ai = tr("Attack", "Idle", {});
    ai.hasExitTime = true;
    ai.exitTime = 1.f;
    auto& hit = tr("Any", "Hit", {{"hit", ConditionOp::Triggered}}, 0.05f);
    hit.priority = 1;
    auto& hi = tr("Hit", "Idle", {});
    hi.hasExitTime = true;
    hi.exitTime = 1.f;
    auto& death = tr("Any", "Death", {{"health", ConditionOp::LessEqual, 0.f}}, 0.2f);
    death.priority = 10; // Hit 보다 먼저
    death.canTransitionToSelf = false;

    auto m = compileStateMachine(d, *layout);
    if (!m) {
        std::printf("compile failed: %s\n", m.error().message.c_str());
        return 1;
    }
    StateMachineInstance sm(*m);
    ParameterSet p(*layout);
    sm.setCallbacks({[](u32, u32, std::string_view name) { std::printf("    enter %s\n", std::string(name).c_str()); },
                     [](u32, u32, std::string_view name) { std::printf("    exit  %s\n", std::string(name).c_str()); }});
    EventQueue q;
    auto step = [&](const char* what, f32 seconds) {
        std::printf("%s\n", what);
        for (f32 t = 0.f; t < seconds; t += 1.f / 30.f) {
            sm.update(1.f / 30.f, p, &q);
        }
        std::printf("  -> %s\n", std::string(sm.currentStateName()).c_str());
    };
    step("start", 0.1f);
    p.setFloat("speed", 1.5f);
    step("speed 1.5", 0.5f);
    EXAMPLE_CHECK(sm.currentStateName() == "Walk");
    p.setFloat("speed", 5.f);
    step("speed 5", 0.5f);
    EXAMPLE_CHECK(sm.currentStateName() == "Run");
    p.setTrigger("jump");
    p.setBool("grounded", false);
    step("jump", 0.6f);
    EXAMPLE_CHECK(sm.currentStateName() == "Fall");
    p.setBool("grounded", true);
    p.setFloat("speed", 0.f);
    step("landed", 0.8f);
    EXAMPLE_CHECK(sm.currentStateName() == "Idle");
    p.setTrigger("attack");
    step("attack", 0.2f);
    EXAMPLE_CHECK(sm.currentStateName() == "Attack");
    p.setTrigger("hit");
    step("hit (any state, interrupts)", 0.2f);
    EXAMPLE_CHECK(sm.currentStateName() == "Hit");
    p.setFloat("health", 0.f);
    step("health 0", 0.5f);
    EXAMPLE_CHECK(sm.currentStateName() == "Death");
    std::printf("%zu state/transition events recorded\n", q.size());
    return 0;
}
