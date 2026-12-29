cmake_minimum_required(VERSION 3.25...4.1)
project(MilkTower LANGUAGES C CXX)
set(APP_NAME MilkTower)
get_filename_component(MILK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(AX_ROOT "$ENV{AX_ROOT}" CACHE PATH "Axmol v2.11.9 源码目录")
if(NOT EXISTS "${AX_ROOT}/cmake/Modules/AXBuildSet.cmake")
    message(FATAL_ERROR "请通过 -DAX_ROOT 指向已准备好 axslcc 的 Axmol v2.11.9")
endif()

set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_EXTENSIONS OFF)
add_subdirectory("${MILK_ROOT}" rules EXCLUDE_FROM_ALL)

set(_AX_ROOT "${AX_ROOT}")
list(APPEND CMAKE_MODULE_PATH "${_AX_ROOT}/cmake/Modules")
foreach(feature EXT_HINT ENABLE_MSEDGE_WEBVIEW2 ENABLE_MFMEDIA ENABLE_MEDIA ENABLE_VLC_MEDIA
        ENABLE_3D ENABLE_PHYSICS ENABLE_CONSOLE ENABLE_HTTP ENABLE_WEBSOCKET)
    set(AX_${feature} OFF CACHE BOOL "" FORCE)
endforeach()
option(MILK_PLAY_AUDIO "Enable local music and sound effects" ON)
set(AX_ENABLE_AUDIO ${MILK_PLAY_AUDIO} CACHE BOOL "" FORCE)
include(AXBuildSet)
add_subdirectory("${_AX_ROOT}/core" "${ENGINE_BINARY_PATH}/axmol/core")

add_library(MilkPresentation STATIC
    "${MILK_ROOT}/modules/presentation/src/Scene.cpp"
    "${MILK_ROOT}/modules/presentation/src/Visuals.cpp"
    "${MILK_ROOT}/modules/presentation/src/Puppet.cpp"
    "${MILK_ROOT}/modules/presentation/src/CombatEffects.cpp"
    "${MILK_ROOT}/modules/presentation/src/CombatMotion.cpp"
    "${MILK_ROOT}/modules/presentation/src/SoundStage.cpp"
)
target_include_directories(MilkPresentation PUBLIC "${MILK_ROOT}/modules/presentation/include")
target_link_libraries(MilkPresentation PUBLIC MilkViewModel MilkClientPlan ${_AX_CORE_LIB})
if(MILK_PLAY_AUDIO)
    target_compile_definitions(MilkPresentation PUBLIC MILK_PLAY_AUDIO=1)
endif()
if(ANDROID)
    add_library(MilkTower SHARED Main.cpp CompatibilityArt.cpp)
    target_link_libraries(MilkTower -Wl,--whole-archive cpp_android_spec -Wl,--no-whole-archive)
else()
    add_executable(MilkTower Main.cpp CompatibilityArt.cpp)
endif()
target_link_libraries(MilkTower MilkTowerSetup MilkNetwork MilkPersistence MilkPresentation MilkClientPlan ${_AX_CORE_LIB})
target_sources(MilkTower PRIVATE UpdateTransport.cpp)
if(WINDOWS)
    enable_language(RC)
    target_sources(MilkTower PRIVATE Logo.rc)
    target_include_directories(MilkTower PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(MilkTower winhttp)
elseif(NOT ANDROID)
    target_link_libraries(MilkTower curl)
endif()
if(MILK_APP_VERSION AND MILK_BUILD_NUMBER)
    target_compile_definitions(MilkTower PRIVATE
        MILK_APP_VERSION="${MILK_APP_VERSION}" MILK_BUILD_NUMBER=${MILK_BUILD_NUMBER})
endif()
if(MSVC)
    target_compile_options(MilkTower PRIVATE /utf-8)
    target_compile_options(MilkPresentation PRIVATE /utf-8)
endif()
ax_setup_app_config(MilkTower)
if(WINDOWS)
    ax_sync_target_dlls(MilkTower)
    if(MILK_PLAY_AUDIO AND TARGET OpenAL)
        add_custom_command(TARGET MilkTower POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:OpenAL>" "$<TARGET_FILE_DIR:MilkTower>"
            VERBATIM)
    endif()
endif()
ax_setup_app_props(MilkTower)

if(NOT ANDROID)
    add_custom_target(MilkResources ALL
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${MILK_ROOT}/assets" "$<TARGET_FILE_DIR:MilkTower>/assets"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${MILK_ROOT}/content" "$<TARGET_FILE_DIR:MilkTower>/content"
        VERBATIM
    )
    add_dependencies(MilkTower MilkResources)
endif()
