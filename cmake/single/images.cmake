# SPDX-License-Identifier: Apache-2.0
## @file images.cmake
# @brief 每个单核目标只生成一份独立启动的 ThreadX 镜像。
target_compile_definitions(abi INTERFACE WCH_BOARD_ID=${WCH_TARGET} WCH_RAM_KB=${WCH_RAM_KB})
single_user_configure_abi()
if(WCH_RAM_KB LESS_EQUAL 8)
    # 小容量芯片连调试版也做体积优化，保留完整调试符号。
    target_compile_options(abi INTERFACE -Os)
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
    # 复位时原厂 GPIO_IPD_Unused 读取封装 ID，接口位于此库，V4J 支持 XW。
    target_link_libraries(single_evt INTERFACE "${EVT}/Flashlib/libISP564.a")
endif()
if(WCH_USER_TESTS)
    single_user_attach_tests(single)
elseif(WCH_SELFTEST)
    target_sources(single PRIVATE "${WCH_TEST_DIR}/app.c" "${WCH_TEST_DIR}/irq.S")
elseif(WCH_UPSTREAM_TESTS)
    target_sources(single PRIVATE "${PROJECT_SOURCE_DIR}/tests/common/control.c")
    set_property(TARGET single PROPERTY WCH_TEST_LINK_OPTIONS
        "-Wl,--undefined=wch_firmware,--undefined=wch_tick_config")
elseif(WCH_USER_MODE)
    target_sources(single PRIVATE "${WCH_EXAMPLE_DIR}/user_app.c")
else()
    target_sources(single PRIVATE "${WCH_EXAMPLE_DIR}/app.c")
endif()
set(ld "${generated}/Link.ld")
set_property(TARGET single APPEND PROPERTY LINK_DEPENDS "${ld}")
target_link_options(single PRIVATE "-T${ld}" -Wl,--undefined=wch_firmware,--undefined=wch_tick_config)
wch_register_image(single threadx)
