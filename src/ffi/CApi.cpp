// Kinetoryta C ABI 구현 (FFI 모듈). 모든 진입점은 guard() 로 감싸 예외가 경계를 넘지 않게 한다.
#include <kinetoryta/ffi/kinetoryta.h>

#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include <kinetoryta/compression/Compression.hpp>
#include <kinetoryta/core/Simd.hpp>
#include <kinetoryta/core/Version.hpp>
#include <kinetoryta/graph/AnimationGraph.hpp>
#include <kinetoryta/kinematics/Ik.hpp>
#include <kinetoryta/player/AnimationPlayer.hpp>
#include <kinetoryta/serialization/Document.hpp>
#include <kinetoryta/skinning/Skinning.hpp>
#include <kinetoryta/tween/Tween.hpp>

namespace k = kinetoryta;

struct kinetoryta_context {
    k::u32 workers = 0;
};
struct kinetoryta_skeleton_builder {
    k::SkeletonBuilder builder;
};
struct kinetoryta_skeleton {
    std::shared_ptr<const k::Skeleton> skeleton;
    std::vector<std::string> names; // NUL 로 끝나는 이름 (string_view 는 NUL 보장이 없다)
};
struct kinetoryta_clip_builder {
    k::ClipBuilder builder;
};
struct kinetoryta_clip {
    std::shared_ptr<const k::AnimationClip> clip;
    std::string name;
};
struct kinetoryta_compressed_clip {
    std::shared_ptr<const k::CompressedClip> clip;
};
struct kinetoryta_pose {
    k::Pose pose;
    std::vector<k::Mat4> scratch;
};
struct kinetoryta_player {
    k::AnimationPlayer player;
    k::EventQueue events;
};
struct kinetoryta_tween {
    k::Tween<k::Vec4> tween;
    k::Vec4 value{};
};
struct kinetoryta_document {
    k::AnimationDocument doc;
};
struct kinetoryta_graph {
    std::unique_ptr<k::GraphInstance> instance;
    k::EventQueue events;
};

namespace {

using k::usize;

thread_local std::string t_lastError;

kinetoryta_result fail(kinetoryta_result code, std::string message) {
    t_lastError = std::move(message);
    return code;
}

kinetoryta_result fromError(const k::Error& e) {
    kinetoryta_result r = KINETORYTA_ERROR_INTERNAL;
    switch (e.code) {
    case k::ErrorCode::InvalidArgument: r = KINETORYTA_ERROR_INVALID_ARGUMENT; break;
    case k::ErrorCode::OutOfRange: r = KINETORYTA_ERROR_OUT_OF_RANGE; break;
    case k::ErrorCode::NotFound: r = KINETORYTA_ERROR_NOT_FOUND; break;
    case k::ErrorCode::ValidationFailed:
    case k::ErrorCode::AlreadyExists: r = KINETORYTA_ERROR_VALIDATION_FAILED; break;
    case k::ErrorCode::ParseError: r = KINETORYTA_ERROR_PARSE; break;
    case k::ErrorCode::VersionMismatch: r = KINETORYTA_ERROR_VERSION_MISMATCH; break;
    case k::ErrorCode::Unsupported: r = KINETORYTA_ERROR_UNSUPPORTED; break;
    case k::ErrorCode::IoError:
    case k::ErrorCode::PermissionDenied: r = KINETORYTA_ERROR_IO; break;
    case k::ErrorCode::OutOfMemory: r = KINETORYTA_ERROR_OUT_OF_MEMORY; break;
    default: break;
    }
    return fail(r, e.context.empty() ? e.message : e.message + " [" + e.context + "]");
}

template <class F>
kinetoryta_result guard(F&& f) noexcept {
    try {
        return f();
    } catch (const std::bad_alloc&) {
        return fail(KINETORYTA_ERROR_OUT_OF_MEMORY, "out of memory");
    } catch (const std::exception& e) {
        return fail(KINETORYTA_ERROR_INTERNAL, e.what());
    } catch (...) {
        return fail(KINETORYTA_ERROR_INTERNAL, "unknown C++ exception");
    }
}

#define KIN_REQUIRE(cond, msg)                                                                                         \
    do {                                                                                                               \
        if (!(cond)) {                                                                                                 \
            return fail(KINETORYTA_ERROR_INVALID_ARGUMENT, msg);                                                       \
        }                                                                                                              \
    } while (0)

// struct_size 규칙: 아는 크기까지만 복사, 나머지는 기본값
template <class T>
bool readDesc(const T* in, T& out) noexcept {
    if (in == nullptr) {
        return true;
    }
    if (in->struct_size == 0) {
        return false;
    }
    const usize n = in->struct_size < sizeof(T) ? in->struct_size : sizeof(T);
    std::memcpy(&out, in, n);
    out.struct_size = sizeof(T);
    return true;
}
bool finite(const float* v, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        if (!std::isfinite(v[i])) {
            return false;
        }
    }
    return true;
}

