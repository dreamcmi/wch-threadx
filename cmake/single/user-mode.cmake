# SPDX-License-Identifier: Apache-2.0
## @file user-mode.cmake
# @brief 单核青稞 M/U 混合态与硬件 PMP 的选项、源码分流与小容量内存配置。

set(WCH_USER_CODE_SIZE "auto" CACHE STRING "单核 U 代码区字节数（auto 或 2 的幂，位于 Flash）")
set(WCH_USER_DATA_SIZE "auto" CACHE STRING "单核 U 数据区字节数（auto 或 2 的幂，位于 SRAM）")

# @brief 汇总传递给 tools/single/prepare.py 的混合态与 PMP 参数。
function(single_user_prepare_args output)
    set(args)
    if(WCH_USER_MODE)
        list(APPEND args --user-mode --user-code-size "${WCH_USER_CODE_SIZE}"
                         --user-data-size "${WCH_USER_DATA_SIZE}")
    endif()
    if(WCH_PMP)
        list(APPEND args --pmp)
    endif()
    set(${output} "${args}" PARENT_SCOPE)
endfunction()

# @brief 在创建镜像目标前处理小容量芯片的混合态内核配置，保持 tx_user.h 无模式宏叠套。
function(single_user_configure_abi)
    if(WCH_USER_MODE AND WCH_RAM_KB LESS_EQUAL 12)
        # 10~12 KiB 芯片开启 U 态时把软件定时器回调放进节拍 ISR，省出 1280 B 定时器线程栈。
        target_compile_definitions(abi INTERFACE TX_TIMER_PROCESS_IN_ISR)
    endif()
endfunction()

# @brief 按纯 M 态、M/U 无 PMP、M/U + PMP 分别装配独立源码文件，避免在正常代码里叠加 #if。
function(single_user_attach target)
    if(WCH_USER_MODE)
        target_sources(${target} PRIVATE "${WCH_SOC_DIR}/user_mode.c")
        if(WCH_PMP)
            target_sources(${target} PRIVATE "${WCH_SOC_DIR}/pmp.c")
        else()
            target_sources(${target} PRIVATE "${WCH_SOC_DIR}/pmp_stub.c")
        endif()
    else()
        target_sources(${target} PRIVATE "${WCH_SOC_DIR}/fault.S")
    endif()
endfunction()

# @brief 装配单核混合态回归测试源码与链接包装选项。
function(single_user_attach_tests target)
    target_sources(${target} PRIVATE "${WCH_TEST_DIR}/user_mode.c"
                                     "${PROJECT_SOURCE_DIR}/tests/common/ecall_regs.S")
    if(WCH_PMP)
        target_sources(${target} PRIVATE "${WCH_TEST_DIR}/user_pmp.c")
    else()
        target_sources(${target} PRIVATE "${WCH_TEST_DIR}/user_pmp_stub.c")
    endif()
    target_link_options(${target} PRIVATE -Wl,--wrap=wch_irq_dispatch,--wrap=wch_user_dispatch)
endfunction()
