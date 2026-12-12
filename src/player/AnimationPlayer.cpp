#include <kinetoryta/player/AnimationPlayer.hpp>

#include <algorithm>
#include <cmath>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

f32 AnimationPlayer::Slot::fadeWeight() const noexcept {
    if (fadeDuration <= 0.f) {
        return 1.f;
    }
    return ease(clamp01(fadeElapsed / fadeDuration));
}

AnimationPlayer::AnimationPlayer(std::shared_ptr<const Skeleton> skeleton) {
    setSkeleton(std::move(skeleton));
}

void AnimationPlayer::setSkeleton(std::shared_ptr<const Skeleton> skeleton) {
    stop();
    m_skeleton = std::move(skeleton);
    if (m_skeleton) {
        m_scratch.setRest(*m_skeleton);
    }
}

Status AnimationPlayer::startSlot(Slot& slot, std::shared_ptr<const AnimationClip> clip, const PlayOptions& o,
                                  std::shared_ptr<const ClipBinding> binding) {
    if (!m_skeleton) {
        return makeError(ErrorCode::InvalidArgument, "player has no skeleton");
    }
    if (!clip) {
        return makeError(ErrorCode::InvalidArgument, "clip is null");
    }
    if (!binding) {
        auto b = ClipBinding::create(*m_skeleton, *clip);
        if (!b) {
            return std::unexpected(b.error());
        }
        binding = std::move(*b);
    }
    if (binding->skeletonId() != m_skeleton->id() || binding->trackBones().size() != clip->boneTracks().size()) {
        return makeError(ErrorCode::InvalidArgument, "clip binding does not match skeleton or clip", clip->name());
    }
    if (!std::isfinite(o.speed) || !std::isfinite(o.startTime)) {
        return makeError(ErrorCode::InvalidArgument, "play options are not finite");
    }
    slot.clip = std::move(clip);
    slot.binding = std::move(binding);
    slot.root = RootMotionExtractor(*slot.clip, *slot.binding, *m_skeleton);
    slot.cache.cursors.assign(slot.clip->boneTracks().size() * 3, 0u);
    slot.cache.floatCursors.assign(slot.clip->floatTracks().size(), 0u);
    slot.fadeElapsed = 0.f;
    slot.fadeDuration = 0.f;
    slot.ease = Ease{};
    Playhead& ph = slot.playhead;
    ph = Playhead{};
    ph.setDuration(slot.clip->duration());
    ph.setLoopMode(o.useClipLoop ? (slot.clip->looping() ? LoopMode::Loop : LoopMode::Once) : o.loop);
    ph.setRepeatCount(o.repeatCount);
    ph.setSpeed(o.speed);
    ph.play();
    const f32 start = o.startNormalized ? o.startTime * slot.clip->duration() : o.startTime;
    const bool atNaturalStart = o.speed >= 0.f ? start == 0.f : start >= slot.clip->duration();
    if (!atNaturalStart) {
        ph.seek(std::clamp(start, 0.f, slot.clip->duration()));
    }
    return ok();
}

void AnimationPlayer::dropOldest(u32 n) noexcept {
    n = std::min(n, m_count);
    if (n == 0) {
        return;
    }
    // 버퍼 (키 캐시) 를 재사용하도록 회전한다
    std::rotate(m_slots.begin(), m_slots.begin() + n, m_slots.begin() + m_count);
    m_count -= n;
    for (u32 i = m_count; i < m_count + n; ++i) {
        m_slots[i].clip.reset();
        m_slots[i].binding.reset();
        m_slots[i].root = RootMotionExtractor{};
    }
}

Status AnimationPlayer::play(std::shared_ptr<const AnimationClip> clip, const PlayOptions& options,
                             std::shared_ptr<const ClipBinding> binding) {
    Slot fresh;
    std::swap(fresh.cache, m_slots[0].cache); // 버퍼 재사용
    if (auto s = startSlot(fresh, std::move(clip), options, std::move(binding)); !s) {
        std::swap(fresh.cache, m_slots[0].cache);
        return s;
    }
    stop();
    m_slots[0] = std::move(fresh);
    m_count = 1;
    return ok();
}

