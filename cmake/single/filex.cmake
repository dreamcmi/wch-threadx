# SPDX-License-Identifier: Apache-2.0
## @file filex.cmake
# @brief 单核 FileX 装配，支持 RAM 盘与 LevelX 后端。
if(WCH_RAM_KB LESS 20)
    message(FATAL_ERROR "FileX 示例至少需要 20 KiB RAM，当前仅有 ${WCH_RAM_KB} KiB")
endif()
wch_add_filex_library()
target_link_libraries(single PRIVATE filex)
message(STATUS "FileX ${FX_TAG}, Generic, ${WCH_EXAMPLE_PATH}")
