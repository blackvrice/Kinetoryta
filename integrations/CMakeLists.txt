# 선택적 SDK 통합 (Adapter). 핵심 라이브러리는 이 디렉터리를 모른다 — 방향은 항상 integration → Kinetoryta · SDK.
# 어댑터끼리 서로 포함하지 않는다 (tools/check_module_deps.cmake 가 검사).
#
#   SDK 패키지를 CMAKE_PREFIX_PATH 로 넘기면 (예: -DCMAKE_PREFIX_PATH="<Serivexa>;<Thesoryta>;...") 찾은 것만 빌드한다.
#   KINETORYTA_INTEGRATION_<SDK>=OFF 로 개별로 끌 수 있다.
#
#   타깃                                    SDK (확인한 버전)        Kinetoryta 모듈
#   Kinetoryta::Integration::Serivexa       Serivexa 0.1.0          Serialization
#   Kinetoryta::Integration::Thesoryta      Thesoryta 0.1.0         Serialization
#   Kinetoryta::Integration::Cytoryta       Cytoryta 0.1.0          Graph (Skeletal · Kinematics)
#   Kinetoryta::Integration::Dynamoryta     Dynamoryta 0.1.0        Skeletal
#
#   graphics/ · genesyra/ · nova/ — 연동 계약 (README) 만. 실행 코드는 그 SDK 의 공개 API 가 확인된 뒤 (docs/INTEGRATION.md).
# Axiontela 는 핵심 의존성이라 별도 어댑터가 없다 (JobSystemExecutor 가 Axiontela Task 를 쓴다).

set(KINETORYTA_INTEGRATIONS_BUILT "" CACHE INTERNAL "")

function(kinetoryta_add_integration sdk)
    cmake_parse_arguments(I "" "" "SDK_COMPONENTS;SDK_TARGETS;MODULES" ${ARGN})
    option(KINETORYTA_INTEGRATION_${sdk} "Build the Kinetoryta ${sdk} integration if ${sdk} is found" ON)
    if(NOT KINETORYTA_INTEGRATION_${sdk})
        return()
    endif()
    foreach(m IN LISTS I_MODULES)
        if(NOT TARGET Kinetoryta${m})
            message(STATUS "Kinetoryta integration ${sdk}: skipped (module ${m} disabled)")
            return()
        endif()
    endforeach()
    find_package(${sdk} 0.1 CONFIG QUIET COMPONENTS ${I_SDK_COMPONENTS})
    if(NOT ${sdk}_FOUND)
        message(STATUS "Kinetoryta integration ${sdk}: skipped (${sdk} package not found — add it to CMAKE_PREFIX_PATH)")
        return()
    endif()
    string(TOLOWER ${sdk} dir)
    set(t KinetorytaIntegration${sdk})
    file(GLOB srcs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/src/*.cpp")
    add_library(${t} STATIC ${srcs})
    add_library(Kinetoryta::Integration::${sdk} ALIAS ${t})
    target_include_directories(${t} PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/include")
    foreach(m IN LISTS I_MODULES)
        target_link_libraries(${t} PUBLIC Kinetoryta::${m})
    endforeach()
    target_link_libraries(${t} PUBLIC ${I_SDK_TARGETS} PRIVATE kinetoryta_warnings)
    message(STATUS "Kinetoryta integration ${sdk}: ${${sdk}_VERSION} (${${sdk}_DIR})")
    set(KINETORYTA_INTEGRATIONS_BUILT ${KINETORYTA_INTEGRATIONS_BUILT} ${sdk} CACHE INTERNAL "")

    if(KINETORYTA_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/test")
        file(GLOB tsrcs CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/test/*.cpp")
        add_executable(kinetoryta_test_integration_${dir} ${tsrcs} $<TARGET_OBJECTS:KinetorytaTestMain>)
        target_include_directories(kinetoryta_test_integration_${dir} PRIVATE ${PROJECT_SOURCE_DIR}/tests/third_party
                                                                              ${PROJECT_SOURCE_DIR}/tests)
        target_compile_definitions(kinetoryta_test_integration_${dir} PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
        target_link_libraries(kinetoryta_test_integration_${dir} PRIVATE ${t} kinetoryta_warnings)
        add_test(NAME Integration${sdk} COMMAND kinetoryta_test_integration_${dir})
        set_tests_properties(Integration${sdk} PROPERTIES LABELS "integration")
    endif()
endfunction()

kinetoryta_add_integration(Serivexa SDK_COMPONENTS Binary Json SDK_TARGETS Serivexa::Binary Serivexa::Json
    MODULES Serialization)
kinetoryta_add_integration(Thesoryta SDK_COMPONENTS Manager VFS SDK_TARGETS Thesoryta::Manager Thesoryta::VFS
    MODULES Serialization)
kinetoryta_add_integration(Cytoryta SDK_COMPONENTS World Scheduler Command SDK_TARGETS Cytoryta::World Cytoryta::Scheduler Cytoryta::Command
    MODULES Graph)
kinetoryta_add_integration(Dynamoryta SDK_TARGETS Dynamoryta::Physics MODULES Skeletal)
