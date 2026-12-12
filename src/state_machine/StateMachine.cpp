#include <kinetoryta/state_machine/StateMachine.hpp>

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

// ---- ParameterLayout · ParameterSet ------------------------------------------------------------------------------
Result<std::shared_ptr<const ParameterLayout>> ParameterLayout::create(std::vector<ParameterDef> defs) {
    auto layout = std::make_shared<ParameterLayout>();
    std::unordered_set<std::string> seen;
    for (const ParameterDef& d : defs) {
        if (d.name.empty()) {
            return makeError(ErrorCode::ValidationFailed, "parameter name is empty");
        }
        if (!seen.insert(d.name).second) {
            return makeError(ErrorCode::AlreadyExists, "duplicate parameter name", d.name);
        }
        layout->m_ids.push_back(NameId::of(d.name));
    }
    layout->m_defs = std::move(defs);
    return std::shared_ptr<const ParameterLayout>(std::move(layout));
}

u32 ParameterLayout::find(std::string_view name) const noexcept {
    const NameId id = NameId::of(name);
    for (u32 i = 0; i < m_ids.size(); ++i) {
        if (m_ids[i] == id && m_defs[i].name == name) {
            return i;
        }
    }
    return kInvalidIndex;
}

ParameterSet::ParameterSet(std::shared_ptr<const ParameterLayout> layout) : m_layout(std::move(layout)) {
    reset();
}

void ParameterSet::reset() {
    m_values.clear();
    if (!m_layout) {
        return;
    }
    for (const ParameterDef& d : m_layout->parameters()) {
        Vec4 v{};
        switch (d.type) {
        case ParameterType::Float: v.x = d.defaultFloat; break;
        case ParameterType::Int: v.x = static_cast<f32>(d.defaultInt); break;
        case ParameterType::Bool: v.x = d.defaultBool ? 1.f : 0.f; break;
        case ParameterType::Trigger: v.x = 0.f; break;
        case ParameterType::Vector3: v = {d.defaultVector.x, d.defaultVector.y, d.defaultVector.z, 0.f}; break;
        }
        m_values.push_back(v);
    }
}

namespace {
template <class F>
bool withParam(const ParameterLayout* l, std::string_view name, std::initializer_list<ParameterType> ok, F&& f) {
    if (l == nullptr) {
        return false;
    }
    const u32 i = l->find(name);
    if (i == kInvalidIndex) {
        return false;
    }
    const ParameterType t = l->parameters()[i].type;
    if (std::find(ok.begin(), ok.end(), t) == ok.end()) {
        return false;
    }
    f(i);
    return true;
}
} // namespace

bool ParameterSet::setFloat(std::string_view n, f32 v) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Float, ParameterType::Int}, [&](u32 i) { setFloat(i, v); });
}
bool ParameterSet::setInt(std::string_view n, i32 v) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Int, ParameterType::Float}, [&](u32 i) { setInt(i, v); });
}
bool ParameterSet::setBool(std::string_view n, bool v) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Bool, ParameterType::Trigger}, [&](u32 i) { setBool(i, v); });
}
bool ParameterSet::setTrigger(std::string_view n) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Trigger}, [&](u32 i) { setBool(i, true); });
}
bool ParameterSet::resetTrigger(std::string_view n) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Trigger}, [&](u32 i) { setBool(i, false); });
}
bool ParameterSet::setVector(std::string_view n, Vec3 v) noexcept {
    return withParam(m_layout.get(), n, {ParameterType::Vector3}, [&](u32 i) { setVector(i, v); });
}

