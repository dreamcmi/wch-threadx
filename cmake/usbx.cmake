# SPDX-License-Identifier: Apache-2.0
## @file usbx.cmake
# @brief 按控制器 IP 选择 WCH DCD，按示例装配 USBX Device 核心和设备类。
string(SUBSTRING "${UX_TAG}" 1 -1 ux_version)
set(ux "${PROJECT_SOURCE_DIR}/third_party/usbx-${ux_version}")
set(ux_core "${ux}/common/core")
set(ux_classes "${ux}/common/usbx_device_classes")
set(ux_port "${ux}/ports/generic/inc")

if(NOT EXISTS "${ux_core}/inc/ux_api.h" OR NOT EXISTS "${ux_port}/ux_port.h" OR
   NOT EXISTS "${ux_classes}/inc/ux_device_class_cdc_acm.h")
    message(FATAL_ERROR "请先运行 python tools/fetch.py --target ${WCH_TARGET} --usbx")
endif()

set(ux_defs WCH_USBX UX_INCLUDE_USER_DEFINE_FILE WCH_USBX_${WCH_USBX_PORT})
# 同一 IP 只登记一个驱动。板级时钟、IRQ 入口和 DMA 内存布局由单核、双核工程选择。
if(WCH_USBX_PORT STREQUAL "HS" AND WCH_SDK MATCHES "^(H417|X315|CH585|V205|V407|CH587|CH564)$")
    set(ux_dcd usbhs_burst_dma)
    list(APPEND ux_defs WCH_USBHS_BURST)
    if(WCH_SDK MATCHES "^(H417|X315|CH585)$")
        list(APPEND ux_defs WCH_USBHS_RX_GAP)
    endif()
    # 定长测速按总字节数结束，CDC 每个 DMA 块之间都不能自动插入 ZLP。
    if(WCH_USBX_CDC_STREAM OR (WCH_EXAMPLE_PATH STREQUAL "USBX/Performance/ThroughputBench"
                              AND WCH_EXAMPLE_USBX_CLASSES STREQUAL "cdc_acm"))
        list(APPEND ux_defs WCH_USBX_CDC_STREAM)
    endif()
elseif(WCH_USBX_PORT STREQUAL "HS" AND WCH_SDK STREQUAL "CH569")
    set(ux_dcd usbhs_ch569)
elseif(WCH_USBX_PORT STREQUAL "HS" AND WCH_SDK STREQUAL "V307")
    set(ux_dcd usbhs_pingpong_dma)
    list(APPEND ux_defs WCH_USBHS_PINGPONG)
    if(WCH_USBX_V317_GAP)
        list(APPEND ux_defs WCH_USBHS_RX_GAP)
    endif()
elseif(WCH_USBX_PORT STREQUAL "FS" AND WCH_USBX_USBD)
    set(ux_dcd usbd_pma)
    list(APPEND ux_defs WCH_USBX_USBD)
elseif(WCH_USBX_PORT STREQUAL "FS")
    set(ux_dcd usbfs_packet_dma)
else()
    message(FATAL_ERROR "${WCH_SOC} 未登记 USB${WCH_USBX_PORT} 设备控制器 IP")
endif()
string(TOLOWER "${WCH_USBX_PORT}" ux_port_name)
if(WCH_USBX_USBD)
    set(ux_dcd_dir "${PROJECT_SOURCE_DIR}/ports/usbx/usbd")
else()
    set(ux_dcd_dir "${PROJECT_SOURCE_DIR}/ports/usbx/usb${ux_port_name}")
endif()
set(ux_dcd_source "${ux_dcd_dir}/${ux_dcd}.c")
message(STATUS "USBX DCD: ${ux_dcd} (${WCH_SOC})")