k::Transform toTransform(const kinetoryta_transform& t) noexcept {
    k::Transform r;
    r.translation = {t.translation[0], t.translation[1], t.translation[2]};
    r.rotation = k::normalize(k::Quat{t.rotation[0], t.rotation[1], t.rotation[2], t.rotation[3]});
    r.scale = {t.scale[0], t.scale[1], t.scale[2]};
    return r;
}
void fromTransform(const k::Transform& t, kinetoryta_transform& o) noexcept {
    o.translation[0] = t.translation.x;
    o.translation[1] = t.translation.y;
    o.translation[2] = t.translation.z;
    o.rotation[0] = t.rotation.x;
    o.rotation[1] = t.rotation.y;
    o.rotation[2] = t.rotation.z;
    o.rotation[3] = t.rotation.w;
    o.scale[0] = t.scale.x;
    o.scale[1] = t.scale.y;
    o.scale[2] = t.scale.z;
}
bool validTransform(const kinetoryta_transform& t) noexcept {
    if (!finite(t.translation, 3) || !finite(t.rotation, 4) || !finite(t.scale, 3)) {
        return false;
    }
    const float l = t.rotation[0] * t.rotation[0] + t.rotation[1] * t.rotation[1] + t.rotation[2] * t.rotation[2] +
                    t.rotation[3] * t.rotation[3];
    return l > 1e-12f;
}

void fromEvent(const k::EventRecord& r, kinetoryta_event& e) noexcept {
    e.name_hash = r.name.value;
    e.phase = static_cast<uint32_t>(r.phase);
    e.source = r.source;
    e.category = r.category;
    e.cycle = r.cycle;
    e.time = r.time;
    e.weight = r.weight;
    e.payload_tag = r.payload.tag.value;
    e.payload_int = r.payload.intValue;
    e.payload_float = r.payload.floatValue;
    e.payload_user = r.payload.user;
}

kinetoryta_skeleton* wrapSkeleton(std::shared_ptr<const k::Skeleton> s) {
    auto* h = new kinetoryta_skeleton{std::move(s), {}};
    h->names.reserve(h->skeleton->boneCount());
    for (k::u32 i = 0; i < h->skeleton->boneCount(); ++i) {
        h->names.emplace_back(h->skeleton->boneName(i));
    }
    return h;
}
kinetoryta_clip* wrapClip(std::shared_ptr<const k::AnimationClip> c) {
    std::string name(c->name());
    return new kinetoryta_clip{std::move(c), std::move(name)};
}

bool poseMatches(const kinetoryta_pose* p, const kinetoryta_skeleton* s) noexcept {
    return p->pose.boneCount() == s->skeleton->boneCount();
}

} // namespace

namespace {
void fromIk(const k::IkResult& r, kinetoryta_ik_result* out) noexcept {
    if (out != nullptr) {
        out->reachable = r.reachable ? 1 : 0;
        out->converged = r.converged ? 1 : 0;
        out->iterations = r.iterations;
        out->error = r.error;
    }
}
} // namespace

namespace {
template <class F>
kinetoryta_result setParam(kinetoryta_graph* g, const char* name, F&& f) {
    return guard([&] {
        KIN_REQUIRE(g != nullptr && name != nullptr, "null argument");
        if (!f(g->instance->parameters(), std::string_view(name))) {
            return fail(KINETORYTA_ERROR_NOT_FOUND, std::string("graph parameter not found or wrong type: ") + name);
        }
        return KINETORYTA_OK;
    });
}
} // namespace

extern "C" {

// ---- 버전 · 오류 -----------------------------------------------------------------------------------------------
uint32_t kinetoryta_abi_version(void) {
    return KINETORYTA_C_ABI_VERSION;
}
const char* kinetoryta_version_string(void) {
    return KINETORYTA_VERSION_STRING;
}
kinetoryta_bool kinetoryta_check_abi(uint32_t header) {
    const uint32_t major = header >> 16;
    const uint32_t minor = header & 0xFFFFu;
    if (major != KINETORYTA_C_ABI_VERSION_MAJOR) {
        return 0;
    }
    // 0.x: MINOR 도 같아야 한다. 1.x 부터는 헤더 MINOR ≤ 라이브러리 MINOR
    return KINETORYTA_C_ABI_VERSION_MAJOR == 0 ? minor == KINETORYTA_C_ABI_VERSION_MINOR
                                               : minor <= KINETORYTA_C_ABI_VERSION_MINOR;
}
const char* kinetoryta_result_string(kinetoryta_result r) {
    switch (r) {
    case KINETORYTA_OK: return "ok";
    case KINETORYTA_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case KINETORYTA_ERROR_OUT_OF_RANGE: return "out of range";
    case KINETORYTA_ERROR_NOT_FOUND: return "not found";
    case KINETORYTA_ERROR_VALIDATION_FAILED: return "validation failed";
    case KINETORYTA_ERROR_PARSE: return "parse error";
    case KINETORYTA_ERROR_VERSION_MISMATCH: return "version mismatch";
    case KINETORYTA_ERROR_UNSUPPORTED: return "unsupported";
    case KINETORYTA_ERROR_IO: return "i/o error";
    case KINETORYTA_ERROR_BUFFER_TOO_SMALL: return "buffer too small";
    case KINETORYTA_ERROR_OUT_OF_MEMORY: return "out of memory";
    case KINETORYTA_ERROR_INTERNAL: return "internal error";
    default: return "unknown result";
    }
}
const char* kinetoryta_last_error(void) {
    return t_lastError.c_str();
}
uint32_t kinetoryta_name_hash(const char* name) {
    return name != nullptr ? k::hashName(name) : 0u;
}
const char* kinetoryta_simd_path(void) {
    return k::simdPathName(k::activeSimdPath()).data(); // 문자열 리터럴 (NUL 로 끝난다)
}

// ---- 컨텍스트 ---------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_context_create(const kinetoryta_context_desc* desc, kinetoryta_context** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr, "out_context is null");
        kinetoryta_context_desc d{sizeof(kinetoryta_context_desc), 0};
        KIN_REQUIRE(readDesc(desc, d), "desc.struct_size is 0");
        *out = new kinetoryta_context{d.worker_threads};
        return KINETORYTA_OK;
    });
}
void kinetoryta_context_destroy(kinetoryta_context* c) {
    delete c;
}