void ParameterSet::setFloat(u32 i, f32 v) noexcept {
    if (i < m_values.size() && std::isfinite(v)) {
        m_values[i].x = m_layout->parameters()[i].type == ParameterType::Int ? std::round(v) : v;
    }
}
void ParameterSet::setInt(u32 i, i32 v) noexcept {
    if (i < m_values.size()) {
        m_values[i].x = static_cast<f32>(v);
    }
}
void ParameterSet::setBool(u32 i, bool v) noexcept {
    if (i < m_values.size()) {
        m_values[i].x = v ? 1.f : 0.f;
    }
}
void ParameterSet::setVector(u32 i, Vec3 v) noexcept {
    if (i < m_values.size() && isFinite(v)) {
        m_values[i] = {v.x, v.y, v.z, 0.f};
    }
}
f32 ParameterSet::getFloat(u32 i) const noexcept {
    return i < m_values.size() ? m_values[i].x : 0.f;
}
i32 ParameterSet::getInt(u32 i) const noexcept {
    return static_cast<i32>(std::lround(getFloat(i)));
}
bool ParameterSet::getBool(u32 i) const noexcept {
    return getFloat(i) != 0.f;
}
Vec3 ParameterSet::getVector(u32 i) const noexcept {
    return i < m_values.size() ? Vec3{m_values[i].x, m_values[i].y, m_values[i].z} : Vec3{};
}
f32 ParameterSet::getFloat(std::string_view name) const noexcept {
    return m_layout ? getFloat(m_layout->find(name)) : 0.f;
}
bool ParameterSet::getBool(std::string_view name) const noexcept {
    return m_layout ? getBool(m_layout->find(name)) : false;
}
void ParameterSet::clearTriggers() noexcept {
    if (!m_layout) {
        return;
    }
    for (u32 i = 0; i < m_values.size(); ++i) {
        if (m_layout->parameters()[i].type == ParameterType::Trigger) {
            m_values[i].x = 0.f;
        }
    }
}

// ---- 컴파일 -------------------------------------------------------------------------------------------------------
u32 CompiledStateMachine::findState(std::string_view name) const noexcept {
    const NameId id = NameId::of(name);
    for (u32 i = 0; i < m_states.size(); ++i) {
        if (m_states[i].name == id && m_states[i].nameString == name) {
            return i;
        }
    }
    return kInvalidIndex;
}

namespace {

bool opAllowed(ParameterType t, ConditionOp op) noexcept {
    switch (op) {
    case ConditionOp::Triggered:
        return t == ParameterType::Trigger;
    case ConditionOp::IsTrue:
    case ConditionOp::IsFalse:
        return t == ParameterType::Bool || t == ParameterType::Trigger;
    case ConditionOp::Equal:
    case ConditionOp::NotEqual:
        return t == ParameterType::Int || t == ParameterType::Float || t == ParameterType::Bool;
    default:
        return t == ParameterType::Int || t == ParameterType::Float;
    }
}

} // namespace

