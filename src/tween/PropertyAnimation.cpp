#include <kinetoryta/tween/PropertyAnimation.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

PropertyValue interpolate(const PropertyValue& a, const PropertyValue& b, f32 t) {
    if (a.index() != b.index()) {
        return t < 1.f ? a : b;
    }
    return std::visit(
        [&](const auto& va) -> PropertyValue {
            using V = std::decay_t<decltype(va)>;
            const V& vb = std::get<V>(b);
            if constexpr (std::is_same_v<V, bool>) {
                // CSS visibility: 전이 중에는 어느 한쪽이 보이면 보인다
                if (t <= 0.f) {
                    return va;
                }
                if (t >= 1.f) {
                    return vb;
                }
                return va || vb;
            } else if constexpr (std::is_same_v<V, i32>) {
                return static_cast<i32>(std::lround(static_cast<f64>(va) + static_cast<f64>(vb - va) * static_cast<f64>(t)));
            } else if constexpr (std::is_same_v<V, f32>) {
                return va + (vb - va) * t;
            } else {
                return lerp(va, vb, t);
            }
        },
        a);
}

usize propertyComponents(const PropertyValue& v, f32 out[10]) noexcept {
    return std::visit(
        [&](const auto& x) -> usize {
            using V = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<V, f32>) {
                out[0] = x;
                return 1;
            } else if constexpr (std::is_same_v<V, Vec2>) {
                out[0] = x.x;
                out[1] = x.y;
                return 2;
            } else if constexpr (std::is_same_v<V, Vec3>) {
                out[0] = x.x;
                out[1] = x.y;
                out[2] = x.z;
                return 3;
            } else if constexpr (std::is_same_v<V, Vec4>) {
                out[0] = x.x;
                out[1] = x.y;
                out[2] = x.z;
                out[3] = x.w;
                return 4;
            } else if constexpr (std::is_same_v<V, Color>) {
                out[0] = x.r;
                out[1] = x.g;
                out[2] = x.b;
                out[3] = x.a;
                return 4;
            } else if constexpr (std::is_same_v<V, Rect>) {
                out[0] = x.x;
                out[1] = x.y;
                out[2] = x.width;
                out[3] = x.height;
                return 4;
            } else if constexpr (std::is_same_v<V, Transform>) {
                const f32 c[10] = {x.translation.x, x.translation.y, x.translation.z, x.rotation.x, x.rotation.y,
                                   x.rotation.z,    x.rotation.w,    x.scale.x,       x.scale.y,    x.scale.z};
                std::copy(c, c + 10, out);
                return 10;
            } else if constexpr (std::is_same_v<V, i32>) {
                out[0] = static_cast<f32>(x);
                return 1;
            } else {
                out[0] = x ? 1.f : 0.f;
                return 1;
            }
        },
        v);
}

void setPropertyComponents(PropertyValue& v, const f32 in[10]) noexcept {
    std::visit(
        [&](auto& x) {
            using V = std::decay_t<decltype(x)>;
            if constexpr (std::is_same_v<V, f32>) {
                x = in[0];
            } else if constexpr (std::is_same_v<V, Vec2>) {
                x = {in[0], in[1]};
            } else if constexpr (std::is_same_v<V, Vec3>) {
                x = {in[0], in[1], in[2]};
            } else if constexpr (std::is_same_v<V, Vec4>) {
                x = {in[0], in[1], in[2], in[3]};
            } else if constexpr (std::is_same_v<V, Color>) {
                x = {in[0], in[1], in[2], in[3]};
            } else if constexpr (std::is_same_v<V, Rect>) {
                x = {in[0], in[1], in[2], in[3]};
            } else if constexpr (std::is_same_v<V, Transform>) {
                x.translation = {in[0], in[1], in[2]};
                x.rotation = normalize(Quat{in[3], in[4], in[5], in[6]});
                x.scale = {in[7], in[8], in[9]};
            } else if constexpr (std::is_same_v<V, i32>) {
                x = static_cast<i32>(std::lround(in[0]));
            } else {
                x = in[0] >= 0.5f;
            }
        },
        v);
}

