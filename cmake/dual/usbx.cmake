# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32H417QEU6 的单核运行镜像选择 USBFS 或 USBHS 设备栈和中断入口。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
target_compile_definitions(abi INTERFACE WCH_USBX_H417 WCH_USBX_${WCH_USBX_PORT})
if(trace_definitions)
    target_compile_definitions(usbx PRIVATE ${trace_definitions})
endif()

if(WCH_USBX_PORT STREQUAL "HS")
    set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
    target_include_directories(abi INTERFACE "${usbhs}")
    set(WCH_USBFS_FAST_IRQ_ACTIVE OFF CACHE INTERNAL "当前配置未使用 USBFS")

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
")
        endif()
        set(${var} "${ld}" PARENT_SCOPE)
    endfunction()

    function(dual_attach_usbx target)
        wch_attach_usbx(${target})
        target_sources(${target} PRIVATE "${WCH_BOARD_DIR}/usbhs.c" "${WCH_SOC_DIR}/usbhs.c"
            "${WCH_SOC_DIR}/usbhs_irq.S" "${usbhs}/ux_dcd_wch_h417.c")
    endfunction()
    message(STATUS "USBX ${UX_TAG}, CH32H417 V3F/V5F USBHS Device classes=${WCH_EXAMPLE_USBX_CLASSES}")
    return()
endif()

target_include_directories(abi INTERFACE "${usbfs}")

string(TOUPPER "${CMAKE_BUILD_TYPE}" ux_config)
string(REGEX MATCHALL "(^|[ \t])-O([0-3gsz]|fast)?" ux_optimizations
    "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${ux_config}}")
set(ux_fast OFF)
if("audio" IN_LIST WCH_EXAMPLE_USBX_CLASSES OR "video" IN_LIST WCH_EXAMPLE_USBX_CLASSES)
    # 等时 IN 固定 DATA0、无握手，整包批量传输的快速入口不适用。
    target_compile_definitions(abi INTERFACE WCH_USBFS_ISO_IN)
elseif(WCH_USBFS_FAST_IRQ AND NOT WCH_TRACE AND NOT WCH_EXAMPLE_NEEDS_TRACE AND
   NOT ux_config STREQUAL "DEBUG" AND ux_optimizations AND NOT WCH_EXAMPLE_USBX_COMPOSITE)
    list(GET ux_optimizations -1 ux_optimization)
    if(NOT ux_optimization MATCHES "-O0$")
        target_compile_definitions(abi INTERFACE WCH_USBFS_FAST_IRQ)
        set(ux_fast ON)
    endif()
endif()
set(WCH_USBFS_FAST_IRQ_ACTIVE "${ux_fast}" CACHE INTERNAL "H417 USBFS 整包快速入口实际开关")

function(dual_attach_usbx target)
    wch_attach_usbx(${target})
    target_sources(${target} PRIVATE "${WCH_BOARD_DIR}/usbfs.c" "${WCH_SOC_DIR}/usbfs.c"
        "${WCH_SOC_DIR}/usbfs_irq.S" "${usbfs}/ux_dcd_wch_usbfs.c")
endfunction()
message(STATUS "USBX ${UX_TAG}, CH32H417 V3F USBFS Device classes=${WCH_EXAMPLE_USBX_CLASSES}, fast IRQ=${ux_fast}")
