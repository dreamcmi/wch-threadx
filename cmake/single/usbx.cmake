# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32V317WCU6 的 USBHS、USBFS 装配 USBX 设备栈、所需设备类和控制器驱动。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
wch_attach_usbx(single)

set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
set(fs_drivers "${WCH_BOARD_DIR}/${WCH_SOC}/usbfs.c" "${usbfs}/ux_dcd_wch_usbfs.c")
if(WCH_USBX_PORT STREQUAL "HS")
    option(WCH_USBHS_FAST_IRQ "USBHS 已预装整包可在纯整数 M 态直接续传" ON)
    if(WCH_USBHS_FAST_IRQ AND WCH_FAST_SWITCH AND WCH_INTEGER_ONLY AND NOT WCH_TRACE AND
       NOT WCH_EXAMPLE_NEEDS_TRACE AND NOT WCH_EXAMPLE_USBX_COMPOSITE)
        target_compile_definitions(abi INTERFACE WCH_USBHS_FAST_IRQ)
    endif()
    target_include_directories(abi INTERFACE "${usbhs}")
    target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbhs.c" "${usbhs}/ux_dcd_wch.c")
else()
    target_compile_definitions(abi INTERFACE WCH_USBX_FS)
    target_include_directories(abi INTERFACE "${usbfs}")
    target_sources(single PRIVATE ${fs_drivers})
endif()
message(STATUS "USBX ${UX_TAG}, CH32V317 ${WCH_USBX_PORT} Device classes=${WCH_EXAMPLE_USBX_CLASSES}")
