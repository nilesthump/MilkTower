cmake_minimum_required(VERSION 3.24)
project(MilkTower LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)

function(milk_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(MilkCore STATIC
    modules/core/src/battle/Actions.cpp
    modules/core/src/battle/Battle.cpp
    modules/core/src/battle/Resolution.cpp
    modules/core/src/effect/Damage.cpp
    modules/core/src/rules/Validation.cpp
)
target_compile_features(MilkCore PUBLIC cxx_std_20)
target_include_directories(MilkCore PRIVATE modules/core/src)
file(GLOB_RECURSE core_headers CONFIGURE_DEPENDS modules/core/include/milk/core/*.hpp)
target_sources(MilkCore PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/core/include FILES ${core_headers}
)
set_target_properties(MilkCore PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkCore)

add_executable(MilkHeadless apps/headless/Main.cpp)
target_link_libraries(MilkHeadless PRIVATE MilkCore)
milk_enable_warnings(MilkHeadless)

if(BUILD_TESTING)
    # 可指定本地源码或使用已安装的同版本 GTest。仅在二者均不可用时拉取。
    include(FetchContent)
    set(BUILD_GMOCK OFF)
    set(INSTALL_GTEST OFF)
    set(gtest_force_shared_crt ON)
    FetchContent_Declare(googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG b514bdc898e2951020cbdca1304b75f5950d1f59 # v1.15.2
        FIND_PACKAGE_ARGS 1.15.2 EXACT CONFIG NAMES GTest
    )
    FetchContent_MakeAvailable(googletest)

    file(GLOB core_tests CONFIGURE_DEPENDS tests/core/*.cpp)
    add_executable(MilkCoreTests ${core_tests})
    target_link_libraries(MilkCoreTests PRIVATE MilkCore GTest::gtest_main)
    milk_enable_warnings(MilkCoreTests)

    include(GoogleTest)
    gtest_discover_tests(MilkCoreTests PROPERTIES TIMEOUT 15)
    add_test(NAME MilkHeadless.Smoke COMMAND MilkHeadless)
    set_tests_properties(MilkHeadless.Smoke PROPERTIES TIMEOUT 15)
endif()
