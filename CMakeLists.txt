cmake_minimum_required(VERSION 3.28)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" _kinetoryta_version LIMIT_COUNT 1)
project(Kinetoryta VERSION ${_kinetoryta_version} DESCRIPTION "Cross-platform animation SDK" LANGUAGES CXX)

# Kinetoryta — 독립 C++23 애니메이션 SDK. docs/ARCHITECTURE.md
#
# 타깃 (모듈 그래프의 단일 진실원: cmake/KinetorytaModules.cmake)
#   Kinetoryta::Core           math · time · curve · event · core(실행기 · SIMD 선택 · 수명 토큰) · diagnostics
#   Kinetoryta::Tween          속성 Tween · Spring · GUI Transition/Keyframe 애니메이션        (Core)
#   Kinetoryta::Timeline       편집 데이터 + 컴파일된 런타임 타임라인                            (Core)
#   Kinetoryta::Sprite         2D 프레임 · 스프라이트 시트 애니메이션                             (Core)
#   Kinetoryta::Skeletal       Skeleton · Pose · Clip · Player · Blend · Skinning · Morph ·
#                              Root Motion · Retargeting · Recording · LOD · Batch               (Core)
#   Kinetoryta::Kinematics     FK · IK · Constraint · Procedural                                 (Skeletal)
#   Kinetoryta::Graph          State Machine · Animation Graph                                   (Skeletal, Kinematics)
#   Kinetoryta::Compression    클립 압축 · 오차 측정                                              (Skeletal)
#   Kinetoryta::Serialization  네이티브 바이너리 형식 (.knta)                                     (Skeletal, Compression, Graph)
#   Kinetoryta::FFI            C ABI (kinetoryta_*) — 공유 라이브러리 kinetoryta_c               (전부)
#   Kinetoryta::Kinetoryta     켜진 모든 C++ 모듈
#
# Axiontela 는 필수 의존성 (Base · Math · Task) — cmake/AxiontelaDependency.cmake (PACKAGE 기본 · SYSTEM · SOURCE).

set(KINETORYTA_IS_TOP_LEVEL ${PROJECT_IS_TOP_LEVEL})
option(KINETORYTA_BUILD_TESTS "Build Kinetoryta tests" ${KINETORYTA_IS_TOP_LEVEL})
option(KINETORYTA_BUILD_EXAMPLES "Build Kinetoryta examples" ${KINETORYTA_IS_TOP_LEVEL})
option(KINETORYTA_BUILD_BENCHMARKS "Build Kinetoryta benchmarks" ${KINETORYTA_IS_TOP_LEVEL})
option(KINETORYTA_BUILD_INTEGRATIONS "Build optional SDK integrations whose SDK is found" ${KINETORYTA_IS_TOP_LEVEL})
option(KINETORYTA_INSTALL "Generate install rules" ON)
option(KINETORYTA_WARNINGS_AS_ERRORS "Treat warnings as errors" OFF)
option(KINETORYTA_ENABLE_SANITIZERS "ASan (+UBSan on GCC/Clang)" OFF)
option(KINETORYTA_ENABLE_TSAN "ThreadSanitizer (GCC/Clang)" OFF)
option(KINETORYTA_ENABLE_SIMD "Build SIMD kernels (runtime dispatch, scalar fallback always present)" ON)
set(KINETORYTA_AXIONTELA_MODE "PACKAGE" CACHE STRING "Axiontela dependency mode: PACKAGE | SYSTEM | SOURCE")
set(KINETORYTA_AXIONTELA_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../Axiontela" CACHE PATH "Axiontela checkout (SOURCE mode)")

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/KinetorytaCompilerSettings.cmake)
include(cmake/AxiontelaDependency.cmake)
include(cmake/KinetorytaModules.cmake)

find_package(Threads REQUIRED)
axiontela_dependency(
    MODE ${KINETORYTA_AXIONTELA_MODE}
    LOCKFILE "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    SOURCE_DIR "${KINETORYTA_AXIONTELA_SOURCE_DIR}"
    COMPONENTS Base Math Task)

# --- 버전 헤더 ---------------------------------------------------------------
set(KINETORYTA_GENERATED_INCLUDE_DIR "${PROJECT_BINARY_DIR}/generated/include")
if(NOT DEFINED KINETORYTA_GIT_COMMIT)
    find_package(Git QUIET)
    set(KINETORYTA_GIT_COMMIT "unknown")
    if(GIT_FOUND AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse HEAD WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE KINETORYTA_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(NOT KINETORYTA_GIT_COMMIT)
            set(KINETORYTA_GIT_COMMIT "unknown")
        endif()
    endif()
endif()
configure_file(cmake/Version.hpp.in "${KINETORYTA_GENERATED_INCLUDE_DIR}/kinetoryta/core/Version.hpp" @ONLY)

# --- 모듈 ------------------------------------------------------------------------
kinetoryta_resolve_modules()
kinetoryta_add_modules()

message(STATUS "Kinetoryta ${PROJECT_VERSION}: modules = ${KINETORYTA_ENABLED_MODULES}; SIMD = ${KINETORYTA_SIMD_PATHS}")

if(KINETORYTA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
if(KINETORYTA_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(KINETORYTA_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif()
if(KINETORYTA_BUILD_INTEGRATIONS)
    add_subdirectory(integrations)
endif()
if(KINETORYTA_INSTALL)
    include(cmake/KinetorytaInstall.cmake)
endif()
