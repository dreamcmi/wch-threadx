# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为单核与双核系列共用的 USBX 设备示例选取协议栈和设备类。
string(SUBSTRING "${UX_TAG}" 1 -1 ux_version)
set(ux "${PROJECT_SOURCE_DIR}/third_party/usbx-${ux_version}")
set(ux_core "${ux}/common/core")
set(ux_classes "${ux}/common/usbx_device_classes")
set(ux_port "${ux}/ports/generic/inc")
set(ux_example "${PROJECT_SOURCE_DIR}/examples/usbx")
set(ux_echo "${ux_example}/echo.c" "${ux_example}/device.c")
set(usbfs "${PROJECT_SOURCE_DIR}/ports/usbx/usbfs")
if(NOT EXISTS "${ux_core}/inc/ux_api.h" OR NOT EXISTS "${ux_port}/ux_port.h" OR
   NOT EXISTS "${ux_classes}/inc/ux_device_class_cdc_acm.h" OR
   NOT EXISTS "${ux_core}/src/ux_device_stack_microsoft_extension_register.c")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --usbx")
endif()

# 官方 Generic 端口直接复用 ThreadX 的整数类型和中断保护。设备栈和应用共用 ux_user.h。
target_compile_definitions(abi INTERFACE WCH_USBX UX_INCLUDE_USER_DEFINE_FILE)
target_include_directories(abi INTERFACE "${ux_core}/inc" "${ux_classes}/inc" "${ux_port}")
file(GLOB ux_sources CONFIGURE_DEPENDS
    "${ux_core}/src/ux_system_*.c" "${ux_core}/src/ux_utility_*.c"
    "${ux_core}/src/ux_trace_*.c" "${ux_core}/src/ux_device_stack_*.c")
if(WCH_USBX_WINUSB)
    set(ux_mode winusb)
    target_compile_definitions(abi INTERFACE WCH_USBX_WINUSB)
else()
    set(ux_mode cdc_acm)
endif()
if(NOT WCH_USBX_WINUSB OR WCH_USBX_PORT STREQUAL "BOTH")
    file(GLOB ux_cdc CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_cdc_acm_*.c")
endif()
add_library(usbx STATIC ${ux_sources})
target_link_libraries(usbx PUBLIC abi)
if(NOT WCH_USBX_WINUSB)
    target_sources(usbx PRIVATE ${ux_cdc})
endif()

# @brief 连接共用应用和设备栈，在最终镜像中保留 USBX 版本号。
# @param target 运行 USBX 的可执行目标名
function(wch_attach_usbx target)
    target_sources(${target} PRIVATE ${ux_echo} "${ux_example}/${ux_mode}.c")
    target_link_libraries(${target} PRIVATE usbx)
    target_link_options(${target} PRIVATE "-Wl,--undefined=_ux_version_id")
endfunction()