// ---- 골격 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_skeleton_builder_create(kinetoryta_context*, kinetoryta_skeleton_builder** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr, "out_builder is null");
        *out = new kinetoryta_skeleton_builder{};
        return KINETORYTA_OK;
    });
}
void kinetoryta_skeleton_builder_destroy(kinetoryta_skeleton_builder* b) {
    delete b;
}
kinetoryta_result kinetoryta_skeleton_builder_add_bone(kinetoryta_skeleton_builder* b, const char* name,
                                                       const char* parent, const kinetoryta_transform* rest) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && name != nullptr, "builder or name is null");
        k::Transform t{};
        if (rest != nullptr) {
            KIN_REQUIRE(validTransform(*rest), "rest transform is not finite or has a zero quaternion");
            t = toTransform(*rest);
        }
        b->builder.addBone(name, parent != nullptr ? parent : "", t);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_skeleton_builder_build(const kinetoryta_skeleton_builder* b, kinetoryta_skeleton** out) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && out != nullptr, "builder or out_skeleton is null");
        auto s = b->builder.build();
        if (!s) {
            return fromError(s.error());
        }
        *out = wrapSkeleton(*s);
        return KINETORYTA_OK;
    });
}
void kinetoryta_skeleton_destroy(kinetoryta_skeleton* s) {
    delete s;
}
uint32_t kinetoryta_skeleton_bone_count(const kinetoryta_skeleton* s) {
    return s != nullptr ? s->skeleton->boneCount() : 0u;
}
uint32_t kinetoryta_skeleton_find_bone(const kinetoryta_skeleton* s, const char* name) {
    if (s == nullptr || name == nullptr) {
        return KINETORYTA_INVALID_INDEX;
    }
    const auto b = s->skeleton->findBone(std::string_view(name));
    return b ? *b : KINETORYTA_INVALID_INDEX;
}
uint32_t kinetoryta_skeleton_bone_parent(const kinetoryta_skeleton* s, uint32_t bone) {
    if (s == nullptr || bone >= s->skeleton->boneCount()) {
        return KINETORYTA_INVALID_INDEX;
    }
    return s->skeleton->parent(bone);
}
const char* kinetoryta_skeleton_bone_name(const kinetoryta_skeleton* s, uint32_t bone) {
    return s != nullptr && bone < s->names.size() ? s->names[bone].c_str() : nullptr;
}

// ---- 클립 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_clip_builder_create(kinetoryta_context*, const char* name, kinetoryta_clip_builder** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr, "out_builder is null");
        *out = new kinetoryta_clip_builder{k::ClipBuilder(name != nullptr ? name : "")};
        return KINETORYTA_OK;
    });
}
void kinetoryta_clip_builder_destroy(kinetoryta_clip_builder* b) {
    delete b;
}
kinetoryta_result kinetoryta_clip_builder_set_duration(kinetoryta_clip_builder* b, float s) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && std::isfinite(s) && s >= 0.f, "invalid builder or duration");
        b->builder.setDuration(s);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_set_looping(kinetoryta_clip_builder* b, kinetoryta_bool looping) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr, "builder is null");
        b->builder.setLooping(looping != 0);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_add_translation_key(kinetoryta_clip_builder* b, const char* bone, float time,
                                                              const float v[3]) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && bone != nullptr && v != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(time) && finite(v, 3), "non-finite key");
        b->builder.addTranslationKey(bone, time, {v[0], v[1], v[2]});
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_add_rotation_key(kinetoryta_clip_builder* b, const char* bone, float time,
                                                           const float q[4]) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && bone != nullptr && q != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(time) && finite(q, 4), "non-finite key");
        const float l = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
        KIN_REQUIRE(l > 1e-12f, "zero quaternion");
        b->builder.addRotationKey(bone, time, k::normalize(k::Quat{q[0], q[1], q[2], q[3]}));
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_add_scale_key(kinetoryta_clip_builder* b, const char* bone, float time,
                                                        const float v[3]) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && bone != nullptr && v != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(time) && finite(v, 3), "non-finite key");
        b->builder.addScaleKey(bone, time, {v[0], v[1], v[2]});
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_add_event(kinetoryta_clip_builder* b, const char* name, float time,
                                                    float duration) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && name != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(time) && std::isfinite(duration) && duration >= 0.f, "invalid event time");
        k::AnimationEvent e;
        e.name = k::NameId::of(name);
        e.time = time;
        e.duration = duration;
        b->builder.addEvent(e);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_clip_builder_build(const kinetoryta_clip_builder* b, kinetoryta_clip** out) {
    return guard([&] {
        KIN_REQUIRE(b != nullptr && out != nullptr, "null argument");
        auto c = b->builder.build();
        if (!c) {
            return fromError(c.error());
        }
        *out = wrapClip(*c);
        return KINETORYTA_OK;
    });
}
void kinetoryta_clip_destroy(kinetoryta_clip* c) {
    delete c;
}
float kinetoryta_clip_duration(const kinetoryta_clip* c) {
    return c != nullptr ? c->clip->duration() : 0.f;
}
const char* kinetoryta_clip_name(const kinetoryta_clip* c) {
    return c != nullptr ? c->name.c_str() : nullptr;
}

