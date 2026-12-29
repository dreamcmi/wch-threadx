# SPDX-License-Identifier: Apache-2.0
## @file dependencies.cmake
# @brief 只使用当前板型的原厂包。下载由 fetch.py 完成，配置时不联网。
include("${PROJECT_SOURCE_DIR}/manifests/versions.cmake")
foreach(key LABEL ROOT URL SHA INCLUDE)
    if(NOT DEFINED WCH_${WCH_SDK}_${key})
        message(FATAL_ERROR "Missing WCH_${WCH_SDK}_${key} in manifests/versions.cmake")
    endif()
    set(WCH_${key} "${WCH_${WCH_SDK}_${key}}")
endforeach()
string(SUBSTRING "${TX_TAG}" 1 -1 TX_DIR)
set(TX "${PROJECT_SOURCE_DIR}/third_party/threadx-${TX_DIR}")
set(EVT "${PROJECT_SOURCE_DIR}/third_party/${WCH_LABEL}/${WCH_ROOT}")
set(PORT "${PROJECT_SOURCE_DIR}/ports/threadx/${WCH_PORT}")
# 板级入口沿用清单分组。组件共用配置头，节拍和向量按芯片选用。
set(WCH_BOARD_DIR "${PROJECT_SOURCE_DIR}/boards/${WCH_SERIES}")
set(WCH_CONFIG_DIR "${PROJECT_SOURCE_DIR}/configs")
set(WCH_SOC_ROOT "${PROJECT_SOURCE_DIR}/soc")
if(WCH_SERIES STREQUAL "dual" AND WCH_SOC STREQUAL "ch32h417")
    set(WCH_SOC_DIR "${WCH_SOC_ROOT}/ch32h4")
elseif(WCH_SERIES STREQUAL "single")
    set(WCH_SOC_DIR "${WCH_SOC_ROOT}/common")
else()
    message(FATAL_ERROR "未登记的芯片层实现 ${WCH_SERIES}/${WCH_SOC}")
endif()
set(WCH_EXAMPLE_DIR "${PROJECT_SOURCE_DIR}/examples")
if(NOT IS_DIRECTORY "${EVT}" OR NOT EXISTS "${TX}/common/inc/tx_api.h")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET}")
endif()
message(STATUS "${WCH_TARGET}  ${WCH_LABEL}  ThreadX ${TX_TAG}  GCC ${CMAKE_C_COMPILER_VERSION}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/firmware_versions.h" CONTENT [=[
/**
 * SPDX-License-Identifier: Apache-2.0
 * @file firmware_versions.h
 * @brief 由版本清单生成，供 CMake 和 MRS3 工程共用。
 */
#pragma once
#define WCH_EVT_VERSION "@WCH_LABEL@"
#define TX_RELEASE "@TX_TAG@"
]=] @ONLY)
if(NOT CMAKE_C_COMPILER_VERSION MATCHES "^${WCH_GCC_MAJOR}[.]")
    message(FATAL_ERROR "请使用 WCH GCC ${WCH_GCC_MAJOR}")
endif()
