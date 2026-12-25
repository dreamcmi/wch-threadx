/**
 * SPDX-License-Identifier: Apache-2.0
 * @file evt_load.c
 * @brief H417 实验板的 RAM 下载程序。仅经 CH32H417EVT-1.81 驱动写入测试固件。
 * @details 仅 V3F 执行，不处理引导区、保护配置或选项字。写入前核验芯片、容量及整包校验值。
 */
#include "ch32h417.h"
#define STATUS ((volatile uint32_t *)0x20118000)
#define DATA ((uint32_t *)0x20120000)

static void run(void) __attribute__((used, noinline));
/** @brief 从调试器指定的入口建立栈，关闭中断，完成后等待停核。 */
__attribute__((naked, section(".text.entry"))) void _start(void)
{
    __asm__ volatile("csrci mstatus,8\nli sp,0x20117000\ncall run\n1: j 1b");
}

/** @brief 按整字检查缓冲区，阻止不完整传输触发编程。 */
static uint32_t crc(const uint32_t *data, unsigned count)
{
    uint32_t value = 0xffffffff;
    for (unsigned i = 0; i < count; i++)
    {
        value ^= data[i];
        for (int bit = 0; bit < 32; bit++)
            value = (value >> 1) ^ ((0u - (value & 1u)) & 0xedb88320u);
    }
    return ~value;
}

/** @brief 在复位时钟下执行官方整页擦写并逐字确认。只接受有显式开始标志的命令。 */
static void run(void)
{
    uint32_t size = STATUS[0];
    uint32_t expected = STATUS[1];
    uint32_t command = STATUS[2];
    STATUS[2] = 0;
    STATUS[3] = 1;
    STATUS[4] = *(volatile uint32_t *)0x1ffff704;
    STATUS[5] = FLASH->OBR;
    STATUS[6] = FLASH->WPR;
    if (STATUS[4] != 0x4170051d || (STATUS[5] & 3u) || STATUS[6] != 0xffffffff || size > 131072 ||
        !size || size % 256)
        return;
    STATUS[3] = 2;
    STATUS[7] = crc(DATA, size / 4);
    if (STATUS[7] != expected || command != 0x417fc001)
        return;
    STATUS[3] = 3;
    STATUS[8] = FLASH_ROM_ERASE(FLASH_BASE, (size + 8191u) & ~8191u);
    if (STATUS[8] != FLASH_COMPLETE)
        return;
    STATUS[3] = 4;
    STATUS[9] = FLASH_ROM_WRITE(FLASH_BASE, DATA, size);
    if (STATUS[9] != FLASH_COMPLETE)
        return;
    STATUS[3] = 5;
    for (unsigned i = 0; i < size / 4; i++)
        if (*(volatile uint32_t *)(FLASH_BASE + 4 * i) != DATA[i])
        {
            STATUS[10] = i;
            STATUS[11] = *(volatile uint32_t *)(FLASH_BASE + 4 * i);
            return;
        }
    STATUS[3] = 6;
}
