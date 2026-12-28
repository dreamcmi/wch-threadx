# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 为 CH32V307VCT6 和 CH32V317WCU6 装配 NetX Duo 协议栈、共用 MAC 驱动和各自的 PHY。
include("${PROJECT_SOURCE_DIR}/cmake/netx.cmake")
wch_netx_add_library("${generated}")

# 两个已登记的目标共用 ETH MAC 和链式 DMA，芯片层提供寄存器和修订版配置。
set(netx_soc "${WCH_SOC_DIR}/ch32v30x")
target_include_directories(abi INTERFACE "${WCH_NETX_INC}" "${WCH_NETX_MAC}" "${netx_soc}")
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
target_sources(single PRIVATE "${WCH_BOARD_DIR}/${WCH_SOC}/ethernet.c"
    "${netx_soc}/ethernet_common.c" "${WCH_NETX_MAC}/netx_driver.c")
target_link_libraries(single PRIVATE netxduo)
target_link_options(single PRIVATE "-Wl,--undefined=_nx_version_id")
include("${PROJECT_SOURCE_DIR}/cmake/netx-addons.cmake")
wch_netx_addons("${WCH_NETX_ROOT}")
message(STATUS "NetX Duo ${NX_TAG}, ${phy}, HSE 8 MHz, HCLK 96 MHz，本示例固定启用 TX_NO_WFI")
