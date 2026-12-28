# SPDX-License-Identifier: Apache-2.0
## @file threadx.cmake
# @brief 建立端口和 ThreadX 静态库。每个镜像独立链接，内核对象不会跨核共享。
wch_build_port()
file(GLOB kernel_sources CONFIGURE_DEPENDS "${TX}/common/src/*.c")
add_library(threadx STATIC ${kernel_sources} ${WCH_KERNEL_EXTRA})
target_link_libraries(threadx PUBLIC abi)

option(WCH_TRACE "在各运行核的 RAM 中记录 TraceX 事件" OFF)
set(WCH_TRACE_BYTES "8192" CACHE STRING "每核 TraceX 缓冲区总字节数，含头部和对象表")
set(trace_default_objects 16)
if(WCH_EXAMPLE STREQUAL "filex")
    # 系统定时器线程、应用线程、FileX 定时器、介质互斥锁、介质和文件。
    set(trace_default_objects 6)
elseif(WCH_EXAMPLE STREQUAL "usbx" AND WCH_SERIES STREQUAL "dual")
    # H417 的收包线程还用一个信号量等待设备完成配置。
    set(trace_default_objects 17)
endif()
set(WCH_TRACE_OBJECTS "${trace_default_objects}" CACHE STRING "每核 TraceX 对象表项数，包含系统定时器线程")
set(WCH_TRACE_CLOCK "timer" CACHE STRING "TraceX 时间戳：timer 使用节拍计数器，sequence 使用事件序号")
set_property(CACHE WCH_TRACE_CLOCK PROPERTY STRINGS timer sequence)
if(WCH_TRACE)
    if(WCH_SERIES STREQUAL "single")
        math(EXPR trace_ram "${WCH_RAM_KB} * 1024")
    else()
        # H4 同时生成两核应用，按较小的 V5F 数据区初筛，实际余量由链接脚本检查。
        math(EXPR trace_ram "256 * 1024 - 512 - 256")
    endif()
    if(NOT WCH_TRACE_BYTES MATCHES "^[1-9][0-9]*$" OR WCH_TRACE_BYTES GREATER_EQUAL trace_ram)
        message(FATAL_ERROR "WCH_TRACE_BYTES 须为小于 ${trace_ram} 字节的正整数，另需预留内核和应用空间")
    endif()
    if(NOT WCH_TRACE_OBJECTS MATCHES "^[1-9][0-9]*$" OR WCH_TRACE_OBJECTS GREATER WCH_TRACE_BYTES)
        message(FATAL_ERROR "WCH_TRACE_OBJECTS 须为可放入缓冲区的正整数")
    endif()
    # FileX 反复卸载和挂载时复用同一批对象。留有空槽时，上游可能把同一地址重复登记。
    if(WCH_EXAMPLE STREQUAL "filex" AND NOT WCH_TRACE_OBJECTS EQUAL trace_default_objects)
        message(FATAL_ERROR "FileX RAM 盘示例需要恰好 6 项以避免追踪对象缺失或重复登记，"
            "请用 -DWCH_TRACE_OBJECTS=6 重新配置")
    endif()
    # RV32 默认头部和对象项各 48 字节，启动即写入两条 32 字节的 RUNNING 事件。
    math(EXPR trace_minimum "48 + 48 * ${WCH_TRACE_OBJECTS} + 64")
    math(EXPR trace_remainder "${WCH_TRACE_BYTES} % 4")
    if(WCH_TRACE_BYTES LESS trace_minimum OR trace_remainder)
        message(FATAL_ERROR "WCH_TRACE_BYTES 须为 4 的倍数且至少为 ${trace_minimum} 字节")
    endif()
    # 每核包括系统定时器线程。
    if(WCH_EXAMPLE STREQUAL "netx")
        # 2 个应用线程、IP 的 4 个内核对象、TCP 快速定时器、2 个包池、IP 和 2 个套接字。
        set(trace_needed 13)
    elseif(WCH_EXAMPLE STREQUAL "usbx")
        # WinUSB 有 4 个线程、4 个信号量、1 个事件组、1 个互斥锁和 1 个接口。
        # CDC 再增加通知端点信号量、2 个互斥锁、1 个接口和 1 个类实例。
        if(WCH_USBX_WINUSB)
            set(trace_needed 11)
        else()
            set(trace_needed 16)
        endif()
        if(WCH_SERIES STREQUAL "dual")
            math(EXPR trace_needed "${trace_needed} + 1")
        endif()
    elseif(WCH_USER_MODE OR WCH_EXAMPLE MATCHES "^(timer|queue)$")
        set(trace_needed 4)
    else()
        set(trace_needed 2)
    endif()
    # configs/single/tx_user.h 和 single_user_configure_abi 将小容量目标的定时器移入 ISR。
    if(WCH_SERIES STREQUAL "single" AND
       (WCH_RAM_KB LESS_EQUAL 8 OR (WCH_USER_MODE AND WCH_RAM_KB LESS_EQUAL 12)))
        math(EXPR trace_needed "${trace_needed} - 1")
    endif()
    if(WCH_TRACE_OBJECTS LESS trace_needed)
        message(WARNING "WCH_TRACE_OBJECTS=${WCH_TRACE_OBJECTS}，本示例默认每核至少需要 ${trace_needed} 项。"
            "表满后仍记录事件，但新增对象会缺少名称。自定义应用请按实际对象数调整。")
    endif()

    set(trace_definitions TX_ENABLE_EVENT_TRACE WCH_TRACE_BYTES=${WCH_TRACE_BYTES}
        WCH_TRACE_OBJECTS=${WCH_TRACE_OBJECTS})
    if(WCH_TRACE_CLOCK STREQUAL "timer")
        list(APPEND trace_definitions WCH_TRACE_TIMER)
    elseif(NOT WCH_TRACE_CLOCK STREQUAL "sequence")
        message(FATAL_ERROR "WCH_TRACE_CLOCK 仅支持 timer 或 sequence")
    endif()
    if(WCH_SERIES STREQUAL "single")
        target_compile_definitions(abi INTERFACE ${trace_definitions})
    else()
        # 只向运行 ThreadX 的镜像传播宏，V3F 引导程序不参与。
        target_compile_definitions(threadx PUBLIC ${trace_definitions})
        target_compile_definitions(${WCH_PORT} PRIVATE ${trace_definitions})
    endif()