Result<std::shared_ptr<const CompiledStateMachine>> CompiledStateMachine::compile(
    const StateMachineDef& def, std::shared_ptr<const ParameterLayout> params, u32 depth) {
    if (depth > 8) {
        return makeError(ErrorCode::ValidationFailed, "sub state machine nesting too deep", def.name);
    }
    if (def.states.empty()) {
        return makeError(ErrorCode::ValidationFailed, "state machine has no states", def.name);
    }
    auto m = std::make_shared<CompiledStateMachine>();
    m->m_name = def.name;
    m->m_params = params;
    for (const StateMachineDef& sub : def.subMachines) {
        auto c = compile(sub, params, depth + 1);
        if (!c) {
            return std::unexpected(c.error());
        }
        m->m_motionCount = std::max(m->m_motionCount, (*c)->motionCount());
        m->m_sub.push_back(std::move(*c));
    }
    std::unordered_set<std::string> names;
    for (const StateDef& s : def.states) {
        if (s.name.empty() || s.name == "Any" || s.name == "Exit") {
            return makeError(ErrorCode::ValidationFailed, "invalid state name", s.name);
        }
        if (!names.insert(s.name).second) {
            return makeError(ErrorCode::AlreadyExists, "duplicate state name", s.name);
        }
        if (s.subMachine != kInvalidIndex && s.subMachine >= def.subMachines.size()) {
            return makeError(ErrorCode::ValidationFailed, "state references a missing sub state machine", s.name);
        }
        if (!std::isfinite(s.duration) || !std::isfinite(s.speed) || s.duration < 0.f) {
            return makeError(ErrorCode::ValidationFailed, "state duration/speed is invalid", s.name);
        }
        CompiledState cs;
        cs.name = NameId::of(s.name);
        cs.nameString = s.name;
        cs.motion = s.motion;
        cs.duration = s.duration;
        cs.speed = s.speed;
        cs.loop = s.loop;
        cs.subMachine = s.subMachine;
        if (!s.speedParameter.empty()) {
            cs.speedParameter = params ? params->find(s.speedParameter) : kInvalidIndex;
            if (cs.speedParameter == kInvalidIndex ||
                !opAllowed(params->parameters()[cs.speedParameter].type, ConditionOp::Greater)) {
                return makeError(ErrorCode::NotFound, "state speed parameter not found or not numeric",
                                 s.speedParameter);
            }
        }
        if (s.motion != kInvalidIndex) {
            m->m_motionCount = std::max(m->m_motionCount, s.motion + 1);
        }
        m->m_states.push_back(std::move(cs));
    }
    m->m_entry = def.entry.empty() ? 0u : m->findState(def.entry);
    if (m->m_entry == kInvalidIndex) {
        return makeError(ErrorCode::NotFound, "entry state not found", def.entry);
    }

    std::vector<std::vector<CompiledTransition>> perState(def.states.size());
    for (u32 ti = 0; ti < def.transitions.size(); ++ti) {
        const TransitionDef& t = def.transitions[ti];
        CompiledTransition c;
        c.definitionIndex = ti;
        c.from = t.from == "Any" ? kAnyState : m->findState(t.from);
        c.to = t.to == "Exit" ? kExitState : m->findState(t.to);
        if (c.from == kInvalidIndex || c.to == kInvalidIndex) {
            return makeError(ErrorCode::NotFound, "transition references an unknown state", t.from + " -> " + t.to);
        }
        if (!std::isfinite(t.duration) || t.duration < 0.f || !std::isfinite(t.exitTime) || t.exitTime < 0.f ||
            !std::isfinite(t.targetOffset)) {
            return makeError(ErrorCode::ValidationFailed, "transition timing is invalid", t.from + " -> " + t.to);
        }
        if (c.from == kAnyState && t.conditions.empty() && !t.hasExitTime) {
            return makeError(ErrorCode::ValidationFailed,
                             "Any State transition without conditions would fire every update", "-> " + t.to);
        }
        c.firstCondition = static_cast<u32>(m->m_conditions.size());
        for (const TransitionConditionDef& cd : t.conditions) {
            const u32 p = params ? params->find(cd.parameter) : kInvalidIndex;
            if (p == kInvalidIndex) {
                return makeError(ErrorCode::NotFound, "transition condition parameter not found", cd.parameter);
            }
            const ParameterType pt = params->parameters()[p].type;
            if (!opAllowed(pt, cd.op)) {
                return makeError(ErrorCode::ValidationFailed, "condition operator does not fit the parameter type",
                                 cd.parameter);
            }
            m->m_conditions.push_back({p, pt, cd.op, cd.value});
        }
        c.conditionCount = static_cast<u32>(t.conditions.size());
        c.duration = t.duration;
        c.normalizedDuration = t.normalizedDuration;
        c.hasExitTime = t.hasExitTime;
        c.exitTime = t.exitTime;
        c.interruptible = t.interruptible;
        c.canTransitionToSelf = t.canTransitionToSelf;
        c.targetOffset = t.targetOffset;
        c.ease = t.ease;
        if (c.from == kAnyState) {
            m->m_any.push_back(c);
        } else {
            perState[c.from].push_back(c);
        }
    }
    auto byPriority = [&](const CompiledTransition& a, const CompiledTransition& b) {
        return def.transitions[a.definitionIndex].priority > def.transitions[b.definitionIndex].priority;
    };
    std::stable_sort(m->m_any.begin(), m->m_any.end(), byPriority);
    for (u32 s = 0; s < perState.size(); ++s) {
        std::stable_sort(perState[s].begin(), perState[s].end(), byPriority);
        m->m_states[s].firstTransition = static_cast<u32>(m->m_transitions.size());
        m->m_states[s].transitionCount = static_cast<u32>(perState[s].size());
        m->m_transitions.insert(m->m_transitions.end(), perState[s].begin(), perState[s].end());
    }

    // 자동 전환 (조건 · 종료 시간 없음) 만으로 된 순환 검사 — 한 갱신 안에서 끝없이 돈다
    const u32 n = static_cast<u32>(m->m_states.size());
    std::vector<u8> color(n, 0);
    std::vector<std::pair<u32, u32>> stack;
    for (u32 start = 0; start < n; ++start) {
        if (color[start] != 0) {
            continue;
        }
        stack.push_back({start, 0});
        color[start] = 1;
        while (!stack.empty()) {
            auto& [v, k] = stack.back();
            const CompiledState& st = m->m_states[v];
            bool pushed = false;
            while (k < st.transitionCount) {
                const CompiledTransition& t = m->m_transitions[st.firstTransition + k++];
                if (t.conditionCount != 0 || t.hasExitTime || t.to == kExitState) {
                    continue;
                }
                if (color[t.to] == 1) {
                    return makeError(ErrorCode::ValidationFailed,
                                     "automatic transitions form a cycle (infinite transitions)",
                                     m->m_states[t.to].nameString);
                }
                if (color[t.to] == 0) {
                    color[t.to] = 1;
                    stack.push_back({t.to, 0});
                    pushed = true;
                    break;
                }
            }
            if (!pushed) {
                color[stack.back().first] = 2;
                stack.pop_back();
            }
        }
    }
    return std::shared_ptr<const CompiledStateMachine>(std::move(m));
}

