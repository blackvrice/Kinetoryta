// C ABI 시험 드라이버 — C 헤더만 쓴다 (C++ 소비자도 C ABI 만으로 동작하는지).
#include <doctest/doctest.h>

#include <cstddef>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <kinetoryta/ffi/kinetoryta.h>

extern "C" int kinetoryta_test_c_api(char* msg, size_t cap);

TEST_CASE("FFI: C smoke test (compiled as C)") {
    char msg[512];
    const int r = kinetoryta_test_c_api(msg, sizeof msg);
    INFO(msg);
    CHECK(r == 0);
}

TEST_CASE("FFI: struct_size versioning accepts older and rejects zero") {
    // 옛 크기 (앞 칸만) 의 tween_desc: duration 까지만 아는 호출자
    kinetoryta_tween_desc d{};
    d.struct_size = static_cast<uint32_t>(offsetof(kinetoryta_tween_desc, delay));
    d.components = 1;
    d.to[0] = 2.f;
    d.duration = 1.f;
    d.easing = 99; // 크기 밖이라 무시된다
    kinetoryta_tween* t = nullptr;
    REQUIRE(kinetoryta_tween_create(&d, &t) == KINETORYTA_OK);
    float v[4];
    REQUIRE(kinetoryta_tween_update(t, 0.5f, nullptr) == KINETORYTA_OK);
    REQUIRE(kinetoryta_tween_value(t, v) == KINETORYTA_OK);
    CHECK(v[0] == doctest::Approx(1.f)); // Linear (기본)
    kinetoryta_tween_destroy(t);

    d.struct_size = 0;
    t = nullptr;
    CHECK(kinetoryta_tween_create(&d, &t) == KINETORYTA_ERROR_INVALID_ARGUMENT);
    CHECK(t == nullptr);
}

TEST_CASE("FFI: errors are reported per thread and never throw") {
    kinetoryta_skeleton_builder* b = nullptr;
    REQUIRE(kinetoryta_skeleton_builder_create(nullptr, &b) == KINETORYTA_OK);
    REQUIRE(kinetoryta_skeleton_builder_add_bone(b, "a", nullptr, nullptr) == KINETORYTA_OK);
    REQUIRE(kinetoryta_skeleton_builder_add_bone(b, "a", nullptr, nullptr) == KINETORYTA_OK); // 중복 이름
    kinetoryta_skeleton* s = nullptr;
    const kinetoryta_result r = kinetoryta_skeleton_builder_build(b, &s);
    CHECK(r == KINETORYTA_ERROR_VALIDATION_FAILED);
    CHECK(s == nullptr);
    CHECK(std::strlen(kinetoryta_last_error()) > 0);
    CHECK(std::string(kinetoryta_result_string(r)) == "validation failed");
    kinetoryta_transform nan{};
    nan.rotation[3] = 1.f;
    nan.translation[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(kinetoryta_skeleton_builder_add_bone(b, "x", nullptr, &nan) == KINETORYTA_ERROR_INVALID_ARGUMENT);
    kinetoryta_skeleton_builder_destroy(b);

    std::vector<uint8_t> junk(200, 0xAB);
    kinetoryta_document* d = nullptr;
    CHECK(kinetoryta_document_read(junk.data(), junk.size(), &d) == KINETORYTA_ERROR_PARSE);
    CHECK(d == nullptr);
    CHECK(kinetoryta_document_load("does/not/exist.knta", &d) == KINETORYTA_ERROR_IO);
}

TEST_CASE("FFI: version and SIMD info") {
    CHECK(kinetoryta_abi_version() == KINETORYTA_C_ABI_VERSION);
    const std::string simd = kinetoryta_simd_path();
    CHECK((simd == "scalar" || simd == "sse2" || simd == "avx2" || simd == "neon"));
    MESSAGE("SIMD path " << simd << ", SDK " << std::string(kinetoryta_version_string()));
}
