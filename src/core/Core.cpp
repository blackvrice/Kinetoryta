#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/core/Types.hpp>
#include <kinetoryta/core/Validation.hpp>

#include <algorithm>
#include <thread>

#include <axiontela/task/JobSystem.hpp>

namespace kinetoryta::inline KINETORYTA_ABI_NAMESPACE {

SdkVersion sdkVersion() noexcept {
    return {KINETORYTA_VERSION_MAJOR, KINETORYTA_VERSION_MINOR, KINETORYTA_VERSION_PATCH};
}
const char* sdkVersionString() noexcept {
    return KINETORYTA_VERSION_STRING;
}
const char* sdkGitCommit() noexcept {
    return KINETORYTA_GIT_COMMIT;
}

// ---- Validation ------------------------------------------------------------------------------------------------
Status ValidationReport::toStatus(std::string_view context) const {
    for (const auto& i : m_issues) {
        if (i.severity == IssueSeverity::Error) {
            std::string ctx(context);
            if (i.object != kInvalidIndex) {
                ctx += " #" + std::to_string(i.object);
            }
            return makeError(i.code, i.message, std::move(ctx));
        }
    }
    return {};
}

std::string ValidationReport::describe() const {
    std::string out;
    for (const auto& i : m_issues) {
        out += i.severity == IssueSeverity::Error ? "error" : "warning";
        if (i.object != kInvalidIndex) {
            out += " [" + std::to_string(i.object) + "]";
        }
        out += ": " + i.message + "\n";
    }
    return out;
}

// ---- Executor --------------------------------------------------------------------------------------------------
RangeSplit splitRange(usize count, usize grain, u32 slots) noexcept {
    if (count == 0) {
        return {};
    }
    grain = std::max<usize>(grain, 1);
    slots = std::max<u32>(slots, 1);
    const usize byGrain = (count + grain - 1) / grain;
    const u32 chunks = static_cast<u32>(std::min<usize>(byGrain, slots));
    const usize size = (count + chunks - 1) / chunks;
    return {static_cast<u32>((count + size - 1) / size), size};
}

void SerialExecutor::parallelFor(usize count, usize /*grain*/, RangeFn fn) {
    if (count > 0) {
        fn(0, count, 0);
    }
}

struct JobSystemExecutor::Impl {
    explicit Impl(u32 workers)
        : ownedJobs(std::make_unique<axiontela::JobSystem>(std::min(workers, axiontela::JobSystem::kMaxWorkers))),
          jobs(ownedJobs.get()) {}
    explicit Impl(axiontela::JobSystem* externalJobs)
        : ownedJobs(externalJobs ? nullptr : std::make_unique<axiontela::JobSystem>(0u)),
          jobs(externalJobs ? externalJobs : ownedJobs.get()) {}
    std::unique_ptr<axiontela::JobSystem> ownedJobs;
    axiontela::JobSystem* jobs = nullptr;
};

JobSystemExecutor::JobSystemExecutor(u32 workers) : m_impl(std::make_unique<Impl>(workers)) {}
JobSystemExecutor::JobSystemExecutor(axiontela::JobSystem* externalJobs) : m_impl(std::make_unique<Impl>(externalJobs)) {}
JobSystemExecutor::~JobSystemExecutor() = default;

u32 JobSystemExecutor::workerCount() const noexcept {
    return m_impl->jobs->workerCount();
}
u32 JobSystemExecutor::slotCount() const noexcept {
    return m_impl->jobs->workerCount() + 1;
}

u32 JobSystemExecutor::defaultWorkerCount() noexcept {
    const u32 hw = std::thread::hardware_concurrency();
    return hw > 1 ? hw - 1 : 0;
}

void JobSystemExecutor::parallelFor(usize count, usize grain, RangeFn fn) {
    const RangeSplit split = splitRange(count, grain, slotCount());
    if (split.chunks == 0) {
        return;
    }
    if (split.chunks == 1) {
        fn(0, count, 0);
        return;
    }
    axiontela::JobGroup group;
    // 구간 1..n-1 을 Worker 에, 구간 0 은 호출 스레드가 맡는다
    for (u32 c = 1; c < split.chunks; ++c) {
        const usize begin = c * split.chunkSize;
        const usize end = std::min(count, begin + split.chunkSize);
        m_impl->jobs->submit(group, [fn, begin, end, c] { fn(begin, end, c); });
    }
    fn(0, std::min(count, split.chunkSize), 0);
    group.wait();
}

} // namespace kinetoryta
