/* 21. C ABI Example — C 에서 골격 · 클립 · 재생 · IK · 트윈 · 문서 저장. 외부 언어 (C# · Rust · Python · Lua · Nova)
 *     바인딩도 같은 함수를 쓴다 (docs/C_ABI.md). 모든 핸들은 짝인 *_destroy 로 해제한다. */
#include <kinetoryta/ffi/kinetoryta.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(call)                                                                                                    \
    do {                                                                                                               \
        kinetoryta_result r_ = (call);                                                                                 \
        if (r_ != KINETORYTA_OK) {                                                                                     \
            fprintf(stderr, "%s failed: %s (%s)\n", #call, kinetoryta_result_string(r_), kinetoryta_last_error());    \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

static kinetoryta_transform offset(float y) {
    kinetoryta_transform t;
    memset(&t, 0, sizeof t);
    t.translation[1] = y;
    t.rotation[3] = 1.f;
    t.scale[0] = t.scale[1] = t.scale[2] = 1.f;
    return t;
}

int main(void) {
    kinetoryta_skeleton_builder* sb = NULL;
    kinetoryta_skeleton* skel = NULL;
    kinetoryta_clip_builder* cb = NULL;
    kinetoryta_clip* clip = NULL;
    kinetoryta_player* player = NULL;
    kinetoryta_pose* pose = NULL;
    kinetoryta_tween* tween = NULL;
    kinetoryta_document* doc = NULL;
    kinetoryta_transform root = offset(1.f), seg = offset(-0.5f), model[3];
    kinetoryta_tween_desc td;
    kinetoryta_ik_result ik;
    const float q[4] = {0.f, 0.f, sinf(0.4f), cosf(0.4f)};
    const float target[3] = {0.3f, 0.3f, 0.f};
    float value[4];
    size_t size = 0;
    int i;

    if (!kinetoryta_check_abi(KINETORYTA_C_ABI_VERSION)) {
        fprintf(stderr, "ABI mismatch: header %u, library %u\n", KINETORYTA_C_ABI_VERSION, kinetoryta_abi_version());
        return 1;
    }
    printf("Kinetoryta %s, C ABI 0x%08x, SIMD %s\n", kinetoryta_version_string(), kinetoryta_abi_version(),
           kinetoryta_simd_path());

    CHECK(kinetoryta_skeleton_builder_create(NULL, &sb));
    CHECK(kinetoryta_skeleton_builder_add_bone(sb, "hip", NULL, &root));
    CHECK(kinetoryta_skeleton_builder_add_bone(sb, "knee", "hip", &seg));
    CHECK(kinetoryta_skeleton_builder_add_bone(sb, "ankle", "knee", &seg));
    CHECK(kinetoryta_skeleton_builder_build(sb, &skel));

    CHECK(kinetoryta_clip_builder_create(NULL, "Kick", &cb));
    CHECK(kinetoryta_clip_builder_set_duration(cb, 0.5f));
    CHECK(kinetoryta_clip_builder_add_rotation_key(cb, "hip", 0.f, q));
    CHECK(kinetoryta_clip_builder_add_event(cb, "Impact", 0.25f, 0.f));
    CHECK(kinetoryta_clip_builder_build(cb, &clip));

    CHECK(kinetoryta_pose_create(skel, &pose));
    CHECK(kinetoryta_player_create(skel, &player));
    CHECK(kinetoryta_player_play(player, clip, NULL));
    for (i = 0; i < 10; ++i) {
        uint32_t e;
        CHECK(kinetoryta_player_update(player, 1.f / 30.f));
        for (e = 0; e < kinetoryta_player_event_count(player); ++e) {
            kinetoryta_event ev;
            CHECK(kinetoryta_player_get_event(player, e, &ev));
            printf("frame %d: event %s at %.3f s\n", i, ev.name_hash == kinetoryta_name_hash("Impact") ? "Impact" : "?", ev.time);
        }
    }
    CHECK(kinetoryta_player_evaluate(player, pose));

    CHECK(kinetoryta_pose_reset(pose, skel));
    CHECK(kinetoryta_ik_solve_two_bone(skel, pose, 0, 1, 2, target, NULL, 1.f, &ik));
    CHECK(kinetoryta_pose_evaluate(pose, skel, model, 3));
    printf("IK reachable %d, ankle (%.3f, %.3f, %.3f)\n", ik.reachable, model[2].translation[0], model[2].translation[1],
           model[2].translation[2]);

    memset(&td, 0, sizeof td);
    td.struct_size = sizeof td;
    td.components = 1;
    td.to[0] = 1.f;
    td.duration = 0.2f;
    td.easing = 8; /* CubicOut */
    CHECK(kinetoryta_tween_create(&td, &tween));
    CHECK(kinetoryta_tween_update(tween, 0.1f, NULL));
    CHECK(kinetoryta_tween_value(tween, value));
    printf("tween at 0.1 s: %.3f\n", value[0]);

    CHECK(kinetoryta_document_create(&doc));
    CHECK(kinetoryta_document_add_skeleton(doc, skel));
    CHECK(kinetoryta_document_add_clip(doc, clip));
    CHECK(kinetoryta_document_write(doc, NULL, 0, &size));
    printf("document size %zu bytes\n", size);

    kinetoryta_document_destroy(doc);
    kinetoryta_tween_destroy(tween);
    kinetoryta_player_destroy(player);
    kinetoryta_pose_destroy(pose);
    kinetoryta_clip_destroy(clip);
    kinetoryta_clip_builder_destroy(cb);
    kinetoryta_skeleton_destroy(skel);
    kinetoryta_skeleton_builder_destroy(sb);
    return fabsf(model[2].translation[0] - 0.3f) < 1e-3f ? 0 : 1;
}
