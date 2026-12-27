# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32V317WCU6 装配 USBX 设备栈、CDC ACM 或 WinUSB 示例和 USBHS 控制器驱动。
string(SUBSTRING "${UX_TAG}" 1 -1 ux_version)
set(ux "${PROJECT_SOURCE_DIR}/third_party/usbx-${ux_version}")
set(ux_core "${ux}/common/core")
set(ux_classes "${ux}/common/usbx_device_classes")
set(ux_port "${ux}/ports/generic/inc")
set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
if(NOT EXISTS "${ux_core}/inc/ux_api.h" OR NOT EXISTS "${ux_port}/ux_port.h" OR
   NOT EXISTS "${ux_classes}/inc/ux_device_class_cdc_acm.h" OR
   NOT EXISTS "${ux_core}/src/ux_device_stack_microsoft_extension_register.c")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --usbx")
endif()

# 官方 Generic 端口直接复用 ThreadX 的整数类型和中断保护。设备栈和应用共用 ux_user.h。
target_compile_definitions(abi INTERFACE WCH_USBX UX_INCLUDE_USER_DEFINE_FILE)
target_include_directories(abi INTERFACE "${ux_core}/inc" "${ux_classes}/inc" "${ux_port}" "${usbhs}")
file(GLOB ux_sources CONFIGURE_DEPENDS
    "${ux_core}/src/ux_system_*.c" "${ux_core}/src/ux_utility_*.c"
    "${ux_core}/src/ux_trace_*.c" "${ux_core}/src/ux_device_stack_*.c")
if(WCH_USBX_WINUSB)
    set(ux_mode winusb)
    target_compile_definitions(abi INTERFACE WCH_USBX_WINUSB)
else()
    set(ux_mode cdc_acm)
    file(GLOB ux_cdc CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_cdc_acm_*.c")
    list(APPEND ux_sources ${ux_cdc})
endif()
add_library(usbx STATIC ${ux_sources})
target_link_libraries(usbx PUBLIC abi)
target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbhs.c" "${usbhs}/ux_dcd_wch.c")
target_link_libraries(single PRIVATE usbx)
target_link_options(single PRIVATE "-Wl,--undefined=_ux_version_id")
message(STATUS "USBX ${UX_TAG}, CH32V317 USBHS Device ${ux_mode}, HSE 8 MHz, HCLK 144 MHz")
