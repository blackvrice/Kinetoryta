// 18. Multithreaded Animation — 캐릭터 2000 명을 Job System 으로 병렬 평가. 직렬 결과와 비트 단위로 같은지 확인.
//     클립 · 골격은 읽기 전용 공유, 플레이어 · 포즈 · 이벤트 큐는 캐릭터마다 (잠금 없음).
#include "common/ExampleRig.hpp"

#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include <kinetoryta/core/Executor.hpp>
#include <kinetoryta/skeletal/Lod.hpp>

using namespace kinetoryta;

struct Crowd {
    std::vector<AnimationPlayer> players;
    std::vector<Pose> poses;
    std::vector<std::vector<Mat4>> palettes, models;
    std::vector<CharacterInstance> chars;
    std::vector<EventQueue> events;
    Crowd(const std::shared_ptr<const Skeleton>& s, const std::shared_ptr<const AnimationClip>& clip, u32 n) {
        players.reserve(n);
        for (u32 i = 0; i < n; ++i) {
            players.emplace_back(s);
            PlayOptions o;
            o.startTime = static_cast<f32>(i % 50) * 0.02f;
            (void)players.back().play(clip, o);
            poses.emplace_back(*s);
            models.emplace_back(s->boneCount());
            palettes.emplace_back(s->boneCount());
        }
        events.resize(n);
        for (u32 i = 0; i < n; ++i) {
            chars.push_back({&players[i], &poses[i], models[i], palettes[i]});
        }
    }
};

int main() {
    auto s = example::makeHumanoid();
    auto clip = example::makeWalk();
    constexpr u32 n = 2000;
    Crowd serialCrowd(s, clip, n), parallelCrowd(s, clip, n);
    SerialExecutor serial;
    JobSystemExecutor jobs(JobSystemExecutor::defaultWorkerCount());
    std::printf("hardware threads %u, executor slots %u\n", std::thread::hardware_concurrency(), jobs.slotCount());

    double serialMs = 0, parallelMs = 0;
    u64 eventCount = 0;
    for (int frame = 0; frame < 60; ++frame) {
        auto t0 = std::chrono::steady_clock::now();
        (void)evaluateBatch(serial, serialCrowd.chars, 1.f / 60.f, serialCrowd.events);
        auto t1 = std::chrono::steady_clock::now();
        (void)evaluateBatch(jobs, parallelCrowd.chars, 1.f / 60.f, parallelCrowd.events, 16);
        auto t2 = std::chrono::steady_clock::now();
        serialMs += std::chrono::duration<double, std::milli>(t1 - t0).count();
        parallelMs += std::chrono::duration<double, std::milli>(t2 - t1).count();
        for (const EventQueue& q : parallelCrowd.events) {
            eventCount += q.size();
        }
    }
    std::printf("60 frames x %u characters: serial %.2f ms/frame, parallel %.2f ms/frame (x%.2f), %llu events\n", n,
                serialMs / 60.0, parallelMs / 60.0, serialMs / parallelMs, static_cast<unsigned long long>(eventCount));
    for (u32 i = 0; i < n; ++i) {
        EXAMPLE_CHECK(std::memcmp(serialCrowd.palettes[i].data(), parallelCrowd.palettes[i].data(),
                                  sizeof(Mat4) * s->boneCount()) == 0);
    }
    std::printf("parallel result is bit-identical to the serial result\n");
    return 0;
}
