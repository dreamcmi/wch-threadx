# SPDX-License-Identifier: Apache-2.0
## @file merge.cmake
# @brief 将 H4 的两个 BIN 拼成从零地址写入的整包。仅填充两核之间的 Flash 空隙。
cmake_minimum_required(VERSION 3.26)

# @brief 核对分区长度和固件中以零结尾的板型、核、运行模式及用途标记。
function(check_part path capacity identity)
    file(SIZE "${path}" size)
    if(size EQUAL 0 OR size GREATER capacity)
        message(FATAL_ERROR "${path}: invalid size ${size}, limit ${capacity}")
    endif()
    file(READ "${path}" data HEX)
    string(HEX "${identity}" marker)
    string(FIND "${data}" "${marker}00" position)
    # HEX 中每个字节占两位。搜索结果必须从字节边界开始。
    math(EXPR alignment "${position} % 2")
    if(position LESS 0 OR alignment)
        message(FATAL_ERROR "${path}: expected ${identity}, rebuild both cores")
    endif()
endfunction()

set(v5_offset 65536)
check_part("${V3}" ${v5_offset} "${ID3}")
check_part("${V5}" 131072 "${ID5}")
execute_process(COMMAND "${OBJCOPY}" -I binary -O binary --gap-fill=0xff --pad-to=${v5_offset}
    "${V3}" "${OUTPUT}.pad" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${OUTPUT}.pad" "${V5}"
    OUTPUT_FILE "${OUTPUT}.tmp" COMMAND_ERROR_IS_FATAL ANY)
file(REMOVE "${OUTPUT}.pad")
file(RENAME "${OUTPUT}.tmp" "${OUTPUT}")
