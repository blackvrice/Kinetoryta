#pragma once
// 수명 토큰 (Core 모듈) — 콜백 대상이 먼저 사라져도 매달린 포인터 · 해제 후 사용이 생기지 않게 한다.
//
// GUI 위젯 · 게임 오브젝트가 LifetimeOwner 를 멤버로 갖고, 애니메이션에 token() 을 넘긴다.
// 소유자가 파괴되면 (또는 reset()) 토큰이 만료되고, Tween · PropertyAnimator 는 만료된 대상의 콜백을 부르지 않고
// 애니메이션을 취소한다.
//
//   struct Button { LifetimeOwner life; float opacity = 1; };
//   tweens.add(Tween<float>{}.from(0).to(1).duration(.2f).bind(button.life.token(), [&b = button](float v) { b.opacity = v; }));
//   // button 이 파괴되면 다음 update 에서 콜백 없이 취소된다.
//
// 스레드 안전: 토큰 복사 · expired() 는 어느 스레드에서나 안전하다. 단, expired() 가 false 를 돌려준 뒤 콜백을
// 부르는 사이에 다른 스레드가 소유자를 파괴하지 않아야 한다 — 소유자 파괴와 애니메이션 갱신은 같은 스레드
// (보통 UI 스레드) 에서 한다.

#include <memory>

#include <kinetoryta/core/Version.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

class LifetimeToken {
public:
    LifetimeToken() = default; // 대상 없음 — 만료되지 않는다 (수명 검사를 쓰지 않는 애니메이션)

    [[nodiscard]] bool tracked() const noexcept { return m_tracked; }
    [[nodiscard]] bool expired() const noexcept { return m_tracked && m_alive.expired(); }

private:
    friend class LifetimeOwner;
    explicit LifetimeToken(std::weak_ptr<const int> w) noexcept : m_alive(std::move(w)), m_tracked(true) {}
    std::weak_ptr<const int> m_alive;
    bool m_tracked = false;
};

class LifetimeOwner {
public:
    LifetimeOwner() : m_alive(std::make_shared<const int>(0)) {}
    // 복사된 객체는 새 수명을 갖는다 (원본의 애니메이션이 복사본을 가리키지 않게)
    LifetimeOwner(const LifetimeOwner&) : m_alive(std::make_shared<const int>(0)) {}
    LifetimeOwner& operator=(const LifetimeOwner&) {
        reset();
        return *this;
    }
    LifetimeOwner(LifetimeOwner&&) = delete; // 이동하면 대상 주소가 바뀐다 — 토큰이 옛 주소를 가리키지 않게 금지
    LifetimeOwner& operator=(LifetimeOwner&&) = delete;
    ~LifetimeOwner() = default;

    [[nodiscard]] LifetimeToken token() const noexcept { return LifetimeToken{m_alive}; }
    // 지금까지 나눠 준 토큰을 모두 만료시킨다 (대상이 재사용될 때)
    void reset() { m_alive = std::make_shared<const int>(0); }

private:
    std::shared_ptr<const int> m_alive;
};

} // namespace kinetoryta
