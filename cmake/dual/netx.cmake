# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 为 CH32H417QEU6 装配 NetX Duo 协议栈、共用 ETH MAC 驱动和片内 10/100M PHY。
include("${PROJECT_SOURCE_DIR}/cmake/netx.cmake")
set(WCH_NETX_APP "default" CACHE STRING "H417 应用选择，默认保留原服务")
set(netx_plain_apps client v6 files dispatch media access)
set(netx_secure_apps tls13 dtls websecure datagrams ssh wss)
set_property(CACHE WCH_NETX_APP PROPERTY STRINGS default ${netx_plain_apps} ${netx_secure_apps})
if(NOT WCH_NETX_APP STREQUAL "default")
    if((WCH_NETX_APP IN_LIST netx_plain_apps AND WCH_EXAMPLE STREQUAL "netx_addons") OR
       (WCH_NETX_APP IN_LIST netx_secure_apps AND WCH_EXAMPLE STREQUAL "netx_secure" AND NOT WCH_NETX_TLS_MDNS))
        set(netx_app_source "netx_${WCH_NETX_APP}.c")
    else()
        message(FATAL_ERROR "WCH_NETX_APP 与所选 NetX 示例不匹配")
    endif()
endif()
wch_netx_add_library("${CMAKE_CURRENT_BINARY_DIR}")

# 双核镜像仅由运行 NetX Duo 的目标链接 netxduo，引导镜像和 AMP 伴随核不引入网络宏。
target_include_directories(netxduo PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${WCH_NETX_INC}"
    "${WCH_NETX_MAC}" "${WCH_SOC_DIR}")
# 双包池、低水位、硬件接收校验和与接收尾余量会改变 NetX 控制块或包池布局，须三方一致。
if(WCH_NETX_APP STREQUAL "client")
    option(WCH_NETX_UPLOAD "允许直连客户端向测试服务器写入 FTP 和 TFTP 文件" OFF)
    if(WCH_NETX_UPLOAD)
        target_compile_definitions(netxduo PUBLIC WCH_NETX_UPLOAD)
    endif()
    target_compile_definitions(netxduo PUBLIC WCH_NETX_MULTICAST WCH_NETX_DHCP
        NX_DHCP_CLIENT_USER_CREATE_PACKET_POOL)
elseif(WCH_NETX_APP STREQUAL "v6")
    target_compile_definitions(netxduo PUBLIC WCH_NETX_MULTICAST WCH_NETX_DHCPV6
        NX_ENABLE_IPV6_MULTICAST NX_MAX_IPV6_ADDRESSES=5 NX_MAX_MULTICAST_GROUPS=12)
else()
    target_compile_definitions(netxduo PUBLIC NX_DISABLE_IPV6)
endif()
if(WCH_NETX_APP MATCHES "^(v6|files|dispatch|media|access|websecure|datagrams|ssh)$")
    target_compile_definitions(netxduo PUBLIC WCH_NETX_ADDRESS=0xc0a82907UL WCH_NETX_MASK=0xffffff00UL)
endif()
target_compile_definitions(netxduo PUBLIC WCH_NETX WCH_NETX_PAYLOAD=1568u
    NX_DRIVER_DEFERRED_PROCESSING NX_ENABLE_LOW_WATERMARK NX_ENABLE_DUAL_PACKET_POOL
    NX_ENABLE_INTERFACE_CAPABILITY NX_TCP_MAXIMUM_TX_QUEUE=36 NX_TCP_MAXIMUM_RX_QUEUE=40
    NX_IP_PERIODIC_RATE=TX_TIMER_TICKS_PER_SECOND ${trace_definitions})

if(dual_netx_service)
    # 保留 EVT 的 128 KiB V5F 代码区。吞吐回显仍使用独立的收发队列和优化级别。
    target_compile_options(abi INTERFACE -Os)
    target_compile_definitions(netxduo PUBLIC WCH_NETX_SERVICE)
endif()
if(WCH_NETX_APP STREQUAL "ssh")
    include("${PROJECT_SOURCE_DIR}/cmake/dual/netx-ssh.cmake")
    dual_ssh_client()
