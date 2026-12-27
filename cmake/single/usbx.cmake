# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32V317WCU6 的 USBHS、USBFS 分别装配 USBX 设备栈和控制器驱动。
string(SUBSTRING "${UX_TAG}" 1 -1 ux_version)
set(ux "${PROJECT_SOURCE_DIR}/third_party/usbx-${ux_version}")
set(ux_core "${ux}/common/core")
set(ux_classes "${ux}/common/usbx_device_classes")
set(ux_port "${ux}/ports/generic/inc")
set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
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
target_link_libraries(single PRIVATE usbx)
target_link_options(single PRIVATE "-Wl,--undefined=_ux_version_id")

set(fs_drivers "${WCH_BOARD_DIR}/${WCH_SOC}/usbfs.c" "${usbfs}/ux_dcd_wch_usbfs.c")
if(NOT WCH_USBX_PORT STREQUAL "FS")
    option(WCH_USBHS_FAST_IRQ "USBHS 已预装整包可在纯整数 M 态直接续传" ON)
    if(WCH_USBHS_FAST_IRQ AND WCH_FAST_SWITCH AND WCH_INTEGER_ONLY AND NOT WCH_TRACE)
        target_compile_definitions(abi INTERFACE WCH_USBHS_FAST_IRQ)
    endif()
    target_include_directories(abi INTERFACE "${usbhs}")
    target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/usbhs.c" "${usbhs}/ux_dcd_wch.c")
endif()
if(WCH_USBX_PORT STREQUAL "FS")
    target_compile_definitions(abi INTERFACE WCH_USBX_FS)
    target_include_directories(abi INTERFACE "${usbfs}")
    target_sources(single PRIVATE ${fs_drivers})
elseif(WCH_USBX_PORT STREQUAL "BOTH")
    set(ux_mode hs_winusb_fs_cdc_acm)
    target_compile_definitions(abi INTERFACE WCH_USBX_DUAL)
    # 共用 ThreadX。FS 版应用、DCD 和 USBX 一起编译并改名，禁止跨库共享设备状态。
    add_library(usbx_fs_raw STATIC ${ux_sources} ${ux_cdc} ${fs_drivers} "${WCH_EXAMPLE_DIR}/usbx.c")
    target_link_libraries(usbx_fs_raw PRIVATE abi)
    target_compile_definitions(usbx_fs_raw PRIVATE WCH_USBX_FS)
    target_include_directories(usbx_fs_raw PRIVATE "${usbfs}")
    set_property(SOURCE ${fs_drivers} "${WCH_EXAMPLE_DIR}/usbx.c"
        APPEND PROPERTY COMPILE_OPTIONS -Wall -Wextra -Werror)
    set(fs_archive "${CMAKE_CURRENT_BINARY_DIR}/libusbx_fs.a")
    set(isolate "${CMAKE_CURRENT_LIST_DIR}/usbx-isolate.cmake")
    add_custom_command(OUTPUT "${fs_archive}"
        BYPRODUCTS "${fs_archive}.syms"
        COMMAND "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}" "-DOBJCOPY=${CMAKE_OBJCOPY}"
            "-DINPUT=$<TARGET_FILE:usbx_fs_raw>" "-DOUTPUT=${fs_archive}" -P "${isolate}"
        DEPENDS usbx_fs_raw "${isolate}" VERBATIM)
    add_custom_target(usbx_fs DEPENDS "${fs_archive}")
    add_dependencies(single usbx_fs)
    target_link_libraries(single PRIVATE "${fs_archive}")
    target_link_options(single PRIVATE "-Wl,--undefined=wch_fs__ux_version_id")
endif()
message(STATUS "USBX ${UX_TAG}, CH32V317 ${WCH_USBX_PORT} Device ${ux_mode}, HSE 8 MHz, HCLK 144 MHz")
