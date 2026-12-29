# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 单核和双核共用的 NetX Duo 协议栈、NetX Crypto 与 NetX Secure 装配。
string(SUBSTRING "${NX_TAG}" 1 -1 nx_version)
set(WCH_NETX_ROOT "${PROJECT_SOURCE_DIR}/third_party/netxduo-${nx_version}")

# @brief 检查从锁定版 NetX Duo 选出的端口头。上游有变动时须重新核对 ABI。
function(wch_netx_check_port header hash)
    if(NOT EXISTS "${header}")
        message(FATAL_ERROR "缺少 ${header}，请运行 python tools/fetch.py --target ${WCH_TARGET} --netx")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${header}")
    file(SHA256 "${header}" sha)
    if(NOT sha STREQUAL hash)
        message(FATAL_ERROR "${header} 已变化，请重新核对 RV32 兼容性")
    endif()
endfunction()

# @brief 独立 Crypto 不需要 IP 栈。TLS 则共用网络栈的端口、随机数源和类型定义。
function(wch_netx_crypto standalone)
    set(crypto "${WCH_NETX_ROOT}/crypto_libraries")
    set(port "${crypto}/ports/cortex_m3/gnu/inc")
    wch_netx_check_port("${port}/nx_crypto_port.h" "${NX_CRYPTO_PORT_SHA}")
    file(GLOB sources CONFIGURE_DEPENDS "${crypto}/src/*.c")
    if(standalone)
        add_library(netxduo STATIC ${sources})
        target_link_libraries(netxduo PUBLIC abi)
        if(WCH_SERIES STREQUAL "single")
            target_include_directories(abi INTERFACE "${crypto}/inc" "${port}")
            target_compile_definitions(abi INTERFACE NX_CRYPTO_STANDALONE_ENABLE
                ALIGN_TYPE=ULONG NX_SECURE_KEY_CLEAR)
            return()
        endif()
        if(WCH_TARGET STREQUAL "ch32h417qeu6")
            file(READ "${port}/nx_crypto_port.h" crypto_header)
            set(port "${CMAKE_CURRENT_BINARY_DIR}/crypto")
            file(CONFIGURE OUTPUT "${port}/nx_crypto_port.h"
                CONTENT "#include \"netx_random.h\"\n${crypto_header}" @ONLY)
            target_include_directories(netxduo PUBLIC "${WCH_SOC_DIR}")
            target_compile_definitions(netxduo PUBLIC WCH_NETX_RANDOM)
        endif()
        target_compile_definitions(netxduo PUBLIC NX_CRYPTO_STANDALONE_ENABLE ALIGN_TYPE=ULONG
            ${trace_definitions})
    else()
        target_sources(netxduo PRIVATE ${sources})
    endif()
    if(WCH_SERIES STREQUAL "single")
        target_include_directories(abi INTERFACE "${crypto}/inc" "${port}")
        target_compile_definitions(abi INTERFACE NX_SECURE_KEY_CLEAR)
    else()
        target_include_directories(netxduo PUBLIC "${crypto}/inc" "${port}")
        target_compile_definitions(netxduo PUBLIC NX_SECURE_KEY_CLEAR)
    endif()
endfunction()