void PropertyAnimator::addTarget(TargetId target, LifetimeToken token) {
    m_targets[target].token = std::move(token);
}

void PropertyAnimator::removeTarget(TargetId target) {
    m_targets.erase(target);
}

PropertyAnimator::Property& PropertyAnimator::property(Target& t, PropertyId id) {
    for (Property& p : t.properties) {
        if (p.id == id) {
            return p;
        }
    }
    t.properties.push_back(Property{id, PropertyValue{0.f}, PropertyValue{0.f}, std::nullopt, false});
    return t.properties.back();
}

const TransitionSpec* PropertyAnimator::transitionFor(const Target& t, PropertyId id) const noexcept {
    for (const TransitionSpec& s : t.transitions) {
        if (s.property == id) {
            return &s;
        }
    }
    return nullptr;
}

void PropertyAnimator::setTransition(TargetId target, const TransitionSpec& spec) {
    auto& t = m_targets[target];
    for (TransitionSpec& s : t.transitions) {
        if (s.property == spec.property) {
            s = spec;
            return;
        }
    }
    t.transitions.push_back(spec);
}

void PropertyAnimator::clearTransition(TargetId target, PropertyId property) {
    auto it = m_targets.find(target);
    if (it == m_targets.end()) {
        return;
    }
    auto& v = it->second.transitions;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const TransitionSpec& s) { return s.property == property; }),
            v.end());
}

void PropertyAnimator::startTransition(TargetId id, Property& p, const TransitionSpec& spec, const PropertyValue& from,
                                       const PropertyValue& to) {
    Transition tr;
    tr.from = from;
    tr.to = to;
    tr.duration = spec.duration;
    tr.delay = spec.delay;
    tr.ease = spec.ease;
    tr.spring = spec.spring;
    if (spec.spring) {
        f32 a[10], b[10];
        const usize n = propertyComponents(from, a);
        (void)propertyComponents(to, b);
        tr.springs.resize(n);
        for (usize i = 0; i < n; ++i) {
            tr.springs[i] = Spring<f32>(spec.springParams, a[i]);
            tr.springs[i].setTarget(b[i]);
        }
        // 진행 중 전이에서 재지정되면 속도를 이어받는다
        if (p.transition && p.transition->spring && p.transition->springs.size() == n) {
            for (usize i = 0; i < n; ++i) {
                tr.springs[i].setValue(a[i], p.transition->springs[i].velocity());
            }
        }
    }
    p.transition = std::move(tr);
    m_notes.push_back({AnimationNotification::Kind::TransitionStart, id, p.id});
}

void PropertyAnimator::setValue(TargetId target, PropertyId prop, const PropertyValue& value, bool animate) {
    auto& t = m_targets[target];
    Property& p = property(t, prop);
    const bool had = p.hasBase;
    p.base = value;
    p.hasBase = true;
    const TransitionSpec* spec = animate && had ? transitionFor(t, prop) : nullptr;
    if (spec && (spec->duration > 0.f || spec->spring) && p.shown.index() == value.index()) {
        startTransition(target, p, *spec, p.shown, value);
    } else {
        p.transition.reset();
        p.shown = value;
        m_changes.push_back({target, prop, value});
    }
}

void PropertyAnimator::play(TargetId target, const KeyframeAnimationSpec& spec) {
    auto& t = m_targets[target];
    Animation a;
    a.spec = spec;
    std::stable_sort(a.spec.stops.begin(), a.spec.stops.end(),
                     [](const KeyframeStop& x, const KeyframeStop& y) { return x.offset < y.offset; });
    for (auto& existing : t.animations) {
        if (existing.spec.name == spec.name) {
            existing = std::move(a);
            m_notes.push_back({AnimationNotification::Kind::AnimationStart, target, spec.name});
            return;
        }
    }
    t.animations.push_back(std::move(a));
    m_notes.push_back({AnimationNotification::Kind::AnimationStart, target, spec.name});
}

void PropertyAnimator::stop(TargetId target, NameId animation) {
    auto it = m_targets.find(target);
    if (it == m_targets.end()) {
        return;
    }
    auto& v = it->second.animations;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Animation& a) { return a.spec.name == animation; }), v.end());
}