Status AnimationPlayer::crossFade(std::shared_ptr<const AnimationClip> clip, const CrossFadeOptions& fade,
                                  const PlayOptions& options, std::shared_ptr<const ClipBinding> binding) {
    if (m_count == 0 || fade.duration <= 0.f) {
        return play(std::move(clip), options, std::move(binding));
    }
    if (m_count == kMaxSlots) {
        dropOldest(1);
    }
    PlayOptions o = options;
    if (fade.sync == CrossFadeSync::NormalizedTime) {
        o.startTime = normalizedTime();
        o.startNormalized = true;
    }
    Slot& slot = m_slots[m_count];
    if (auto s = startSlot(slot, std::move(clip), o, std::move(binding)); !s) {
        return s;
    }
    slot.fadeDuration = fade.duration;
    slot.ease = fade.ease;
    ++m_count;
    return ok();
}

void AnimationPlayer::stop() noexcept {
    dropOldest(m_count);
    m_rootDelta = {};
}

void AnimationPlayer::pause() noexcept {
    for (u32 i = 0; i < m_count; ++i) {
        m_slots[i].playhead.pause();
    }
}

void AnimationPlayer::resume() noexcept {
    for (u32 i = 0; i < m_count; ++i) {
        m_slots[i].playhead.resume();
    }
}

void AnimationPlayer::restart() noexcept {
    if (m_count == 0) {
        return;
    }
    dropOldest(m_count - 1);
    Slot& s = m_slots[0];
    s.playhead.play();
    s.fadeDuration = 0.f;
    s.cache.reset();
}

void AnimationPlayer::seek(f32 time) noexcept {
    if (m_count > 0) {
        m_slots[m_count - 1].playhead.seek(time);
    }
}

void AnimationPlayer::seekNormalized(f32 t) noexcept {
    if (m_count > 0) {
        m_slots[m_count - 1].playhead.seekNormalized(t);
    }
}

void AnimationPlayer::setSpeed(f32 speed) noexcept {
    if (m_count > 0) {
        m_slots[m_count - 1].playhead.setSpeed(speed);
    }
}

void AnimationPlayer::setLoopMode(LoopMode mode) noexcept {
    if (m_count > 0) {
        m_slots[m_count - 1].playhead.setLoopMode(mode);
    }
}

f32 AnimationPlayer::slotWeight(u32 slot) const noexcept {
    if (slot >= m_count) {
        return 0.f;
    }
    f32 w = slot == 0 ? 1.f : m_slots[slot].fadeWeight();
    for (u32 j = slot + 1; j < m_count; ++j) {
        w *= 1.f - m_slots[j].fadeWeight();
    }
    return w;
}

