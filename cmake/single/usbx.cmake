# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 为 CH32V317WCU6 的 USBHS、USBFS 分别装配 USBX 设备栈和控制器驱动。
include("${PROJECT_SOURCE_DIR}/cmake/usbx.cmake")
wch_attach_usbx(single)

set(usbhs "${PROJECT_SOURCE_DIR}/ports/usbx/usbhs")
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
    set(fs_app ${ux_echo} "${ux_example}/cdc_acm.c")
    add_library(usbx_fs_raw STATIC ${ux_sources} ${ux_cdc} ${fs_drivers} ${fs_app})
    target_link_libraries(usbx_fs_raw PRIVATE abi)
    target_compile_definitions(usbx_fs_raw PRIVATE WCH_USBX_FS)
    target_include_directories(usbx_fs_raw PRIVATE "${usbfs}")
    set_property(SOURCE ${fs_drivers} ${fs_app}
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
