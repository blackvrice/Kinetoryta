# 22. Binary Package Consumer — Kinetoryta 소스 없이 설치된 바이너리 패키지만으로 빌드하는 독립 프로젝트.
#
#   cmake -S examples/22_package_consumer -B build/consumer -DCMAKE_PREFIX_PATH=<kinetoryta-설치-경로>
#   cmake --build build/consumer && ctest --test-dir build/consumer
#
# tools/test_consumer.cmake 가 설치 → 이 프로젝트 configure · build · 실행을 자동으로 한다.
cmake_minimum_required(VERSION 3.28)
project(KinetorytaConsumer LANGUAGES C CXX)

find_package(Kinetoryta 0.1 CONFIG REQUIRED COMPONENTS Core Tween Skeletal)
message(STATUS "Kinetoryta ${Kinetoryta_VERSION}: modules ${Kinetoryta_MODULES}, SIMD ${Kinetoryta_SIMD_PATHS}")

add_executable(consumer_cpp main.cpp)
target_link_libraries(consumer_cpp PRIVATE Kinetoryta::Kinetoryta)

enable_testing()
add_test(NAME consumer_cpp COMMAND consumer_cpp)

if(TARGET Kinetoryta::FFI)
    add_executable(consumer_c main.c)
    target_link_libraries(consumer_c PRIVATE Kinetoryta::FFI)
    # 공유 C ABI 라이브러리를 실행 파일 옆에 (Windows 는 PATH 대신 같은 폴더에서 DLL 을 찾는다)
    get_target_property(_kin_ffi_type Kinetoryta::FFI TYPE)
    if(WIN32 AND _kin_ffi_type STREQUAL "SHARED_LIBRARY")
        add_custom_command(TARGET consumer_c POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:Kinetoryta::FFI> $<TARGET_FILE_DIR:consumer_c>)
    endif()
    add_test(NAME consumer_c COMMAND consumer_c)
endif()
if(BUILD_SHARED_LIBS OR Kinetoryta_SHARED_CXX)
    if(WIN32)
        add_custom_command(TARGET consumer_cpp POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:consumer_cpp> $<TARGET_FILE_DIR:consumer_cpp>
            COMMAND_EXPAND_LISTS)
    endif()
endif()
