# SPDX-License-Identifier: Apache-2.0
## @file images.cmake
# @brief 构建 CH32H417EVT-1.81 的 V3F、V5F 引导组合和 AMP 双镜像。

set(kernel_V3F threadx)
set(kernel_V5F threadx)
# 共用板级目录后，官方板也要在编译清单中明确身份。串口仍只在官方板上启用。
target_compile_definitions(abi INTERFACE WCH_BOARD_ID=${WCH_TARGET})
if(NOT WCH_TARGET STREQUAL "ch32h417qeu6")
    # 这四个封装共用双核启动和时钟。缺少具体板型接线，禁止默认配置 QEU6 的串口。
    target_compile_definitions(abi INTERFACE WCH_H4_NO_UART)
endif()
if(WCH_INLINE_IRQ AND WCH_V5F_SINGLE_CSR_RESTORE)
    # 保持同一份上游代码及归档顺序，仅 V5F 的库使用一次 CSR 恢复。
    get_target_property(v5_sources threadx SOURCES)
    add_library(threadx_v5f STATIC ${v5_sources})
    target_link_libraries(threadx_v5f PUBLIC abi)
    target_compile_definitions(threadx_v5f PUBLIC WCH_SINGLE_CSR_RESTORE ${trace_definitions})
    set(kernel_V5F threadx_v5f)
endif()

# 独立运行和 AMP 各选一个应用，引导核不链接应用。
if(WCH_USER_MODE)
    if(NOT WCH_EXAMPLE MATCHES "^(auto|user_mode)$")
        message(FATAL_ERROR "WCH_USER_MODE=ON 示例请使用 WCH_EXAMPLE=auto 或 user_mode")
    endif()
    set(standalone_example user_mode)
    set(amp_example user_amp)
elseif(WCH_EXAMPLE STREQUAL "user_mode")
    message(FATAL_ERROR "WCH_EXAMPLE=user_mode requires WCH_USER_MODE=ON")
elseif(WCH_EXAMPLE STREQUAL "auto" OR WCH_EXAMPLE STREQUAL "amp")
    set(standalone_example basic)
    set(amp_example amp)
else()
    set(standalone_example "${WCH_EXAMPLE}")
    set(amp_example "${WCH_EXAMPLE}")
endif()

