# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32H417QEU6 的 V3F 独立镜像装配 USBFS 设备栈与中断入口。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
target_compile_definitions(abi INTERFACE WCH_USBX_H417 WCH_USBX_FS)
target_include_directories(abi INTERFACE "${usbfs}")
if(WCH_TRACE)
    target_compile_definitions(usbx PRIVATE ${trace_definitions})
endif()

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
