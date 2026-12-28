# SPDX-License-Identifier: Apache-2.0
## @file levelx.cmake
# @brief CH32V307RC 的 FileX FAT12 卷和 LevelX NOR 端口，每个镜像选择一个物理分区。
set(storage_board "${WCH_BOARD_DIR}/ch32v307")
target_include_directories(abi INTERFACE "${PROJECT_SOURCE_DIR}/ports" "${storage_board}")
include("${CMAKE_CURRENT_LIST_DIR}/filex.cmake")
string(SUBSTRING "${LX_TAG}" 1 -1 lx_version)
set(lx "${PROJECT_SOURCE_DIR}/third_party/levelx-${lx_version}")
set(lx_port "${PROJECT_SOURCE_DIR}/ports/levelx")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/.cache/levelx.zip")
file(GLOB lx_sources CONFIGURE_DEPENDS LIST_DIRECTORIES false "${lx}/common/src/lx_nor_flash_*.c")
list(REMOVE_ITEM lx_sources "${lx}/common/src/lx_nor_flash_simulator.c")
add_library(levelx STATIC ${lx_sources})
target_compile_definitions(abi INTERFACE WCH_LEVELX LX_INCLUDE_USER_DEFINE_FILE WCH_LEVELX_${WCH_LEVELX_MEDIA})
target_include_directories(abi INTERFACE "${lx}/common/inc" "${lx_port}")
target_link_libraries(levelx PUBLIC abi)
target_link_libraries(single PRIVATE levelx)
target_sources(single PRIVATE "${lx_port}/fx_wch_nor.c" "${lx_port}/lx_wch_nor.c"
    "${storage_board}/storage.c")
if(WCH_LEVELX_MEDIA STREQUAL "INTERNAL")
    if(WCH_FLASH_KB GREATER 128)
        message(FATAL_ERROR "内部 NOR 保留区与程序 Flash 重叠")
    endif()
    target_sources(single PRIVATE "${WCH_SOC_DIR}/ch32v30x/internal_nor.c"
        "${EVT}/SRC/Peripheral/src/ch32v30x_flash.c")
else()
    target_sources(single PRIVATE "${storage_board}/spi_bus.c" "${PROJECT_SOURCE_DIR}/ports/storage/spi_nor.c")
endif()
message(STATUS "LevelX ${LX_TAG}, NOR ${WCH_LEVELX_MEDIA}")
