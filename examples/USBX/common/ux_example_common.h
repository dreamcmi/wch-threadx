/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ux_example_common.h
 * @brief USBX 设备示例公共层：描述符构造宏、协议栈/DCD 启动封装与设备状态跟踪。
 * @details 本文件将 Eclipse ThreadX USBX 设备栈初始化与具体芯片 DCD 解耦。
 *          V317、H417 和 CH585M 可选 USBFS 或 USBHS，X315 用 USBHS，CH592F 用 USBFS。
 *          移植到 STM32 等 ARM Cortex-M 平台时，仅需替换 ux_example_dcd_start() 一处实现。
 */
#ifndef UX_EXAMPLE_COMMON_H
#define UX_EXAMPLE_COMMON_H

#include "example_common.h"
#include "ux_api.h"
#include "ux_device_stack.h"
#include "ux_system.h"

/* 缓冲区跟随控制器放入可供 DMA 访问的内存，未指定时用普通 SRAM。 */
#ifndef WCH_USBHS_DMA
#define WCH_USBHS_DMA
#endif

/** @brief 数据端点 DMA 缓冲修饰：满足 4 字节对齐及 H417 V5F 共享 DMA SRAM 约束。 */
#define UX_EX_DMA_ALIGN _Alignas(4) WCH_USBHS_DMA

/* V5F 的音视频写线程由 USBX 从普通池创建，栈和控制对象留在本核 DTCM。
 * 仅控制和数据端点的缓冲需要 USBHS 可见的共享 SRAM。 */
#if defined(WCH_USBX_H417) && defined(Core_V5F) && defined(WCH_USBX_HS) &&                         \
    defined(WCH_USBX_ISO) && UX_DEVICE_ENDPOINT_BUFFER_OWNER == 0
#define UX_EX_SEPARATE_DMA_POOL
#define UX_EX_POOL_ATTR _Alignas(16)
#else
#define UX_EX_POOL_ATTR _Alignas(16) WCH_USBHS_DMA
#endif

/* 演示专用 VID/PID（遵循原仓既有演示值，量产须替换为正式申请的 VID/PID）。 */
#define UX_EX_VID_WCH 0x1A86u

/* 按平台 SRAM 与控制器能力自适应线程栈、最大包长与读超时。 */
#ifdef WCH_USBX_H417
#define UX_EX_STACK_SMALL 2048u
#define UX_EX_STACK_MEDIUM 3072u
#define UX_EX_STACK_LARGE 4096u
#else
#define UX_EX_STACK_SMALL 1024u
#define UX_EX_STACK_MEDIUM 1280u
#define UX_EX_STACK_LARGE 1536u
#endif

#if defined(WCH_USBFS_RX_GAP) || defined(WCH_USBHS_RX_GAP)
/* 由硬件定时器检测整包后的空闲间隔，首包到达前不轮询。 */
#define UX_EX_READ_TIMEOUT UX_WAIT_FOREVER
#else
/* V317 未启用空闲计时器时，使用 2 个节拍的读超时交付已收到的整包。 */
#define UX_EX_READ_TIMEOUT 2u
#endif

#ifdef WCH_USBX_FS
#define UX_EX_BULK_MPS 64u
#else
#define UX_EX_BULK_MPS 512u
#endif

/** @brief USBX 示例线程优先级约定。
 *  @details WCH USBHS/USBFS DCD 控制线程优先级为 3。应用收发线程将抢占阈值设为
 *           UX_EX_CTRL_PRIORITY，可避免查找端点与提交传输之间被控制线程拆除接口，
 *           同时在阻塞等待传输时仍允许控制线程正常运行。
 */
enum
{
    UX_EX_CTRL_PRIORITY = 3u,
    UX_EX_RX_PRIORITY = 5u,
    UX_EX_TX_PRIORITY = 6u,
    UX_EX_WORKER_PRIORITY = 8u
};

/* ---------- USB 2.0 描述符小端字段与标准结构体构造宏 ---------- */

