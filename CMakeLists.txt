# SPDX-License-Identifier: Apache-2.0
## @file CMakeLists.txt
# @brief 按板型装配工具链、ThreadX 端口和芯片镜像，保持每个构建目录只服务一块板。
# MRS3 导出依赖 compile_commands.json 从 3.26 起提供的 output 字段。
cmake_minimum_required(VERSION 3.26)
include(cmake/target.cmake)
project(wch_threadx LANGUAGES C ASM)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${registry}")
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
include(cmake/dependencies.cmake)
include(cmake/ports/${WCH_PORT}.cmake)
include(cmake/examples.cmake)
include(cmake/${WCH_SERIES}/target.cmake)
include(cmake/threadx.cmake)
include(cmake/${WCH_SERIES}/images.cmake)
get_property(WCH_IMAGES DIRECTORY PROPERTY WCH_IMAGES)
get_property(WCH_KERNEL_IMAGES DIRECTORY PROPERTY WCH_KERNEL_IMAGES)
wch_write_build_info()