Result<std::shared_ptr<const CompiledStateMachine>> compileStateMachine(const StateMachineDef& def,
                                                                       std::shared_ptr<const ParameterLayout> params) {
    if (!params) {
        auto empty = ParameterLayout::create({});
        params = *empty;
    }
    return CompiledStateMachine::compile(def, std::move(params), 0);
}

// ---- 인스턴스 -----------------------------------------------------------------------------------------------------
StateMachineInstance::StateMachineInstance(std::shared_ptr<const CompiledStateMachine> machine) {
    setMachine(std::move(machine));
}

void StateMachineInstance::setMachine(std::shared_ptr<const CompiledStateMachine> machine) {
    m_machine = std::move(machine);
    m_times.assign(m_machine ? m_machine->states().size() : 0, {});
    m_subs.clear();
    m_subs.resize(m_times.size());
    if (m_machine) {
        m_motionDurations.assign(m_machine->motionCount(), 0.f);
        for (u32 s = 0; s < m_times.size(); ++s) {
            const u32 sub = m_machine->states()[s].subMachine;
            if (sub != kInvalidIndex) {
                m_subs[s] = std::make_unique<StateMachineInstance>(m_machine->subMachines()[sub]);
                m_subs[s]->m_depth = m_depth + 1;
            }
        }
    }
    m_output.motions.reserve(8);
    m_started = false;
}

void StateMachineInstance::setMotionDuration(u32 motion, f32 seconds) {
    if (motion >= m_motionDurations.size()) {
        m_motionDurations.resize(motion + 1, 0.f);
    }
    m_motionDurations[motion] = std::isfinite(seconds) ? seconds : 0.f;
    for (auto& s : m_subs) {
        if (s) {
            s->setMotionDuration(motion, seconds);
        }
    }
}

