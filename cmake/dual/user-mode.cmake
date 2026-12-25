# SPDX-License-Identifier: Apache-2.0
## @file user-mode.cmake
# @brief H417 的 U 代码放入 EVT 搬运的运行段，用户栈放入 EVT 清零的 BSS。

# @brief 两个区域分别按自身大小对齐，供 PMP 的 NAPOT 模式使用。
function(dual_user_sections output cpu)
    set(layout "${${output}}")
    # GCC 为自定义栈段标注 PROGBITS。显式声明 NOLOAD，避免把整块零值 BSS 写进 Flash。
    string(REPLACE ".bss :" ".bss (NOLOAD) :" layout "${layout}")
    # V3F 取中断向量会经过 PMP。给地址表独留 1 KiB，防止连带放开后面的内核函数。
    if((WCH_PMP OR WCH_USER_BENCH) AND cpu STREQUAL "V3F")
        string(REPLACE "*(.vector);" "
        __wch_vectors_start = .;
        *(.vector);
        . = __wch_vectors_start + 1024;
        __wch_vectors_end = .;" layout "${layout}")
        string(APPEND layout "
ASSERT(__wch_vectors_start % 1024 == 0, \"PMP vector alignment\")
")
    endif()
    if(WCH_USER_BENCH)
        # @brief 让两种 M/U 计时版只有启动配置区不同，避免 PMP 初始化代码挪动热路径。
        string(REPLACE "*(.text.*)" "
        . = ALIGN(4);
        __bench_setup_start = .;
        *(.text.wch_user_setup)
        . = __bench_setup_start + 512;
        __bench_setup_end = .;
        *(.text.*)" layout "${layout}")
        string(APPEND layout "
ASSERT(wch_user_setup == __bench_setup_start, \"Benchmark PMP setup placement\")
")
    endif()
    foreach(symbol _highcode_vma_end _ebss)
        string(REGEX MATCH "PROVIDE\\( *${symbol} *= *\\. *\\);" marker "${layout}")
        if(NOT marker)
            message(FATAL_ERROR "请核对 EVT 链接脚本中的 ${symbol}")
        endif()
        if(symbol STREQUAL "_highcode_vma_end")
            set(region code)
            set(bytes 4096)
            set(inputs ".wch_user.text .wch_user.rodata")
        else()
            set(region data)
            set(bytes 8192)
            set(inputs ".wch_user.bss")
        endif()
        set(base "__wch_user_${region}")
        string(REPLACE "${marker}" "
        . = ALIGN(${bytes});
        ${base}_start = .;
        KEEP(*(${inputs}))
        ${base}_used = .;
        . = ${base}_start + ${bytes};
        ${base}_end = .;
        ${marker}" layout "${layout}")
        string(APPEND layout "
ASSERT(${base}_used <= ${base}_end, \"User ${region} exceeds PMP region\")
ASSERT(${base}_start % ${bytes} == 0, \"User ${region} alignment\")
")
    endforeach()
    set(${output} "${layout}" PARENT_SCOPE)
endfunction()
