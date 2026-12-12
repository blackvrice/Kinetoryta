#pragma once
// 소유하지 않는 호출 가능 참조 (Core 모듈) — 힙 할당 없이 람다를 넘긴다. 호출되는 동안만 유효하다.
// 스레드 안전: 참조한 호출 가능 객체의 안전성을 따른다.
//
//   void forEach(FunctionRef<void(int)> fn);
//   forEach([&](int i) { sum += i; });

#include <memory>

#include <kinetoryta/core/Version.hpp>
#include <type_traits>
#include <utility>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

template <class Sig>
class FunctionRef;

template <class R, class... Args>
class FunctionRef<R(Args...)> {
public:
    template <class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, FunctionRef> && std::is_invocable_r_v<R, F&, Args...>)
    FunctionRef(F&& f) noexcept // NOLINT(google-explicit-constructor)
        : m_obj(const_cast<void*>(static_cast<const void*>(std::addressof(f)))),
          m_call([](void* obj, Args... args) -> R {
              return (*static_cast<std::remove_reference_t<F>*>(obj))(std::forward<Args>(args)...);
          }) {}

    R operator()(Args... args) const { return m_call(m_obj, std::forward<Args>(args)...); }

private:
    void* m_obj;
    R (*m_call)(void*, Args...);
};

} // namespace kinetoryta
