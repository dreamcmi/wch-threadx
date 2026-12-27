# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 为 CH32H417QEU6 装配 NetX Duo 协议栈、共用 ETH MAC 驱动和片内 10/100M PHY。
include("${PROJECT_SOURCE_DIR}/cmake/netx.cmake")
wch_netx_add_library("${CMAKE_CURRENT_BINARY_DIR}")

# 双核镜像仅由运行 NetX Duo 的目标链接 netxduo，引导镜像和 AMP 伴随核不引入网络宏。
target_include_directories(netxduo PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${WCH_NETX_INC}"
    "${WCH_NETX_MAC}" "${WCH_SOC_DIR}")
# 双包池、低水位、硬件接收校验和与接收尾余量会改变 NetX 控制块或包池布局，须三方一致。
target_compile_definitions(netxduo PUBLIC WCH_NETX WCH_NETX_PAYLOAD=1568u NX_DISABLE_IPV6
    NX_DRIVER_DEFERRED_PROCESSING NX_ENABLE_LOW_WATERMARK NX_ENABLE_DUAL_PACKET_POOL
    NX_ENABLE_INTERFACE_CAPABILITY NX_TCP_MAXIMUM_TX_QUEUE=36 NX_TCP_MAXIMUM_RX_QUEUE=40
    NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND ${trace_definitions})

# @brief 为运行 NetX Duo 的 H4 镜像装配 ETH HAL、芯片层、板级 PHY 和共用零拷贝驱动。
function(dual_attach_netx name)
    target_sources(${name}_evt PRIVATE "${SRC}/Peripheral/src/ch32h417_eth.c")
    target_sources(${name} PRIVATE "${WCH_BOARD_DIR}/ethernet.c"
        "${WCH_SOC_DIR}/ethernet.c" "${WCH_NETX_MAC}/netx_driver.c")
    target_link_libraries(${name} PRIVATE netxduo)
    target_link_options(${name} PRIVATE "-Wl,--undefined=_nx_version_id")
endfunction()

message(STATUS "NetX Duo ${NX_TAG}, CH32H417 内置 10/100M PHY, HSE 25 MHz, HCLK 100 MHz")