// ---- 압축 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_clip_compress(const kinetoryta_clip* clip, const kinetoryta_skeleton* skeleton,
                                           const kinetoryta_compression_settings* settings,
                                           kinetoryta_compressed_clip** out, kinetoryta_compression_stats* outStats) {
    return guard([&] {
        KIN_REQUIRE(clip != nullptr && skeleton != nullptr && out != nullptr, "null argument");
        k::CompressionSettings st;
        kinetoryta_compression_settings d{sizeof(kinetoryta_compression_settings), st.maxPoseError,
                                          st.rotationTolerance, st.translationTolerance};
        KIN_REQUIRE(readDesc(settings, d), "settings.struct_size is 0");
        KIN_REQUIRE(d.max_pose_error > 0.f && d.rotation_tolerance > 0.f && d.translation_tolerance > 0.f,
                    "tolerances must be positive");
        st.maxPoseError = d.max_pose_error;
        st.rotationTolerance = d.rotation_tolerance;
        st.translationTolerance = d.translation_tolerance;
        k::CompressionStats stats;
        auto c = k::CompressedClip::compress(*clip->clip, *skeleton->skeleton, st, &stats);
        if (!c) {
            return fromError(c.error());
        }
        if (outStats != nullptr) {
            KIN_REQUIRE(outStats->struct_size != 0, "out_stats.struct_size is 0");
            kinetoryta_compression_stats s{};
            s.struct_size = sizeof(s);
            s.original_bytes = stats.originalBytes;
            s.compressed_bytes = stats.compressedBytes;
            s.ratio = static_cast<float>(stats.ratio);
            s.max_pose_error = stats.maxPoseError;
            s.threshold_met = stats.thresholdMet ? 1 : 0;
            const usize n = outStats->struct_size < sizeof(s) ? outStats->struct_size : sizeof(s);
            const uint32_t callerSize = outStats->struct_size;
            std::memcpy(outStats, &s, n);
            outStats->struct_size = callerSize;
        }
        *out = new kinetoryta_compressed_clip{*c};
        return KINETORYTA_OK;
    });
}
void kinetoryta_compressed_clip_destroy(kinetoryta_compressed_clip* c) {
    delete c;
}
kinetoryta_result kinetoryta_compressed_clip_sample(const kinetoryta_compressed_clip* c,
                                                    const kinetoryta_skeleton* skeleton, float time,
                                                    kinetoryta_pose* pose) {
    return guard([&] {
        KIN_REQUIRE(c != nullptr && skeleton != nullptr && pose != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(time), "non-finite time");
        KIN_REQUIRE(poseMatches(pose, skeleton), "pose does not match the skeleton");
        const auto binding = c->clip->bind(*skeleton->skeleton); // 호출마다 묶는다 (C ABI 는 단순함 우선)
        c->clip->sample(binding, time, pose->pose);
        return KINETORYTA_OK;
    });
}

// ---- 자세 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_pose_create(const kinetoryta_skeleton* s, kinetoryta_pose** out) {
    return guard([&] {
        KIN_REQUIRE(s != nullptr && out != nullptr, "null argument");
        *out = new kinetoryta_pose{k::Pose(*s->skeleton), {}};
        return KINETORYTA_OK;
    });
}
void kinetoryta_pose_destroy(kinetoryta_pose* p) {
    delete p;
}
kinetoryta_result kinetoryta_pose_reset(kinetoryta_pose* p, const kinetoryta_skeleton* s) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && s != nullptr, "null argument");
        p->pose.setRest(*s->skeleton);
        return KINETORYTA_OK;
    });
}
uint32_t kinetoryta_pose_bone_count(const kinetoryta_pose* p) {
    return p != nullptr ? p->pose.boneCount() : 0u;
}
kinetoryta_result kinetoryta_pose_get_local(const kinetoryta_pose* p, uint32_t bone, kinetoryta_transform* out) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && out != nullptr, "null argument");
        if (bone >= p->pose.boneCount()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "bone index out of range");
        }
        fromTransform(p->pose.local(bone), *out);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_pose_set_local(kinetoryta_pose* p, uint32_t bone, const kinetoryta_transform* t) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && t != nullptr, "null argument");
        if (bone >= p->pose.boneCount()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "bone index out of range");
        }
        KIN_REQUIRE(validTransform(*t), "transform is not finite or has a zero quaternion");
        p->pose.setLocal(bone, toTransform(*t));
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_pose_evaluate(const kinetoryta_pose* p, const kinetoryta_skeleton* s,
                                           kinetoryta_transform* out, uint32_t count) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && s != nullptr && out != nullptr, "null argument");
        KIN_REQUIRE(poseMatches(p, s), "pose does not match the skeleton");
        const k::u32 n = s->skeleton->boneCount();
        if (count < n) {
            return fail(KINETORYTA_ERROR_BUFFER_TOO_SMALL, "out_model needs bone_count entries");
        }
        std::vector<k::Transform> model(n);
        k::computeModelTransforms(*s->skeleton, p->pose, model);
        for (k::u32 i = 0; i < n; ++i) {
            fromTransform(model[i], out[i]);
        }
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_pose_skinning_matrices(const kinetoryta_pose* p, const kinetoryta_skeleton* s,
                                                    float* out, uint32_t count) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && s != nullptr && out != nullptr, "null argument");
        KIN_REQUIRE(poseMatches(p, s), "pose does not match the skeleton");
        const k::u32 n = s->skeleton->boneCount();
        if (count < n) {
            return fail(KINETORYTA_ERROR_BUFFER_TOO_SMALL, "out_matrices needs bone_count * 16 floats");
        }
        std::vector<k::Mat4> model(n), palette(n);
        k::computeModelMatrices(*s->skeleton, p->pose, model);
        k::computeSkinningPalette(*s->skeleton, model, palette);
        for (k::u32 i = 0; i < n; ++i) {
            for (int c = 0; c < 4; ++c) {
                const k::Vec4& col = palette[i].columns[static_cast<usize>(c)];
                out[i * 16 + c * 4 + 0] = col.x;
                out[i * 16 + c * 4 + 1] = col.y;
                out[i * 16 + c * 4 + 2] = col.z;
                out[i * 16 + c * 4 + 3] = col.w;
            }
        }
        return KINETORYTA_OK;
    });
}