void AnimationPlayer::update(f32 dt, EventQueue* events) {
    m_rootDelta = {};
    if (m_count == 0 || !std::isfinite(dt)) {
        return;
    }
    const f32 scaled = dt * m_timeScale;
    for (u32 i = 1; i < m_count; ++i) {
        m_slots[i].fadeElapsed += std::abs(scaled);
    }
    std::array<std::shared_ptr<const AnimationClip>, kMaxSlots> completed{};
    bool topCompleted = false;
    u32 nCompleted = 0;
    for (u32 i = 0; i < m_count; ++i) {
        Slot& s = m_slots[i];
        const PlayheadStep step = s.playhead.advance(scaled);
        const f32 w = slotWeight(i);
        if (events != nullptr) {
            collectEvents(s.clip->events(), step, m_source, w, m_policy, *events);
            const bool passes = w >= m_policy.minWeight;
            if (passes && step.cyclesCompleted > 0 && !step.finished) {
                EventRecord r;
                r.name = kAnimationLoopEvent;
                r.source = m_source;
                r.eventIndex = kInvalidIndex;
                r.cycle = s.playhead.cycle();
                r.time = static_cast<f32>(s.playhead.time());
                r.weight = w;
                r.payload.intValue = static_cast<i32>(step.cyclesCompleted);
                events->push(r);
            }
            if (passes && step.finished) {
                EventRecord r;
                r.name = kAnimationCompleteEvent;
                r.source = m_source;
                r.eventIndex = kInvalidIndex;
                r.cycle = s.playhead.cycle();
                r.time = static_cast<f32>(s.playhead.time());
                r.weight = w;
                r.payload.tag = s.clip->nameId();
                events->push(r);
            }
        }
        if (step.finished) {
            completed[nCompleted++] = s.clip;
            topCompleted = topCompleted || i + 1 == m_count;
        }
        if (m_rootMotionEnabled && s.root.valid()) {
            const RootMotionDelta d = s.root.delta(step);
            m_rootDelta = i == 0 ? d : blend(m_rootDelta, d, s.fadeWeight());
        }
    }
    // 페이드가 끝난 슬롯 아래를 버린다
    for (u32 i = m_count; i-- > 1;) {
        if (m_slots[i].fadeWeight() >= 1.f) {
            m_slots[i].fadeDuration = 0.f;
            dropOldest(i);
            break;
        }
    }
    if (topCompleted && m_onComplete && nCompleted > 0) {
        // 콜백이 play() 를 불러도 안전하도록 슬롯 갱신이 끝난 뒤 · 클립을 붙잡은 채로
        m_onComplete(*completed[nCompleted - 1]);
    }
}

void AnimationPlayer::evaluate(Pose& pose, const BoneMask* lodMask) {
    if (!m_skeleton) {
        return;
    }
    const Skeleton& skel = *m_skeleton;
    if (pose.boneCount() != skel.boneCount()) {
        pose.setRest(skel);
    }
    if (m_count == 0) {
        pose.setRest(skel);
        return;
    }
    if (m_scratch.boneCount() != skel.boneCount()) {
        m_scratch.setRest(skel);
    }
    const auto rest = skel.restPose();
    for (u32 i = 0; i < m_count; ++i) {
        Slot& s = m_slots[i];
        Pose& target = i == 0 ? pose : m_scratch;
        const f32 t = static_cast<f32>(s.playhead.time());
        if (s.clip->additive()) {
            target.setIdentity();
            sampleClip(*s.clip, *s.binding, t, target, &s.cache, lodMask);
            for (u32 b = 0; b < skel.boneCount(); ++b) {
                target.translations()[b] = rest[b].translation + target.translations()[b];
                target.rotations()[b] = normalize(rest[b].rotation * target.rotations()[b]);
                target.scales()[b] = mul(rest[b].scale, target.scales()[b]);
            }
        } else {
            target.setRest(skel);
            sampleClip(*s.clip, *s.binding, t, target, &s.cache, lodMask);
        }
        if (s.clip->rootMotion().inPlace && s.root.valid()) {
            s.root.makeInPlace(t, target);
        }
        if (i > 0) {
            blendPoses(pose, m_scratch, s.fadeWeight(), pose);
        }
    }
}

const AnimationClip* AnimationPlayer::currentClip() const noexcept {
    return m_count > 0 ? m_slots[m_count - 1].clip.get() : nullptr;
}

f32 AnimationPlayer::time() const noexcept {
    return m_count > 0 ? static_cast<f32>(m_slots[m_count - 1].playhead.time()) : 0.f;
}

f32 AnimationPlayer::normalizedTime() const noexcept {
    return m_count > 0 ? static_cast<f32>(m_slots[m_count - 1].playhead.normalizedTime()) : 0.f;
}

PlaybackState AnimationPlayer::state() const noexcept {
    return m_count > 0 ? m_slots[m_count - 1].playhead.state() : PlaybackState::Stopped;
}

usize AnimationPlayer::memoryBytes() const noexcept {
    usize b = sizeof(*this) + m_scratch.memoryBytes();
    for (const Slot& s : m_slots) {
        b += s.cache.cursors.capacity() * sizeof(u32) + s.cache.floatCursors.capacity() * sizeof(u32);
    }
    return b;
}

} // namespace kinetoryta
