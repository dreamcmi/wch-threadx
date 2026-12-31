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
    if(NOT WCH_USBX_PORT MATCHES "^(HS|FS)$")
        message(FATAL_ERROR "WCH_USBX_PORT 必须为 HS 或 FS")
    endif()
endif()
foreach(key WCH_USBX_WINUSB WCH_USBX_CDC_STREAM WCH_USBX_V317_GAP WCH_USBX_HS2 WCH_USBX_FS2 WCH_USBX_USBD)
    if(NOT DEFINED ${key})
        continue()
    endif()
    string(TOUPPER "${${key}}" value)
    if(key STREQUAL "WCH_USBX_V317_GAP" AND value STREQUAL "AUTO")
        # 只规范本次配置的拼写，保留缓存中的自动选择。
        set(WCH_USBX_V317_GAP "auto")
    elseif(NOT value MATCHES "^(ON|OFF|TRUE|FALSE|YES|NO|Y|N|1|0)$")
        if(key STREQUAL "WCH_USBX_V317_GAP")
            message(FATAL_ERROR "WCH_USBX_V317_GAP 必须为 auto 或布尔值")
        endif()
        message(FATAL_ERROR "${key} 必须为布尔值")
    endif()
endforeach()

# @brief 登记全部镜像和其中带内核的镜像，供工程导出和仓库外的镜像验收使用。
function(wch_write_build_info)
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
    set(component_info "\n  \"example\": \"${WCH_EXAMPLE_PATH}\",")
    if(TARGET filex)
        string(APPEND component_info "\n  \"filex\": \"${FX_TAG}\",\n  \"filex_commit\": \"${FX_REV}\",")
    endif()
    if(TARGET levelx)
        if(DEFINED WCH_STORAGE_MHZ)
            string(APPEND component_info "\n  \"storage_mhz\": ${WCH_STORAGE_MHZ},")
        endif()
        string(APPEND component_info "\n  \"levelx\": \"${LX_TAG}\",\n  \"levelx_commit\": \"${LX_REV}\",")
        string(APPEND component_info "\n  \"levelx_mode\": \"${WCH_EXAMPLE_LEVELX_MODE}\",")
    endif()
    if(TARGET netxduo)
        string(APPEND component_info "\n  \"netxduo\": \"${NX_TAG}\",\n  \"netxduo_commit\": \"${NX_REV}\",")
        if(DEFINED WCH_NETX_DRIVER_ACTUAL)
            string(APPEND component_info "\n  \"netx_driver\": \"${WCH_NETX_DRIVER_ACTUAL}\",")
        endif()
        if(WCH_NETX_ENABLED_ADDONS)
            list(JOIN WCH_NETX_ENABLED_ADDONS "\", \"" addons)
            string(APPEND component_info "\n  \"netx_addons\": [\"${addons}\"],")
        endif()
    elseif(TARGET usbx)
        string(APPEND component_info "\n  \"usbx\": \"${UX_TAG}\",\n  \"usbx_commit\": \"${UX_REV}\",")
        string(APPEND component_info "\n  \"usbx_port\": \"${WCH_USBX_PORT}\",\n  \"usbx_classes\": \"${WCH_EXAMPLE_USBX_CLASSES}\",")
        # 同为 FS 或 HS 的镜像可能接到不同的物理引脚，额外记录非默认控制器。
        if(WCH_USBX_USBD)
            string(APPEND component_info "\n  \"usbx_controller\": \"USBD\",")
        elseif(WCH_USBX_FS2 OR WCH_USBX_HS2)
            string(APPEND component_info "\n  \"usbx_controller\": \"USB${WCH_USBX_PORT}2\",")
        endif()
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