/* clang-format off */
#define UX_EX_LE16(v) ((UCHAR)((v) & 0xFFu)), ((UCHAR)(((v) >> 8) & 0xFFu))
#define UX_EX_LE24(v)                                                                              \
    ((UCHAR)((v) & 0xFFu)), ((UCHAR)(((v) >> 8) & 0xFFu)), ((UCHAR)(((v) >> 16) & 0xFFu))
#define UX_EX_LE32(v)                                                                              \
    ((UCHAR)((v) & 0xFFu)), ((UCHAR)(((v) >> 8) & 0xFFu)), ((UCHAR)(((v) >> 16) & 0xFFu)),        \
        ((UCHAR)(((v) >> 24) & 0xFFu))

/** @brief 18 字节标准 USB 2.0 设备描述符。 */
#define UX_EX_DEVICE_DESC(cls, sub, proto, vid, pid, rev, i_mfr, i_prod, i_ser, num_cfg)           \
    18u, UX_DEVICE_DESCRIPTOR_ITEM, UX_EX_LE16(0x0200u), (cls), (sub), (proto), 64u,               \
        UX_EX_LE16(vid), UX_EX_LE16(pid), UX_EX_LE16(rev), (i_mfr), (i_prod), (i_ser), (num_cfg)

/** @brief 10 字节标准 USB 2.0 设备限定符描述符（高速/全速双速设备使用）。 */
#define UX_EX_QUALIFIER_DESC(cls, sub, proto, num_cfg)                                             \
    10u, UX_DEVICE_QUALIFIER_DESCRIPTOR_ITEM, UX_EX_LE16(0x0200u), (cls), (sub), (proto), 64u,     \
        (num_cfg), 0u

/** @brief 9 字节标准配置描述符。attr 常用值：0x80 总线供电，0xC0 自供电，0xE0 自供电+远程唤醒。 */
#define UX_EX_CONFIG_DESC(total_len, num_if, cfg_val, i_cfg, attr, max_pwr_2ma)                    \
    9u, UX_CONFIGURATION_DESCRIPTOR_ITEM, UX_EX_LE16(total_len), (num_if), (cfg_val), (i_cfg),     \
        (attr), (max_pwr_2ma)

/** @brief 8 字节接口关联描述符（IAD），将多个连续接口绑定到同一个 USBX 设备类实例。 */
#define UX_EX_IAD_DESC(first_if, if_cnt, cls, sub, proto, i_func)                                  \
    8u, UX_INTERFACE_ASSOCIATION_DESCRIPTOR_ITEM, (first_if), (if_cnt), (cls), (sub), (proto),     \
        (i_func)

/** @brief 9 字节标准接口描述符。 */
#define UX_EX_INTERFACE_DESC(if_num, alt, num_ep, cls, sub, proto, i_if)                           \
    9u, UX_INTERFACE_DESCRIPTOR_ITEM, (if_num), (alt), (num_ep), (cls), (sub), (proto), (i_if)

/** @brief 7 字节标准端点描述符。 */
#define UX_EX_ENDPOINT_DESC(ep_addr, attr, mps, interval)                                          \
    7u, UX_ENDPOINT_DESCRIPTOR_ITEM, (ep_addr), (attr), UX_EX_LE16(mps), (interval)

/** @brief 9 字节标准 HID 类描述符（固定 1 份报告描述符）。 */
#define UX_EX_HID_DESC(report_desc_len)                                                            \
    9u, 0x21u, UX_EX_LE16(0x0111u), 0x00u, 0x01u, 0x22u, UX_EX_LE16(report_desc_len)

/** @brief 19 字节 CDC ACM 功能描述符集合（Header 5 + CallMgmt 5 + ACM 4 + Union 5）。 */
#define UX_EX_CDC_FUNC_DESCS(comm_if, data_if)                                                     \
    5u, 0x24u, 0x00u, UX_EX_LE16(0x0110u),                                                         \
    5u, 0x24u, 0x01u, 0x00u, (data_if),                                                            \
    4u, 0x24u, 0x02u, 0x02u,                                                                       \
    5u, 0x24u, 0x06u, (comm_if), (data_if)
