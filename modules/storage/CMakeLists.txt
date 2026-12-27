enable_language(C)
include(FetchContent)
find_package(Threads REQUIRED)

# 两端静态编译相同的 SQLite，避免 Android 系统版本及扩展差异。
FetchContent_Declare(sqlite3
    URL https://www.sqlite.org/2025/sqlite-amalgamation-3500400.zip
    URL_HASH SHA256=1d3049dd0f830a025a53105fc79fd2ab9431aea99e137809d064d8ee8356b032
)
FetchContent_Declare(nanopb
    URL https://codeload.github.com/nanopb/nanopb/tar.gz/refs/tags/0.4.9.1
    URL_HASH SHA256=4575944a468718ef25f05eb01d994364650b581563089a9841986bb1e460eac3
    SOURCE_SUBDIR runtime-only
)
FetchContent_MakeAvailable(sqlite3 nanopb)
file(SHA256 "${sqlite3_SOURCE_DIR}/sqlite3.c" sqlite_source_hash)
file(SHA256 "${sqlite3_SOURCE_DIR}/sqlite3.h" sqlite_header_hash)
if(NOT sqlite_source_hash STREQUAL "e3f5d6901e7492af4a1fc8c4d745cae84c264942524c3fbfc02b82a5ca8818c8"
    OR NOT sqlite_header_hash STREQUAL "abd1514e0351f79393d1be882830afdb40a8099e8257f311f0bfdf8486f11bea")
    message(FATAL_ERROR "MilkPersistence requires the SQLite 3.50.4 amalgamation")
endif()
add_library(MilkSqlite STATIC "${sqlite3_SOURCE_DIR}/sqlite3.c")
target_include_directories(MilkSqlite SYSTEM PUBLIC "${sqlite3_SOURCE_DIR}")
target_compile_definitions(MilkSqlite PRIVATE SQLITE_OMIT_LOAD_EXTENSION SQLITE_DQS=0)
target_link_libraries(MilkSqlite PRIVATE Threads::Threads)

# 生成文件随仓库维护，交叉编译时无需运行目标平台工具。
add_library(MilkSaveSchema STATIC
    generated/Checkpoint.pb.c
    "${nanopb_SOURCE_DIR}/pb_common.c"
    "${nanopb_SOURCE_DIR}/pb_decode.c"
    "${nanopb_SOURCE_DIR}/pb_encode.c"
)
target_include_directories(MilkSaveSchema SYSTEM PUBLIC generated "${nanopb_SOURCE_DIR}")
target_compile_definitions(MilkSaveSchema PUBLIC PB_FIELD_32BIT)
if(MSVC)
    target_compile_options(MilkSaveSchema PRIVATE /utf-8)
endif()
set_target_properties(MilkSaveSchema MilkSqlite PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(MilkPersistence STATIC src/Store.cpp src/Database.cpp src/Snapshot.cpp)
target_compile_features(MilkPersistence PUBLIC cxx_std_20)
target_link_libraries(MilkPersistence PUBLIC MilkPorts PRIVATE MilkSaveSchema MilkSqlite Threads::Threads)
target_sources(MilkPersistence PUBLIC
    FILE_SET HEADERS BASE_DIRS include FILES include/milk/storage/Store.hpp
)
set_target_properties(MilkPersistence PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkPersistence)

if(BUILD_TESTING)
    add_executable(MilkStorageTests ../../tests/storage/StoreTest.cpp)
    target_link_libraries(MilkStorageTests PRIVATE MilkPersistence MilkSqlite GTest::gtest_main)
    milk_enable_warnings(MilkStorageTests)
    gtest_discover_tests(MilkStorageTests PROPERTIES TIMEOUT 15)
endif()
