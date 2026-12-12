// libFuzzer 대상: .knta 문서 읽기 (신뢰할 수 없는 외부 파일). 성공하면 읽은 내용으로 다시 쓰고 다시 읽어 본다.
//   clang:  -fsanitize=fuzzer,address,undefined      MSVC: /fsanitize=fuzzer /fsanitize=address
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include <kinetoryta/serialization/Document.hpp>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    using namespace kinetoryta;
    ReadOptions opt;
    opt.verifyCrc = (size > 0 && (data[0] & 1u) != 0); // 절반은 CRC 를 끄고 구조 해석까지 들어간다
    auto doc = readDocument(std::span<const u8>(data, size), opt);
    if (doc) {
        auto again = writeDocument(*doc);
        if (again) {
            auto back = readDocument(*again);
            if (!back) {
                std::abort(); // 쓴 것을 다시 못 읽으면 버그
            }
        }
    }
    return 0;
}
