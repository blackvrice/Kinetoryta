#include <kinetoryta_integration/cytoryta/CytorytaAnimation.hpp>

#include <kinetoryta/skinning/Skinning.hpp>

namespace kinetoryta::integration::cytoryta {

namespace {
using ::cytoryta::SystemContext;

// LOD: 이번 틱에 갱신하는가. 아니면 dt 를 모아 둔다 (다음 갱신에 한 번에 → 그 사이 이벤트도 그때 모두 나온다)
bool lodStep(AnimationLODComponent* lod, u64 tick, f32 dt, f32& outDt) {
    if (lod == nullptr || lod->updateInterval <= 1) {
        outDt = dt + (lod ? std::exchange(lod->pendingDt, 0.f) : 0.f);
        return true;
    }
    lod->pendingDt += dt;
    if ((tick + lod->phase) % lod->updateInterval != 0) {
        return false;
    }
    outDt = std::exchange(lod->pendingDt, 0.f);
    return true;
}

template <class Runner>
void updateOne(Runner& runner, PoseComponent& pose, AnimationEventsComponent& ev, RootMotionComponent& rm,
               AnimationLODComponent* lod, u64 tick, f32 dt) {
    f32 step = 0.f;
    ev.events.clear();
    if (!lodStep(lod, tick, dt, step)) {
        rm.delta = {};
        return;
    }
    runner.update(step, &ev.events);
    if (lod == nullptr || lod->evaluatePose) {
        runner.evaluate(pose.pose, lod ? lod->boneMask : nullptr);
    }
    rm.delta = runner.rootMotionDelta();
    rm.accumulated.apply(rm.delta);
}

void runUpdate(SystemContext& ctx, usize chunk) {
    const f32 dt = static_cast<f32>(ctx.deltaSeconds);
    const u64 tick = ctx.tick;
    ctx.query<AnimationPlayerComponent, PoseComponent, AnimationEventsComponent, RootMotionComponent>()
        .without<AnimationLODComponent>()
        .parallelEach(ctx.jobs, chunk, [&](AnimationPlayerComponent& p, PoseComponent& pose, AnimationEventsComponent& ev,
                                           RootMotionComponent& rm) { updateOne(p.player, pose, ev, rm, nullptr, tick, dt); });
    ctx.query<AnimationPlayerComponent, PoseComponent, AnimationEventsComponent, RootMotionComponent, AnimationLODComponent>()
        .parallelEach(ctx.jobs, chunk,
                      [&](AnimationPlayerComponent& p, PoseComponent& pose, AnimationEventsComponent& ev, RootMotionComponent& rm,
                          AnimationLODComponent& lod) { updateOne(p.player, pose, ev, rm, &lod, tick, dt); });
    ctx.query<AnimationGraphComponent, PoseComponent, AnimationEventsComponent, RootMotionComponent>()
        .without<AnimationLODComponent>()
        .parallelEach(ctx.jobs, chunk, [&](AnimationGraphComponent& g, PoseComponent& pose, AnimationEventsComponent& ev,
                                           RootMotionComponent& rm) { updateOne(g.instance, pose, ev, rm, nullptr, tick, dt); });
    ctx.query<AnimationGraphComponent, PoseComponent, AnimationEventsComponent, RootMotionComponent, AnimationLODComponent>()
        .parallelEach(ctx.jobs, chunk,
                      [&](AnimationGraphComponent& g, PoseComponent& pose, AnimationEventsComponent& ev, RootMotionComponent& rm,
                          AnimationLODComponent& lod) { updateOne(g.instance, pose, ev, rm, &lod, tick, dt); });
}

void runIk(SystemContext& ctx, usize chunk) {
    ctx.query<IKComponent, PoseComponent, const SkeletonComponent>().parallelEach(
        ctx.jobs, chunk, [](IKComponent& ik, PoseComponent& pose, const SkeletonComponent& s) {
            if (!s.skeleton) {
                return;
            }
            for (TwoBoneIkGoal& g : ik.goals) {
                if (!g.enabled || g.weight <= 0.f) {
                    continue;
                }
                g.lastResult = solveTwoBone(*s.skeleton, pose.pose, g.upper, g.mid, g.end, g.target, g.pole, g.usePole, g.weight);
            }
        });
}

void runSkinning(SystemContext& ctx, usize chunk) {
    ctx.query<PoseComponent, const SkeletonComponent>().parallelEach(ctx.jobs, chunk,
                                                                    [](PoseComponent& pose, const SkeletonComponent& s) {
        if (!s.skeleton) {
            return;
        }
        pose.model.resize(s.skeleton->boneCount());
        computeModelMatrices(*s.skeleton, pose.pose, pose.model);
    });
    ctx.query<SkinningPaletteComponent, const PoseComponent, const SkeletonComponent>().parallelEach(
        ctx.jobs, chunk, [](SkinningPaletteComponent& pal, const PoseComponent& pose, const SkeletonComponent& s) {
            if (!s.skeleton || pose.model.size() != s.skeleton->boneCount()) {
                return;
            }
            pal.palette.resize(s.skeleton->boneCount());
            computeSkinningPalette(*s.skeleton, pose.model, pal.palette);
        });
}

Status fromEcs(const ::cytoryta::EcsResult<::cytoryta::SystemId>& r) {
    if (!r) {
        return makeError(ErrorCode::ValidationFailed, std::string(r.error().message), "cytoryta scheduler");
    }
    return {};
}
} // namespace

Status registerAnimationSystems(::cytoryta::Scheduler& scheduler, const AnimationSystemOptions& o) {
    const usize chunk = std::max<usize>(1, o.minEntitiesPerChunk);
    auto r = scheduler.addSystem(kUpdateSystem)
                 .phase(o.updatePhase)
                 .write<AnimationPlayerComponent>()
                 .write<AnimationGraphComponent>()
                 .write<PoseComponent>()
                 .write<AnimationEventsComponent>()
                 .write<RootMotionComponent>()
                 .write<AnimationLODComponent>()
                 .run([chunk](SystemContext& ctx) { runUpdate(ctx, chunk); });
    if (auto s = fromEcs(r); !s) {
        return s;
    }
    if (o.ik) {
        r = scheduler.addSystem(kIkSystem)
                .phase(o.updatePhase)
                .after(kUpdateSystem)
                .write<IKComponent>()
                .write<PoseComponent>()
                .read<SkeletonComponent>()
                .run([chunk](SystemContext& ctx) { runIk(ctx, chunk); });
        if (auto s = fromEcs(r); !s) {
            return s;
        }
    }
    if (o.skinning) {
        r = scheduler.addSystem(kSkinningSystem)
                .phase(o.skinningPhase)
                .write<PoseComponent>()
                .write<SkinningPaletteComponent>()
                .read<SkeletonComponent>()
                .run([chunk](SystemContext& ctx) { runSkinning(ctx, chunk); });
        if (auto s = fromEcs(r); !s) {
            return s;
        }
    }
    return {};
}

namespace {
void addCommon(::cytoryta::World& w, ::cytoryta::EntityId e, const std::shared_ptr<const Skeleton>& s, bool skinning) {
    w.emplace<SkeletonComponent>(e, SkeletonComponent{s});
    w.emplace<PoseComponent>(e, PoseComponent{Pose(*s), std::vector<Mat4>(s->boneCount())});
    w.emplace<AnimationEventsComponent>(e);
    w.emplace<RootMotionComponent>(e);
    if (skinning) {
        w.emplace<SkinningPaletteComponent>(e, SkinningPaletteComponent{std::vector<Mat4>(s->boneCount())});
    }
}
} // namespace

AnimationPlayerComponent& addAnimatedCharacter(::cytoryta::World& w, ::cytoryta::EntityId e,
                                               std::shared_ptr<const Skeleton> skeleton, bool skinning) {
    addCommon(w, e, skeleton, skinning);
    return w.emplace<AnimationPlayerComponent>(e, AnimationPlayerComponent{AnimationPlayer(std::move(skeleton))});
}

AnimationGraphComponent& addGraphCharacter(::cytoryta::World& w, ::cytoryta::EntityId e,
                                           std::shared_ptr<const CompiledGraph> graph, bool skinning) {
    addCommon(w, e, graph->skeleton(), skinning);
    return w.emplace<AnimationGraphComponent>(e, AnimationGraphComponent{GraphInstance(std::move(graph))});
}

} // namespace kinetoryta::integration::cytoryta
