# SPDX-License-Identifier: Apache-2.0
## @file levelx.cmake
# @brief 单核 LevelX 装配，支持 RAM 模拟 NOR/NAND 与 CH32V307RC 片内/SPI NOR 硬件驱动。
wch_add_levelx_library("${WCH_EXAMPLE_LEVELX_MODE}")
target_link_libraries(single PRIVATE levelx)

if(WCH_EXAMPLE_LEVELX_MODE STREQUAL "NOR_HW")
    set(storage_board "${WCH_BOARD_DIR}/ch32v307")
    set(lx_port "${PROJECT_SOURCE_DIR}/ports/levelx")
    target_include_directories(abi INTERFACE "${PROJECT_SOURCE_DIR}/ports" "${storage_board}" "${lx_port}")
    target_sources(single PRIVATE "${lx_port}/lx_wch_nor.c" "${storage_board}/storage.c")
    if(WCH_EXAMPLE_NEEDS_FILEX)
        target_sources(single PRIVATE "${lx_port}/fx_wch_nor.c")
    endif()
    if(WCH_LEVELX_MEDIA STREQUAL "INTERNAL")
        if(WCH_FLASH_KB GREATER 128)
            message(FATAL_ERROR "内部 NOR 保留区与程序 Flash 重叠")
        endif()
        target_include_directories(abi INTERFACE "${WCH_SOC_ROOT}")
        target_sources(single PRIVATE "${WCH_SOC_ROOT}/ch32v30x/internal_nor.c"
            "${EVT}/SRC/Peripheral/src/ch32v30x_flash.c")
    else()
        target_sources(single PRIVATE "${storage_board}/spi_bus.c"
            "${PROJECT_SOURCE_DIR}/ports/storage/spi_nor.c")
    endif()
endif()
message(STATUS "LevelX ${LX_TAG}, mode=${WCH_EXAMPLE_LEVELX_MODE}, media=${WCH_LEVELX_MEDIA}")