void PropertyAnimator::pause(TargetId target, NameId animation, bool paused) {
    auto it = m_targets.find(target);
    if (it == m_targets.end()) {
        return;
    }
    for (Animation& a : it->second.animations) {
        if (a.spec.name == animation) {
            a.paused = paused;
        }
    }
}

std::optional<PropertyValue> PropertyAnimator::sampleAnimation(const Animation& a, PropertyId id, bool& active) {
    const auto& s = a.spec;
    active = false;
    const f32 dur = std::max(s.duration, 1e-6f);
    const f32 local = a.time - s.delay;
    const f32 total = std::isinf(s.iterationCount) ? std::numeric_limits<f32>::infinity() : dur * s.iterationCount;
    f32 iterF;
    if (local < 0.f) {
        if (s.fillMode != FillMode::Backwards && s.fillMode != FillMode::Both) {
            return std::nullopt;
        }
        iterF = 0.f;
    } else if (local >= total) {
        if (s.fillMode != FillMode::Forwards && s.fillMode != FillMode::Both) {
            return std::nullopt;
        }
        iterF = s.iterationCount; // 끝 상태
    } else {
        active = true;
        iterF = local / dur;
    }
    // 현재 반복 번호와 진행률
    f32 iteration = std::floor(iterF);
    f32 progress = iterF - iteration;
    if (local >= total && progress == 0.f && iterF > 0.f) {
        iteration -= 1.f;
        progress = 1.f;
    }
    bool reverse = s.direction == AnimationDirection::Reverse;
    if (s.direction == AnimationDirection::Alternate || s.direction == AnimationDirection::AlternateReverse) {
        const bool odd = (static_cast<i64>(iteration) & 1) != 0;
        reverse = (s.direction == AnimationDirection::Alternate) ? odd : !odd;
    }
    if (reverse) {
        progress = 1.f - progress;
    }
    // 이 속성을 가진 정지점들 사이에서 보간
    const KeyframeStop* lo = nullptr;
    const KeyframeStop* hi = nullptr;
    const PropertyValue* lov = nullptr;
    const PropertyValue* hiv = nullptr;
    for (const KeyframeStop& st : s.stops) {
        for (const auto& [pid, v] : st.values) {
            if (pid != id) {
                continue;
            }
            if (st.offset <= progress) {
                lo = &st;
                lov = &v;
            } else if (!hi) {
                hi = &st;
                hiv = &v;
            }
        }
    }
    if (!lov && !hiv) {
        return std::nullopt;
    }
    if (!lov) {
        return *hiv;
    }
    if (!hiv) {
        return *lov;
    }
    const f32 span = hi->offset - lo->offset;
    const f32 u = span > 0.f ? (progress - lo->offset) / span : 1.f;
    return interpolate(*lov, *hiv, lo->ease(u));
}

