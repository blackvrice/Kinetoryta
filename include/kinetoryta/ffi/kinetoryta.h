/*
 * Kinetoryta C ABI (FFI 모듈) — C · C# · Rust · Python · Lua · Nova 같은 외부 언어용 안정 인터페이스.
 *
 * 규칙 (docs/C_ABI.md):
 *   - 불투명 핸들. 만든 함수와 짝인 *_destroy 로만 해제한다. NULL 을 destroy 하면 아무 일도 없다.
 *   - 모든 함수는 kinetoryta_result 를 돌려준다 (값을 얻는 간단한 조회 함수 제외 — 문서에 적는다).
 *     실패하면 출력 인수는 바뀌지 않는다. 자세한 메시지는 kinetoryta_last_error() (호출 스레드마다 따로).
 *   - C++ 예외는 경계를 넘지 않는다 (모두 잡아 KINETORYTA_ERROR_OUT_OF_MEMORY / _INTERNAL 로 바꾼다).
 *   - 입력 구조체는 첫 칸이 struct_size (sizeof). 라이브러리는 아는 크기까지만 읽고, 모르는 뒷부분은 기본값.
 *     더 작은 (옛) 구조체도 받는다. 0 이면 KINETORYTA_ERROR_INVALID_ARGUMENT.
 *   - 문자열: UTF-8, NUL 로 끝난다. 라이브러리가 돌려주는 문자열은 그 핸들이 살아 있는 동안만 유효하다.
 *   - 버퍼 출력: (buffer, capacity, *written) — buffer 가 NULL 이면 필요한 크기만 written 에 쓴다.
 *   - 스레드: skeleton · clip · compressed clip · document 는 만든 뒤 불변이라 여러 스레드에서 동시에 읽어도 된다.
 *     player · pose · tween · graph 는 한 번에 한 스레드만 쓴다 (서로 다른 핸들은 병렬로 써도 된다).
 *     핸들 해제는 그 핸들을 쓰는 다른 호출과 겹치면 안 된다.
 *   - 수명: player · graph 는 쓰는 clip · skeleton 의 참조를 따로 가진다 — clip 핸들을 먼저 해제해도 된다.
 *   - 좌표계: 오른손, +Y 위, -Z 앞, 미터 · 초 · 라디안. 쿼터니언 (x, y, z, w). 행렬은 열 우선 float[16].
 *   - ABI 버전: KINETORYTA_C_ABI_VERSION (헤더) 과 kinetoryta_abi_version() (라이브러리) 의 MAJOR 가 같아야 한다.
 *     0.x 동안은 MINOR 도 같아야 한다 (kinetoryta_check_abi).
 */
#ifndef KINETORYTA_FFI_KINETORYTA_H
#define KINETORYTA_FFI_KINETORYTA_H

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(KINETORYTA_C_BUILD_SHARED)
#    define KINETORYTA_C_API __declspec(dllexport)
#  elif defined(KINETORYTA_C_SHARED)
#    define KINETORYTA_C_API __declspec(dllimport)
#  else
#    define KINETORYTA_C_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define KINETORYTA_C_API __attribute__((visibility("default")))
#else
#  define KINETORYTA_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* (MAJOR << 16) | MINOR — C 인터페이스 자체의 버전 (SDK 버전 · 파일 형식 버전과 따로) */
#define KINETORYTA_C_ABI_VERSION_MAJOR 0
#define KINETORYTA_C_ABI_VERSION_MINOR 1
#define KINETORYTA_C_ABI_VERSION ((KINETORYTA_C_ABI_VERSION_MAJOR << 16) | KINETORYTA_C_ABI_VERSION_MINOR)

