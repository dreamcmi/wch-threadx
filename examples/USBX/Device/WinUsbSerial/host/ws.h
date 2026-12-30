/**
 * SPDX-License-Identifier: Apache-2.0
 * @file ws.h
 * @brief Windows x64 类串口接口。返回 0 表示成功，其他值为 Win32 错误码。
 */
#ifndef WCH_WS_H
#define WCH_WS_H
#include <stdint.h>
#ifdef WS_BUILD
#define WS_API __declspec(dllexport)
#else
#define WS_API __declspec(dllimport)
#endif
#ifdef __cplusplus
extern "C"
{
#endif

    typedef struct ws_device ws_device;
    typedef struct
    {
        uint8_t channel, lines, opened, benchmark;
        uint32_t baud;
        uint8_t stop, parity, bits, version;
        uint32_t rx, tx, generation;
    } ws_status;

    /** @brief 独占打开唯一匹配的 WinUsbSerial。一个设备句柄可服务七路。 */
    WS_API uint32_t ws_connect(ws_device **dev);
    /** @brief 所有调用结束后释放设备，并尝试关闭仍打开的通道。 */
    WS_API void ws_disconnect(ws_device *dev);
    /** @brief 打开或关闭指定通道（1～7）。每次打开后 DTR 与 RTS 均为低。 */
    WS_API uint32_t ws_open(ws_device *dev, uint8_t channel, int enable);
    /** @brief 切换控制线，位 0 为 DTR，位 1 为 RTS。同路操作前先结束该路读写。 */
    WS_API uint32_t ws_lines(ws_device *dev, uint8_t channel, uint8_t lines);
    /** @brief 设置串口参数。停止位和校验编码同 CDC ACM。 */
    WS_API uint32_t ws_config(ws_device *dev, uint8_t channel, uint32_t baud, uint8_t stop,
                              uint8_t parity, uint8_t bits);
    /** @brief 读取固件保存的参数和收发计数。未打开的通道也可查询。 */
    WS_API uint32_t ws_query(ws_device *dev, uint8_t channel, ws_status *status);
    /** @brief 丢弃本路未完成的数据，保留控制线和串口参数。 */
    WS_API uint32_t ws_purge(ws_device *dev, uint8_t channel);
    /** @brief 同一路允许一读一写并行。读取最多 capacity 字节，超时返回 0 字节。
     *  @param actual 返回实际读取量，可能小于请求长度。调用返回后可复用缓冲。
     */
    WS_API uint32_t ws_read(ws_device *dev, uint8_t channel, void *data, uint32_t capacity,
                            uint32_t timeout_ms, uint32_t *actual);
    /** @brief 写入指定通道，超时返回错误，不自动重发。大文件须同时读回或分块发送。 */
    WS_API uint32_t ws_write(ws_device *dev, uint8_t channel, const void *data, uint32_t length,
                             uint32_t timeout_ms, uint32_t *actual);
#ifdef __cplusplus
}
#endif
#endif
