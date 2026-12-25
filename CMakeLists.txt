# SPDX-License-Identifier: Apache-2.0
## @file CMakeLists.txt
# @brief 按板型装配工具链、ThreadX 端口和芯片镜像，保持每个构建目录只服务一块板。
cmake_minimum_required(VERSION 3.25)
include(cmake/target.cmake)
project(wch_threadx LANGUAGES C ASM)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${registry}")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(cmake/dependencies.cmake)
include(cmake/ports/${WCH_PORT}.cmake)
include(cmake/${WCH_SERIES}/target.cmake)
# 普通示例可以独立构建。显式选择测试时，缺少对应套件要在配置阶段报错。
if(EXISTS "${PROJECT_SOURCE_DIR}/tests/cmake/options.cmake" AND
   EXISTS "${PROJECT_SOURCE_DIR}/tests/cmake/${WCH_SERIES}/options.cmake")
    include(tests/cmake/options.cmake)
elseif(WCH_API_TESTS OR WCH_SMOKE_TESTS OR WCH_USER_TESTS OR WCH_UPSTREAM_TESTS OR
       WCH_PROFILE OR WCH_USER_BENCH OR WCH_ECALL_TIMING OR WCH_TEST_RESTORE OR
       WCH_TESTCONTROL OR WCH_SELFTEST OR TX_ENABLE_EXECUTION_CHANGE_NOTIFY)
    message(FATAL_ERROR "${WCH_TARGET} 缺少本地 tests/ 测试套件，请使用示例预设或补齐测试目录")
endif()
include(cmake/threadx.cmake)
include(cmake/${WCH_SERIES}/images.cmake)
get_property(WCH_IMAGES DIRECTORY PROPERTY WCH_IMAGES)
get_property(WCH_KERNEL_IMAGES DIRECTORY PROPERTY WCH_KERNEL_IMAGES)
wch_write_build_info()

if(WCH_UPSTREAM_TESTS)
    include(tests/cmake/threadx-tests.cmake)
endif()