typedef enum kinetoryta_result {
    KINETORYTA_OK = 0,
    KINETORYTA_ERROR_INVALID_ARGUMENT = 1,
    KINETORYTA_ERROR_OUT_OF_RANGE = 2,
    KINETORYTA_ERROR_NOT_FOUND = 3,
    KINETORYTA_ERROR_VALIDATION_FAILED = 4,
    KINETORYTA_ERROR_PARSE = 5,
    KINETORYTA_ERROR_VERSION_MISMATCH = 6,
    KINETORYTA_ERROR_UNSUPPORTED = 7,
    KINETORYTA_ERROR_IO = 8,
    KINETORYTA_ERROR_BUFFER_TOO_SMALL = 9,
    KINETORYTA_ERROR_OUT_OF_MEMORY = 10,
    KINETORYTA_ERROR_INTERNAL = 11,
    KINETORYTA_RESULT_FORCE_32 = 0x7FFFFFFF
} kinetoryta_result;

typedef int32_t kinetoryta_bool;
#define KINETORYTA_INVALID_INDEX 0xFFFFFFFFu

typedef struct kinetoryta_context kinetoryta_context;
typedef struct kinetoryta_skeleton_builder kinetoryta_skeleton_builder;
typedef struct kinetoryta_skeleton kinetoryta_skeleton;
typedef struct kinetoryta_clip_builder kinetoryta_clip_builder;
typedef struct kinetoryta_clip kinetoryta_clip;
typedef struct kinetoryta_compressed_clip kinetoryta_compressed_clip;
typedef struct kinetoryta_pose kinetoryta_pose;
typedef struct kinetoryta_player kinetoryta_player;
typedef struct kinetoryta_tween kinetoryta_tween;
typedef struct kinetoryta_document kinetoryta_document;
typedef struct kinetoryta_graph kinetoryta_graph;

typedef struct kinetoryta_transform {
    float translation[3];
    float rotation[4]; /* x, y, z, w */
    float scale[3];
} kinetoryta_transform;

typedef struct kinetoryta_event {
    uint32_t name_hash;  /* FNV-1a 32 (kinetoryta_name_hash) */
    uint32_t phase;      /* 0 Fire · 1 Begin · 2 End */
    uint32_t source;
    uint32_t category;
    uint32_t cycle;
    float time;
    float weight;
    uint32_t payload_tag;
    int32_t payload_int;
    float payload_float;
    uint64_t payload_user;
} kinetoryta_event;

/* ---- 버전 · 오류 ------------------------------------------------------------------------------------------- */
KINETORYTA_C_API uint32_t kinetoryta_abi_version(void);
KINETORYTA_C_API const char* kinetoryta_version_string(void);       /* SDK 버전 "0.1.0" */
KINETORYTA_C_API kinetoryta_bool kinetoryta_check_abi(uint32_t header_abi_version);
KINETORYTA_C_API const char* kinetoryta_result_string(kinetoryta_result result);
/* 이 스레드의 마지막 오류 메시지 (없으면 ""). 다음 실패까지 유효 */
KINETORYTA_C_API const char* kinetoryta_last_error(void);
KINETORYTA_C_API uint32_t kinetoryta_name_hash(const char* name);
/* 실행 중인 CPU 에서 고른 SIMD 경로 ("scalar" · "sse2" · "avx2" · "neon") */
KINETORYTA_C_API const char* kinetoryta_simd_path(void);

/* ---- 컨텍스트 ----------------------------------------------------------------------------------------------- */
typedef struct kinetoryta_context_desc {
    uint32_t struct_size;
    uint32_t worker_threads; /* 0 = 직렬 (현재 C ABI 는 직렬 평가만 쓴다 — 예약) */
} kinetoryta_context_desc;
KINETORYTA_C_API kinetoryta_result kinetoryta_context_create(const kinetoryta_context_desc* desc,
                                                             kinetoryta_context** out_context);
KINETORYTA_C_API void kinetoryta_context_destroy(kinetoryta_context* context);

/* ---- 골격 --------------------------------------------------------------------------------------------------- */
KINETORYTA_C_API kinetoryta_result kinetoryta_skeleton_builder_create(kinetoryta_context* context,
                                                                      kinetoryta_skeleton_builder** out_builder);
KINETORYTA_C_API void kinetoryta_skeleton_builder_destroy(kinetoryta_skeleton_builder* builder);
/* parent_name 이 NULL 이나 "" 이면 뿌리. rest 가 NULL 이면 단위 변환 */
KINETORYTA_C_API kinetoryta_result kinetoryta_skeleton_builder_add_bone(kinetoryta_skeleton_builder* builder,
                                                                        const char* name, const char* parent_name,
                                                                        const kinetoryta_transform* rest);
