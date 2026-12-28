# SPDX-License-Identifier: Apache-2.0
## @file netx-ssh.cmake
# @brief 可选的 wolfSSH 客户端。其余镜像不引入这些源码或头文件。

# @brief 构建 SSH 和 SFTP，默认只在构建目录生成一次性直连凭据。
function(dual_ssh_client)
    string(REGEX REPLACE "^v" "" ssh_version "${WS_TAG}")
    string(REGEX REPLACE "^v" "" ssl_version "${WC_TAG}")
    set(ssh "${PROJECT_SOURCE_DIR}/third_party/wolfssh-${ssh_version}")
    set(ssl "${PROJECT_SOURCE_DIR}/third_party/wolfssl-${ssl_version}")
    if(NOT EXISTS "${ssh}/wolfssh/ssh.h" OR NOT EXISTS "${ssl}/wolfssl/wolfcrypt/settings.h")
        message(FATAL_ERROR "请先运行 python tools/fetch.py --target ch32h417qeu6 --ssh")
    endif()
    foreach(unit ssh internal io log port ossh wolfsftp)
        target_sources(netxduo PRIVATE "${ssh}/src/${unit}.c")
    endforeach()
    foreach(unit aes asn coding ecc hash hmac memory random sha256 signature sp_c32 sp_int wc_port wolfmath)
        target_sources(netxduo PRIVATE "${ssl}/wolfcrypt/src/${unit}.c")
    endforeach()
    target_include_directories(netxduo PUBLIC "${ssh}" "${ssl}" "${PROJECT_SOURCE_DIR}/configs/dual/ssh")
    target_compile_definitions(netxduo PUBLIC WCH_NETX_RANDOM WCH_NETX_SERVICE_STACK=32768 WOLFSSL_USER_SETTINGS)
    target_compile_options(netxduo PRIVATE -flto)
    target_link_options(netxduo INTERFACE -flto -flto-partition=one -Os -msave-restore)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(generator "${PROJECT_SOURCE_DIR}/tools/dual/netx_ssh.py")
    set(identity "${CMAKE_CURRENT_BINARY_DIR}/ssh_client.h" "${CMAKE_CURRENT_BINARY_DIR}/ssh_peer.h")
    add_custom_command(OUTPUT ${identity}
        COMMAND "${Python3_EXECUTABLE}" "${generator}" "${CMAKE_CURRENT_BINARY_DIR}"
        DEPENDS "${generator}" VERBATIM)
    add_custom_target(netx_credentials DEPENDS ${identity})
endfunction()
