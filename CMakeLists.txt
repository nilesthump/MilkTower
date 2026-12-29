cmake_minimum_required(VERSION 3.24)
project(MilkTower LANGUAGES CXX)

set(CMAKE_CXX_EXTENSIONS OFF)
include(CTest)
include(FetchContent)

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
    modules/core/src/battle/Restore.cpp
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

set(JSON_BuildTests OFF)
set(JSON_Install OFF)
set(JSON_SystemInclude ON)
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    FIND_PACKAGE_ARGS 3.12.0 EXACT CONFIG
)
FetchContent_MakeAvailable(nlohmann_json)

add_library(MilkContent STATIC
    modules/content/src/CardFile.cpp
    modules/content/src/RuleCatalog.cpp
)
target_link_libraries(MilkContent PUBLIC MilkCore PRIVATE nlohmann_json::nlohmann_json)
target_sources(MilkContent PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/content/include
    FILES modules/content/include/milk/content/RuleCatalog.hpp
)
set_target_properties(MilkContent PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkContent)

add_executable(MilkHeadless apps/headless/Main.cpp apps/headless/Play.cpp)
target_link_libraries(MilkHeadless PRIVATE MilkCore MilkContent)
milk_enable_warnings(MilkHeadless)
install(TARGETS MilkHeadless RUNTIME DESTINATION .)
install(FILES third_party/nlohmann_json/LICENSE.MIT DESTINATION licenses/nlohmann_json)
if(WIN32)
    configure_file(apps/headless/Play.cmd Play.cmd @ONLY NEWLINE_STYLE CRLF)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/Play.cmd" DESTINATION .)
endif()
install(DIRECTORY content/cards DESTINATION content FILES_MATCHING PATTERN "*.json")

if(BUILD_TESTING)
    # 可指定本地源码或使用已安装的同版本 GTest。仅在二者均不可用时拉取。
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
    add_executable(MilkContentTests tests/content/CatalogTest.cpp)
    target_link_libraries(MilkContentTests PRIVATE MilkContent MilkCore GTest::gtest_main)
    milk_enable_warnings(MilkContentTests)
    gtest_discover_tests(MilkContentTests PROPERTIES TIMEOUT 15)

    set(cards_dir "${CMAKE_CURRENT_SOURCE_DIR}/content/cards")
    add_test(NAME MilkHeadless.Smoke COMMAND MilkHeadless --catalog "${cards_dir}")
    add_test(NAME MilkHeadless.JsonOnly
        COMMAND "${CMAKE_COMMAND}"
            "-DPROGRAM=$<TARGET_FILE:MilkHeadless>"
            "-DCARDS=${cards_dir}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/tests"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/content/VerifyContent.cmake"
    )
    set_tests_properties(MilkHeadless.Smoke MilkHeadless.JsonOnly PROPERTIES TIMEOUT 30)
endif()

add_library(MilkPorts INTERFACE)
target_compile_features(MilkPorts INTERFACE cxx_std_20)
target_sources(MilkPorts INTERFACE
    FILE_SET HEADERS BASE_DIRS modules/ports/include
    FILES modules/ports/include/milk/ports/Link.hpp modules/ports/include/milk/ports/Channel.hpp
        modules/ports/include/milk/ports/Fields.hpp
        modules/ports/include/milk/ports/Store.hpp
)
set_target_properties(MilkPorts PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)

add_library(MilkProtocol STATIC modules/protocol/src/Frame.cpp)
target_compile_features(MilkProtocol PUBLIC cxx_std_20)
target_sources(MilkProtocol PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/protocol/include FILES modules/protocol/include/milk/protocol/Frame.hpp
)
set_target_properties(MilkProtocol PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkProtocol)
add_subdirectory(modules/storage)
add_subdirectory(modules/network)
target_sources(MilkNetwork PRIVATE modules/network/src/Channel.cpp
    PUBLIC FILE_SET HEADERS BASE_DIRS modules/network/include FILES modules/network/include/milk/network/Channel.hpp
)
target_link_libraries(MilkNetwork PRIVATE MilkProtocol)

add_library(MilkApplication STATIC
    modules/application/src/Run.cpp
    modules/application/src/World.cpp
    modules/application/src/Economy.cpp
    modules/application/src/Stage.cpp
    modules/application/src/Decision.cpp
    modules/application/src/NodeFlow.cpp
    modules/application/src/Archive.cpp
    modules/application/src/Room.cpp
    modules/application/src/Portraits.cpp
    modules/application/src/Progress.cpp
    modules/application/src/Replica.cpp
    modules/application/src/Checksum.cpp
)
target_link_libraries(MilkApplication PUBLIC MilkCore MilkPorts)
target_sources(MilkApplication PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/application/include
    FILES modules/application/include/milk/application/World.hpp modules/application/include/milk/application/Economy.hpp
        modules/application/include/milk/application/Run.hpp modules/application/include/milk/application/Room.hpp
        modules/application/include/milk/application/Archive.hpp
        modules/application/include/milk/application/Portraits.hpp
        modules/application/include/milk/application/Progress.hpp
)
set_target_properties(MilkApplication PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkApplication)

add_library(MilkTowerSetup STATIC apps/game/TowerFile.cpp apps/game/Package.cpp)
target_include_directories(MilkTowerSetup PUBLIC apps/game)
target_link_libraries(MilkTowerSetup PUBLIC MilkApplication MilkContent PRIVATE nlohmann_json::nlohmann_json)
milk_enable_warnings(MilkTowerSetup)

