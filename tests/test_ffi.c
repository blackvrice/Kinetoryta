/* C ABI 시험 — C 컴파일러로 컴파일한다 (헤더가 순수 C 인지 확인). test_ffi_cpp.cpp 의 doctest 가 호출한다. */
#include <kinetoryta/ffi/kinetoryta.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#define EXPECT(cond)                                                                                                   \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            snprintf(msg, cap, "%s:%d: %s (last error: %s)", __FILE__, __LINE__, #cond, kinetoryta_last_error());     \
            goto cleanup;                                                                                              \
        }                                                                                                              \
    } while (0)

static kinetoryta_transform make_transform(float x, float y, float z) {
    kinetoryta_transform t;
    memset(&t, 0, sizeof t);
    t.translation[0] = x;
    t.translation[1] = y;
    t.translation[2] = z;
    t.rotation[3] = 1.f;
    t.scale[0] = t.scale[1] = t.scale[2] = 1.f;
    return t;
}

/* 0 = 성공. 실패하면 msg 에 원인 */
int kinetoryta_test_c_api(char* msg, size_t cap) {
    int ok = 0;
    kinetoryta_context* ctx = NULL;
    kinetoryta_skeleton_builder* sb = NULL;
    kinetoryta_skeleton* skel = NULL;
    kinetoryta_clip_builder* cb = NULL;
    kinetoryta_clip* clip = NULL;
    kinetoryta_pose* pose = NULL;
    kinetoryta_player* player = NULL;
    kinetoryta_tween* tween = NULL;
    kinetoryta_compressed_clip* cc = NULL;
    kinetoryta_document* doc = NULL;
    kinetoryta_document* doc2 = NULL;
    kinetoryta_clip* clip2 = NULL;
    unsigned char* bytes = NULL;
    msg[0] = '\0';

    EXPECT(kinetoryta_check_abi(KINETORYTA_C_ABI_VERSION));
    EXPECT(!kinetoryta_check_abi(KINETORYTA_C_ABI_VERSION + (1u << 16)));
    EXPECT(strcmp(kinetoryta_version_string(), "") != 0);

    {
        kinetoryta_context_desc cd;
        memset(&cd, 0, sizeof cd);
        cd.struct_size = sizeof cd;
        EXPECT(kinetoryta_context_create(&cd, &ctx) == KINETORYTA_OK);
    }

    /* 골격: root → upper → lower → hand (아래로 0.5 m 씩) */
    EXPECT(kinetoryta_skeleton_builder_create(ctx, &sb) == KINETORYTA_OK);
    {
        kinetoryta_transform r = make_transform(0.f, 1.5f, 0.f);
        kinetoryta_transform d = make_transform(0.f, -0.5f, 0.f);
        EXPECT(kinetoryta_skeleton_builder_add_bone(sb, "root", NULL, &r) == KINETORYTA_OK);
        EXPECT(kinetoryta_skeleton_builder_add_bone(sb, "upper", "root", &d) == KINETORYTA_OK);
        EXPECT(kinetoryta_skeleton_builder_add_bone(sb, "lower", "upper", &d) == KINETORYTA_OK);
        EXPECT(kinetoryta_skeleton_builder_add_bone(sb, "hand", "lower", &d) == KINETORYTA_OK);
    }
    EXPECT(kinetoryta_skeleton_builder_build(sb, &skel) == KINETORYTA_OK);
    EXPECT(kinetoryta_skeleton_bone_count(skel) == 4);
    EXPECT(kinetoryta_skeleton_find_bone(skel, "lower") == 2);
    EXPECT(kinetoryta_skeleton_find_bone(skel, "nope") == KINETORYTA_INVALID_INDEX);
    EXPECT(strcmp(kinetoryta_skeleton_bone_name(skel, 3), "hand") == 0);
    EXPECT(kinetoryta_skeleton_bone_parent(skel, 0) == KINETORYTA_INVALID_INDEX);

    /* 클립: upper 가 X 축으로 0 → 1 rad, 이벤트 하나 */
    EXPECT(kinetoryta_clip_builder_create(ctx, "Swing", &cb) == KINETORYTA_OK);
    EXPECT(kinetoryta_clip_builder_set_duration(cb, 1.f) == KINETORYTA_OK);
    EXPECT(kinetoryta_clip_builder_set_looping(cb, 0) == KINETORYTA_OK);
    {
        const float q0[4] = {0.f, 0.f, 0.f, 1.f};
        const float q1[4] = {sinf(0.5f), 0.f, 0.f, cosf(0.5f)};
        EXPECT(kinetoryta_clip_builder_add_rotation_key(cb, "upper", 0.f, q0) == KINETORYTA_OK);
        EXPECT(kinetoryta_clip_builder_add_rotation_key(cb, "upper", 1.f, q1) == KINETORYTA_OK);
        EXPECT(kinetoryta_clip_builder_add_event(cb, "Hit", 0.5f, 0.f) == KINETORYTA_OK);
    }
    EXPECT(kinetoryta_clip_builder_build(cb, &clip) == KINETORYTA_OK);
    EXPECT(fabsf(kinetoryta_clip_duration(clip) - 1.f) < 1e-6f);
    EXPECT(strcmp(kinetoryta_clip_name(clip), "Swing") == 0);

    /* 재생 · 이벤트 · 완료 */
    EXPECT(kinetoryta_pose_create(skel, &pose) == KINETORYTA_OK);
    EXPECT(kinetoryta_player_create(skel, &player) == KINETORYTA_OK);
    EXPECT(kinetoryta_player_play(player, clip, NULL) == KINETORYTA_OK);
    kinetoryta_clip_destroy(clip); /* 플레이어가 참조를 가진다 */
    clip = NULL;
    {
        int i;
        int hits = 0;
        for (i = 0; i < 12; ++i) {
            uint32_t e;
            EXPECT(kinetoryta_player_update(player, 0.1f) == KINETORYTA_OK);
            for (e = 0; e < kinetoryta_player_event_count(player); ++e) {
                kinetoryta_event ev;
                EXPECT(kinetoryta_player_get_event(player, e, &ev) == KINETORYTA_OK);
                if (ev.name_hash == kinetoryta_name_hash("Hit")) {
                    ++hits;
                }
            }
        }
        EXPECT(hits == 1);
        EXPECT(kinetoryta_player_state(player) == KINETORYTA_STATE_FINISHED);
    }
    EXPECT(kinetoryta_player_evaluate(player, pose) == KINETORYTA_OK);
    {
        kinetoryta_transform t;
        EXPECT(kinetoryta_pose_get_local(pose, 1, &t) == KINETORYTA_OK);
        EXPECT(fabsf(t.rotation[0] - sinf(0.5f)) < 1e-4f);
        EXPECT(kinetoryta_pose_get_local(pose, 9, &t) == KINETORYTA_ERROR_OUT_OF_RANGE);
    }

    /* IK: 손을 (0, 0.8, -0.4) 로 */
    {
        const float target[3] = {0.f, 0.8f, -0.4f};
        const float pole[3] = {0.f, 1.f, -1.f};
        kinetoryta_ik_result r;
        kinetoryta_transform model[4];
        EXPECT(kinetoryta_pose_reset(pose, skel) == KINETORYTA_OK);
        EXPECT(kinetoryta_ik_solve_two_bone(skel, pose, 1, 2, 3, target, pole, 1.f, &r) == KINETORYTA_OK);
        EXPECT(r.reachable);
        EXPECT(kinetoryta_pose_evaluate(pose, skel, model, 4) == KINETORYTA_OK);
        EXPECT(fabsf(model[3].translation[1] - 0.8f) < 1e-3f);
        EXPECT(fabsf(model[3].translation[2] + 0.4f) < 1e-3f);
        EXPECT(kinetoryta_pose_evaluate(pose, skel, model, 3) == KINETORYTA_ERROR_BUFFER_TOO_SMALL);
        EXPECT(kinetoryta_ik_solve_two_bone(skel, pose, 1, 3, 2, target, pole, 1.f, &r) ==
               KINETORYTA_ERROR_INVALID_ARGUMENT);
    }
    {
        float palette[4 * 16];
        EXPECT(kinetoryta_pose_reset(pose, skel) == KINETORYTA_OK);
        EXPECT(kinetoryta_pose_skinning_matrices(pose, skel, palette, 4) == KINETORYTA_OK);
        EXPECT(fabsf(palette[0] - 1.f) < 1e-5f && fabsf(palette[13]) < 1e-5f); /* rest = 단위 */
    }

    /* 트윈 (색 4 성분) */
    {
        kinetoryta_tween_desc td;
        kinetoryta_bool done = 0;
        float v[4];
        int steps = 0;
        memset(&td, 0, sizeof td);
        td.struct_size = sizeof td;
        td.components = 4;
        td.to[0] = 1.f;
        td.to[3] = 1.f;
        td.duration = 0.5f;
        td.easing = 0;
        EXPECT(kinetoryta_tween_create(&td, &tween) == KINETORYTA_OK);
        EXPECT(kinetoryta_tween_update(tween, 0.25f, &done) == KINETORYTA_OK);
        EXPECT(kinetoryta_tween_value(tween, v) == KINETORYTA_OK);
        EXPECT(fabsf(v[0] - 0.5f) < 1e-5f && fabsf(v[3] - 0.5f) < 1e-5f);
        while (!done && steps++ < 10) {
            EXPECT(kinetoryta_tween_update(tween, 0.1f, &done) == KINETORYTA_OK);
        }
        EXPECT(done);
        EXPECT(kinetoryta_tween_value(tween, v) == KINETORYTA_OK);
        EXPECT(v[0] == 1.f);
        td.components = 5;
        {
            kinetoryta_tween* bad = NULL;
            EXPECT(kinetoryta_tween_create(&td, &bad) == KINETORYTA_ERROR_INVALID_ARGUMENT);
            EXPECT(bad == NULL);
        }
        EXPECT(fabsf(kinetoryta_ease(5 /* QuadOut */, 0.5f) - 0.75f) < 1e-6f);
    }

    /* 문서 왕복 (메모리) */
    EXPECT(kinetoryta_clip_builder_build(cb, &clip) == KINETORYTA_OK);
    EXPECT(kinetoryta_clip_compress(clip, skel, NULL, &cc, NULL) == KINETORYTA_OK);
    EXPECT(kinetoryta_document_create(&doc) == KINETORYTA_OK);
    EXPECT(kinetoryta_document_add_skeleton(doc, skel) == KINETORYTA_OK);
    EXPECT(kinetoryta_document_add_clip(doc, clip) == KINETORYTA_OK);
    EXPECT(kinetoryta_document_add_compressed_clip(doc, cc) == KINETORYTA_OK);
    {
        size_t size = 0;
        size_t written = 0;
        static unsigned char storage[1 << 16];
        EXPECT(kinetoryta_document_write(doc, NULL, 0, &size) == KINETORYTA_OK);
        EXPECT(size > 64 && size <= sizeof storage);
        bytes = storage;
        EXPECT(kinetoryta_document_write(doc, bytes, 10, &written) == KINETORYTA_ERROR_BUFFER_TOO_SMALL);
        EXPECT(kinetoryta_document_write(doc, bytes, size, &written) == KINETORYTA_OK);
        EXPECT(written == size);
        EXPECT(kinetoryta_document_read(bytes, size, &doc2) == KINETORYTA_OK);
        EXPECT(kinetoryta_document_clip_count(doc2) == 1);
        EXPECT(kinetoryta_document_compressed_clip_count(doc2) == 1);
        EXPECT(kinetoryta_document_get_clip(doc2, 0, &clip2) == KINETORYTA_OK);
        EXPECT(strcmp(kinetoryta_clip_name(clip2), "Swing") == 0);
        bytes[size / 2] ^= 0x40;
        {
            kinetoryta_document* bad = NULL;
            EXPECT(kinetoryta_document_read(bytes, size, &bad) != KINETORYTA_OK);
            EXPECT(bad == NULL);
            EXPECT(strlen(kinetoryta_last_error()) > 0);
        }
    }

    /* NULL 안전 */
    EXPECT(kinetoryta_player_play(NULL, NULL, NULL) == KINETORYTA_ERROR_INVALID_ARGUMENT);
    kinetoryta_player_destroy(NULL);
    kinetoryta_document_destroy(NULL);
    ok = 1;

cleanup:
    kinetoryta_clip_destroy(clip2);
    kinetoryta_document_destroy(doc2);
    kinetoryta_document_destroy(doc);
    kinetoryta_compressed_clip_destroy(cc);
    kinetoryta_tween_destroy(tween);
    kinetoryta_player_destroy(player);
    kinetoryta_pose_destroy(pose);
    kinetoryta_clip_destroy(clip);
    kinetoryta_clip_builder_destroy(cb);
    kinetoryta_skeleton_destroy(skel);
    kinetoryta_skeleton_builder_destroy(sb);
    kinetoryta_context_destroy(ctx);
    return ok ? 0 : 1;
}
