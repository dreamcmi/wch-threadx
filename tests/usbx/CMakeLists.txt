# SPDX-License-Identifier: Apache-2.0
# @file CMakeLists.txt
# @brief 构建 Windows 原生音频和视频检查程序，不引入固件交叉工具链。
cmake_minimum_required(VERSION 3.21)
project(USBXIsoCheck VERSION 1.0 LANGUAGES CXX)
if(NOT WIN32 OR NOT MSVC)
    message(FATAL_ERROR "需要 Windows x64、MSVC 和 Windows SDK")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "请选择 x64 工具链")
endif()

add_executable(usbx-iso-media "${CMAKE_CURRENT_SOURCE_DIR}/../../examples/USBX/host/iso_media.cpp")
target_compile_features(usbx-iso-media PRIVATE cxx_std_17)
target_compile_definitions(usbx-iso-media PRIVATE UNICODE _UNICODE)
target_compile_options(usbx-iso-media PRIVATE /utf-8 /W4 /WX /EHsc)
set_target_properties(usbx-iso-media PROPERTIES
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
target_link_libraries(usbx-iso-media PRIVATE avrt ole32 uuid cfgmgr32 ksuser mfplat mf mfreadwrite mfuuid)

enable_testing()
add_test(NAME synthetic_media COMMAND usbx-iso-media selftest)
add_test(NAME reject_unknown_input COMMAND usbx-iso-media default)
set_tests_properties(reject_unknown_input PROPERTIES WILL_FAIL TRUE)
find_package(Python3 3.10 QUIET COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME python_suite COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s checks -v
             WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()
install(TARGETS usbx-iso-media RUNTIME DESTINATION bin)