KINETORYTA_C_API kinetoryta_result kinetoryta_skeleton_builder_build(const kinetoryta_skeleton_builder* builder,
                                                                     kinetoryta_skeleton** out_skeleton);
KINETORYTA_C_API void kinetoryta_skeleton_destroy(kinetoryta_skeleton* skeleton);
KINETORYTA_C_API uint32_t kinetoryta_skeleton_bone_count(const kinetoryta_skeleton* skeleton);
/* 없으면 KINETORYTA_INVALID_INDEX */
KINETORYTA_C_API uint32_t kinetoryta_skeleton_find_bone(const kinetoryta_skeleton* skeleton, const char* name);
KINETORYTA_C_API uint32_t kinetoryta_skeleton_bone_parent(const kinetoryta_skeleton* skeleton, uint32_t bone);
/* skeleton 이 살아 있는 동안 유효. 범위 밖이면 NULL */
KINETORYTA_C_API const char* kinetoryta_skeleton_bone_name(const kinetoryta_skeleton* skeleton, uint32_t bone);

/* ---- 클립 --------------------------------------------------------------------------------------------------- */
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_create(kinetoryta_context* context, const char* name,
                                                                  kinetoryta_clip_builder** out_builder);
KINETORYTA_C_API void kinetoryta_clip_builder_destroy(kinetoryta_clip_builder* builder);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_set_duration(kinetoryta_clip_builder* builder, float seconds);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_set_looping(kinetoryta_clip_builder* builder,
                                                                       kinetoryta_bool looping);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_add_translation_key(kinetoryta_clip_builder* builder,
                                                                               const char* bone, float time,
                                                                               const float value[3]);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_add_rotation_key(kinetoryta_clip_builder* builder,
                                                                            const char* bone, float time,
                                                                            const float xyzw[4]);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_add_scale_key(kinetoryta_clip_builder* builder,
                                                                         const char* bone, float time,
                                                                         const float value[3]);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_add_event(kinetoryta_clip_builder* builder,
                                                                     const char* name, float time, float duration);
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_builder_build(const kinetoryta_clip_builder* builder,
                                                                 kinetoryta_clip** out_clip);
KINETORYTA_C_API void kinetoryta_clip_destroy(kinetoryta_clip* clip);
KINETORYTA_C_API float kinetoryta_clip_duration(const kinetoryta_clip* clip);
KINETORYTA_C_API const char* kinetoryta_clip_name(const kinetoryta_clip* clip);

/* ---- 압축 --------------------------------------------------------------------------------------------------- */
typedef struct kinetoryta_compression_settings {
    uint32_t struct_size;
    float max_pose_error;       /* 미터 (모델 공간 껍데기 점), 기본 1e-3 */
    float rotation_tolerance;   /* 라디안, 기본 1e-3 */
    float translation_tolerance;/* 미터, 기본 1e-4 */
} kinetoryta_compression_settings;
typedef struct kinetoryta_compression_stats {
    uint32_t struct_size;
    uint64_t original_bytes;
    uint64_t compressed_bytes;
    float ratio;
    float max_pose_error;
    kinetoryta_bool threshold_met;
} kinetoryta_compression_stats;
/* settings · out_stats 는 NULL 가능 */
KINETORYTA_C_API kinetoryta_result kinetoryta_clip_compress(const kinetoryta_clip* clip,
                                                            const kinetoryta_skeleton* skeleton,
                                                            const kinetoryta_compression_settings* settings,
                                                            kinetoryta_compressed_clip** out_compressed,
                                                            kinetoryta_compression_stats* out_stats);
KINETORYTA_C_API void kinetoryta_compressed_clip_destroy(kinetoryta_compressed_clip* compressed);
/* 압축 클립을 pose 에 샘플링 (트랙 없는 뼈는 pose 값을 둔다) */
KINETORYTA_C_API kinetoryta_result kinetoryta_compressed_clip_sample(const kinetoryta_compressed_clip* compressed,
                                                                     const kinetoryta_skeleton* skeleton, float time,
                                                                     kinetoryta_pose* pose);

