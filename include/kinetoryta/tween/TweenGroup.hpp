#pragma once
// Tween 묶음 (Tween 모듈): Sequence (차례로) · Parallel (동시에). 그룹도 Tweenable 이라 중첩할 수 있다.
// 그룹은 자기 Playhead 로 재생 · 일시정지 · 반복 · seek 를 하고, 자식에게 로컬 시간을 applyAt 으로 넘긴다
// (시간 기반 — seek 와 역재생이 정확하다). 무한 반복 자식은 그룹에 넣을 수 없다 (add 가 false).
// 자식의 완료 콜백은 그룹 시간이 그 자식의 끝을 정방향으로 지날 때 한 번 불린다 (seek 는 부르지 않는다).
// 스레드 안전: 한 그룹을 한 스레드에서.
//
//   TweenGroup seq(TweenGroup::Mode::Sequence);
//   seq.add(Tween<f32>{}.from(0).to(1).duration(.2f).onUpdate(setOpacity));
//   seq.add(Tween<Vec2>{}.from({0, 0}).to({0, 20}).duration(.3f).onUpdate(setOffset));
//   seq.play();  seq.update(dt);

#include <memory>
#include <vector>

#include <kinetoryta/tween/Tween.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

class TweenGroup final : public Tweenable {
public:
    enum class Mode : u8 { Sequence, Parallel };
    explicit TweenGroup(Mode mode = Mode::Sequence) : m_mode(mode) {}

    // 끝에 덧붙인다 (Sequence 는 앞 자식이 끝난 뒤 시작). 무한 반복이면 false
    template <class T>
    bool add(Tween<T> tween) {
        return addTweenable(std::make_unique<Tween<T>>(std::move(tween)));
    }
    bool add(TweenGroup group) { return addTweenable(std::make_unique<TweenGroup>(std::move(group))); }
    bool addTweenable(std::unique_ptr<Tweenable> child);
    // Sequence 에서 다음 자식 앞에 쉼 (초)
    void addInterval(f32 seconds);

    TweenGroup& loop(u32 count = 0);
    TweenGroup& pingPong(u32 count = 0);
    TweenGroup& speed(f32 s);
    TweenGroup& onComplete(std::function<void()> fn) {
        m_onComplete = std::move(fn);
        return *this;
    }

    void play();
    void pause() { m_playhead.pause(); }
    void resume() { m_playhead.resume(); }
    void cancel() { m_playhead.stop(); }
    void seek(f64 t);
    bool update(f32 dt); // 완료되면 true 한 번

    [[nodiscard]] PlaybackState state() const noexcept { return m_playhead.state(); }
    [[nodiscard]] usize childCount() const noexcept { return m_children.size(); }

    [[nodiscard]] f64 totalDuration() const noexcept override;
    bool applyAt(f64 t) override;
    void notifyComplete() override {
        if (m_onComplete) {
            m_onComplete();
        }
    }

private:
    struct Child {
        std::unique_ptr<Tweenable> item;
        f64 start = 0.0;
        f64 length = 0.0;
    };
    void applyRange(f64 from, f64 to); // 완료 알림 포함
    Mode m_mode;
    std::vector<Child> m_children;
    f64 m_length = 0.0;
    f64 m_pendingInterval = 0.0;
    Playhead m_playhead;
    std::function<void()> m_onComplete;
};

} // namespace kinetoryta