void PropertyAnimator::update(f32 dt) {
    m_changes.clear();
    m_notes.clear();
    for (auto it = m_targets.begin(); it != m_targets.end();) {
        if (it->second.token.expired()) {
            it = m_targets.erase(it); // 위젯이 사라졌다 — 알림 없이 제거
            continue;
        }
        const TargetId id = it->first;
        Target& t = it->second;
        // 전이
        for (Property& p : t.properties) {
            if (!p.transition) {
                continue;
            }
            Transition& tr = *p.transition;
            PropertyValue next = p.shown;
            bool done = false;
            if (tr.spring) {
                f32 comps[10];
                (void)propertyComponents(tr.from, comps);
                bool settled = true;
                for (usize i = 0; i < tr.springs.size(); ++i) {
                    tr.springs[i].update(dt);
                    comps[i] = tr.springs[i].value();
                    settled = settled && tr.springs[i].settled(1e-3f, 1e-3f);
                }
                next = tr.from;
                setPropertyComponents(next, comps);
                if (settled) {
                    next = tr.to;
                    done = true;
                }
            } else {
                tr.elapsed += dt;
                const f32 local = tr.elapsed - tr.delay;
                if (local >= 0.f) {
                    const f32 u = tr.duration > 0.f ? std::min(local / tr.duration, 1.f) : 1.f;
                    next = interpolate(tr.from, tr.to, tr.ease(u));
                    done = u >= 1.f;
                    if (done) {
                        next = tr.to;
                    }
                }
            }
            if (next != p.shown) {
                p.shown = next;
                m_changes.push_back({id, p.id, next});
            }
            if (done) {
                p.transition.reset();
                m_notes.push_back({AnimationNotification::Kind::TransitionEnd, id, p.id});
            }
        }
        // 키프레임 애니메이션 (나중 것이 이긴다)
        for (Animation& a : t.animations) {
            if (a.finished) {
                continue;
            }
            if (!a.paused) {
                a.time += dt;
            }
            const f32 dur = std::max(a.spec.duration, 1e-6f);
            const f32 local = a.time - a.spec.delay;
            if (local > 0.f) {
                const u32 iter = static_cast<u32>(std::min(local / dur, 1.0e9f));
                if (iter > a.lastIteration && (std::isinf(a.spec.iterationCount) ||
                                               static_cast<f32>(iter) < a.spec.iterationCount)) {
                    m_notes.push_back({AnimationNotification::Kind::AnimationIteration, id, a.spec.name});
                }
                a.lastIteration = iter;
            }
            if (!std::isinf(a.spec.iterationCount) && local >= dur * a.spec.iterationCount) {
                a.finished = true;
                m_notes.push_back({AnimationNotification::Kind::AnimationEnd, id, a.spec.name});
            }
        }
        // 애니메이션이 덮는 속성
        for (Property& p : t.properties) {
            std::optional<PropertyValue> animated;
            for (const Animation& a : t.animations) {
                bool active = false;
                if (auto v = sampleAnimation(a, p.id, active)) {
                    animated = std::move(v);
                }
            }
            const PropertyValue& target = animated ? *animated : (p.transition ? p.shown : p.base);
            if (!p.transition && target != p.shown) {
                p.shown = target;
                m_changes.push_back({id, p.id, target});
            } else if (animated && *animated != p.shown) {
                p.shown = *animated;
                m_changes.push_back({id, p.id, *animated});
            }
        }
        // 애니메이션에만 있는 속성 (기본값 없음) 도 내보낸다
        for (const Animation& a : t.animations) {
            for (const KeyframeStop& st : a.spec.stops) {
                for (const auto& [pid, v] : st.values) {
                    bool known = false;
                    for (const Property& p : t.properties) {
                        known = known || p.id == pid;
                    }
                    if (!known) {
                        bool active = false;
                        if (auto sv = sampleAnimation(a, pid, active)) {
                            Property& np = property(t, pid);
                            np.shown = *sv;
                            np.base = *sv;
                            m_changes.push_back({id, pid, *sv});
                        }
                    }
                }
            }
        }
        // 끝났고 fill 이 없는 애니메이션은 지운다
        auto& anims = t.animations;
        anims.erase(std::remove_if(anims.begin(), anims.end(),
                                   [](const Animation& a) {
                                       return a.finished && a.spec.fillMode != FillMode::Forwards &&
                                              a.spec.fillMode != FillMode::Both;
                                   }),
                    anims.end());
        ++it;
    }
}

std::optional<PropertyValue> PropertyAnimator::value(TargetId target, PropertyId property) const {
    auto it = m_targets.find(target);
    if (it == m_targets.end()) {
        return std::nullopt;
    }
    for (const Property& p : it->second.properties) {
        if (p.id == property) {
            return p.shown;
        }
    }
    return std::nullopt;
}

bool PropertyAnimator::active() const noexcept {
    for (const auto& [id, t] : m_targets) {
        if (t.token.expired()) {
            continue;
        }
        for (const Property& p : t.properties) {
            if (p.transition) {
                return true;
            }
        }
        for (const Animation& a : t.animations) {
            if (!a.finished) {
                return true;
            }
        }
    }
    return false;
}

} // namespace kinetoryta
