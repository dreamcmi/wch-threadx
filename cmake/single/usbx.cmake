# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32X315MCU6、CH32V317WCU6、CH585M 和 CH592F 选择 USBX 设备控制器驱动。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
wch_attach_usbx(single)

set(ux_port_sources "${WCH_BOARD_DIR}/${WCH_SOC}/usb${ux_port_name}.c")
if(WCH_TARGET MATCHES "^(ch585m|ch592f)$")
    # 两种芯片都用 TMR2 检测整包后的空闲间隔，计数值按各自的系统时钟计算。
    target_compile_definitions(abi INTERFACE TX_NO_WFI)
    if(WCH_TARGET STREQUAL "ch585m")
        target_compile_definitions(abi INTERFACE WCH_USBX_CH585
            FREQ_SYS=78000000 SYSCLK_FREQ=CLK_SOURCE_HSE_PLL_78MHz)
    else()
        target_compile_definitions(abi INTERFACE WCH_USBX_CH592 FREQ_SYS=60000000)
    endif()
    if(WCH_USBX_PORT STREQUAL "FS")
        target_compile_definitions(abi INTERFACE WCH_USBFS_RX_GAP)
    endif()
    list(APPEND ux_port_sources "${WCH_SOC_ROOT}/ch5xx/usb_gap_tmr2.c")
elseif(WCH_TARGET STREQUAL "ch32x315mcu6")
    # X315 用 TIM2 检测整包后的空闲间隔。
    # 实板上空闲执行 WFI 时能收到 SETUP 中断，但 EP0 缓冲区读不到请求内容。
    # 仅此 USBHS 镜像保持内核运行，其他 X315 示例仍沿用通用的空闲策略。
    target_compile_definitions(abi INTERFACE WCH_USBX_X315 TX_NO_WFI)
    list(APPEND ux_port_sources "${WCH_SOC_ROOT}/${WCH_SOC}/usbhs_gap.c")
elseif(WCH_USBX_PORT STREQUAL "HS")
    if(WCH_USBX_V317_GAP)
        # 保持 V317 的链接顺序，计时器驱动在板级初始化之前。
        list(PREPEND ux_port_sources "${WCH_SOC_ROOT}/${WCH_SOC}/usbhs_gap.c")
    endif()
    option(WCH_USBHS_FAST_IRQ "USBHS 已预装整包可在纯整数 M 态直接续传" ON)
    if(WCH_USBHS_FAST_IRQ AND WCH_FAST_SWITCH AND WCH_INTEGER_ONLY AND NOT WCH_TRACE AND
       NOT WCH_EXAMPLE_NEEDS_TRACE AND NOT WCH_EXAMPLE_USBX_COMPOSITE)
        target_compile_definitions(abi INTERFACE WCH_USBHS_FAST_IRQ)
    endif()
endif()
target_sources(single PRIVATE ${ux_port_sources} "${ux_dcd_source}")
message(STATUS "USBX ${UX_TAG}, ${WCH_TARGET} ${WCH_USBX_PORT} Device classes=${WCH_EXAMPLE_USBX_CLASSES}")