f32 StateMachineInstance::stateDuration(u32 s) const noexcept {
    const CompiledState& st = m_machine->states()[s];
    if (st.motion != kInvalidIndex && st.motion < m_motionDurations.size() && m_motionDurations[st.motion] > 0.f) {
        return m_motionDurations[st.motion];
    }
    return st.duration;
}

f32 StateMachineInstance::stateSpeed(u32 s, const ParameterSet& p) const noexcept {
    const CompiledState& st = m_machine->states()[s];
    return st.speedParameter == kInvalidIndex ? st.speed : st.speed * p.getFloat(st.speedParameter);
}

f32 StateMachineInstance::normalized(u32 s, f32 time) const noexcept {
    const f32 d = stateDuration(s);
    return d > 1e-6f ? time / d : (time > 0.f ? 1.f : 0.f);
}

f32 StateMachineInstance::stateNormalizedTime() const noexcept {
    return m_machine && m_current < m_times.size() ? normalized(m_current, m_times[m_current].time) : 0.f;
}

f32 StateMachineInstance::transitionProgress() const noexcept {
    if (m_prev == kInvalidIndex) {
        return 1.f;
    }
    return m_transitionDuration > 0.f ? std::min(1.f, m_transitionTime / m_transitionDuration) : 1.f;
}

std::string_view StateMachineInstance::currentStateName() const noexcept {
    return m_machine ? std::string_view(m_machine->states()[m_current].nameString) : std::string_view{};
}

const StateMachineInstance* StateMachineInstance::subInstance(u32 state) const noexcept {
    return state < m_subs.size() ? m_subs[state].get() : nullptr;
}

void StateMachineInstance::emit(EventQueue* events, NameId name, u32 state) const {
    if (events == nullptr || state >= m_machine->states().size()) {
        return;
    }
    EventRecord r;
    r.name = name;
    r.source = m_depth;
    r.eventIndex = state;
    r.payload.tag = m_machine->states()[state].name;
    events->push(r);
}

void StateMachineInstance::enter(u32 state, f32 normalizedOffset, EventQueue* events) {
    m_current = state;
    StateTime& t = m_times[state];
    t.time = normalizedOffset * stateDuration(state);
    t.prevTime = t.time - 1e-6f;
    t.entered = true;
    if (m_subs[state]) {
        m_subs[state]->m_callbacks = m_callbacks;
        m_subs[state]->reset();
    }
    emit(events, kStateEnterEvent, state);
    if (m_callbacks.onEnter) {
        m_callbacks.onEnter(m_depth, state, m_machine->states()[state].nameString);
    }
}

void StateMachineInstance::reset() {
    if (!m_machine) {
        return;
    }
    for (auto& t : m_times) {
        t = {};
    }
    m_prev = kInvalidIndex;
    m_transition = nullptr;
    m_transitionTime = 0.f;
    m_exited = false;
    m_started = true;
    enter(m_machine->entry(), 0.f, nullptr);
    buildOutput();
}

void StateMachineInstance::forceState(std::string_view name, f32 normalizedTime) {
    if (!m_machine) {
        return;
    }
    const u32 s = m_machine->findState(name);
    if (s == kInvalidIndex) {
        return;
    }
    m_started = true;
    m_prev = kInvalidIndex;
    m_transition = nullptr;
    m_exited = false;
    enter(s, normalizedTime, nullptr);
    buildOutput();
}

