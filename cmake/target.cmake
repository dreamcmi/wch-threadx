# SPDX-License-Identifier: Apache-2.0
## @file target.cmake
# @brief 在选择编译器前确定板型。目录名只从已登记的条目里取。
set(registry "${CMAKE_CURRENT_LIST_DIR}/../manifests/targets.json")
file(READ "${registry}" catalog)
string(JSON default_board GET "${catalog}" default)
set(WCH_TARGET "${default_board}" CACHE STRING "目标板，参见 manifests/targets.json")
string(JSON board ERROR_VARIABLE error GET "${catalog}" targets "${WCH_TARGET}")
if(error OR NOT WCH_TARGET MATCHES "^[a-z][a-z0-9_]*$")
    message(FATAL_ERROR "Unknown WCH_TARGET: ${WCH_TARGET}. 请先查阅 manifests/targets.json")
endif()
string(JSON kind TYPE "${catalog}" targets "${WCH_TARGET}")
if(kind STREQUAL "STRING")
    string(JSON board GET "${catalog}" profiles "${board}")
endif()
if(DEFINED WCH_CONFIGURED_TARGET AND NOT WCH_TARGET STREQUAL WCH_CONFIGURED_TARGET)
    message(FATAL_ERROR "Changing WCH_TARGET requires a new build directory")
endif()
set(WCH_CONFIGURED_TARGET "${WCH_TARGET}" CACHE INTERNAL "防止两块板共用缓存和镜像")
foreach(field series soc port sdk)
    string(JSON value GET "${board}" ${field})
    if(NOT value MATCHES "^[A-Za-z][A-Za-z0-9_]*$")
        message(FATAL_ERROR "Invalid ${field} for ${WCH_TARGET}")
    endif()
    string(TOUPPER "${field}" key)
    set(WCH_${key} "${value}")
endforeach()
string(JSON WCH_GCC_MAJOR GET "${board}" gcc)
if(NOT WCH_GCC_MAJOR MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "Invalid gcc for ${WCH_TARGET}")
endif()
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES WCH_GCC_MAJOR)

if(DEFINED WCH_USBX_PORT)
    if(NOT WCH_USBX_PORT MATCHES "^(HS|FS|BOTH)$")
        message(FATAL_ERROR "WCH_USBX_PORT 必须为 HS、FS 或 BOTH")
    endif()
    if(NOT WCH_USBX_PORT STREQUAL "HS" AND NOT WCH_EXAMPLE STREQUAL "usbx")
        message(FATAL_ERROR "WCH_USBX_PORT=FS 或 BOTH 仅用于 WCH_EXAMPLE=usbx")
    endif()
endif()
if(DEFINED WCH_USBX_WINUSB)
    string(TOUPPER "${WCH_USBX_WINUSB}" winusb)
    if(NOT winusb MATCHES "^(ON|OFF|TRUE|FALSE|YES|NO|Y|N|1|0)$")
        message(FATAL_ERROR "WCH_USBX_WINUSB 必须为布尔值")
    endif()
    if(WCH_USBX_WINUSB AND NOT WCH_EXAMPLE STREQUAL "usbx")
        message(FATAL_ERROR "WCH_USBX_WINUSB=ON 仅用于 WCH_EXAMPLE=usbx")
    endif()
endif()

# @brief 登记全部镜像和其中带内核的镜像，供工程导出和仓库外的镜像验收使用。
function(wch_write_build_info)
    if((NOT "${WCH_NETX_ADDONS}" STREQUAL "" OR WCH_NETX_PPPOE_ROLE)
       AND NOT WCH_EXAMPLE MATCHES "^(netx|netx_secure|netx_addons)$")
        message(FATAL_ERROR "WCH_NETX_ADDONS 和 WCH_NETX_PPPOE_ROLE 需要含 IP 栈的 NetX Duo 示例")
    endif()
    if(WCH_NETX_TLS_MDNS AND NOT WCH_EXAMPLE STREQUAL "netx_secure")
        message(FATAL_ERROR "WCH_NETX_TLS_MDNS 仅用于 WCH_EXAMPLE=netx_secure")
    endif()
    if(NOT WCH_IMAGES OR NOT WCH_KERNEL_IMAGES)
        message(FATAL_ERROR "目标板没有登记可用的 ThreadX 镜像")
    endif()
    foreach(image IN LISTS WCH_IMAGES WCH_KERNEL_IMAGES)
        if(NOT TARGET ${image} OR NOT image IN_LIST WCH_IMAGES OR NOT image MATCHES "^[a-z][a-z0-9_]*$")
            message(FATAL_ERROR "Invalid image: ${image}")
        endif()
    endforeach()
    list(JOIN WCH_IMAGES "\", \"" images)
    list(JOIN WCH_KERNEL_IMAGES "\", \"" kernels)
    set(component_info "")
    if(TARGET filex)
        set(component_info "\n  \"filex\": \"${FX_TAG}\",\n  \"filex_commit\": \"${FX_REV}\",")
    endif()
    if(TARGET levelx)
        string(APPEND component_info "\n  \"storage_mhz\": ${WCH_STORAGE_MHZ},")
        string(APPEND component_info "\n  \"levelx\": \"${LX_TAG}\",\n  \"levelx_commit\": \"${LX_REV}\",")
        string(APPEND component_info "\n  \"levelx_media\": \"${WCH_LEVELX_MEDIA}\",")
    endif()
    if(TARGET netxduo)
        string(APPEND component_info "\n  \"netxduo\": \"${NX_TAG}\",\n  \"netxduo_commit\": \"${NX_REV}\",")
        if(WCH_EXAMPLE MATCHES "^netx_")
            string(APPEND component_info "\n  \"netx_example\": \"${WCH_EXAMPLE}\",")
        endif()
        if(WCH_NETX_ENABLED_ADDONS)
            list(JOIN WCH_NETX_ENABLED_ADDONS "\", \"" addons)
            string(APPEND component_info "\n  \"netx_addons\": [\"${addons}\"],")
        endif()
        if(WCH_NETX_PPPOE_ROLE)
            string(APPEND component_info "\n  \"netx_pppoe_role\": \"${WCH_NETX_PPPOE_ROLE}\",")
        endif()
    elseif(TARGET usbx)
        set(component_info "\n  \"usbx\": \"${UX_TAG}\",\n  \"usbx_commit\": \"${UX_REV}\",")
        string(APPEND component_info "\n  \"usbx_port\": \"${WCH_USBX_PORT}\",\n  \"usbx_mode\": \"${ux_mode}\",")
    endif()
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/wch-target.json" CONTENT [=[
{
  "SPDX-License-Identifier": "Apache-2.0",
  "@file": "wch-target.json",
  "@brief": "当前构建的目标、依赖和镜像，重新配置时自动生成。",
  "target": "@WCH_TARGET@",
  "image_format": 1,
  "series": "@WCH_SERIES@",
  "soc": "@WCH_SOC@",
  "port": "@WCH_PORT@",
  "evt": "@WCH_LABEL@",
  "threadx": "@TX_TAG@",
  "commit": "@TX_REV@",@component_info@
  "compiler": "@CMAKE_C_COMPILER_VERSION@",
  "images": ["@images@"],
  "kernels": ["@kernels@"]
}
]=] @ONLY)
endfunction()