/* ---- 자세 --------------------------------------------------------------------------------------------------- */
/* rest pose 로 채운 자세 */
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_create(const kinetoryta_skeleton* skeleton,
                                                          kinetoryta_pose** out_pose);
KINETORYTA_C_API void kinetoryta_pose_destroy(kinetoryta_pose* pose);
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_reset(kinetoryta_pose* pose, const kinetoryta_skeleton* skeleton);
KINETORYTA_C_API uint32_t kinetoryta_pose_bone_count(const kinetoryta_pose* pose);
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_get_local(const kinetoryta_pose* pose, uint32_t bone,
                                                             kinetoryta_transform* out_transform);
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_set_local(kinetoryta_pose* pose, uint32_t bone,
                                                             const kinetoryta_transform* transform);
/* 모델 공간 변환 (count = 뼈 수 이상) */
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_evaluate(const kinetoryta_pose* pose,
                                                            const kinetoryta_skeleton* skeleton,
                                                            kinetoryta_transform* out_model, uint32_t count);
/* 스키닝 행렬 팔레트 (model × inverseBind), 열 우선 float[16] × 뼈 수. out_matrices 길이 = count × 16 */
KINETORYTA_C_API kinetoryta_result kinetoryta_pose_skinning_matrices(const kinetoryta_pose* pose,
                                                                     const kinetoryta_skeleton* skeleton,
                                                                     float* out_matrices, uint32_t count);

/* ---- 플레이어 ----------------------------------------------------------------------------------------------- */
typedef enum kinetoryta_loop_mode {
    KINETORYTA_LOOP_CLIP = 0, /* 클립의 looping 설정을 따른다 */
    KINETORYTA_LOOP_ONCE = 1,
    KINETORYTA_LOOP_REPEAT = 2,
    KINETORYTA_LOOP_PING_PONG = 3
} kinetoryta_loop_mode;
typedef enum kinetoryta_playback_state {
    KINETORYTA_STATE_STOPPED = 0,
    KINETORYTA_STATE_PLAYING = 1,
    KINETORYTA_STATE_PAUSED = 2,
    KINETORYTA_STATE_FINISHED = 3
} kinetoryta_playback_state;
typedef struct kinetoryta_play_options {
    uint32_t struct_size;
    uint32_t loop_mode;    /* kinetoryta_loop_mode */
    uint32_t repeat_count; /* 0 = 무한 */
    float speed;           /* 음수 = 역재생 (기본 1) */
    float start_time;
} kinetoryta_play_options;
KINETORYTA_C_API kinetoryta_result kinetoryta_player_create(const kinetoryta_skeleton* skeleton,
                                                            kinetoryta_player** out_player);
KINETORYTA_C_API void kinetoryta_player_destroy(kinetoryta_player* player);
/* options 는 NULL 가능 */
KINETORYTA_C_API kinetoryta_result kinetoryta_player_play(kinetoryta_player* player, const kinetoryta_clip* clip,
                                                          const kinetoryta_play_options* options);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_cross_fade(kinetoryta_player* player,
                                                                const kinetoryta_clip* clip, float duration);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_stop(kinetoryta_player* player);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_pause(kinetoryta_player* player);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_resume(kinetoryta_player* player);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_seek(kinetoryta_player* player, float time);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_set_speed(kinetoryta_player* player, float speed);
/* 시간을 dt 만큼 진행. 이 구간의 이벤트는 다음 update 까지 player_event_* 로 읽는다 */
KINETORYTA_C_API kinetoryta_result kinetoryta_player_update(kinetoryta_player* player, float dt);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_evaluate(kinetoryta_player* player, kinetoryta_pose* pose);
KINETORYTA_C_API kinetoryta_playback_state kinetoryta_player_state(const kinetoryta_player* player);
KINETORYTA_C_API float kinetoryta_player_time(const kinetoryta_player* player);
KINETORYTA_C_API float kinetoryta_player_normalized_time(const kinetoryta_player* player);
KINETORYTA_C_API uint32_t kinetoryta_player_event_count(const kinetoryta_player* player);
KINETORYTA_C_API kinetoryta_result kinetoryta_player_get_event(const kinetoryta_player* player, uint32_t index,
                                                               kinetoryta_event* out_event);
