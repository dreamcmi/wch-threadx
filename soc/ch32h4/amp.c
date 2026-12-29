/**
 * SPDX-License-Identifier: Apache-2.0
 * @file amp.c
 * @brief CH32H417EVT-1.81 双核握手。用 IPC 两个消息寄存器传递序号，用 HSEM 保护共享校验。
 * @details V3F 独占初始化。V5F 只在唤醒后访问。两核不共享任何 ThreadX 控制块。
 */
#include "debug.h"
#include "platform.h"
#include "tx_api.h"

typedef struct
{
    uint32_t magic;
    uint32_t counts[2];
    uint32_t total;
    uint32_t payload[2];
} amp_shared;

#define SHARED ((volatile amp_shared *)0x2017F000u)
#define AMP_MAGIC 0x414D5031u
#ifdef Core_V3F
#define SELF 0
#else
#define SELF 1
#endif

/** @brief 强制共享内存与外设事务按协议顺序可见。 */
static inline void barrier(void)
{
    __asm__ volatile("fence iorw, iorw" ::: "memory");
}

#ifdef Core_V3F
/** @brief 在 V5F 复位释放前清空邮箱并发布共享区初值。 */
void amp_init(void)
{
    IPC_DeInit();
    IPC_InitTypeDef out = {IPC_CH0, IPC_TxCID0, IPC_RxCID1, DISABLE, DISABLE, DISABLE};
    IPC_InitTypeDef back = {IPC_CH1, IPC_TxCID1, IPC_RxCID0, DISABLE, DISABLE, DISABLE};
    IPC_Init(&out);
    IPC_Init(&back);
    SHARED->counts[0] = SHARED->counts[1] = 0;
    SHARED->total = 0;
    SHARED->payload[0] = SHARED->payload[1] = 0;
    barrier();
    SHARED->magic = AMP_MAGIC;
    barrier();
}
#endif

/** @brief 轮询一次并检查对端是否存活。 @return 最近一次通过校验的对端序号。 */
uint32_t amp_poll(void)
{
    static uint32_t sent;
    static uint32_t received;
    static uint32_t progress;
    const unsigned peer = 1 - SELF;
    /* 取本核单调计数。无符号差允许计数跨越 UINT32_MAX。 */
    const uint32_t now = wch_ticks;
    if ((uint32_t)(now - progress) > 5 * TX_TIMER_TICKS_PER_SECOND)
        wch_panic_detail(WCH_FAULT_AMP_TIMEOUT, received);
    if (HSEM_FastTake(HSEM_ID1) != READY)
        return received;
    barrier();
    uint32_t message = IPC_ReadMSG((IPC_MSG_TypeDef)peer);
    unsigned error = 0;
    if (SHARED->magic != AMP_MAGIC || SHARED->total != SHARED->counts[0] + SHARED->counts[1])
        error = WCH_FAULT_AMP_HEADER;
    if (message != received)
    {
        if (message != received + 1u || SHARED->payload[peer] != (message ^ AMP_MAGIC))
            error = WCH_FAULT_AMP_SEQ;
        received = message;
        progress = now;
    }
    /* 仅允许一个在途请求。V3F 发起，V5F 收到后应答。 */
    if (!error && (SELF == 0 ? sent == received : sent != received))
    {
        ++sent;
        SHARED->payload[SELF] = sent ^ AMP_MAGIC;
        ++SHARED->counts[SELF];
        ++SHARED->total;
        barrier();
        IPC_WriteMSG((IPC_MSG_TypeDef)SELF, sent);
    }
    barrier();
    HSEM_ReleaseOneSem(HSEM_ID1, 0);
    if (error)
        wch_panic_detail(error, message);
    return received;
}
