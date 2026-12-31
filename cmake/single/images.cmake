# SPDX-License-Identifier: Apache-2.0
## @file images.cmake
# @brief 每个单核目标只生成一份独立启动的 ThreadX 镜像。
target_compile_definitions(abi INTERFACE WCH_BOARD_ID=${WCH_TARGET} WCH_RAM_KB=${WCH_RAM_KB})
single_user_configure_abi()
if(WCH_RAM_KB LESS_EQUAL 8 OR (WCH_EXAMPLE_USBX_ISO AND WCH_FLASH_KB LESS_EQUAL 32))
    target_compile_options(abi INTERFACE -Os)
elseif(WCH_EXAMPLE_USBX_ISO AND WCH_RAM_KB LESS_EQUAL 20)
    # 小内存目标的全速控制线程使用 1 KiB 栈，调试构建也需要保留优化。
    target_compile_options(abi INTERFACE "$<$<CONFIG:Debug>:-Os>")
elseif((WCH_EXAMPLE_NEEDS_FILEX OR WCH_EXAMPLE_NEEDS_LEVELX OR WCH_EXAMPLE_NEEDS_NETX) AND WCH_FLASH_KB LESS_EQUAL 128)
    target_compile_options(abi INTERFACE "$<$<CONFIG:Debug>:-Os>")
endif()
target_include_directories(abi INTERFACE "${generated}" "${CMAKE_CURRENT_BINARY_DIR}"
    "${WCH_BOARD_DIR}" "${WCH_SOC_DIR}")
target_include_directories(abi SYSTEM INTERFACE ${WCH_INCLUDES})
target_link_options(abi INTERFACE "-Wl,--wrap=_sbrk")
if(WCH_PART)
    target_compile_definitions(abi INTERFACE ${WCH_PART})
endif()

add_library(single_evt OBJECT "${generated}/startup.S" ${WCH_CLOCK})
target_link_libraries(single_evt PRIVATE abi)
add_executable(single "${WCH_BOARD_DIR}/boot.c" "${WCH_SOC_DIR}/tick.c" "${WCH_SOC_DIR}/vectors.S")
single_user_attach(single)
target_link_libraries(single PRIVATE single_evt)
if(WCH_SDK STREQUAL "CH564")
    target_link_libraries(single_evt INTERFACE "${EVT}/Flashlib/libISP564.a")
endif()

if(WCH_EXAMPLE_NEEDS_FILEX)
    include("${CMAKE_CURRENT_LIST_DIR}/filex.cmake")
endif()
if(WCH_EXAMPLE_NEEDS_LEVELX)
    include("${CMAKE_CURRENT_LIST_DIR}/levelx.cmake")
endif()
if(WCH_EXAMPLE_NEEDS_NETX)
    include("${CMAKE_CURRENT_LIST_DIR}/netx.cmake")
endif()
if(WCH_EXAMPLE_NEEDS_USBX)
    include("${CMAKE_CURRENT_LIST_DIR}/usbx.cmake")
endif()

wch_attach_example(single "${WCH_EXAMPLE_PATH}")

set(ld "${generated}/Link.ld")
set_property(TARGET single APPEND PROPERTY LINK_DEPENDS "${ld}")
target_link_options(single PRIVATE "-T${ld}" -Wl,--undefined=wch_firmware,--undefined=wch_tick_config)
wch_register_image(single threadx "${WCH_EXAMPLE_ROLE}")
