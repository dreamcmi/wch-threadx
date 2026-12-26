# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 为 CH32V307VCT6 和 CH32V317WCU6 装配 NetX Duo 协议栈、共用 MAC 驱动和各自的 PHY。
string(SUBSTRING "${NX_TAG}" 1 -1 nx_version)
set(nx "${PROJECT_SOURCE_DIR}/third_party/netxduo-${nx_version}")
set(nx_port "${nx}/ports/cortex_m3/gnu/inc/nx_port.h")
if(NOT EXISTS "${nx}/common/inc/nx_api.h" OR NOT EXISTS "${nx_port}")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --netx")
endif()

# 该版本没有 RV32 端口。上游小端 GNU 头仅使用 C 和字节序内建函数，
# 保留原有调用上下文检查和许可，在构建副本中替换处理器标识。
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${nx_port}")
file(SHA256 "${nx_port}" nx_port_sha)
if(NOT nx_port_sha STREQUAL NX_PORT_SHA)
    message(FATAL_ERROR "NetX Duo GNU 端口头已变化，请重新核对 RV32 兼容性")
endif()
file(READ "${nx_port}" nx_header)
string(REPLACE "Cortex-M3/GNU" "WCH QingKe RV32/GNU" nx_header "${nx_header}")
file(CONFIGURE OUTPUT "${generated}/nx_port.h" CONTENT "${nx_header}" @ONLY)

# 两个已登记的目标共用 ETH MAC 和链式 DMA，芯片层提供寄存器和修订版配置。
set(netx_mac "${PROJECT_SOURCE_DIR}/ports/netxduo/eth")
set(netx_soc "${WCH_SOC_DIR}/ch32v30x")
target_include_directories(abi INTERFACE "${nx}/common/inc" "${netx_mac}" "${netx_soc}")
if(WCH_TARGET STREQUAL "ch32v317wcu6")
    target_compile_definitions(abi INTERFACE WCH_NETX_V317 NX_TCP_MAXIMUM_TX_QUEUE=4
        NX_ENABLE_INTERFACE_CAPABILITY)
    set(phy "CH32V317 RMII, PLL3 100 MHz")
else()
    set(phy "CH32V307 10M, PLL3 60 MHz")
endif()
# V307 内置 PHY 实测在空闲 WFI 时会丢失接收进度。两个 NetX 示例都保持开中断轮询。
# 双包池和低水位会改变 NetX 控制块布局，协议栈、驱动和应用必须一致。
target_compile_definitions(abi INTERFACE WCH_NETX TX_NO_WFI NX_DISABLE_IPV6 NX_DRIVER_DEFERRED_PROCESSING
    NX_ENABLE_LOW_WATERMARK NX_ENABLE_DUAL_PACKET_POOL NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND)
file(GLOB nx_sources CONFIGURE_DEPENDS "${nx}/common/src/*.c")
add_library(netxduo STATIC ${nx_sources})
target_link_libraries(netxduo PUBLIC abi)
target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/ethernet.c"
    "${netx_soc}/ethernet_common.c" "${netx_mac}/netx_driver.c")
target_link_libraries(single PRIVATE netxduo)
target_link_options(single PRIVATE "-Wl,--undefined=_nx_version_id")
message(STATUS "NetX Duo ${NX_TAG}, ${phy}, HSE 8 MHz, HCLK 96 MHz，本示例固定启用 TX_NO_WFI")