endif()

# @brief 登记镜像，设置固件身份并为运行 ThreadX 的目标链接端口及内核。
# @param name CMake 可执行目标名
# @param kernel 静态库名，引导程序传空字符串
# @param example 实际选中的示例文件名（不含扩展名），引导镜像传空字符串
function(wch_register_image name kernel example)
    get_property(WCH_IMAGES DIRECTORY PROPERTY WCH_IMAGES)
    if(name IN_LIST WCH_IMAGES)
        message(FATAL_ERROR "Duplicate image: ${name}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY WCH_IMAGES "${name}")
    # 同一套 ABI 能生成多种不可互换的固件，板级入口把实际用途写进加载段。
    if(NOT kernel)
        set(role boot)
    elseif(example)
        set(role "${example}")
    else()
        message(FATAL_ERROR "Missing firmware role: ${name}")
    endif()
    if(WCH_SERIES STREQUAL "single")
        # 单核 MRS3 工程要求所有编译单元共享同一套宏。
        target_compile_definitions(abi INTERFACE WCH_IMAGE_ROLE=${role})
    else()
        target_compile_definitions(${name} PRIVATE WCH_IMAGE_ROLE=${role})
    endif()
    if(kernel)
        target_link_libraries(${name} PRIVATE ${WCH_PORT} ${kernel})
        set_property(DIRECTORY APPEND PROPERTY WCH_KERNEL_IMAGES "${name}")
    endif()
    set_target_properties(${name} PROPERTIES SUFFIX ".elf")
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror)
    target_link_options(${name} PRIVATE "-Wl,-Map,${name}.map")
    add_custom_command(TARGET ${name} POST_BUILD
        BYPRODUCTS "${name}.bin"
        COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${name}>" "${name}.bin"
        COMMAND "${WCH_SIZE}" "$<TARGET_FILE:${name}>" VERBATIM)
endfunction()