# @brief 仅在构建目录调整官方脚本的栈和 V3F RAM 上界，预留独立共享区。
function(dual_image name core mode)
    string(TOLOWER "${core}" lower)
    set(user "${EVT}/GPIO/GPIO_Toggle/${core}/User")
    set(ld "${SRC}/Ld/${core}/Link_${lower}.ld")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ld}")
    file(READ "${ld}" script)
    string(REPLACE "__stack_size = 2048;" "__stack_size = 4096;" script "${script}")
    if(core STREQUAL "V3F")
        string(REPLACE "(448K-256)" "(444K-256)" script "${script}")
        string(APPEND script "\nASSERT(_eusrstack == 0x2017F000, \"V3F shared SRAM overlap\")\n")
    endif()
    # @brief 保留原厂 _sbrk 的上下界符号，ThreadX 独占 C 库堆与启动栈之间的连续区间。
    string(REPLACE "PROVIDE( _end = _ebss);" "_end = ALIGN(_ebss, 16);" script "${script}")
    string(REPLACE "PROVIDE( end = . );" "PROVIDE(end = _end);" script "${script}")
    string(REPLACE "PROVIDE( _heap_end = . );" "" script "${script}")
    if(script MATCHES "_heap_end" OR NOT script MATCHES "_end = ALIGN\\(_ebss")
        message(FATAL_ERROR "Check EVT heap symbols before building")
    endif()
    string(APPEND script "
_heap_end = ALIGN(_end + ${WCH_LIBC_HEAP_SIZE}, 16);
__tx_free_memory_start = _heap_end;
__tx_free_memory_end = _susrstack;
ASSERT(_ebss <= _end && _end <= _heap_end, \"RAM overflow\")
ASSERT(__tx_free_memory_start < __tx_free_memory_end, \"No ThreadX application RAM\")
")
    if(WCH_USER_MODE AND NOT name STREQUAL "v5f_boot")
        dual_user_sections(script ${core})
    endif()
    set(linker "${CMAKE_CURRENT_BINARY_DIR}/${name}.ld")
    file(CONFIGURE OUTPUT "${linker}" CONTENT "${script}" @ONLY)
    # @brief 复位后的 mret 必须以机器态进入内核，应用建立中断栈之前关闭全局中断。
    set(startup "${SRC}/Startup/startup_ch32h417_${lower}.S")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${startup}")
    file(READ "${startup}" reset)
    if(NOT reset MATCHES "li[ \t]+t0,[ \t]*0x6088")
        message(FATAL_ERROR "EVT startup mstatus changed, review MPP / MPIE before building")
    endif()
    string(REPLACE "0x6088" "${reset_status}" reset "${reset}")
    set(entry "${CMAKE_CURRENT_BINARY_DIR}/${name}_startup.S")
    file(CONFIGURE OUTPUT "${entry}" CONTENT "${reset}" @ONLY)
    add_executable(${name} "${WCH_BOARD_DIR}/boot.c")
    # M/U 运行核由端口接管异常。V5F 单核运行时，V3F 引导镜像始终是纯 M 态。
    if(NOT WCH_USER_MODE OR name STREQUAL "v5f_boot")
        target_sources(${name} PRIVATE "${WCH_SOC_DIR}/fault.S")
    endif()
    set_target_properties(${name} PROPERTIES LINK_DEPENDS "${linker}")
    add_library(${name}_evt OBJECT "${entry}"
        "${SRC}/Core/core_riscv.c" "${SRC}/Debug/debug.c" "${user}/system_ch32h417.c")
    foreach(unit rcc gpio usart hsem ipc tim pwr flash misc)
        if(EXISTS "${SRC}/Peripheral/src/ch32h417_${unit}.c")
            target_sources(${name}_evt PRIVATE "${SRC}/Peripheral/src/ch32h417_${unit}.c")
        endif()
    endforeach()
    foreach(t ${name} ${name}_evt)
        target_link_libraries(${t} PRIVATE abi)
        target_compile_definitions(${t} PRIVATE Core_${core} Run_Core=${mode}
            WCH_V3F_TIM=${WCH_V3F_TIM} WCH_V5F_TIM=${WCH_V5F_TIM})
        target_include_directories(${t} PRIVATE "${WCH_SOC_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
        target_include_directories(${t} SYSTEM PRIVATE "${user}" "${SRC}/Core" "${SRC}/Debug"
            "${SRC}/Peripheral/inc")
    endforeach()
    target_link_libraries(${name} PRIVATE ${name}_evt)
    set(kernel "")
    set(dual_example "")
    if(NOT (mode EQUAL 1 AND core STREQUAL "V3F"))
        set(kernel "${kernel_${core}}")
        target_sources(${name} PRIVATE "${WCH_SOC_DIR}/tick.c" "${WCH_SOC_DIR}/vectors.S")
        if(WCH_USER_MODE)
            target_sources(${name} PRIVATE "${WCH_SOC_DIR}/user_memory.c")
            wch_user_definitions(${name})
        endif()
        if(mode EQUAL 2)
            set(dual_example "${amp_example}")
        else()
            set(dual_example "${standalone_example}")
        endif()
        target_sources(${name} PRIVATE "${WCH_EXAMPLE_DIR}/${dual_example}.c")
    endif()
    if(mode EQUAL 2)
        target_sources(${name} PRIVATE "${WCH_SOC_DIR}/amp.c")
        target_compile_definitions(${name} PRIVATE WCH_AMP)
    endif()
    target_link_options(${name} PRIVATE "-T${linker}")
    wch_register_image(${name} "${kernel}" "${dual_example}")
endfunction()
dual_image(v3f V3F 0)
dual_image(v5f_boot V3F 1)
dual_image(v5f V5F 1)
dual_image(amp_v3f V3F 2)
dual_image(amp_v5f V5F 2)

# @brief 按模式配对。依赖实际 BIN，清理或更新任一输入后，Ninja 都能重新生成对应整包。
function(dual_pair target output v3 v5 mode role3 role5)
    set(merge "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/merge.cmake")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" "-DOBJCOPY=${CMAKE_OBJCOPY}" "-DOUTPUT=${output}"
            "-DV3=${v3}.bin" "-DID3=wch1/${WCH_TARGET}/v3f/${mode}/${role3}"
            "-DV5=${v5}.bin" "-DID5=wch1/${WCH_TARGET}/v5f/${mode}/${role5}"
            -P "${merge}"
        DEPENDS "${v3}.bin" "${v5}.bin" "${merge}" VERBATIM)
    add_custom_target(${target} ALL DEPENDS "${output}")
endfunction()
dual_pair(single_v5f v5f_pair.bin v5f_boot v5f 1 boot ${standalone_example})
dual_pair(amp amp_pair.bin amp_v3f amp_v5f 2 ${amp_example} ${amp_example})
