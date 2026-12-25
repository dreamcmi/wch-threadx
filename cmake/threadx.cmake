# SPDX-License-Identifier: Apache-2.0
## @file threadx.cmake
# @brief 建立端口和 ThreadX 静态库。每个镜像独立链接，内核对象不会跨核共享。
wch_build_port()
foreach(feature TX_NO_WFI TX_ENABLE_EXECUTION_CHANGE_NOTIFY)
    if(${feature})
        target_compile_definitions(abi INTERFACE ${feature})
    endif()
endforeach()
file(GLOB kernel_sources CONFIGURE_DEPENDS "${TX}/common/src/*.c")
add_library(threadx STATIC ${kernel_sources} ${WCH_KERNEL_EXTRA})
target_link_libraries(threadx PUBLIC abi)
if(WCH_USER_TESTS)
    target_compile_definitions(abi INTERFACE WCH_USER_TESTS)
elseif(WCH_SELFTEST)
    include("${PROJECT_SOURCE_DIR}/tests/cmake/${WCH_SERIES}/firmware.cmake")
elseif(NOT WCH_UPSTREAM_TESTS)
    target_compile_definitions(abi INTERFACE WCH_EXAMPLE)
endif()

# @brief 登记真实可执行目标。带内核的镜像额外记录内核库，官方回归直接复用。
# @param name CMake 可执行目标名
# @param kernel 静态库名，引导程序传空字符串
function(wch_register_image name kernel)
    get_property(WCH_IMAGES DIRECTORY PROPERTY WCH_IMAGES)
    if(name IN_LIST WCH_IMAGES)
        message(FATAL_ERROR "Duplicate image: ${name}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY WCH_IMAGES "${name}")
    if(kernel)
        set_property(TARGET ${name} PROPERTY WCH_KERNEL "${kernel}")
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
