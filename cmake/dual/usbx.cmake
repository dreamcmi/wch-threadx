# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32H417QEU6 的单核运行镜像选择 USBFS 或 USBHS 设备栈和中断入口。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
target_compile_definitions(abi INTERFACE WCH_USBX_H417 WCH_USBX_${WCH_USBX_PORT})
if(WCH_TRACE)
    target_compile_definitions(usbx PRIVATE ${trace_definitions})
endif()

if(WCH_USBX_PORT STREQUAL "HS")
    set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
    target_include_directories(abi INTERFACE "${usbhs}")
    set(WCH_USBFS_FAST_IRQ_ACTIVE OFF CACHE INTERNAL "当前配置未使用 USBFS")

    # V3F 只引导时，USBHS 可借用引导堆与启动栈之间的 SRAM。EP0 与数据缓冲共享该段。
    function(dual_usbhs_sections var image)
        set(ld "${${var}}")
        set(dma_start 0x20120000)
        set(dma_end 0x2017e000)
        if(image STREQUAL "v5f_boot")
            string(APPEND ld "
ASSERT(_heap_end <= ${dma_start} && _susrstack >= ${dma_end}, \"USBHS DMA overlaps V3F boot\")
")
        elseif(image STREQUAL "v5f")
            string(APPEND ld "
MEMORY { USB_DMA (rw) : ORIGIN = ${dma_start}, LENGTH = ${dma_end} - ${dma_start} }
SECTIONS { .usb_dma (NOLOAD) : { *(.usb_dma) } >USB_DMA }
ASSERT(SIZEOF(.usb_dma) > 0, \"Missing USBHS DMA buffers\")
")
        endif()
        set(${var} "${ld}" PARENT_SCOPE)
    endfunction()

    function(dual_attach_usbx target)
        wch_attach_usbx(${target})
        target_sources(${target} PRIVATE "${WCH_BOARD_DIR}/usbhs.c" "${WCH_SOC_DIR}/usbhs.c"
            "${WCH_SOC_DIR}/usbhs_irq.S" "${usbhs}/ux_dcd_wch_h417.c")
    endfunction()
    message(STATUS "USBX ${UX_TAG}, CH32H417 V3F / V5F USBHS Device ${ux_mode}")
    return()
endif()

target_include_directories(abi INTERFACE "${usbfs}")

# GCC 采用最后一个 -O 选项。调试、无优化或开启追踪时，整包也走 ThreadX 通用入口。
string(TOUPPER "${CMAKE_BUILD_TYPE}" ux_config)
string(REGEX MATCHALL "(^|[ \t])-O([0-3gsz]|fast)?" ux_optimizations
    "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${ux_config}}")
set(ux_fast OFF)
if(WCH_USBFS_FAST_IRQ AND NOT WCH_TRACE AND NOT ux_config STREQUAL "DEBUG" AND ux_optimizations)
    list(GET ux_optimizations -1 ux_optimization)
    if(NOT ux_optimization MATCHES "-O0$")
        target_compile_definitions(abi INTERFACE WCH_USBFS_FAST_IRQ)
        set(ux_fast ON)
    endif()
endif()
set(WCH_USBFS_FAST_IRQ_ACTIVE "${ux_fast}" CACHE INTERNAL "H417 USBFS 整包快速入口实际开关，供 MRS3 核对")

# @brief 将应用、板级接线、芯片初始化和 USBFS 控制器接入 V3F。
# @param target 运行 USBX 的 V3F 可执行目标名
function(dual_attach_usbx target)
    wch_attach_usbx(${target})
    target_sources(${target} PRIVATE "${WCH_BOARD_DIR}/usbfs.c" "${WCH_SOC_DIR}/usbfs.c"
        "${WCH_SOC_DIR}/usbfs_irq.S" "${usbfs}/ux_dcd_wch_usbfs.c")
endfunction()
message(STATUS "USBX ${UX_TAG}, CH32H417 V3F USBFS Device ${ux_mode}, fast IRQ=${ux_fast}")
