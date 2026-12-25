#pragma once
// 병렬 실행 인터페이스 (Core 모듈). Kinetoryta 는 스레드를 직접 만들지 않고 Executor 에 일을 나눠 준다.
//
// - SerialExecutor     호출한 스레드에서 차례로 (기본값 · 결정론 확인용)
// - JobSystemExecutor  Axiontela::Task 의 JobSystem 위에서 (Axiontela 에 실제로 있는 API — docs/DEPENDENCIES.md)
// - 응용 프로그램이 자기 Job 시스템을 쓰려면 Executor 를 상속한다 (Cytoryta 스케줄러 · 엔진 Job 시스템).
//
// 계약 (결정론): parallelFor 는 [0, count) 를 최대 slotCount() 개의 연속 구간으로 나눈다. 구간 i 는 slot i 로 한 번
// 실행된다 — 같은 slot 이 동시에 두 번 실행되지 않으므로 slot 별 scratch 버퍼를 잠금 없이 쓸 수 있다. 구간 분할은
// count · grain · slotCount 에만 의존하고, 실행 순서는 결과에 영향을 주지 않아야 한다 (각 구간은 자기 출력만 쓴다).
// 콜백에서 예외를 던지지 않는다.
//
//   JobSystemExecutor exec(4);
//   exec.parallelFor(instances.size(), 16, [&](usize begin, usize end, u32 slot) {
//       for (usize i = begin; i < end; ++i) evaluate(instances[i], scratch[slot]);
//   });

#include <memory>

#include <kinetoryta/core/FunctionRef.hpp>
#include <kinetoryta/core/Types.hpp>

namespace axiontela::inline AXIONTELA_ABI_NAMESPACE {
class JobSystem;
} // namespace axiontela

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

class Executor {
public:
    using RangeFn = FunctionRef<void(usize begin, usize end, u32 slot)>;

    virtual ~Executor() = default;
    // 동시에 쓰일 수 있는 slot 수 (scratch 배열 크기). 1 이상.
    [[nodiscard]] virtual u32 slotCount() const noexcept = 0;
    virtual void parallelFor(usize count, usize grain, RangeFn fn) = 0;

protected:
    Executor() = default;
    Executor(const Executor&) = default;
    Executor& operator=(const Executor&) = default;
};

// 구간 분할 규칙 (모든 Executor 가 같게 쓰도록 공개한다)
struct RangeSplit {
    u32 chunks = 0;
    usize chunkSize = 0;
};
[[nodiscard]] RangeSplit splitRange(usize count, usize grain, u32 slots) noexcept;

class SerialExecutor final : public Executor {
public:
    [[nodiscard]] u32 slotCount() const noexcept override { return 1; }
    void parallelFor(usize count, usize grain, RangeFn fn) override;
};

// Axiontela JobSystem 기반. workers = 0 이면 호출한 스레드에서 실행한다. 호출한 스레드도 구간 하나를 맡는다.
// 스레드 안전: parallelFor 를 여러 스레드에서 동시에 불러도 된다 (각 호출이 자기 JobGroup 을 쓴다).
class JobSystemExecutor final : public Executor {
public:
    explicit JobSystemExecutor(u32 workers);
    // 비소유 외부 Axiontela JobSystem 주입 (nullptr 이면 호출 스레드 인라인 실행)
    explicit JobSystemExecutor(axiontela::JobSystem* externalJobs);
    ~JobSystemExecutor() override;
    JobSystemExecutor(const JobSystemExecutor&) = delete;
    JobSystemExecutor& operator=(const JobSystemExecutor&) = delete;

    [[nodiscard]] u32 slotCount() const noexcept override;
    [[nodiscard]] u32 workerCount() const noexcept;
    void parallelFor(usize count, usize grain, RangeFn fn) override;

    // 하드웨어 스레드 수 - 1 (호출 스레드 몫), 최소 0
    [[nodiscard]] static u32 defaultWorkerCount() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace kinetoryta
