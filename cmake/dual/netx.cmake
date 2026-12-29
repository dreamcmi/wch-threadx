# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 为 CH32H417 装配 NetX Duo（支持片内 10/100M ETH、官方 RAM 驱动、TLS 与独立 Crypto）。
include("${PROJECT_SOURCE_DIR}/cmake/netx.cmake")

if(WCH_EXAMPLE_NETX_MODE STREQUAL "CRYPTO")
    wch_netx_crypto(TRUE)
    function(dual_attach_netx name)
        target_link_libraries(${name} PRIVATE netxduo)
    endfunction()
    message(STATUS "NetX Crypto ${NX_TAG}, CH32H417 standalone")
    return()
endif()

wch_netx_add_library("${CMAKE_CURRENT_BINARY_DIR}")
target_include_directories(netxduo PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${WCH_NETX_INC}"
    "${WCH_SOC_DIR}")

set(nx_defs NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND ${trace_definitions})
if(NOT WCH_EXAMPLE_NETX_IPV6)
    list(APPEND nx_defs NX_DISABLE_IPV6)
else()
    list(APPEND nx_defs NX_ENABLE_IPV6_MULTICAST NX_MAX_IPV6_ADDRESSES=5 NX_MAX_MULTICAST_GROUPS=12)
endif()
if(WCH_EXAMPLE_NETX_MULTICAST)
    list(APPEND nx_defs WCH_NETX_MULTICAST)
endif()

if(dual_network)
    target_include_directories(netxduo PUBLIC "${WCH_NETX_MAC}")
    list(APPEND nx_defs WCH_NETX WCH_NETX_PAYLOAD=1568u
        NX_DRIVER_DEFERRED_PROCESSING NX_ENABLE_LOW_WATERMARK NX_ENABLE_DUAL_PACKET_POOL
        NX_ENABLE_INTERFACE_CAPABILITY NX_TCP_MAXIMUM_TX_QUEUE=24 NX_TCP_MAXIMUM_RX_QUEUE=24)
    if(NOT WCH_EXAMPLE_PATH STREQUAL "NetX/Performance/ThroughputBench")
        # 非吞吐极限压测示例使用 8 RX / 16 TX 紧凑 DMA 槽位，控制在 96 KiB 共享 ETH_DMA 区间内。
        list(APPEND nx_defs WCH_NETX_SERVICE)
    endif()
else()
    list(APPEND nx_defs WCH_NETX_USE_RAM_DRIVER)
endif()
target_compile_definitions(netxduo PUBLIC ${nx_defs})

if(WCH_EXAMPLE_NETX_TLS)
    wch_netx_secure()
    if(WCH_EXAMPLE_PATH STREQUAL "NetX/HTTPS/Server")
        # H417 V5F 代码区上限 128 KiB：HTTPS 服务端裁剪未使用的 TLS 客户端、重协商、分片与统计信息路径。
        target_compile_definitions(netxduo PUBLIC
            NX_SECURE_TLS_CLIENT_DISABLED
            NX_SECURE_TLS_DISABLE_SECURE_RENEGOTIATION
            NX_DISABLE_FRAGMENTATION
            NX_DISABLE_LOOPBACK_INTERFACE
            NX_DISABLE_IP_INFO
            NX_DISABLE_TCP_INFO
            NX_DISABLE_UDP_INFO
            NX_DISABLE_ARP_INFO
            NX_DISABLE_ICMP_INFO
            NX_DISABLE_PACKET_INFO)
        if(TARGET filex)
            target_compile_definitions(filex PUBLIC
                FX_DISABLE_FAST_OPEN
                FX_DISABLE_DIRECT_DATA_READ_CACHE_FILL
                FX_DISABLE_ONE_LINE_FUNCTION)
        endif()
    elseif(WCH_EXAMPLE_PATH MATCHES "^NetX/(HTTPS/Client|MQTT/TlsClient)$")
        target_compile_definitions(netxduo PUBLIC NX_SECURE_TLS_SERVER_DISABLED)
    endif()
    target_compile_options(netxduo PRIVATE -flto)
    if(TARGET filex)
        target_compile_options(filex PRIVATE -flto)
    endif()
    target_link_options(netxduo INTERFACE -flto -flto-partition=one -Os -msave-restore)
endif()

include("${PROJECT_SOURCE_DIR}/cmake/netx-addons.cmake")
wch_netx_addons("${WCH_NETX_ROOT}")

function(dual_netx_sections var limit core)
    set(ld "${${var}}")
    set(dma_end 0x2017E000)
    if(WCH_EXAMPLE_PATH STREQUAL "NetX/Performance/ThroughputBench")
        set(dma_start 0x2014A000) # 208 KiB 吞吐回显共享 ETH DMA 区间
    else()
        set(dma_start 0x20166000) # 96 KiB 协议示例共享 ETH DMA 区间
    endif()
    if(core STREQUAL "V3F")
        set(${limit} ${dma_start} PARENT_SCOPE)
        string(APPEND ld "
ASSERT(_susrstack >= ${dma_end}, \"ETH DMA overlaps V3F stack\")
")
    else()
        if(WCH_EXAMPLE_NETX_TLS OR WCH_EXAMPLE_NETX_ADDONS)
            set(old_gp "PROVIDE( __global_pointer$ = . + 0x800 );")
            string(FIND "${ld}" "${old_gp}" gp_pos)
            if(NOT gp_pos EQUAL -1)
                string(REPLACE "${old_gp}" "PROVIDE( __global_pointer$ = _sbss + 0x2000 );" ld "${ld}")
            endif()
        endif()
        string(APPEND ld "
MEMORY { ETH_DMA (rw) : ORIGIN = ${dma_start}, LENGTH = ${dma_end} - ${dma_start} }
SECTIONS { .eth_dma (NOLOAD) : { *(.eth_dma) } >ETH_DMA }
ASSERT(SIZEOF(.eth_dma) > 0, \"Missing ETH DMA buffers\")
")
    endif()
    set(${var} "${ld}" PARENT_SCOPE)
endfunction()

function(dual_attach_netx name)
    if(dual_network)
        if(NOT name STREQUAL "v3f")
            target_compile_definitions(${name} PRIVATE WCH_NETX_DMA_SRAM)
        endif()
        target_sources(${name}_evt PRIVATE "${SRC}/Peripheral/src/ch32h417_eth.c")
        target_sources(${name} PRIVATE "${WCH_BOARD_DIR}/ethernet.c"
            "${WCH_SOC_DIR}/ethernet.c" "${WCH_NETX_MAC}/netx_driver.c")
    endif()
    target_link_libraries(${name} PRIVATE netxduo)
    target_link_options(${name} PRIVATE "-Wl,--undefined=_nx_version_id")
endfunction()

message(STATUS "NetX Duo ${NX_TAG}, CH32H417 driver=${WCH_NETX_DRIVER_ACTUAL}")
