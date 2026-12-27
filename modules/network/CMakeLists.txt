include(FetchContent)
FetchContent_Declare(asio
    URL https://codeload.github.com/chriskohlhoff/asio/tar.gz/refs/tags/asio-1-30-2
    URL_HASH SHA256=755bd7f85a4b269c67ae0ea254907c078d408cce8e1a352ad2ed664d233780e8
)
FetchContent_MakeAvailable(asio)
find_package(Threads REQUIRED)

add_library(MilkAsio INTERFACE)
target_include_directories(MilkAsio SYSTEM INTERFACE "${asio_SOURCE_DIR}/asio/include")
target_compile_definitions(MilkAsio INTERFACE ASIO_STANDALONE ASIO_NO_DEPRECATED)
target_link_libraries(MilkAsio INTERFACE Threads::Threads)
if(WIN32)
    target_compile_definitions(MilkAsio INTERFACE _WIN32_WINNT=0x0A00 WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(MilkAsio INTERFACE ws2_32 mswsock)
endif()

add_library(MilkNetwork STATIC src/Link.cpp src/Discovery.cpp)
target_compile_features(MilkNetwork PUBLIC cxx_std_20)
target_link_libraries(MilkNetwork PUBLIC MilkPorts PRIVATE MilkAsio)
target_sources(MilkNetwork PUBLIC
    FILE_SET HEADERS BASE_DIRS include FILES include/milk/network/Link.hpp
)
set_target_properties(MilkNetwork PROPERTIES VERIFY_INTERFACE_HEADER_SETS ON)
milk_enable_warnings(MilkNetwork)

if(BUILD_TESTING)
    add_executable(MilkNetworkTests ../../tests/network/LinkTest.cpp)
    target_link_libraries(MilkNetworkTests PRIVATE MilkNetwork MilkAsio GTest::gtest_main)
    milk_enable_warnings(MilkNetworkTests)
    gtest_discover_tests(MilkNetworkTests PROPERTIES TIMEOUT 15)
endif()