/* clang-format on */

/** @brief USBX 设备栈初始化参数包。 */
typedef struct ux_example_stack_cfg
{
    VOID *pool;
    ULONG pool_size;
    UCHAR *hs_framework;
    ULONG hs_framework_len;
    UCHAR *fs_framework;
    ULONG fs_framework_len;
    UCHAR *string_framework;
    ULONG string_framework_len;
    UCHAR *language_framework;
    ULONG language_framework_len;
    UINT (*change_callback)(ULONG);
} ux_example_stack_cfg_t;

/** @brief USBX 设备全局连接与电源状态快照。 */
typedef struct ux_example_state
{
    volatile ULONG device_state;
    volatile UINT configured;
    volatile UINT suspended;
    volatile ULONG configured_count;
    volatile ULONG suspend_count;
    volatile ULONG resume_count;
    volatile ULONG disconnect_count;
} ux_example_state_t;

/** @brief 缺省英语（en-US, 0x0409）语言 ID 框架。 */
extern UCHAR ux_example_lang_en_us[2];

/** @brief 初始化 USBX 系统内存池与设备协议栈。
 *  @details 当编译定义了 WCH_USBX_FS 时自动向高速框架传 UX_NULL/0，仅启用全速框架。
 *           若 cfg->change_callback 为 UX_NULL，则默认挂接 ux_example_device_change_callback()。
 *  @param cfg 协议栈内存池与描述符配置指针，运行期其指向的描述符数组须保持有效。
 *  @return UX_SUCCESS 表示成功，否则返回 USBX 错误码。
 */
UINT ux_example_stack_start(const ux_example_stack_cfg_t *cfg);

/** @brief 从线程上下文启动底层 USB 设备控制器（DCD）。
 *  @details 禁止在 example_init()（调度器尚未启动）中直接调用，因为内部会调用
 *           tx_thread_sleep() 等待控制器复位，且 CH32H417 P2 高速口会预留 5 秒调试窗口。
 *  @param rx_gap_us 启用 USBHS 空闲检测时对 EP1 OUT 生效。0 表示标准定长语义，
 *                   2..65536 表示整包空闲检测间隔，单位 µs。
 *  @return UX_SUCCESS 表示控制器已启动并开放上拉。
 */
UINT ux_example_dcd_start(UINT rx_gap_us);

/** @brief 公共 USBX 设备状态变化回调，统一跟踪 Configured / Suspended / Resumed / Removed。
 *  @param event USBX 上报的 UX_DEVICE_* 事件码。
 *  @return 恒返回 UX_SUCCESS。
 */
UINT ux_example_device_change_callback(ULONG event);

/** @brief 供类驱动 activate/deactivate 同步更新全局状态跟踪器。
 *  @param event 期望记录的 UX_DEVICE_* 事件码。
 */
void ux_example_state_notify(ULONG event);

/** @brief 注册用户自定义状态变化观察钩子（如 PowerAndDescriptors 示例）。
 *  @param hook 回调函数指针，传 NULL 可取消注册。
 */
void ux_example_state_set_hook(void (*hook)(ULONG event));

/** @brief 获取当前 USB 设备状态快照只读指针。
 *  @return 指向静态 ux_example_state_t 实例的常量指针。
 */
const ux_example_state_t *ux_example_state_get(void);

/** @brief 将 USBX 设备事件码转换为可读名称。
 *  @param event UX_DEVICE_* 常量。
 *  @return 静态常量字符串。
 */
const char *ux_example_event_str(ULONG event);

/** @brief 将常见 USBX 状态码转换为可读名称。
 *  @param status USBX API 返回值。
 *  @return 静态常量字符串。
 */
const char *ux_example_status_str(UINT status);

#endif /* UX_EXAMPLE_COMMON_H */