# @brief 使已完成握手的 TLS 1.2 服务器在 session_end 中可应答正常关闭告警。
function(wch_netx_secure_receive sources_var original)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${original}")
    file(SHA256 "${original}" sha)
    if(NOT sha STREQUAL NX_SECURE_RECEIVE_SHA)
        message(FATAL_ERROR "NetX Secure 接收逻辑已变化，请核对 TLS 1.2 关闭告警处理")
    endif()
    file(READ "${original}" source)
    set(assignment "tls_session -> nx_secure_tls_server_state = NX_SECURE_TLS_SERVER_STATE_ERROR;")
    string(FIND "${source}" "${assignment}" first)
    string(FIND "${source}" "${assignment}" last REVERSE)
    if(first LESS 0 OR NOT first EQUAL last)
        message(FATAL_ERROR "NetX Secure 服务器错误状态赋值位置不唯一")
    endif()
    string(REPLACE "${assignment}" [=[/* RFC 5246 7.2.1: allow session_end to reply to close_notify. */
            if (error_number != NX_SECURE_TLS_ALERT_RECEIVED ||
                tls_session -> nx_secure_tls_server_state != NX_SECURE_TLS_SERVER_STATE_HANDSHAKE_FINISHED ||
                tls_session -> nx_secure_tls_received_alert_level != NX_SECURE_TLS_ALERT_LEVEL_WARNING ||
                tls_session -> nx_secure_tls_received_alert_value != NX_SECURE_TLS_ALERT_CLOSE_NOTIFY)
            {
                tls_session -> nx_secure_tls_server_state = NX_SECURE_TLS_SERVER_STATE_ERROR;
            }]=] source "${source}")
    set(copy "${CMAKE_CURRENT_BINARY_DIR}/nx_secure_tls_session_receive_records.c")
    file(CONFIGURE OUTPUT "${copy}" CONTENT "/* WCH NetX Secure: TLS 1.2 close_notify */\n${source}" @ONLY)
    list(REMOVE_ITEM ${sources_var} "${original}")
    list(APPEND ${sources_var} "${copy}")
    set(${sources_var} "${${sources_var}}" PARENT_SCOPE)
endfunction()

# @brief TLS 与 X.509 共用官方 Crypto 方法；CH32H417 自动绑定片上 TRNG。
function(wch_netx_secure)
    wch_netx_crypto(FALSE)
    set(secure "${WCH_NETX_ROOT}/nx_secure")
    wch_netx_check_port("${secure}/ports/nx_secure_port.h" "${NX_SECURE_PORT_SHA}")
    file(GLOB sources CONFIGURE_DEPENDS "${secure}/src/*.c")
    wch_netx_secure_receive(sources "${secure}/src/nx_secure_tls_session_receive_records.c")
    target_sources(netxduo PRIVATE ${sources})
    set(sec_defs NX_SECURE_ENABLE NX_SECURE_ENABLE_ECC_CIPHERSUITE NX_SECURE_ENABLE_AEAD_CIPHER)
    if(WCH_TARGET STREQUAL "ch32h417qeu6")
        list(APPEND sec_defs WCH_NETX_RANDOM)
    endif()
    if(WCH_SERIES STREQUAL "single")
        target_include_directories(abi INTERFACE "${secure}/inc" "${secure}/ports")
        target_compile_definitions(abi INTERFACE ${sec_defs})
    else()
        target_include_directories(netxduo PUBLIC "${secure}/inc" "${secure}/ports")
        target_compile_definitions(netxduo PUBLIC ${sec_defs})
    endif()
endfunction()

# @brief 校验上游 NetX Duo 源码并生成青稞 nx_port.h，建立 netxduo 静态库。
# @param port_dir 生成 nx_port.h 的输出目录。
function(wch_netx_add_library port_dir)
    set(nx "${WCH_NETX_ROOT}")
    set(nx_port "${nx}/ports/cortex_m3/gnu/inc/nx_port.h")
    if(NOT EXISTS "${nx}/common/inc/nx_api.h" OR NOT EXISTS "${nx_port}")
        message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --netx")
    endif()

    wch_netx_check_port("${nx_port}" "${NX_PORT_SHA}")
    file(READ "${nx_port}" nx_header)
    string(REPLACE "Cortex-M3/GNU" "WCH QingKe RV32/GNU" nx_header "${nx_header}")
    if(WCH_EXAMPLE_NETX_TLS AND WCH_TARGET STREQUAL "ch32h417qeu6")
        string(PREPEND nx_header "#include \"netx_random.h\"\n")
    endif()
    file(CONFIGURE OUTPUT "${port_dir}/nx_port.h" CONTENT "${nx_header}" @ONLY)

    file(GLOB nx_sources CONFIGURE_DEPENDS "${nx}/common/src/*.c")
    add_library(netxduo STATIC ${nx_sources})
    target_link_libraries(netxduo PUBLIC abi)
    set(WCH_NETX_INC "${nx}/common/inc" PARENT_SCOPE)
    set(WCH_NETX_MAC "${PROJECT_SOURCE_DIR}/ports/netxduo/eth" PARENT_SCOPE)
endfunction()
