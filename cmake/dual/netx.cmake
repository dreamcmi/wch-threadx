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

if(dual_netx_service)
    # 保留 EVT 的 128 KiB V5F 代码区。吞吐回显仍使用独立的收发队列和优化级别。
    target_compile_options(abi INTERFACE -Os)
    target_compile_definitions(netxduo PUBLIC WCH_NETX_SERVICE)
endif()
if(WCH_EXAMPLE STREQUAL "netx_secure")
    wch_netx_secure()
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(WCH_NETX_CERTIFICATE "" CACHE FILEPATH "P-256 服务器测试证书 (PEM)")
    set(WCH_NETX_KEY "" CACHE FILEPATH "对应的 P-256 测试私钥 (PEM)")
    set(generator "${PROJECT_SOURCE_DIR}/tools/dual/netx_credentials.py")
    set(identity_args "")
    if(WCH_NETX_CERTIFICATE OR WCH_NETX_KEY)
        if(NOT EXISTS "${WCH_NETX_CERTIFICATE}" OR NOT EXISTS "${WCH_NETX_KEY}")
            message(FATAL_ERROR "请成对提供 WCH_NETX_CERTIFICATE 和 WCH_NETX_KEY")
        endif()
        list(APPEND identity_args --certificate "${WCH_NETX_CERTIFICATE}" --key "${WCH_NETX_KEY}")
    endif()
    set(identity "${CMAKE_CURRENT_BINARY_DIR}/netx_credentials.h" "${CMAKE_CURRENT_BINARY_DIR}/netx_server.pem")
    add_custom_command(OUTPUT ${identity}
        COMMAND "${Python3_EXECUTABLE}" "${generator}" --output "${CMAKE_CURRENT_BINARY_DIR}" ${identity_args}
        DEPENDS "${generator}" ${WCH_NETX_CERTIFICATE} ${WCH_NETX_KEY} VERBATIM)
    add_custom_target(netx_credentials DEPENDS ${identity})
elseif(WCH_EXAMPLE STREQUAL "netx_addons")
    set(WCH_NETX_PEER_IP "169.254.156.118" CACHE STRING "直连 DNS、SNTP 和 MQTT 主机的 IPv4 地址")
    set(WCH_NETX_SNTP_PORT "123" CACHE STRING "直连主机上的 SNTP 服务端 UDP 端口")
    if(NOT WCH_NETX_SNTP_PORT MATCHES "^[1-9][0-9]*$" OR WCH_NETX_SNTP_PORT GREATER 65535)
        message(FATAL_ERROR "WCH_NETX_SNTP_PORT 需要 1 到 65535 的十进制端口号")
    endif()
    if(NOT WCH_NETX_SNTP_PORT STREQUAL "123")
        target_compile_definitions(netxduo PUBLIC NX_SNTP_SERVER_UDP_PORT=${WCH_NETX_SNTP_PORT})
    endif()
    string(REPLACE "." ";" octets "${WCH_NETX_PEER_IP}")
    list(LENGTH octets count)
    if(NOT count EQUAL 4)
        message(FATAL_ERROR "WCH_NETX_PEER_IP 必须是点分十进制 IPv4 地址")
    endif()
    set(peer 0)
    foreach(octet IN LISTS octets)
        if(NOT octet MATCHES "^(0|[1-9][0-9]?[0-9]?)$" OR octet GREATER 255)
            message(FATAL_ERROR "WCH_NETX_PEER_IP 各段必须在 0 到 255 之间")
        endif()
        math(EXPR peer "(${peer} << 8) | ${octet}" OUTPUT_FORMAT HEXADECIMAL)
    endforeach()
    target_compile_definitions(netxduo PUBLIC WCH_NETX_PEER_IP=${peer}UL)
endif()
include("${PROJECT_SOURCE_DIR}/cmake/netx-addons.cmake")
wch_netx_addons("${WCH_NETX_ROOT}")

# @brief 为运行 NetX Duo 的 H4 镜像装配 ETH HAL、芯片层、板级 PHY 和共用零拷贝驱动。
function(dual_attach_netx name)
    target_sources(${name}_evt PRIVATE "${SRC}/Peripheral/src/ch32h417_eth.c")
    target_sources(${name} PRIVATE "${WCH_BOARD_DIR}/ethernet.c"
        "${WCH_SOC_DIR}/ethernet.c" "${WCH_NETX_MAC}/netx_driver.c")
    if(dual_netx_service)
        target_sources(${name} PRIVATE "${WCH_EXAMPLE_DIR}/netx_service.c")
    endif()
    if(TARGET netx_credentials)
        add_dependencies(${name} netx_credentials)
    endif()
    target_link_libraries(${name} PRIVATE netxduo)
    target_link_options(${name} PRIVATE "-Wl,--undefined=_nx_version_id")
endfunction()

message(STATUS "NetX Duo ${NX_TAG}, CH32H417 内置 10/100M PHY, HSE 25 MHz, HCLK 100 MHz")
