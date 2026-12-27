# SPDX-License-Identifier: Apache-2.0
## @file netx.cmake
# @brief 单核和双核共用的 NetX Duo 协议栈装配与青稞端口头生成。

# @brief 校验上游 NetX Duo 源码并生成青稞 nx_port.h，建立 netxduo 静态库。
# @param port_dir 生成 nx_port.h 的输出目录。
function(wch_netx_add_library port_dir)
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
    file(CONFIGURE OUTPUT "${port_dir}/nx_port.h" CONTENT "${nx_header}" @ONLY)

    file(GLOB nx_sources CONFIGURE_DEPENDS "${nx}/common/src/*.c")
    add_library(netxduo STATIC ${nx_sources})
    target_link_libraries(netxduo PUBLIC abi)
    set(WCH_NETX_INC "${nx}/common/inc" PARENT_SCOPE)
    set(WCH_NETX_MAC "${PROJECT_SOURCE_DIR}/ports/netxduo/eth" PARENT_SCOPE)
endfunction()