if(WCH_EXAMPLE_USBX_ISO)
    # 各 DMA 引擎共用单事务的等时请求。CH5xx 的全速端点每帧最多 64 字节。
    list(APPEND ux_defs WCH_USBX_ISO)
    if(WCH_USBX_USBD OR (WCH_USBX_PORT STREQUAL "FS" AND WCH_SDK MATCHES "^(CH5[0-9]+|CH643|X035)$"))
        list(APPEND ux_defs WCH_USBFS_ISO_SMALL)
    endif()
endif()

if("winusb" IN_LIST WCH_EXAMPLE_USBX_CLASSES)
    list(APPEND ux_defs WCH_USBX_WINUSB)
elseif(NOT WCH_EXAMPLE_USBX_CLASSES STREQUAL "cdc_acm")
    # 含非 CDC 类的设备使用 USBX 管理的端点缓冲，纯 CDC 设备由应用提供缓冲。
    list(APPEND ux_defs WCH_USBX_CUSTOM_CLASSES UX_DEVICE_ENDPOINT_BUFFER_OWNER=0)
endif()

if(WCH_EXAMPLE_PATH STREQUAL "USBX/Device/WinUsbMultiBulk" OR
   WCH_EXAMPLE_PATH STREQUAL "USBX/Device/WinUsbSerial")
    # 使用 H417 的分方向端点表。只声明 EP1～7，不切换高编号地址。
    list(APPEND ux_defs UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT WCH_USBHS_TX_AF
                        UX_MAX_DEVICE_ENDPOINTS=14)
elseif(WCH_EXAMPLE_PATH STREQUAL "USBX/Composite/MultiCdc")
    # 每路使用两个接口、三个端点地址，配置描述符长 471 字节。
    list(APPEND ux_defs
        UX_DEVICE_BIDIRECTIONAL_ENDPOINT_SUPPORT
        WCH_USBHS_TX_AF
        UX_MAX_SLAVE_CLASS_DRIVER=7
        UX_MAX_SLAVE_INTERFACES=14
        UX_MAX_DEVICE_INTERFACES=14
        UX_MAX_DEVICE_ENDPOINTS=21
        UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH=512)
elseif(WCH_EXAMPLE_USBX_COMPOSITE)
    if(NOT WCH_USBX_PORT STREQUAL "HS")
        message(FATAL_ERROR
            "${WCH_EXAMPLE_PATH} 需要 EP4 或更高编号的端点。请选择 -DWCH_USBX_PORT=HS（H417 P2 或 V317 P4）")
    endif()
    list(APPEND ux_defs
        UX_MAX_SLAVE_CLASS_DRIVER=3
        UX_MAX_SLAVE_INTERFACES=4
        UX_MAX_DEVICE_INTERFACES=4
        UX_MAX_DEVICE_ENDPOINTS=6)
elseif("audio" IN_LIST WCH_EXAMPLE_USBX_CLASSES OR "video" IN_LIST WCH_EXAMPLE_USBX_CLASSES)
    # IAD 下的控制接口和流接口共享类实例。12 KiB 芯片均为全速，
    # 最长配置描述符 168 B，EP3 视频端点每次最多申请 256 B。
    set(ux_buffer_size 512)
    if(WCH_SERIES STREQUAL "single" AND WCH_RAM_KB LESS_EQUAL 12)
        set(ux_buffer_size 256)
    endif()
    list(APPEND ux_defs
        UX_MAX_SLAVE_CLASS_DRIVER=1
        UX_SLAVE_REQUEST_DATA_MAX_LENGTH=${ux_buffer_size}
        UX_MAX_SLAVE_INTERFACES=3
        UX_MAX_DEVICE_INTERFACES=3
        UX_MAX_DEVICE_ENDPOINTS=4
        UX_SLAVE_REQUEST_CONTROL_MAX_LENGTH=${ux_buffer_size})
endif()

if("hid" IN_LIST WCH_EXAMPLE_USBX_CLASSES)
    list(APPEND ux_defs UX_DEVICE_CLASS_HID_INTERRUPT_OUT_SUPPORT)
endif()

