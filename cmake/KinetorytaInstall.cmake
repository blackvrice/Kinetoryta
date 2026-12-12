# 설치 규칙 · CMake 패키지 (find_package(Kinetoryta CONFIG)).
#
#   <prefix>/include/kinetoryta/...                공개 헤더 (+ 생성된 core/Version.hpp)
#   <prefix>/lib/Kinetoryta<Module>[d].lib|.a      C++ 모듈 (정적 기본 · BUILD_SHARED_LIBS 면 공유)
#   <prefix>/bin|lib/kinetoryta_c[d].dll|.so|.dylib  C ABI
#   <prefix>/lib/cmake/Kinetoryta/                 KinetorytaConfig · ConfigVersion · Targets(-<config>)
#   <prefix>/share/doc/Kinetoryta/                 LICENSE · 문서 · 의존성 목록 (dependencies.json)
#
# Debug · Release 를 같은 접두에 차례로 설치하면 한 패키지에 두 구성이 함께 들어간다 (Debug 는 접미사 d).

set(KINETORYTA_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/Kinetoryta" CACHE STRING "Install dir for CMake package files")

set(_kin_targets ${KINETORYTA_ALL_TARGETS} KinetorytaAll)
if(TARGET KinetorytaFFI)
    list(APPEND _kin_targets KinetorytaFFI)
endif()

install(TARGETS ${_kin_targets}
    EXPORT KinetorytaTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Development
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Runtime
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Runtime
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# 헤더: 켜진 모듈의 헤더만이 아니라 전부 (헤더 간 포함 관계가 모듈 경계를 넘지 않게 모듈 그래프로 검사한다 — tools/check_module_deps.cmake)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/include/kinetoryta" DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT Development
    FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
install(FILES "${KINETORYTA_GENERATED_INCLUDE_DIR}/kinetoryta/core/Version.hpp"
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/kinetoryta/core COMPONENT Development)

# MSVC: 디버그 정보 (정적 라이브러리는 컴파일 PDB, 공유 라이브러리는 링크 PDB)
if(MSVC)
    install(DIRECTORY "${PROJECT_BINARY_DIR}/pdb/Debug/" DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT Development
        CONFIGURATIONS Debug OPTIONAL FILES_MATCHING PATTERN "*.pdb")
    foreach(t IN LISTS _kin_targets)
        get_target_property(_type ${t} TYPE)
        if(_type STREQUAL "SHARED_LIBRARY")
            install(FILES "$<TARGET_PDB_FILE:${t}>" DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT Development
                CONFIGURATIONS Debug RelWithDebInfo OPTIONAL)
        endif()
    endforeach()
endif()

install(EXPORT KinetorytaTargets NAMESPACE Kinetoryta:: DESTINATION ${KINETORYTA_INSTALL_CMAKEDIR} COMPONENT Development)

# 소비자가 같은 Axiontela 를 찾도록 잠금 버전 · 플랫폼을 Config 에 적는다
file(READ "${PROJECT_SOURCE_DIR}/axiontela.lock.json" _lock)
string(JSON KINETORYTA_AXIONTELA_VERSION GET "${_lock}" sdks Axiontela version)
get_target_property(KINETORYTA_BUILD_SHARED_CXX KinetorytaCore TYPE)
if(KINETORYTA_BUILD_SHARED_CXX STREQUAL "SHARED_LIBRARY")
    set(KINETORYTA_BUILD_SHARED_CXX ON)
else()
    set(KINETORYTA_BUILD_SHARED_CXX OFF)
endif()
set(KINETORYTA_PACKAGE_MODULES "${KINETORYTA_ENABLED_MODULES}")

configure_package_config_file("${PROJECT_SOURCE_DIR}/cmake/KinetorytaConfig.cmake.in"
    "${PROJECT_BINARY_DIR}/KinetorytaConfig.cmake"
    INSTALL_DESTINATION ${KINETORYTA_INSTALL_CMAKEDIR})
# 0.x: 마이너가 같아야 호환 (0.1 ↔ 0.2 는 ABI · API 가 바뀔 수 있다). 1.0 이후 SameMajorVersion 로 바꾼다
write_basic_package_version_file("${PROJECT_BINARY_DIR}/KinetorytaConfigVersion.cmake"
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMinorVersion)
install(FILES "${PROJECT_BINARY_DIR}/KinetorytaConfig.cmake" "${PROJECT_BINARY_DIR}/KinetorytaConfigVersion.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/AxiontelaDependency.cmake" "${PROJECT_SOURCE_DIR}/axiontela.lock.json"
    DESTINATION ${KINETORYTA_INSTALL_CMAKEDIR} COMPONENT Development)
# 소비자 도구 — 소비자 저장소의 cmake/ 에 복사해 잠금 파일 (kinetoryta.lock.json) 로 패키지를 받는다
install(FILES "${PROJECT_SOURCE_DIR}/packaging/consumer/KinetorytaDependency.cmake"
    "${PROJECT_SOURCE_DIR}/cmake/AxiontelaDependency.cmake"
    DESTINATION ${KINETORYTA_INSTALL_CMAKEDIR}/consumer COMPONENT Development)

# 의존성 목록 (Dependency Manifest)
string(TIMESTAMP _kin_date "%Y-%m-%d" UTC)
set(KINETORYTA_DEPENDENCY_MANIFEST "{
  \"name\": \"Kinetoryta\",
  \"version\": \"${PROJECT_VERSION}\",
  \"abi\": { \"cxxNamespace\": \"abi_v${PROJECT_VERSION_MAJOR}_${PROJECT_VERSION_MINOR}\", \"cAbi\": \"0.1\", \"formatVersion\": \"1.0\" },
  \"modules\": \"${KINETORYTA_ENABLED_MODULES}\",
  \"simd\": \"${KINETORYTA_SIMD_PATHS}\",
  \"compiler\": \"${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}\",
  \"system\": \"${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}\",
  \"sharedCxx\": ${KINETORYTA_BUILD_SHARED_CXX},
  \"msvcStaticRuntime\": \"${KINETORYTA_MSVC_STATIC_RUNTIME}\",
  \"gitCommit\": \"${KINETORYTA_GIT_COMMIT}\",
  \"generated\": \"${_kin_date}\",
  \"dependencies\": [
    { \"name\": \"Axiontela\", \"version\": \"${KINETORYTA_AXIONTELA_VERSION}\", \"license\": \"see Axiontela package\", \"components\": [\"Base\", \"Math\", \"Task\"], \"linkage\": \"static\" },
    { \"name\": \"Threads\", \"version\": \"system\", \"license\": \"system\" }
  ],
  \"testOnly\": [ { \"name\": \"doctest\", \"license\": \"MIT\", \"note\": \"vendored in tests/third_party, not installed\" } ]
}
")
file(GENERATE OUTPUT "${PROJECT_BINARY_DIR}/dependencies.json" CONTENT "${KINETORYTA_DEPENDENCY_MANIFEST}")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_BINARY_DIR}/dependencies.json" "${PROJECT_SOURCE_DIR}/VERSION"
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Kinetoryta COMPONENT Development)
install(DIRECTORY "${PROJECT_SOURCE_DIR}/docs/" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Kinetoryta/docs
    COMPONENT Development OPTIONAL)
foreach(f README.md CHANGELOG.md ROADMAP.md)
    if(EXISTS "${PROJECT_SOURCE_DIR}/${f}")
        install(FILES "${PROJECT_SOURCE_DIR}/${f}" DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/Kinetoryta COMPONENT Development)
    endif()
endforeach()
