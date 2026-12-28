# SPDX-License-Identifier: Apache-2.0
## @file filex.cmake
# @brief 使用 FileX 官方 Generic 端口和 RAM 盘驱动，与 ThreadX 共用单核 ABI。
if(WCH_RAM_KB LESS 20)
    message(FATAL_ERROR "FileX RAM 盘示例至少需要 20 KiB RAM，当前仅有 ${WCH_RAM_KB} KiB")
endif()
string(SUBSTRING "${FX_TAG}" 1 -1 fx_version)
set(fx "${PROJECT_SOURCE_DIR}/third_party/filex-${fx_version}")
if(NOT EXISTS "${fx}/common/inc/fx_api.h" OR NOT EXISTS "${fx}/ports/generic/inc/fx_port.h"
   OR NOT EXISTS "${fx}/common/src/fx_ram_driver.c")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --filex")
endif()

# 扇区缓存上限影响 FX_MEDIA 布局，库和调用方必须使用同一份 fx_user.h。
target_compile_definitions(abi INTERFACE WCH_FILEX FX_INCLUDE_USER_DEFINE_FILE)
target_include_directories(abi INTERFACE "${fx}/common/inc" "${fx}/ports/generic/inc")
# 清单变化时重新运行 prepare.py，按已锁定的 ZIP 核对编译单元。
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/.cache/filex.zip")
file(GLOB fx_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false "${fx}/common/src/*.c")
add_library(filex STATIC ${fx_sources})
target_link_libraries(filex PUBLIC abi)
target_link_libraries(single PRIVATE filex)
target_link_options(single PRIVATE "-Wl,--undefined=_fx_version_id")
message(STATUS "FileX ${FX_TAG}, Generic, ${single_example}")