/* 마지막 update 의 루트 모션 (translation[3], rotation xyzw[4]) */
KINETORYTA_C_API kinetoryta_result kinetoryta_player_root_motion(const kinetoryta_player* player,
                                                                 float out_translation[3], float out_rotation[4]);

/* ---- 트윈 (1~4 성분 실수: 투명도 · 위치 · 색) ------------------------------------------------------------------ */
typedef struct kinetoryta_tween_desc {
    uint32_t struct_size;
    uint32_t components; /* 1..4 */
    float from[4];
    float to[4];
    float duration;
    float delay;
    uint32_t easing;     /* 0 Linear · 1 EaseIn · 2 EaseOut · 3 EaseInOut · 4.. QuadIn … (docs/C_ABI.md 표) */
    uint32_t loop_mode;  /* KINETORYTA_LOOP_ONCE · _REPEAT · _PING_PONG (_CLIP 은 ONCE) */
    uint32_t repeat_count;
    float speed;         /* 0 이면 1 */
} kinetoryta_tween_desc;
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_create(const kinetoryta_tween_desc* desc,
                                                           kinetoryta_tween** out_tween);
KINETORYTA_C_API void kinetoryta_tween_destroy(kinetoryta_tween* tween);
/* 만들면 재생 중이다. update 가 끝났으면 *out_finished = 1 (NULL 가능) */
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_update(kinetoryta_tween* tween, float dt,
                                                           kinetoryta_bool* out_finished);
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_value(const kinetoryta_tween* tween, float out_value[4]);
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_pause(kinetoryta_tween* tween);
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_resume(kinetoryta_tween* tween);
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_restart(kinetoryta_tween* tween);
KINETORYTA_C_API kinetoryta_result kinetoryta_tween_seek(kinetoryta_tween* tween, float time);
/* 이징 함수 하나 (t ∈ [0, 1]) */
KINETORYTA_C_API float kinetoryta_ease(uint32_t easing, float t);

/* ---- 역운동학 ----------------------------------------------------------------------------------------------- */
typedef enum kinetoryta_ik_algorithm {
    KINETORYTA_IK_CCD = 0,
    KINETORYTA_IK_FABRIK = 1,
    KINETORYTA_IK_JACOBIAN_TRANSPOSE = 2,
    KINETORYTA_IK_JACOBIAN_DLS = 3
} kinetoryta_ik_algorithm;
typedef struct kinetoryta_ik_settings {
    uint32_t struct_size;
    uint32_t max_iterations; /* 기본 16 */
    float tolerance;         /* 미터, 기본 1e-3 */
    float weight;            /* 0..1, 기본 1 */
} kinetoryta_ik_settings;
typedef struct kinetoryta_ik_result {
    kinetoryta_bool reachable;
    kinetoryta_bool converged;
    uint32_t iterations;
    float error;
} kinetoryta_ik_result;
/* upper → mid → end 세 뼈. pole 이 NULL 이면 현재 굽힘 방향 유지. 목표 · 극은 모델 공간 */
KINETORYTA_C_API kinetoryta_result kinetoryta_ik_solve_two_bone(const kinetoryta_skeleton* skeleton,
                                                                kinetoryta_pose* pose, uint32_t upper, uint32_t mid,
                                                                uint32_t end, const float target[3],
                                                                const float pole[3], float weight,
                                                                kinetoryta_ik_result* out_result);
/* root … tip 사슬 (tip 은 root 의 자손). settings 는 NULL 가능 */
KINETORYTA_C_API kinetoryta_result kinetoryta_ik_solve(const kinetoryta_skeleton* skeleton, kinetoryta_pose* pose,
                                                       kinetoryta_ik_algorithm algorithm, uint32_t root, uint32_t tip,
                                                       const float target[3], const kinetoryta_ik_settings* settings,
                                                       kinetoryta_ik_result* out_result);

