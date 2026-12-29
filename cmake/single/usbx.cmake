# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32X315MCU6 和 CH32V317WCU6 选择 USBX 设备控制器驱动。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
wch_attach_usbx(single)

if(WCH_TARGET STREQUAL "ch32x315mcu6")
    # X315 和 H417 共用 EP1 OUT、EP2 IN 突发 DMA。X315 用 TIM2 检测整包后的空闲间隔。
    # 实板上空闲执行 WFI 时能收到 SETUP 中断，但 EP0 缓冲区读不到请求内容。
    # 仅此 USBHS 镜像保持内核运行，其他 X315 示例仍沿用通用的空闲策略。
    target_compile_definitions(abi INTERFACE WCH_USBX_X315 TX_NO_WFI)
    target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbhs.c"
        "${WCH_SOC_DIR}/${WCH_SOC}/usbhs.c" "${ux_dcd_source}")
elseif(WCH_USBX_PORT STREQUAL "HS")
    if(WCH_USBX_V317_GAP)
        target_sources(single PRIVATE "${WCH_SOC_DIR}/${WCH_SOC}/usbhs.c")
    endif()
    option(WCH_USBHS_FAST_IRQ "USBHS 已预装整包可在纯整数 M 态直接续传" ON)
    if(WCH_USBHS_FAST_IRQ AND WCH_FAST_SWITCH AND WCH_INTEGER_ONLY AND NOT WCH_TRACE AND
       NOT WCH_EXAMPLE_NEEDS_TRACE AND NOT WCH_EXAMPLE_USBX_COMPOSITE)
        target_compile_definitions(abi INTERFACE WCH_USBHS_FAST_IRQ)
    endif()
    target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbhs.c" "${ux_dcd_source}")
else()
    target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbfs.c" "${ux_dcd_source}")
endif()
message(STATUS "USBX ${UX_TAG}, ${WCH_TARGET} ${WCH_USBX_PORT} Device classes=${WCH_EXAMPLE_USBX_CLASSES}")
