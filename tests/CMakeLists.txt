# Kinetoryta 시험. 모듈마다 실행 파일 하나 (켜진 모듈만). doctest — tests/third_party/doctest
#
#   ctest --preset windows-msvc-debug               # 전체
#   ctest --preset windows-msvc-debug -R Skeletal   # 한 모듈

add_library(KinetorytaTestMain OBJECT main.cpp)
target_include_directories(KinetorytaTestMain PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/third_party)
target_compile_features(KinetorytaTestMain PUBLIC cxx_std_23)
# string_view · 스마트 포인터 출력에 <ostream> 이 필요하다
target_compile_definitions(KinetorytaTestMain PUBLIC DOCTEST_CONFIG_USE_STD_HEADERS)

# kinetoryta_add_test(<이름> MODULES <모듈...> SOURCES <파일...>)
function(kinetoryta_add_test name)
    cmake_parse_arguments(T "" "" "MODULES;SOURCES" ${ARGN})
    foreach(m IN LISTS T_MODULES)
        if(NOT TARGET Kinetoryta${m})
            message(STATUS "Kinetoryta test ${name}: skipped (module ${m} disabled)")
            return()
        endif()
    endforeach()
    add_executable(kinetoryta_test_${name} ${T_SOURCES} $<TARGET_OBJECTS:KinetorytaTestMain>)
    target_include_directories(kinetoryta_test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party
                                                               ${PROJECT_SOURCE_DIR}/src)
    foreach(m IN LISTS T_MODULES)
        target_link_libraries(kinetoryta_test_${name} PRIVATE Kinetoryta::${m})
    endforeach()
    target_link_libraries(kinetoryta_test_${name} PRIVATE kinetoryta_warnings)
    target_compile_definitions(kinetoryta_test_${name} PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
    add_test(NAME ${name} COMMAND kinetoryta_test_${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit")
endfunction()

kinetoryta_add_test(Core MODULES Core SOURCES test_math.cpp test_curve.cpp test_time_events.cpp test_simd.cpp)
kinetoryta_add_test(Tween MODULES Tween SOURCES test_tween.cpp test_v0_2.cpp)
kinetoryta_add_test(Skeletal MODULES Skeletal SOURCES test_skeleton.cpp test_player.cpp test_blend.cpp
                    test_skinning.cpp test_retarget.cpp)
kinetoryta_add_test(Timeline MODULES Timeline SOURCES test_timeline.cpp)
kinetoryta_add_test(Sprite MODULES Sprite SOURCES test_sprite.cpp)
kinetoryta_add_test(Kinematics MODULES Kinematics SOURCES test_kinematics.cpp test_constraint.cpp test_procedural.cpp)
kinetoryta_add_test(Graph MODULES Graph SOURCES test_state_machine.cpp test_graph.cpp)
kinetoryta_add_test(Compression MODULES Compression SOURCES test_compression.cpp)
kinetoryta_add_test(Serialization MODULES Serialization SOURCES test_serialization.cpp)
if(TARGET KinetorytaFFI)
    enable_language(C) # test_ffi.c: 헤더가 순수 C 로 컴파일되는지
endif()
kinetoryta_add_test(Ffi MODULES FFI SOURCES test_ffi.c test_ffi_cpp.cpp)
kinetoryta_add_test(Integration MODULES Skeletal Kinematics SOURCES test_multithread.cpp)

# 공개 헤더 자기 완결성: 헤더마다 그 헤더 하나만 포함하는 TU 를 컴파일한다 (포함 순서에 따라 ABI 이름공간이
# 달라지는 문제 같은 것을 잡는다). 켜진 모듈의 헤더만.
set(_hdr_sources "")
foreach(m IN LISTS KINETORYTA_ENABLED_MODULES)
    foreach(d IN LISTS KINETORYTA_MODULE_${m}_DIRS)
        file(GLOB _hdrs RELATIVE ${PROJECT_SOURCE_DIR}/include ${PROJECT_SOURCE_DIR}/include/kinetoryta/${d}/*.hpp)
        foreach(h IN LISTS _hdrs)
            string(MAKE_C_IDENTIFIER "${h}" _id)
            set(_f ${CMAKE_CURRENT_BINARY_DIR}/header_check/${_id}.cpp)
            file(CONFIGURE OUTPUT ${_f} CONTENT "#include <${h}>\n#include <${h}>\n#ifndef KINETORYTA_ABI_NAMESPACE\n#error ${h} uses the ABI namespace without including Version.hpp\n#endif\n" @ONLY)
            list(APPEND _hdr_sources ${_f})
        endforeach()
    endforeach()
endforeach()
add_library(kinetoryta_header_check OBJECT ${_hdr_sources})
foreach(m IN LISTS KINETORYTA_ENABLED_MODULES)
    if(TARGET Kinetoryta${m})
        target_link_libraries(kinetoryta_header_check PRIVATE Kinetoryta::${m})
    endif()
endforeach()
target_link_libraries(kinetoryta_header_check PRIVATE kinetoryta_warnings)

# 모듈 의존 · 순환 검사 (소스 #include ↔ cmake/KinetorytaModules.cmake 표)
add_test(NAME ModuleDependencies COMMAND ${CMAKE_COMMAND} -P "${PROJECT_SOURCE_DIR}/tools/check_module_deps.cmake")
set_tests_properties(ModuleDependencies PROPERTIES LABELS "static")

# libFuzzer 대상 (KINETORYTA_BUILD_FUZZERS=ON, Clang 또는 MSVC). CI 의 fuzz 작업이 정해진 시간 동안 돌린다.
option(KINETORYTA_BUILD_FUZZERS "Build libFuzzer targets" OFF)
if(KINETORYTA_BUILD_FUZZERS AND TARGET KinetorytaSerialization)
    add_executable(kinetoryta_fuzz_document fuzz/fuzz_document.cpp)
    target_link_libraries(kinetoryta_fuzz_document PRIVATE Kinetoryta::Serialization kinetoryta_warnings)
    if(MSVC)
        target_compile_options(kinetoryta_fuzz_document PRIVATE /fsanitize=fuzzer /fsanitize=address)
        target_link_options(kinetoryta_fuzz_document PRIVATE /INCREMENTAL:NO)
    else()
        target_compile_options(kinetoryta_fuzz_document PRIVATE -fsanitize=fuzzer,address,undefined)
        target_link_options(kinetoryta_fuzz_document PRIVATE -fsanitize=fuzzer,address,undefined)
    endif()
    # 짧은 회귀 실행 (ctest): 2 000 회
    add_test(NAME FuzzDocumentSmoke COMMAND kinetoryta_fuzz_document -runs=2000 -seed=1)
    set_tests_properties(FuzzDocumentSmoke PROPERTIES LABELS "fuzz")
endif()