bool StateMachineInstance::conditionsPass(const CompiledTransition& t, const ParameterSet& p) const noexcept {
    if (t.hasExitTime) {
        const StateTime& st = m_times[m_current];
        const CompiledState& cs = m_machine->states()[m_current];
        const StateMachineInstance* sub = m_subs[m_current].get();
        if (sub != nullptr && sub->exited()) {
            // 하위 상태 머신이 끝났으면 완료로 본다
        } else {
            const f32 now = normalized(m_current, st.time);
            const f32 prev = normalized(m_current, st.prevTime);
            const f32 e = t.exitTime;
            bool pass = now >= e;
            if (pass && cs.loop && e < 1.f) {
                pass = std::floor(now - e) > std::floor(prev - e); // 이번 갱신에 그 지점을 지났다
            }
            if (!pass) {
                return false;
            }
        }
    }
    for (u32 i = 0; i < t.conditionCount; ++i) {
        const CompiledCondition& c = m_machine->conditions()[t.firstCondition + i];
        const f32 v = p.getFloat(c.parameter);
        const f32 ref = c.type == ParameterType::Int ? std::round(c.value) : c.value;
        bool ok = false;
        switch (c.op) {
        case ConditionOp::Greater: ok = v > ref; break;
        case ConditionOp::Less: ok = v < ref; break;
        case ConditionOp::GreaterEqual: ok = v >= ref; break;
        case ConditionOp::LessEqual: ok = v <= ref; break;
        case ConditionOp::Equal: ok = v == ref; break;
        case ConditionOp::NotEqual: ok = v != ref; break;
        case ConditionOp::IsTrue:
        case ConditionOp::Triggered: ok = v != 0.f; break;
        case ConditionOp::IsFalse: ok = v == 0.f; break;
        }
        if (!ok) {
            return false;
        }
    }
    return true;
}

void StateMachineInstance::startTransition(const CompiledTransition& t, ParameterSet& p, EventQueue* events) {
    ++m_transitionsLastUpdate;
    // 쓰인 트리거 소비
    for (u32 i = 0; i < t.conditionCount; ++i) {
        const CompiledCondition& c = m_machine->conditions()[t.firstCondition + i];
        if (c.type == ParameterType::Trigger) {
            p.setBool(c.parameter, false);
        }
    }
    if (t.to == kExitState) {
        m_exited = true;
        emit(events, kStateExitEvent, m_current);
        return;
    }
    const f32 duration = t.normalizedDuration ? t.duration * stateDuration(m_current) : t.duration;
    if (m_prev != kInvalidIndex) {
        // 끊긴 전환: 이전 상태를 버리고 지금 상태에서 새로 섞는다 (단순화 — 무게가 큰 쪽을 남긴다)
        if (transitionProgress() < 0.5f && m_prev != t.to) {
            emit(events, kStateExitEvent, m_current);
            if (m_callbacks.onExit) {
                m_callbacks.onExit(m_depth, m_current, m_machine->states()[m_current].nameString);
            }
            m_current = m_prev;
        } else {
            emit(events, kStateExitEvent, m_prev);
            if (m_callbacks.onExit) {
                m_callbacks.onExit(m_depth, m_prev, m_machine->states()[m_prev].nameString);
            }
        }
    }
    emit(events, kTransitionBeginEvent, t.to);
    if (duration <= 0.f) {
        emit(events, kStateExitEvent, m_current);
        if (m_callbacks.onExit) {
            m_callbacks.onExit(m_depth, m_current, m_machine->states()[m_current].nameString);
        }
        m_prev = kInvalidIndex;
        m_transition = nullptr;
        enter(t.to, t.targetOffset, events);
        emit(events, kTransitionEndEvent, t.to);
        return;
    }
    m_prev = m_current == t.to ? kInvalidIndex : m_current;
    m_transition = &t;
    m_transitionTime = 0.f;
    m_transitionDuration = duration;
    enter(t.to, t.targetOffset, events);
    if (m_prev == kInvalidIndex) {
        m_transition = nullptr; // 자기 자신으로: 시간만 다시
        emit(events, kTransitionEndEvent, t.to);
    }
}

bool StateMachineInstance::tryTransitions(std::span<const CompiledTransition> list, ParameterSet& p,
                                          EventQueue* events, bool any) {
    for (const CompiledTransition& t : list) {
        if (any && t.to == m_current && !t.canTransitionToSelf) {
            continue;
        }
        if (any && m_transition != nullptr && t.to == m_current) {
            continue;
        }
        if (conditionsPass(t, p)) {
            startTransition(t, p, events);
            return true;
        }
    }
    return false;
}