// ---- 플레이어 ---------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_player_create(const kinetoryta_skeleton* s, kinetoryta_player** out) {
    return guard([&] {
        KIN_REQUIRE(s != nullptr && out != nullptr, "null argument");
        *out = new kinetoryta_player{k::AnimationPlayer(s->skeleton), k::EventQueue{}};
        return KINETORYTA_OK;
    });
}
void kinetoryta_player_destroy(kinetoryta_player* p) {
    delete p;
}
kinetoryta_result kinetoryta_player_play(kinetoryta_player* p, const kinetoryta_clip* c,
                                         const kinetoryta_play_options* options) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && c != nullptr, "null argument");
        kinetoryta_play_options d{sizeof(kinetoryta_play_options), KINETORYTA_LOOP_CLIP, 0, 1.f, 0.f};
        KIN_REQUIRE(readDesc(options, d), "options.struct_size is 0");
        KIN_REQUIRE(d.loop_mode <= KINETORYTA_LOOP_PING_PONG, "invalid loop_mode");
        KIN_REQUIRE(std::isfinite(d.speed) && std::isfinite(d.start_time), "non-finite option");
        k::PlayOptions o;
        o.useClipLoop = d.loop_mode == KINETORYTA_LOOP_CLIP;
        o.loop = d.loop_mode == KINETORYTA_LOOP_ONCE        ? k::LoopMode::Once
                 : d.loop_mode == KINETORYTA_LOOP_PING_PONG ? k::LoopMode::PingPong
                                                            : k::LoopMode::Loop;
        o.repeatCount = d.repeat_count;
        o.speed = d.speed;
        o.startTime = d.start_time;
        if (auto st = p->player.play(c->clip, o); !st) {
            return fromError(st.error());
        }
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_player_cross_fade(kinetoryta_player* p, const kinetoryta_clip* c, float duration) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && c != nullptr, "null argument");
        KIN_REQUIRE(std::isfinite(duration) && duration >= 0.f, "invalid duration");
        if (auto st = p->player.crossFade(c->clip, duration); !st) {
            return fromError(st.error());
        }
        return KINETORYTA_OK;
    });
}
#define KIN_PLAYER_SIMPLE(fn, expr)                                                                                    \
    kinetoryta_result fn(kinetoryta_player* p) {                                                                       \
        return guard([&] {                                                                                             \
            KIN_REQUIRE(p != nullptr, "player is null");                                                               \
            expr;                                                                                                      \
            return KINETORYTA_OK;                                                                                      \
        });                                                                                                            \
    }
KIN_PLAYER_SIMPLE(kinetoryta_player_stop, p->player.stop())
KIN_PLAYER_SIMPLE(kinetoryta_player_pause, p->player.pause())
KIN_PLAYER_SIMPLE(kinetoryta_player_resume, p->player.resume())
#undef KIN_PLAYER_SIMPLE
kinetoryta_result kinetoryta_player_seek(kinetoryta_player* p, float time) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && std::isfinite(time), "invalid argument");
        p->player.seek(time);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_player_set_speed(kinetoryta_player* p, float speed) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && std::isfinite(speed), "invalid argument");
        p->player.setSpeed(speed);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_player_update(kinetoryta_player* p, float dt) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && std::isfinite(dt) && dt >= 0.f, "invalid argument");
        p->events.clear();
        p->player.update(dt, &p->events);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_player_evaluate(kinetoryta_player* p, kinetoryta_pose* pose) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && pose != nullptr, "null argument");
        KIN_REQUIRE(pose->pose.boneCount() == p->player.skeleton()->boneCount(), "pose does not match the skeleton");
        p->player.evaluate(pose->pose);
        return KINETORYTA_OK;
    });
}
kinetoryta_playback_state kinetoryta_player_state(const kinetoryta_player* p) {
    return p != nullptr ? static_cast<kinetoryta_playback_state>(p->player.state()) : KINETORYTA_STATE_STOPPED;
}
float kinetoryta_player_time(const kinetoryta_player* p) {
    return p != nullptr ? p->player.time() : 0.f;
}
float kinetoryta_player_normalized_time(const kinetoryta_player* p) {
    return p != nullptr ? p->player.normalizedTime() : 0.f;
}
uint32_t kinetoryta_player_event_count(const kinetoryta_player* p) {
    return p != nullptr ? static_cast<uint32_t>(p->events.size()) : 0u;
}
kinetoryta_result kinetoryta_player_get_event(const kinetoryta_player* p, uint32_t index, kinetoryta_event* out) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && out != nullptr, "null argument");
        if (index >= p->events.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "event index out of range");
        }
        fromEvent(p->events.records()[index], *out);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_player_root_motion(const kinetoryta_player* p, float t[3], float r[4]) {
    return guard([&] {
        KIN_REQUIRE(p != nullptr && t != nullptr && r != nullptr, "null argument");
        const k::RootMotionDelta& d = p->player.rootMotionDelta();
        t[0] = d.translation.x;
        t[1] = d.translation.y;
        t[2] = d.translation.z;
        r[0] = d.rotation.x;
        r[1] = d.rotation.y;
        r[2] = d.rotation.z;
        r[3] = d.rotation.w;
        return KINETORYTA_OK;
    });
}

