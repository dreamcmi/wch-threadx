# SPDX-License-Identifier: Apache-2.0
## @file threadx.cmake
# @brief 建立端口和 ThreadX 静态库。每个镜像独立链接，内核对象不会跨核共享。
wch_build_port()
file(GLOB kernel_sources CONFIGURE_DEPENDS "${TX}/common/src/*.c")
add_library(threadx STATIC ${kernel_sources} ${WCH_KERNEL_EXTRA})
target_link_libraries(threadx PUBLIC abi)

# 性能统计示例启用全部 ThreadX 内核对象运行期性能计数宏（所有编译单元共享同一布局）。
if(WCH_EXAMPLE_NEEDS_TX_PERF)
    target_compile_definitions(abi INTERFACE
        TX_THREAD_ENABLE_PERFORMANCE_INFO
        TX_SEMAPHORE_ENABLE_PERFORMANCE_INFO
        TX_MUTEX_ENABLE_PERFORMANCE_INFO
        TX_QUEUE_ENABLE_PERFORMANCE_INFO
        TX_EVENT_FLAGS_ENABLE_PERFORMANCE_INFO
        TX_BYTE_POOL_ENABLE_PERFORMANCE_INFO
        TX_BLOCK_POOL_ENABLE_PERFORMANCE_INFO
        TX_TIMER_ENABLE_PERFORMANCE_INFO)
endif()

option(WCH_TRACE "在各运行核的 RAM 中自动启用 TraceX 事件缓冲" OFF)
set(WCH_TRACE_BYTES "8192" CACHE STRING "每核 TraceX 缓冲区总字节数，含头部和对象表")
set(WCH_TRACE_OBJECTS "16" CACHE STRING "每核 TraceX 对象表项数，包含系统定时器线程")
set(WCH_TRACE_CLOCK "timer" CACHE STRING "TraceX 时间戳：timer 使用节拍计数器，sequence 使用事件序号")
set_property(CACHE WCH_TRACE_CLOCK PROPERTY STRINGS timer sequence)
set(trace_definitions "")

if(WCH_TRACE)
    if(WCH_SERIES STREQUAL "single")
        math(EXPR trace_ram "${WCH_RAM_KB} * 1024")
    else()
        math(EXPR trace_ram "256 * 1024 - 512 - 256")
    endif()
    if(NOT WCH_TRACE_BYTES MATCHES "^[1-9][0-9]*$" OR WCH_TRACE_BYTES GREATER_EQUAL trace_ram)
        message(FATAL_ERROR "WCH_TRACE_BYTES 须为小于 ${trace_ram} 字节的正整数，另需预留内核和应用空间")
    endif()
    if(NOT WCH_TRACE_OBJECTS MATCHES "^[1-9][0-9]*$" OR WCH_TRACE_OBJECTS GREATER WCH_TRACE_BYTES)
        message(FATAL_ERROR "WCH_TRACE_OBJECTS 须为可放入缓冲区的正整数")
    endif()
    math(EXPR trace_minimum "48 + 48 * ${WCH_TRACE_OBJECTS} + 64")
    math(EXPR trace_remainder "${WCH_TRACE_BYTES} % 4")
    if(WCH_TRACE_BYTES LESS trace_minimum OR trace_remainder)
        message(FATAL_ERROR "WCH_TRACE_BYTES 须为 4 的倍数且至少为 ${trace_minimum} 字节")
    endif()
    set(trace_definitions TX_ENABLE_EVENT_TRACE WCH_TRACE_BYTES=${WCH_TRACE_BYTES}
        WCH_TRACE_OBJECTS=${WCH_TRACE_OBJECTS})
elseif(WCH_EXAMPLE_NEEDS_TRACE)
    # TraceX 示例自行启停缓冲区，无需端口自动初始化。
    set(trace_definitions TX_ENABLE_EVENT_TRACE)
endif()

if(trace_definitions)
    # 时间戳与缓冲区所有权相互独立，端口和示例共用同一个时钟选项。
    if(WCH_TRACE_CLOCK STREQUAL "timer")
        list(APPEND trace_definitions WCH_TRACE_TIMER)
    elseif(NOT WCH_TRACE_CLOCK STREQUAL "sequence")
        message(FATAL_ERROR "WCH_TRACE_CLOCK 仅支持 timer 或 sequence")
    endif()
    if(WCH_SERIES STREQUAL "single")
        target_compile_definitions(abi INTERFACE ${trace_definitions})
    else()
        target_compile_definitions(threadx PUBLIC ${trace_definitions})
        target_compile_definitions(${WCH_PORT} PRIVATE ${trace_definitions})
    endif()
endif()

# @brief 登记镜像，设置固件身份并为运行 ThreadX 的目标链接端口及内核。
# @param name CMake 可执行目标名
# @param kernel 静态库名，引导程序传空字符串
# @param role 镜像角色标识符（纯小写字母数字下划线），引导镜像传空字符串
function(wch_register_image name kernel role)
    get_property(WCH_IMAGES DIRECTORY PROPERTY WCH_IMAGES)
    if(name IN_LIST WCH_IMAGES)
        message(FATAL_ERROR "Duplicate image: ${name}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY WCH_IMAGES "${name}")
    if(NOT kernel)
        set(img_role boot)
    elseif(role)
        set(img_role "${role}")
    else()
        message(FATAL_ERROR "Missing firmware role: ${name}")
    endif()
    if(WCH_SERIES STREQUAL "single")
        target_compile_definitions(abi INTERFACE WCH_IMAGE_ROLE=${img_role})
    else()
        target_compile_definitions(${name} PRIVATE WCH_IMAGE_ROLE=${img_role})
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