void StateMachineInstance::update(f32 dt, ParameterSet& p, EventQueue* events) {
    if (!m_machine) {
        return;
    }
    if (!m_started) {
        reset();
        emit(events, kStateEnterEvent, m_current);
    }
    m_transitionsLastUpdate = 0;
    for (auto& t : m_times) {
        t.entered = false;
    }
    if (!(dt >= 0.f) || !std::isfinite(dt)) {
        dt = 0.f;
    }
    // 1) 시간 진행
    auto advance = [&](u32 s) {
        StateTime& t = m_times[s];
        t.prevTime = t.time;
        t.time += dt * stateSpeed(s, p);
        const CompiledState& cs = m_machine->states()[s];
        if (!cs.loop) {
            t.time = std::min(t.time, stateDuration(s));
        }
    };
    advance(m_current);
    if (m_subs[m_current] && !m_exited) {
        m_subs[m_current]->update(dt, p, events);
    }
    if (m_prev != kInvalidIndex) {
        advance(m_prev);
        m_transitionTime += dt;
        if (m_transitionTime >= m_transitionDuration) {
            emit(events, kStateExitEvent, m_prev);
            if (m_callbacks.onExit) {
                m_callbacks.onExit(m_depth, m_prev, m_machine->states()[m_prev].nameString);
            }
            emit(events, kTransitionEndEvent, m_current);
            m_prev = kInvalidIndex;
            m_transition = nullptr;
        }
    }
    // 2) 전환 평가 (시간 없는 전환이 이어지면 반복, 최대 m_maxTransitions)
    if (!m_exited) {
        for (u32 round = 0; round < m_maxTransitions; ++round) {
            if (m_transition != nullptr && !m_transition->interruptible) {
                break;
            }
            const CompiledState& cs = m_machine->states()[m_current];
            const u32 before = m_transitionsLastUpdate;
            // Any State 전환은 첫 단계에서만 — 0 초 전환이 이어질 때 Any 전환끼리 서로 뺏는 것을 막는다
            if (!(round == 0 && tryTransitions(m_machine->anyTransitions(), p, events, true))) {
                tryTransitions(m_machine->transitions().subspan(cs.firstTransition, cs.transitionCount), p, events,
                               false);
            }
            if (m_transitionsLastUpdate == before || m_exited || m_prev != kInvalidIndex) {
                break; // 전환 없음 · 혼합 시작 (다음 갱신에서 다시 평가)
            }
        }
    }
    if (m_consumeUnused) {
        p.clearTriggers();
    }
    buildOutput();
}

void StateMachineInstance::buildOutput() {
    m_output.motions.clear();
    auto push = [&](u32 s, f32 w) {
        if (w <= 0.f) {
            return;
        }
        const CompiledState& cs = m_machine->states()[s];
        const StateTime& t = m_times[s];
        if (m_subs[s]) {
            for (const ActiveMotion& m : m_subs[s]->output().motions) {
                ActiveMotion c = m;
                c.weight *= w;
                c.entered = m.entered || t.entered;
                m_output.motions.push_back(c);
            }
            return;
        }
        ActiveMotion a;
        a.motion = cs.motion;
        a.weight = w;
        const f32 nt = normalized(s, t.time);
        a.normalizedTime = cs.loop ? nt - std::floor(nt) : std::clamp(nt, 0.f, 1.f);
        a.time = t.time;
        a.entered = t.entered;
        a.depth = m_depth;
        m_output.motions.push_back(a);
    };
    if (m_prev != kInvalidIndex && m_transition != nullptr) {
        const f32 w = m_transition->ease(transitionProgress());
        push(m_current, w);
        push(m_prev, 1.f - w);
    } else {
        push(m_current, 1.f);
    }
}

} // namespace kinetoryta
