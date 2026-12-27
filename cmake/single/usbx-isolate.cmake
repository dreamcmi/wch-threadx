# SPDX-License-Identifier: Apache-2.0
## @file usbx-isolate.cmake
# @brief 双口模式只重命名 USBFS 静态库的 USBX 定义和引用，保留 ThreadX、板级与中断入口。
cmake_minimum_required(VERSION 3.26)

execute_process(COMMAND "${NM}" --extern-only --defined-only --format=just-symbols "${INPUT}"
    OUTPUT_VARIABLE names COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\n" ";" names "${names}")
list(FILTER names INCLUDE REGEX "^_?uxe?_")
list(REMOVE_DUPLICATES names)
if(NOT "_ux_system_slave" IN_LIST names OR NOT "_ux_version_id" IN_LIST names)
    message(FATAL_ERROR "USBFS 静态库缺少 USBX 设备栈或版本符号")
endif()
set(mapping "")
foreach(name IN LISTS names)
    string(APPEND mapping "${name} wch_fs_${name}\n")
endforeach()
file(WRITE "${OUTPUT}.syms" "${mapping}")
execute_process(COMMAND "${OBJCOPY}" "--redefine-syms=${OUTPUT}.syms" "${INPUT}" "${OUTPUT}.tmp"
    COMMAND_ERROR_IS_FATAL ANY)
# 同时查看未定义引用，防止 FS 库缺失的函数在最终链接时绑定到 HS 设备栈。
execute_process(COMMAND "${NM}" --extern-only --format=just-symbols "${OUTPUT}.tmp"
    OUTPUT_VARIABLE remaining COMMAND_ERROR_IS_FATAL ANY)
if(remaining MATCHES "(^|\n)(_?uxe?_[^\n]+)")
    message(FATAL_ERROR "USBFS 静态库仍引用原 USBX 符号 ${CMAKE_MATCH_2}")
endif()
file(RENAME "${OUTPUT}.tmp" "${OUTPUT}")