// ---- 트윈 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_tween_create(const kinetoryta_tween_desc* desc, kinetoryta_tween** out) {
    return guard([&] {
        KIN_REQUIRE(desc != nullptr && out != nullptr, "null argument");
        kinetoryta_tween_desc d{};
        d.struct_size = sizeof(d);
        d.components = 1;
        d.duration = 1.f;
        d.loop_mode = KINETORYTA_LOOP_ONCE;
        d.speed = 1.f;
        KIN_REQUIRE(readDesc(desc, d), "desc.struct_size is 0");
        KIN_REQUIRE(d.components >= 1 && d.components <= 4, "components must be 1..4");
        KIN_REQUIRE(finite(d.from, 4) && finite(d.to, 4) && std::isfinite(d.duration) && std::isfinite(d.delay) &&
                        std::isfinite(d.speed),
                    "non-finite tween value");
        KIN_REQUIRE(d.duration >= 0.f && d.delay >= 0.f, "negative duration or delay");
        KIN_REQUIRE(d.easing < static_cast<uint32_t>(k::Easing::Count), "invalid easing");
        KIN_REQUIRE(d.loop_mode <= KINETORYTA_LOOP_PING_PONG, "invalid loop_mode");
        auto* t = new kinetoryta_tween{};
        k::Vec4 from{}, to{};
        for (uint32_t i = 0; i < 4; ++i) {
            const float a = i < d.components ? d.from[i] : 0.f;
            const float b = i < d.components ? d.to[i] : 0.f;
            (&from.x)[i] = a;
            (&to.x)[i] = b;
        }
        t->tween.from(from).to(to).duration(d.duration).delay(d.delay).ease(static_cast<k::Easing>(d.easing));
        if (d.loop_mode == KINETORYTA_LOOP_REPEAT) {
            t->tween.loop(d.repeat_count);
        } else if (d.loop_mode == KINETORYTA_LOOP_PING_PONG) {
            t->tween.pingPong(d.repeat_count);
        }
        if (d.speed != 0.f) {
            t->tween.speed(d.speed);
        }
        t->tween.onUpdate([t](const k::Vec4& v) { t->value = v; });
        t->value = from;
        t->tween.play();
        *out = t;
        return KINETORYTA_OK;
    });
}
void kinetoryta_tween_destroy(kinetoryta_tween* t) {
    delete t;
}
kinetoryta_result kinetoryta_tween_update(kinetoryta_tween* t, float dt, kinetoryta_bool* finished) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr && std::isfinite(dt) && dt >= 0.f, "invalid argument");
        const bool done = t->tween.update(dt);
        if (finished != nullptr) {
            *finished = done ? 1 : 0;
        }
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_tween_value(const kinetoryta_tween* t, float out[4]) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr && out != nullptr, "null argument");
        out[0] = t->value.x;
        out[1] = t->value.y;
        out[2] = t->value.z;
        out[3] = t->value.w;
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_tween_pause(kinetoryta_tween* t) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr, "tween is null");
        t->tween.pause();
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_tween_resume(kinetoryta_tween* t) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr, "tween is null");
        t->tween.resume();
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_tween_restart(kinetoryta_tween* t) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr, "tween is null");
        t->tween.restart();
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_tween_seek(kinetoryta_tween* t, float time) {
    return guard([&] {
        KIN_REQUIRE(t != nullptr && std::isfinite(time), "invalid argument");
        t->tween.seek(time);
        return KINETORYTA_OK;
    });
}
float kinetoryta_ease(uint32_t easing, float t) {
    if (easing >= static_cast<uint32_t>(k::Easing::Count) || !std::isfinite(t)) {
        return t;
    }
    return k::Ease(static_cast<k::Easing>(easing))(t);
}

// ---- 역운동학 ---------------------------------------------------------------------------------------------------

