# SPDX-License-Identifier: Apache-2.0
## @file target.cmake
# @brief 单核青稞目标配置。默认纯 M 态，可按芯片硬件能力开启 M/U 模式切换与 PMP。
if(DEFINED WCH_V3F_TIM OR DEFINED WCH_V5F_TIM)
    message(FATAL_ERROR "单核目标不支持双核定时器选项，请通过 WCH_TIM 选择时基")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/user-mode.cmake")
option(WCH_INTEGER_ONLY "单核默认使用纯整数 ABI，带单精度 FPU 的型号可关闭" ON)
set(WCH_TIM "auto" CACHE STRING
    "单核 ThreadX 时基：auto/systick 默认使用内核 SysTick（启用 SysTick 时禁止在内核启动后调用原厂 SDK 的 Delay_Init/Delay_Us/Delay_Ms 及 CH569 mDelayuS/mDelaymS），也可指定硬件 TIM/TMR 编号")
set(WCH_EXAMPLE "auto" CACHE STRING
    "单核示例程序：auto（默认，纯 M 用 basic，M/U 用 user_mode）、basic、timer、queue、user_mode、netx")
set_property(CACHE WCH_EXAMPLE PROPERTY STRINGS auto basic timer queue user_mode netx)
if(NOT WCH_EXAMPLE MATCHES "^(auto|basic|timer|queue|user_mode|netx)$")
    message(FATAL_ERROR "Invalid WCH_EXAMPLE=${WCH_EXAMPLE}，单核仅支持 auto、basic、timer、queue、user_mode、netx")
endif()
if(WCH_EXAMPLE STREQUAL "netx")
    if(NOT WCH_TARGET MATCHES "^(ch32v307vct6|ch32v317wcu6)$" OR WCH_USER_MODE)
        message(FATAL_ERROR "NetX Duo 示例仅支持 ch32v307vct6 和 ch32v317wcu6 纯 M 态")
    endif()
    set(netx_prepare_args --netx)
endif()
set(WCH_LIBC_HEAP_SIZE "0" CACHE STRING "预留的 C 库堆字节数，向上按 16 字节对齐，默认不分配")
if(NOT WCH_LIBC_HEAP_SIZE MATCHES "^(0|[1-9][0-9]*)$")
    message(FATAL_ERROR "Invalid WCH_LIBC_HEAP_SIZE")
endif()
if(NOT WCH_TIM MATCHES "^(auto|systick|SYSTICK|255|[0-9])$")
    message(FATAL_ERROR "WCH_TIM 必须是 auto、systick 或一个硬件定时器编号")
endif()
find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(generated "${CMAKE_CURRENT_BINARY_DIR}/device")
set(single_tools "${PROJECT_SOURCE_DIR}/tools/single")
if(WCH_INTEGER_ONLY)
    set(integer 1)
else()
    set(integer 0)
endif()
single_user_prepare_args(user_prepare_args)
execute_process(
    COMMAND "${Python3_EXECUTABLE}" -B "${single_tools}/prepare.py" "${WCH_TARGET}" "${generated}" "${WCH_TIM}" ${integer}
            --heap "${WCH_LIBC_HEAP_SIZE}" ${user_prepare_args} ${netx_prepare_args}
    COMMAND_ERROR_IS_FATAL ANY)
include("${generated}/device.cmake")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${WCH_SOC_DIR}/devices.json" "${single_tools}/prepare.py"
    "${PROJECT_SOURCE_DIR}/tools/target.py" "${PROJECT_SOURCE_DIR}/tools/fetch.py" ${WCH_VENDOR_FILES})
message(STATUS "${WCH_MARCH} / ${WCH_MABI}, ${WCH_RAM_KB} KiB, WCH_TIM=${WCH_TIM}, M/U=${WCH_USER_MODE}, PMP=${WCH_PMP}")
if(WCH_TIM MATCHES "^(auto|systick|SYSTICK|255)$")
    message(STATUS "提示：单核当前使用 SysTick 作为 RTOS 时基，内核启动后禁止调用原厂 SDK 的 SysTick 延时函数（Delay_Init / Delay_Us / Delay_Ms，CH569 含 mDelayuS / mDelaymS），任务内延时请改用 tx_thread_sleep()")
endif()
