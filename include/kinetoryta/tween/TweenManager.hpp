#pragma once
// Tween 관리 (Tween 모듈).
//
// TweenManager    타입이 다른 Tween · 그룹을 세대 핸들로 관리 (GUI · 게임 로직). 끝나거나 대상이 사라진 Tween 은
//                 다음 update 에서 지운다. 핸들은 슬롯이 재사용되면 무효가 된다 (매달린 핸들이 다른 Tween 을 건드리지 않음).
// FloatTweenBatch 데이터 지향 (SoA) 대량 f32 Tween — 콜백 없이 values() 배열을 갱신한다 (차트 · 파티클 · 대량 UI).
//                 정상 재생 중 힙 할당이 없다 (용량을 넘겨 add 할 때만).
// 스레드 안전: 한 관리자를 한 스레드에서.
//
//   TweenManager tweens;
//   TweenHandle h = tweens.add(Tween<f32>{}.from(0).to(1).duration(.3f).bind(widget.life.token(), setOpacity));
//   tweens.update(dt);   tweens.cancel(h);

#include <memory>
#include <span>
#include <vector>

#include <kinetoryta/tween/TweenGroup.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

struct TweenHandle {
    u32 index = kInvalidIndex;
    u32 generation = 0;
    [[nodiscard]] constexpr bool valid() const noexcept { return index != kInvalidIndex; }
    friend constexpr bool operator==(TweenHandle, TweenHandle) noexcept = default;
};

class TweenManager {
public:
    // 넣으면서 play() 한다
    template <class T>
    TweenHandle add(Tween<T> tween) {
        tween.play();
        return insert(std::make_unique<Entry<Tween<T>>>(std::move(tween)));
    }
    TweenHandle add(TweenGroup group) {
        group.play();
        return insert(std::make_unique<Entry<TweenGroup>>(std::move(group)));
    }

    void update(f32 dt);
    bool pause(TweenHandle h);
    bool resume(TweenHandle h);
    bool cancel(TweenHandle h);
    void cancelAll();
    [[nodiscard]] bool alive(TweenHandle h) const noexcept;
    [[nodiscard]] usize activeCount() const noexcept { return m_active; }

private:
    struct EntryBase {
        virtual ~EntryBase() = default;
        virtual bool update(f32 dt) = 0; // 끝났으면 true (지운다)
        virtual void pause() = 0;
        virtual void resume() = 0;
    };
    template <class X>
    struct Entry final : EntryBase {
        explicit Entry(X x) : item(std::move(x)) {}
        bool update(f32 dt) override {
            item.update(dt);
            const auto s = item.state();
            return s == PlaybackState::Finished || s == PlaybackState::Stopped;
        }
        void pause() override { item.pause(); }
        void resume() override { item.resume(); }
        X item;
    };
    struct Slot {
        std::unique_ptr<EntryBase> entry;
        u32 generation = 1;
    };
    TweenHandle insert(std::unique_ptr<EntryBase> e);
    EntryBase* find(TweenHandle h) const noexcept;
    void release(u32 index);

    std::vector<Slot> m_slots;
    std::vector<u32> m_free;
    usize m_active = 0;
};

class FloatTweenBatch {
public:
    explicit FloatTweenBatch(usize reserve = 0);
    // 번호를 돌려준다 (remove 전까지 고정). loops = 0 이면 한 번, kInfinite 면 무한 반복
    static constexpr u32 kInfinite = 0xFFFF'FFFFu;
    u32 add(f32 from, f32 to, f32 duration, Easing ease = Easing::Linear, f32 delay = 0.f, u32 loops = 0,
            bool pingPong = false);
    void remove(u32 index);
    void update(f32 dt) noexcept;
    [[nodiscard]] std::span<const f32> values() const noexcept { return m_value; }
    [[nodiscard]] bool finished(u32 index) const noexcept { return index < m_flags.size() && (m_flags[index] & kDone); }
    [[nodiscard]] usize size() const noexcept { return m_value.size(); }
    [[nodiscard]] usize activeCount() const noexcept { return m_active; }

private:
    static constexpr u8 kLive = 1, kDone = 2, kPingPong = 4;
    std::vector<f32> m_from, m_to, m_invDuration, m_time, m_delay, m_value;
    std::vector<u32> m_loopsLeft;
    std::vector<Easing> m_ease;
    std::vector<u8> m_flags;
    std::vector<u32> m_free;
    usize m_active = 0;
};

} // namespace kinetoryta