kinetoryta_result kinetoryta_ik_solve_two_bone(const kinetoryta_skeleton* s, kinetoryta_pose* pose, uint32_t upper,
                                               uint32_t mid, uint32_t end, const float target[3], const float pole[3],
                                               float weight, kinetoryta_ik_result* out) {
    return guard([&] {
        KIN_REQUIRE(s != nullptr && pose != nullptr && target != nullptr, "null argument");
        KIN_REQUIRE(poseMatches(pose, s), "pose does not match the skeleton");
        const k::Skeleton& sk = *s->skeleton;
        if (upper >= sk.boneCount() || mid >= sk.boneCount() || end >= sk.boneCount()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "bone index out of range");
        }
        KIN_REQUIRE(sk.parent(mid) == upper && sk.parent(end) == mid, "upper -> mid -> end must be parent links");
        KIN_REQUIRE(finite(target, 3) && (pole == nullptr || finite(pole, 3)) && std::isfinite(weight),
                    "non-finite input");
        const k::Vec3 p = pole != nullptr ? k::Vec3{pole[0], pole[1], pole[2]} : k::Vec3{};
        const k::IkResult r = k::solveTwoBone(sk, pose->pose, upper, mid, end, {target[0], target[1], target[2]}, p,
                                              pole != nullptr, weight);
        fromIk(r, out);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_ik_solve(const kinetoryta_skeleton* s, kinetoryta_pose* pose,
                                      kinetoryta_ik_algorithm algorithm, uint32_t root, uint32_t tip,
                                      const float target[3], const kinetoryta_ik_settings* settings,
                                      kinetoryta_ik_result* out) {
    return guard([&] {
        KIN_REQUIRE(s != nullptr && pose != nullptr && target != nullptr, "null argument");
        KIN_REQUIRE(poseMatches(pose, s), "pose does not match the skeleton");
        KIN_REQUIRE(static_cast<uint32_t>(algorithm) <= KINETORYTA_IK_JACOBIAN_DLS, "invalid algorithm");
        KIN_REQUIRE(finite(target, 3), "non-finite target");
        k::IkSettings st;
        kinetoryta_ik_settings d{sizeof(kinetoryta_ik_settings), st.maxIterations, st.tolerance, st.weight};
        KIN_REQUIRE(readDesc(settings, d), "settings.struct_size is 0");
        KIN_REQUIRE(d.tolerance > 0.f && std::isfinite(d.weight) && d.max_iterations <= 100000, "invalid settings");
        st.maxIterations = d.max_iterations;
        st.tolerance = d.tolerance;
        st.weight = d.weight;
        auto chain = k::makeIkChain(*s->skeleton, root, tip);
        if (!chain) {
            return fromError(chain.error());
        }
        const k::IkResult r = k::solveIk(static_cast<k::IkAlgorithm>(algorithm), *s->skeleton, pose->pose, *chain,
                                         {target[0], target[1], target[2]}, st);
        fromIk(r, out);
        return KINETORYTA_OK;
    });
}

// ---- 문서 -------------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_document_create(kinetoryta_document** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr, "out_document is null");
        *out = new kinetoryta_document{};
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_read(const void* bytes, size_t size, kinetoryta_document** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr && (bytes != nullptr || size == 0), "null argument");
        auto d = k::readDocument(std::span<const k::u8>(static_cast<const k::u8*>(bytes), size));
        if (!d) {
            return fromError(d.error());
        }
        *out = new kinetoryta_document{std::move(*d)};
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_load(const char* path, kinetoryta_document** out) {
    return guard([&] {
        KIN_REQUIRE(out != nullptr && path != nullptr, "null argument");
        const std::u8string p(reinterpret_cast<const char8_t*>(path));
        auto d = k::loadDocument(std::filesystem::path(p));
        if (!d) {
            return fromError(d.error());
        }
        *out = new kinetoryta_document{std::move(*d)};
        return KINETORYTA_OK;
    });
}
void kinetoryta_document_destroy(kinetoryta_document* d) {
    delete d;
}
kinetoryta_result kinetoryta_document_add_skeleton(kinetoryta_document* d, const kinetoryta_skeleton* s) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && s != nullptr, "null argument");
        d->doc.skeletons.push_back(s->skeleton);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_add_clip(kinetoryta_document* d, const kinetoryta_clip* c) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && c != nullptr, "null argument");
        d->doc.clips.push_back(c->clip);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_add_compressed_clip(kinetoryta_document* d, const kinetoryta_compressed_clip* c) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && c != nullptr, "null argument");
        d->doc.compressedClips.push_back(c->clip);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_write(const kinetoryta_document* d, void* buffer, size_t capacity,
                                            size_t* outSize) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && outSize != nullptr, "null argument");
        auto bytes = k::writeDocument(d->doc);
        if (!bytes) {
            return fromError(bytes.error());
        }
        *outSize = bytes->size();
        if (buffer == nullptr) {
            return KINETORYTA_OK;
        }
        if (capacity < bytes->size()) {
            return fail(KINETORYTA_ERROR_BUFFER_TOO_SMALL, "buffer is smaller than the document");
        }
        std::memcpy(buffer, bytes->data(), bytes->size());
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_save(const kinetoryta_document* d, const char* path) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && path != nullptr, "null argument");
        const std::u8string p(reinterpret_cast<const char8_t*>(path));
        if (auto st = k::saveDocument(std::filesystem::path(p), d->doc); !st) {
            return fromError(st.error());
        }
        return KINETORYTA_OK;
    });
}
uint32_t kinetoryta_document_skeleton_count(const kinetoryta_document* d) {
    return d != nullptr ? static_cast<uint32_t>(d->doc.skeletons.size()) : 0u;
}
uint32_t kinetoryta_document_clip_count(const kinetoryta_document* d) {
    return d != nullptr ? static_cast<uint32_t>(d->doc.clips.size()) : 0u;
}
uint32_t kinetoryta_document_compressed_clip_count(const kinetoryta_document* d) {
    return d != nullptr ? static_cast<uint32_t>(d->doc.compressedClips.size()) : 0u;
}
uint32_t kinetoryta_document_graph_count(const kinetoryta_document* d) {
    return d != nullptr ? static_cast<uint32_t>(d->doc.graphs.size()) : 0u;
}
kinetoryta_result kinetoryta_document_get_skeleton(const kinetoryta_document* d, uint32_t i, kinetoryta_skeleton** out) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && out != nullptr, "null argument");
        if (i >= d->doc.skeletons.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "skeleton index out of range");
        }
        *out = wrapSkeleton(d->doc.skeletons[i]);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_get_clip(const kinetoryta_document* d, uint32_t i, kinetoryta_clip** out) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && out != nullptr, "null argument");
        if (i >= d->doc.clips.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "clip index out of range");
        }
        *out = wrapClip(d->doc.clips[i]);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_document_get_compressed_clip(const kinetoryta_document* d, uint32_t i,
                                                          kinetoryta_compressed_clip** out) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && out != nullptr, "null argument");
        if (i >= d->doc.compressedClips.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "compressed clip index out of range");
        }
        *out = new kinetoryta_compressed_clip{d->doc.compressedClips[i]};
        return KINETORYTA_OK;
    });
}

