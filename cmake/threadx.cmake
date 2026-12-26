# SPDX-License-Identifier: Apache-2.0
## @file threadx.cmake
# @brief 建立端口和 ThreadX 静态库。每个镜像独立链接，内核对象不会跨核共享。
wch_build_port()
file(GLOB kernel_sources CONFIGURE_DEPENDS "${TX}/common/src/*.c")
add_library(threadx STATIC ${kernel_sources} ${WCH_KERNEL_EXTRA})
target_link_libraries(threadx PUBLIC abi)
target_compile_definitions(abi INTERFACE WCH_EXAMPLE)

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
        COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${name}>" "${name}.bin"
        COMMAND "${WCH_SIZE}" "$<TARGET_FILE:${name}>" VERBATIM)
endfunction()