/* ---- 문서 (.knta) ------------------------------------------------------------------------------------------- */
KINETORYTA_C_API kinetoryta_result kinetoryta_document_create(kinetoryta_document** out_document);
/* 신뢰할 수 없는 입력도 된다 (전부 검증). 바이트는 복사한다 */
KINETORYTA_C_API kinetoryta_result kinetoryta_document_read(const void* bytes, size_t size,
                                                            kinetoryta_document** out_document);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_load(const char* utf8_path, kinetoryta_document** out_document);
KINETORYTA_C_API void kinetoryta_document_destroy(kinetoryta_document* document);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_add_skeleton(kinetoryta_document* document,
                                                                    const kinetoryta_skeleton* skeleton);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_add_clip(kinetoryta_document* document,
                                                                const kinetoryta_clip* clip);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_add_compressed_clip(kinetoryta_document* document,
                                                                           const kinetoryta_compressed_clip* clip);
/* buffer 가 NULL 이면 *out_size 에 필요한 크기만. 작으면 KINETORYTA_ERROR_BUFFER_TOO_SMALL (*out_size = 필요한 크기) */
KINETORYTA_C_API kinetoryta_result kinetoryta_document_write(const kinetoryta_document* document, void* buffer,
                                                             size_t capacity, size_t* out_size);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_save(const kinetoryta_document* document, const char* utf8_path);
KINETORYTA_C_API uint32_t kinetoryta_document_skeleton_count(const kinetoryta_document* document);
KINETORYTA_C_API uint32_t kinetoryta_document_clip_count(const kinetoryta_document* document);
KINETORYTA_C_API uint32_t kinetoryta_document_compressed_clip_count(const kinetoryta_document* document);
KINETORYTA_C_API uint32_t kinetoryta_document_graph_count(const kinetoryta_document* document);
/* 새 핸들 (공유 참조) — 각자 destroy */
KINETORYTA_C_API kinetoryta_result kinetoryta_document_get_skeleton(const kinetoryta_document* document,
                                                                    uint32_t index, kinetoryta_skeleton** out_skeleton);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_get_clip(const kinetoryta_document* document, uint32_t index,
                                                                kinetoryta_clip** out_clip);
KINETORYTA_C_API kinetoryta_result kinetoryta_document_get_compressed_clip(const kinetoryta_document* document,
                                                                           uint32_t index,
                                                                           kinetoryta_compressed_clip** out_clip);

/* ---- 애니메이션 그래프 (문서에 저장된 그래프를 컴파일해 실행) ---------------------------------------------------- */
/* 함수 자원 (procedural · custom 노드 · retargeter) 이 필요한 그래프는 C ABI 로 만들 수 없다 (KINETORYTA_ERROR_UNSUPPORTED) */
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_create(const kinetoryta_document* document, uint32_t graph_index,
                                                           const kinetoryta_skeleton* skeleton,
                                                           kinetoryta_graph** out_graph);
KINETORYTA_C_API void kinetoryta_graph_destroy(kinetoryta_graph* graph);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_set_float(kinetoryta_graph* graph, const char* name, float value);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_set_int(kinetoryta_graph* graph, const char* name, int32_t value);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_set_bool(kinetoryta_graph* graph, const char* name,
                                                             kinetoryta_bool value);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_set_trigger(kinetoryta_graph* graph, const char* name);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_set_vector(kinetoryta_graph* graph, const char* name,
                                                               const float value[3]);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_update(kinetoryta_graph* graph, float dt);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_evaluate(kinetoryta_graph* graph, kinetoryta_pose* pose);
KINETORYTA_C_API uint32_t kinetoryta_graph_event_count(const kinetoryta_graph* graph);
KINETORYTA_C_API kinetoryta_result kinetoryta_graph_get_event(const kinetoryta_graph* graph, uint32_t index,
                                                              kinetoryta_event* out_event);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* KINETORYTA_FFI_KINETORYTA_H */