// ---- 그래프 -----------------------------------------------------------------------------------------------------
kinetoryta_result kinetoryta_graph_create(const kinetoryta_document* d, uint32_t index, const kinetoryta_skeleton* s,
                                          kinetoryta_graph** out) {
    return guard([&] {
        KIN_REQUIRE(d != nullptr && s != nullptr && out != nullptr, "null argument");
        if (index >= d->doc.graphs.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "graph index out of range");
        }
        const k::GraphDef& def = d->doc.graphs[index];
        auto missing = [](const auto& v) {
            return std::any_of(v.begin(), v.end(), [](const auto& x) { return !x; });
        };
        if (missing(def.resources.procedurals) || missing(def.resources.customNodes) ||
            missing(def.resources.retargeters)) {
            return fail(KINETORYTA_ERROR_UNSUPPORTED,
                        "graph needs function resources (procedural/custom/retarget) that the C ABI cannot provide");
        }
        auto g = k::compileGraph(def, s->skeleton);
        if (!g) {
            return fromError(g.error());
        }
        *out = new kinetoryta_graph{std::make_unique<k::GraphInstance>(*g), k::EventQueue{}};
        return KINETORYTA_OK;
    });
}
void kinetoryta_graph_destroy(kinetoryta_graph* g) {
    delete g;
}
kinetoryta_result kinetoryta_graph_set_float(kinetoryta_graph* g, const char* name, float v) {
    if (!std::isfinite(v)) {
        return fail(KINETORYTA_ERROR_INVALID_ARGUMENT, "non-finite value");
    }
    return setParam(g, name, [&](k::ParameterSet& p, std::string_view n) { return p.setFloat(n, v); });
}
kinetoryta_result kinetoryta_graph_set_int(kinetoryta_graph* g, const char* name, int32_t v) {
    return setParam(g, name, [&](k::ParameterSet& p, std::string_view n) { return p.setInt(n, v); });
}
kinetoryta_result kinetoryta_graph_set_bool(kinetoryta_graph* g, const char* name, kinetoryta_bool v) {
    return setParam(g, name, [&](k::ParameterSet& p, std::string_view n) { return p.setBool(n, v != 0); });
}
kinetoryta_result kinetoryta_graph_set_trigger(kinetoryta_graph* g, const char* name) {
    return setParam(g, name, [&](k::ParameterSet& p, std::string_view n) { return p.setTrigger(n); });
}
kinetoryta_result kinetoryta_graph_set_vector(kinetoryta_graph* g, const char* name, const float v[3]) {
    if (v == nullptr || !finite(v, 3)) {
        return fail(KINETORYTA_ERROR_INVALID_ARGUMENT, "null or non-finite vector");
    }
    return setParam(g, name, [&](k::ParameterSet& p, std::string_view n) { return p.setVector(n, {v[0], v[1], v[2]}); });
}
kinetoryta_result kinetoryta_graph_update(kinetoryta_graph* g, float dt) {
    return guard([&] {
        KIN_REQUIRE(g != nullptr && std::isfinite(dt) && dt >= 0.f, "invalid argument");
        g->events.clear();
        g->instance->update(dt, &g->events);
        return KINETORYTA_OK;
    });
}
kinetoryta_result kinetoryta_graph_evaluate(kinetoryta_graph* g, kinetoryta_pose* pose) {
    return guard([&] {
        KIN_REQUIRE(g != nullptr && pose != nullptr, "null argument");
        KIN_REQUIRE(pose->pose.boneCount() == g->instance->graph().skeleton()->boneCount(),
                    "pose does not match the graph skeleton");
        g->instance->evaluate(pose->pose);
        return KINETORYTA_OK;
    });
}
uint32_t kinetoryta_graph_event_count(const kinetoryta_graph* g) {
    return g != nullptr ? static_cast<uint32_t>(g->events.size()) : 0u;
}
kinetoryta_result kinetoryta_graph_get_event(const kinetoryta_graph* g, uint32_t index, kinetoryta_event* out) {
    return guard([&] {
        KIN_REQUIRE(g != nullptr && out != nullptr, "null argument");
        if (index >= g->events.size()) {
            return fail(KINETORYTA_ERROR_OUT_OF_RANGE, "event index out of range");
        }
        fromEvent(g->events.records()[index], *out);
        return KINETORYTA_OK;
    });
}

} // extern "C"