elseif(WCH_EXAMPLE STREQUAL "netx_secure")
    wch_netx_secure()
    if(WCH_NETX_APP MATCHES "^(tls13|websecure|wss)$")
        # HTTPS、MQTTS 共用一份 TLS 1.3 库，跨文件消除未使用路径以适配 V5F 代码区。
        target_compile_options(netxduo PRIVATE -flto)
        target_link_options(netxduo INTERFACE -flto -flto-partition=one -Os -msave-restore)
        target_compile_definitions(netxduo PUBLIC NX_SECURE_TLS_ENABLE_TLS_1_3 NX_WEB_HTTPS_ENABLE)
        if(WCH_NETX_APP MATCHES "^(tls13|wss)$")
            target_compile_definitions(netxduo PUBLIC NX_SECURE_TLS_SERVER_DISABLED)
        endif()
    elseif(WCH_NETX_APP MATCHES "^(dtls|datagrams)$")
        target_compile_definitions(netxduo PUBLIC NX_SECURE_ENABLE_DTLS)
    endif()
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
    if(WCH_NETX_APP MATCHES "^(tls13|dtls|websecure|datagrams|wss)$")
        set(WCH_NETX_CA "" CACHE FILEPATH "直接签发对端证书的 P-256 CA 公有证书 (PEM)")
        if(WCH_NETX_CERTIFICATE OR WCH_NETX_CA)
            if(NOT WCH_NETX_CERTIFICATE OR NOT EXISTS "${WCH_NETX_CA}")
                message(FATAL_ERROR "直连客户端自定义凭据需提供 WCH_NETX_CERTIFICATE、WCH_NETX_KEY 和 WCH_NETX_CA")
            endif()
            list(APPEND identity_args --ca "${WCH_NETX_CA}")
        endif()
        target_compile_definitions(netxduo PUBLIC WCH_NETX_ADDRESS=0xc0a82907UL WCH_NETX_MASK=0xffffff00UL)
        if(WCH_NETX_APP MATCHES "^(websecure|datagrams)$")
            list(APPEND identity_args --server-ca)
        else()
            list(APPEND identity_args --peer)
        endif()
        list(APPEND identity "${CMAKE_CURRENT_BINARY_DIR}/netx_trust.h")
    endif()
    add_custom_command(OUTPUT ${identity}
        COMMAND "${Python3_EXECUTABLE}" "${generator}" --output "${CMAKE_CURRENT_BINARY_DIR}" ${identity_args}
        DEPENDS "${generator}" ${WCH_NETX_CERTIFICATE} ${WCH_NETX_KEY} ${WCH_NETX_CA} VERBATIM)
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

# @brief V5F 发长帧并收短 ACK 时，避免 ETH DMA 访问 V5F DTCM。
# @param var 链接脚本变量名。V3F 引导和 AMP 心跳都要为 V5F 留出相同区间。
# @param limit V3F 可供 ThreadX 分配的内存上界变量名。
# @param core 当前子镜像的内核。V3F 独立运行时不调用。
function(dual_netx_sections var limit core)
    set(ld "${${var}}")
    set(dma_end 0x2017E000)
    if(dual_netx_service)
        set(dma_start 0x20166000) # 96 KiB
    else()
        set(dma_start 0x2014A000) # 208 KiB
    endif()
    if(core STREQUAL "V3F")
        set(${limit} ${dma_start} PARENT_SCOPE)
        string(APPEND ld "
ASSERT(_susrstack >= ${dma_end}, \"ETH DMA overlaps V3F stack\")
")
    else()
        # GCC 12 松弛前 ITCM 尾部可能越过 DTCM 起点。将 GP 放到 BSS 内部，避免把
        # 这些只读常量误转为 GP 相对寻址。CMake 和 MRS3 共同使用这一份链接脚本。
        if(WCH_NETX_APP MATCHES "^(tls13|websecure|datagrams|files|dispatch|media|access|v6|ssh|wss)$")
            set(old_gp "PROVIDE( __global_pointer$ = . + 0x800 );")
            string(FIND "${ld}" "${old_gp}" gp_pos)
            if(gp_pos EQUAL -1)
                message(FATAL_ERROR "请核对 H417 V5F 链接脚本的 GP 定义")
            endif()
            string(REPLACE "${old_gp}" "PROVIDE( __global_pointer$ = _sbss + 0x2000 );" ld "${ld}")
        endif()
        string(APPEND ld "
MEMORY { ETH_DMA (rw) : ORIGIN = ${dma_start}, LENGTH = ${dma_end} - ${dma_start} }
SECTIONS { .eth_dma (NOLOAD) : { *(.eth_dma) } >ETH_DMA }
ASSERT(SIZEOF(.eth_dma) > 0, \"Missing ETH DMA buffers\")
")
    endif()
    set(${var} "${ld}" PARENT_SCOPE)
endfunction()

# @brief 为运行 NetX Duo 的 H4 镜像装配 ETH HAL、芯片层、板级 PHY 和共用零拷贝驱动。
function(dual_attach_netx name)
    if(NOT name STREQUAL "v3f")
        target_compile_definitions(${name} PRIVATE WCH_NETX_DMA_SRAM)
    endif()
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