if(BUILD_TESTING)
    file(GLOB app_tests CONFIGURE_DEPENDS tests/application/*.cpp)
    add_executable(MilkApplicationTests ${app_tests})
    target_link_libraries(MilkApplicationTests PRIVATE MilkTowerSetup GTest::gtest_main)
    target_compile_definitions(MilkApplicationTests PRIVATE MILK_CONTENT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/content")
    milk_enable_warnings(MilkApplicationTests)
    gtest_discover_tests(MilkApplicationTests PROPERTIES TIMEOUT 15)
endif()

add_library(MilkViewModel STATIC
    modules/viewmodel/src/Recovery.cpp
    modules/viewmodel/src/Game.cpp
    modules/viewmodel/src/Preparation.cpp
    modules/viewmodel/src/Equipment.cpp
    modules/viewmodel/src/Screen.cpp
    modules/viewmodel/src/Lobby.cpp
    modules/viewmodel/src/Session.cpp
    modules/viewmodel/src/Playback.cpp
    modules/viewmodel/src/BattleScreen.cpp
    modules/viewmodel/src/MapScreen.cpp
    modules/viewmodel/src/ScreenParts.cpp
)
target_link_libraries(MilkViewModel PUBLIC MilkApplication)
target_sources(MilkViewModel PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/viewmodel/include
    FILES modules/viewmodel/include/milk/viewmodel/Game.hpp
)
set_target_properties(MilkViewModel PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkViewModel)

if(BUILD_TESTING)
    file(GLOB view_tests CONFIGURE_DEPENDS tests/viewmodel/*.cpp)
    add_executable(MilkViewModelTests ${view_tests})
    target_link_libraries(MilkViewModelTests PRIVATE MilkViewModel MilkTowerSetup GTest::gtest_main)
    target_compile_definitions(MilkViewModelTests PRIVATE MILK_CONTENT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/content")
    milk_enable_warnings(MilkViewModelTests)
    gtest_discover_tests(MilkViewModelTests PROPERTIES TIMEOUT 15)
endif()

if(BUILD_TESTING)
    enable_language(C)
    add_executable(MilkInteropTests tests/network/InteropTest.cpp modules/protocol/generated/room.pb.c)
    target_include_directories(MilkInteropTests PRIVATE modules/protocol/generated)
    target_link_libraries(MilkInteropTests PRIVATE MilkProtocol MilkSaveSchema GTest::gtest_main)
    milk_enable_warnings(MilkInteropTests)
    gtest_discover_tests(MilkInteropTests PROPERTIES TIMEOUT 15)
    set(legacy_content "${CMAKE_CURRENT_BINARY_DIR}/legacy/content")
    file(COPY content/cards DESTINATION "${legacy_content}")
    configure_file(tests/lan/TowerV2.json "${legacy_content}/tower.json" COPYONLY)
    file(GLOB coop_tests CONFIGURE_DEPENDS tests/lan/*.cpp)
    add_executable(MilkCoopTests ${coop_tests})
    target_link_libraries(MilkCoopTests PRIVATE MilkViewModel MilkTowerSetup MilkNetwork MilkPersistence GTest::gtest_main)
    target_compile_definitions(MilkCoopTests PRIVATE MILK_LEGACY_DIR="${legacy_content}" MILK_CONTENT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/content")
    milk_enable_warnings(MilkCoopTests)
    gtest_discover_tests(MilkCoopTests PROPERTIES TIMEOUT 20 RUN_SERIAL TRUE)
endif()

find_package(Threads REQUIRED)
target_sources(MilkViewModel PRIVATE modules/viewmodel/src/Client.cpp
    PUBLIC FILE_SET HEADERS BASE_DIRS modules/viewmodel/include FILES modules/viewmodel/include/milk/viewmodel/Client.hpp)
target_link_libraries(MilkViewModel PRIVATE Threads::Threads)

add_library(MilkClientPlan STATIC
    modules/presentation/src/ClientPlan.cpp
    modules/presentation/src/UpdatePanel.cpp
)
target_sources(MilkClientPlan PUBLIC
    FILE_SET HEADERS BASE_DIRS modules/presentation/include
    FILES modules/presentation/include/milk/presentation/ClientPlan.hpp
          modules/presentation/include/milk/presentation/UpdatePanel.hpp)
target_link_libraries(MilkClientPlan PUBLIC MilkViewModel PRIVATE nlohmann_json::nlohmann_json Threads::Threads)
set_target_properties(MilkClientPlan PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkClientPlan)
if(BUILD_TESTING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/PresentationTests.cpp")
    add_executable(MilkPresentationTests tests/PresentationTests.cpp tests/UpdateTests.cpp)
    target_link_libraries(MilkPresentationTests PRIVATE MilkClientPlan GTest::gtest_main)
    target_compile_definitions(MilkPresentationTests PRIVATE MILK_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    milk_enable_warnings(MilkPresentationTests)
    gtest_discover_tests(MilkPresentationTests PROPERTIES TIMEOUT 15)
endif()

option(MILK_BUILD_VECTORS "Build portable game vectors" ${BUILD_TESTING})
if(MILK_BUILD_VECTORS)
    add_executable(MilkVectorTests tests/portable/Vectors.cpp)
    target_link_libraries(MilkVectorTests PRIVATE MilkCore MilkPorts MilkProtocol)
    milk_enable_warnings(MilkVectorTests)
    if(ANDROID)
        target_link_options(MilkVectorTests PRIVATE -static)
    endif()
    if(BUILD_TESTING)
        add_test(NAME Portable.Vectors COMMAND MilkVectorTests)
    endif()
endif()
