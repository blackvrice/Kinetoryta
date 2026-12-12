# 컴파일러 설정 — Axiontela · Sonoryta 와 같은 기준 (C++23 · 경고 · 런타임 · 새니타이저).
if(NOT CMAKE_CXX_STANDARD)
    set(CMAKE_CXX_STANDARD 23)
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
set(CMAKE_DEBUG_POSTFIX d)

# Axiontela 패키지와 같은 MSVC 런타임 (/MD) — 섞으면 링크가 깨진다
option(KINETORYTA_MSVC_STATIC_RUNTIME "Use the static MSVC runtime (/MT) — Axiontela must match" OFF)
if(KINETORYTA_MSVC_STATIC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# 모든 코드는 PIC — 정적 C++ 라이브러리를 공유 C ABI 라이브러리 (kinetoryta_c) 에 넣는다.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(BUILD_SHARED_LIBS)
    # 공개 헤더에 export 매크로가 없다 (Axiontela 와 같은 방식). 전역 데이터를 공개 헤더에 두지 않는다.
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    # 실행 파일 · DLL 을 한 폴더에 — 시험이 DLL 을 찾게 한다
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/bin")
endif()

add_library(kinetoryta_warnings INTERFACE)
if(MSVC)
    target_compile_options(kinetoryta_warnings INTERFACE /W4 /Zc:preprocessor /utf-8
        $<$<COMPILE_LANGUAGE:CXX>:/permissive- /Zc:__cplusplus>)
    if(KINETORYTA_WARNINGS_AS_ERRORS)
        target_compile_options(kinetoryta_warnings INTERFACE /WX)
    endif()
else()
    target_compile_options(kinetoryta_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
        -Wsign-conversion $<$<COMPILE_LANGUAGE:CXX>:-Wnon-virtual-dtor -Wold-style-cast -Woverloaded-virtual>)
    if(KINETORYTA_WARNINGS_AS_ERRORS)
        target_compile_options(kinetoryta_warnings INTERFACE -Werror)
    endif()
endif()
if(MSVC)
    add_compile_options(/utf-8)
endif()

if(KINETORYTA_ENABLE_SANITIZERS AND KINETORYTA_ENABLE_TSAN)
    message(FATAL_ERROR "Kinetoryta: ASan/UBSan and TSan cannot be combined")
endif()
if(KINETORYTA_ENABLE_SANITIZERS)
    if(MSVC)
        add_compile_options(/fsanitize=address)
        # 미리 빌드된 Axiontela 패키지 (ASan 아님) 와 링크하려면 컨테이너 주석을 꺼야 한다 (LNK2038 annotate_*).
        add_compile_definitions(_DISABLE_VECTOR_ANNOTATION _DISABLE_STRING_ANNOTATION)
    else()
        add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()
if(KINETORYTA_ENABLE_TSAN)
    add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
    add_link_options(-fsanitize=thread)
endif()

# --- SIMD 경로 -----------------------------------------------------------------
# 스칼라 경로는 항상 있다. 그 밖의 경로는 이 아키텍처에서 컴파일만 하고, 실행 여부는 런타임 CPU 검사가 정한다
# (src/core/CpuFeatures.cpp). AVX2 번역 단위만 /arch:AVX2 (-mavx2 -mfma) 로 컴파일한다 — 다른 코드에 AVX 명령이
# 섞이지 않는다.
set(_kinetoryta_proc "${CMAKE_SYSTEM_PROCESSOR}")
if(APPLE AND CMAKE_OSX_ARCHITECTURES)
    list(LENGTH CMAKE_OSX_ARCHITECTURES _kinetoryta_narch)
    if(_kinetoryta_narch GREATER 1)
        message(FATAL_ERROR "Kinetoryta: universal (multi-arch) builds are not supported — build arm64 and x86_64 separately")
    endif()
    set(_kinetoryta_proc "${CMAKE_OSX_ARCHITECTURES}")
endif()
string(TOLOWER "${_kinetoryta_proc}" _kinetoryta_proc)
if(_kinetoryta_proc MATCHES "^(amd64|x86_64|x64)$")
    set(KINETORYTA_ARCH x64)
elseif(_kinetoryta_proc MATCHES "^(arm64|aarch64)$")
    set(KINETORYTA_ARCH arm64)
else()
    set(KINETORYTA_ARCH "${_kinetoryta_proc}")
endif()

set(KINETORYTA_SIMD_PATHS scalar)
if(KINETORYTA_ENABLE_SIMD)
    if(KINETORYTA_ARCH STREQUAL "x64")
        list(APPEND KINETORYTA_SIMD_PATHS sse2 avx2)
    elseif(KINETORYTA_ARCH STREQUAL "arm64")
        list(APPEND KINETORYTA_SIMD_PATHS neon)
    endif()
endif()

# AVX2 번역 단위에 필요한 플래그
function(kinetoryta_avx2_source file)
    if(MSVC)
        set_source_files_properties(${file} PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(${file} PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
endfunction()