if(WCH_EXAMPLE_PATH STREQUAL "USBX/Composite/CdcMsc")
    # 回显只使用同步读写。省去两个异步 CDC 线程及其栈，留给 V317 的 MSC 端点。
    list(APPEND ux_defs UX_DEVICE_CLASS_CDC_ACM_TRANSMISSION_DISABLE)
endif()
if(WCH_EXAMPLE_PATH MATCHES "^USBX/Composite/(CdcHid|CdcMsc)$")
    # 复合设备使用 USBX 内置缓冲，整包回显需要 ZLP 让主机及时结束变长读。
    list(APPEND ux_defs UX_DEVICE_CLASS_CDC_ACM_WRITE_AUTO_ZLP)
endif()

target_compile_definitions(abi INTERFACE ${ux_defs})
target_include_directories(abi INTERFACE "${ux_core}/inc" "${ux_classes}/inc" "${ux_port}" "${ux_dcd_dir}")

file(GLOB ux_sources CONFIGURE_DEPENDS
    "${ux_core}/src/ux_system_*.c"
    "${ux_core}/src/ux_utility_*.c"
    "${ux_core}/src/ux_trace_*.c"
    "${ux_core}/src/ux_device_stack_*.c")

foreach(cls IN LISTS WCH_EXAMPLE_USBX_CLASSES)
    if(cls STREQUAL "cdc_acm")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_cdc_acm_*.c")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "hid")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_hid_*.c")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "storage")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_storage_*.c")
        # USBX 6.5.2 以固定 64 B 等待 31 B CBW。高速 DMA 必须留出一个完整的 OUT 包。
        # 只改构建副本的接收容量，保留上游对 CBW 实际长度、签名和 LUN 的校验。
        set(_msc_src "${ux_classes}/src/ux_device_class_storage_thread.c")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_msc_src}")
        file(READ "${_msc_src}" _msc_text)
        set(_old "_ux_device_stack_transfer_request(transfer_request, 64, 64)")
        string(FIND "${_msc_text}" "${_old}" _first)
        string(FIND "${_msc_text}" "${_old}" _last REVERSE)
        if(_first LESS 0 OR NOT _first EQUAL _last)
            message(FATAL_ERROR "USBX MSC 的 CBW 接收位置已变化，请重新核对适配")
        endif()
        set(_mps "endpoint_out->ux_slave_endpoint_descriptor.wMaxPacketSize")
        string(REPLACE "${_old}" "_ux_device_stack_transfer_request(transfer_request, ${_mps}, ${_mps})"
            _msc_text "${_msc_text}")
        set(_msc_copy "${CMAKE_CURRENT_BINARY_DIR}/generated/ux_device_class_storage_thread.c")
        file(CONFIGURE OUTPUT "${_msc_copy}" CONTENT "${_msc_text}" @ONLY)
        list(REMOVE_ITEM _cls_srcs "${_msc_src}")
        list(APPEND _cls_srcs "${_msc_copy}")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "audio")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_audio*.c")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "video")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_video_*.c")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "dfu")
        file(GLOB _cls_srcs CONFIGURE_DEPENDS "${ux_classes}/src/ux_device_class_dfu_*.c")
        list(APPEND ux_sources ${_cls_srcs})
    elseif(cls STREQUAL "winusb")
        # 自定义 WinUSB 类由示例实现，依赖 core 的 microsoft_extension_register。
    else()
        message(FATAL_ERROR "未知 USBX 设备类：${cls}")
    endif()
endforeach()

list(REMOVE_DUPLICATES ux_sources)
add_library(usbx STATIC ${ux_sources})
target_link_libraries(usbx PUBLIC abi)

# @brief 将 USBX 静态库链接到目标并在镜像中保留版本串。
function(wch_attach_usbx target)
    target_link_libraries(${target} PRIVATE usbx)
    target_link_options(${target} PRIVATE "-Wl,--undefined=_ux_version_id")
endfunction()
