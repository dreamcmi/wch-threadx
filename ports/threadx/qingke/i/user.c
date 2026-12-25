/**
 * SPDX-License-Identifier: Apache-2.0
 * @file user.c
 * @brief 青稞 RV32I 用户线程的入口、静态地址检查和 M 态系统调用分发。
 */
#include "wch_user.h"
#include "frame.h"
#include <stddef.h>
#include <string.h>

extern UCHAR __wch_user_code_start[], __wch_user_code_used[];
extern UCHAR __wch_user_data_start[], __wch_user_data_used[], __wch_user_data_end[];
extern void wch_panic(unsigned code) __attribute__((noreturn));
extern void wch_user_run(ULONG config);

/** @brief 仅在用户线程的内核栈上保留，汇编在切换栈时读写最后四个字。 */
typedef struct
{
    wch_frame frame;
    uint32_t sp;
    uint32_t low;
    uint32_t high;
    uint32_t reserved;
} user_context;

_Static_assert(offsetof(user_context, sp) == WCH_FRAME_SIZE, "user sp");
_Static_assert(offsetof(user_context, low) == WCH_FRAME_SIZE + 4, "user stack low");
_Static_assert(offsetof(user_context, high) == WCH_FRAME_SIZE + 8, "user stack high");
_Static_assert(offsetof(user_context, reserved) == WCH_FRAME_SIZE + 12, "reserved slot");
_Static_assert(sizeof(user_context) == WCH_FRAME_SIZE + 16, "machine frame");
_Static_assert(sizeof(ULONG) == sizeof(uintptr_t), "RV32 syscall ABI");

volatile wch_user_fault_record wch_user_fault;

/** @brief 先检查两端再做减法，避免地址相加回绕。缓冲区按 ULONG 对齐。 */
static int user_buffer(uintptr_t address, ULONG bytes)
{
    uintptr_t end = (uintptr_t)__wch_user_data_used;
    return !(address & 3u) && address >= (uintptr_t)__wch_user_data_start && address < end &&
           bytes <= end - address;
}

/** @brief 检查入口或系统调用的指令范围，禁止把对齐填充当作应用代码。 */
static int user_code(uintptr_t address, ULONG bytes)
{
    uintptr_t end = (uintptr_t)__wch_user_code_used;
    return !(address & 1u) && address >= (uintptr_t)__wch_user_code_start && address < end &&
           bytes <= end - address;
}

/** @brief 拦截把内核对象、授权表或内核栈误放进 U 可写区的配置。 */
static int outside_user_data(const void *pointer, ULONG bytes)
{
    uintptr_t base = (uintptr_t)pointer;
    uintptr_t start = (uintptr_t)__wch_user_data_start;
    return base && bytes <= UINTPTR_MAX - base &&
           (base >= (uintptr_t)__wch_user_data_end || (base < start && bytes <= start - base));
}

/** @brief 只接受静态分配、由 M 态持有的控制块。对象实际类型仍由 ThreadX 检查。 */
static int valid_grants(const wch_user_config *config)
{
    if (!config->grant_count)
        return 1;
    if (config->grant_count > UINTPTR_MAX / sizeof(wch_user_grant) ||
        !outside_user_data(config->grants, config->grant_count * sizeof(wch_user_grant)))
        return 0;
    for (UINT i = 0; i < config->grant_count; ++i)
    {
        const wch_user_grant *grant = &config->grants[i];
        UINT bytes;
        switch (grant->service)
        {
        case WCH_U_SEMAPHORE_GET:
        case WCH_U_SEMAPHORE_PUT:
            bytes = sizeof(TX_SEMAPHORE);
            break;
        case WCH_U_QUEUE_SEND:
        case WCH_U_QUEUE_RECEIVE:
            bytes = sizeof(TX_QUEUE);
            break;
        case WCH_U_MUTEX_GET:
        case WCH_U_MUTEX_PUT:
            bytes = sizeof(TX_MUTEX);
            break;
        case WCH_U_FLAGS_GET:
        case WCH_U_FLAGS_SET:
            bytes = sizeof(TX_EVENT_FLAGS_GROUP);
            break;
        default:
            return 0;
        }
        if (!outside_user_data(grant->object, bytes))
            return 0;
    }
    return 1;
}

/** @brief 创建时仍使用官方线程外壳，保留线程启动、返回、互斥锁清理及状态通知。 */
UINT wch_user_thread_create(TX_THREAD *thread, CHAR *name, const wch_user_config *config,
                            VOID *kernel_stack, ULONG kernel_size, UINT priority, UINT threshold,
                            ULONG time_slice, UINT auto_start)
{
    if (!outside_user_data(config, sizeof(*config)) ||
        !outside_user_data(thread, sizeof(*thread)) ||
        !outside_user_data(kernel_stack, kernel_size) || !valid_grants(config) ||
        !user_code((uintptr_t)config->entry, 2) ||
        !user_buffer((uintptr_t)config->stack, config->stack_size))
        return TX_PTR_ERROR;
    if (((uintptr_t)config->stack | config->stack_size | (uintptr_t)kernel_stack) & 15u ||
        config->stack_size < 128u || kernel_size < 2048u)
        return TX_SIZE_ERROR;
    return tx_thread_create(thread, name, wch_user_run, (ULONG)config, kernel_stack, kernel_size,
                            priority, threshold, time_slice, auto_start);
}

/** @brief 用户入口自然返回到这里。实际清理由 M 态的 ThreadX 线程外壳完成。 */
static WCH_USER_CODE void user_return(void)
{
    (void)wch_u_call(WCH_U_EXIT, 0, 0, 0, 0, 0);
    __builtin_unreachable();
}

/** @brief 首次下放权限前清空所有用户寄存器，不带入内核调用现场。 */
void wch_user_init(user_context *ctx, const wch_user_config *config)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->low = (uintptr_t)config->stack;
    ctx->high = ctx->low + config->stack_size;
    ctx->sp = ctx->high;
    ctx->frame.x[0] = (uintptr_t)config->entry;
    ctx->frame.x[1] = (uintptr_t)user_return;
    ctx->frame.x[2] = WCH_INITIAL_STATUS & ~0x1800u;
    __asm__ volatile("mv %0, gp" : "=r"(ctx->frame.x[3]));
    ctx->frame.x[10] = config->input;
}

/** @brief 仅把内核栈中的临时地址交给 ThreadX。挂起后对端可以在任意线程中完成复制。 */
static UINT queue_call(TX_QUEUE *queue, UINT service, ULONG *buffer, ULONG wait)
{
    ULONG copy[TX_QUEUE_MESSAGE_MAX_SIZE];
    UINT words = queue->tx_queue_message_size;
    if (!words || words > TX_QUEUE_MESSAGE_MAX_SIZE)
        return TX_SIZE_ERROR;
    UINT bytes = words * sizeof(ULONG);
    if (!user_buffer((uintptr_t)buffer, bytes))
        return TX_PTR_ERROR;
    if (service == WCH_U_QUEUE_SEND)
    {
        memcpy(copy, buffer, bytes);
        return tx_queue_send(queue, copy, wait);
    }
    UINT status = tx_queue_receive(queue, copy, wait);
    if (status == TX_SUCCESS)
        memcpy(buffer, copy, bytes);
    return status;
}

/** @brief 只接受授权表下标。用户提供的数值不能直接转换成 ThreadX 对象指针。 */
static ULONG service_call(const wch_user_config *config, const uint32_t *a)
{
    UINT service = a[7];
    switch (service)
    {
    case WCH_U_SLEEP:
        return tx_thread_sleep(a[0]);
    case WCH_U_RELINQUISH:
        tx_thread_relinquish();
        return TX_SUCCESS;
    case WCH_U_TIME_GET:
        return tx_time_get();
    default:
        break;
    }
    if (a[0] >= config->grant_count)
        return TX_CALLER_ERROR;
    const wch_user_grant *grant = &config->grants[a[0]];
    if (grant->service != service || !grant->object)
        return TX_CALLER_ERROR;
    void *object = grant->object;
    switch (service)
    {
    case WCH_U_SEMAPHORE_GET:
        return tx_semaphore_get(object, a[1]);
    case WCH_U_SEMAPHORE_PUT:
        return tx_semaphore_put(object);
    case WCH_U_QUEUE_SEND:
    case WCH_U_QUEUE_RECEIVE:
        return queue_call(object, service, (ULONG *)a[1], a[2]);
    case WCH_U_MUTEX_GET:
        return tx_mutex_get(object, a[1]);
    case WCH_U_MUTEX_PUT:
        return tx_mutex_put(object);
    case WCH_U_FLAGS_SET:
        return tx_event_flags_set(object, a[1], a[2]);
    case WCH_U_FLAGS_GET:
    {
        ULONG actual = 0;
        if (!user_buffer(a[3], sizeof(actual)))
            return TX_PTR_ERROR;
        UINT status = tx_event_flags_get(object, a[1], a[2], &actual, a[4]);
        /* 官方内核在判断是否满足条件之前就会写入当前标志，包括 TX_NO_EVENTS。 */
        if (status == TX_SUCCESS || status == TX_NO_EVENTS || status == TX_WAIT_ABORTED ||
            status == TX_DELETED)
            *(ULONG *)a[3] = actual;
        return status;
    }
    default:
        return TX_CALLER_ERROR;
    }
}

/** @brief 在 M 态线程上下文执行，可被抢占和阻塞。返回非零表示用户入口已返回。 */
UINT wch_user_dispatch(user_context *ctx, const wch_user_config *config, UINT cause, ULONG address)
{
    uint32_t *x = ctx->frame.x;
    if (ctx->sp < ctx->low || ctx->sp > ctx->high || (ctx->sp & 15u))
    {
        cause = UINT32_MAX;
        address = ctx->sp;
    }
    if (cause == 8u && user_code(x[0], 4))
    {
        if (x[17] == WCH_U_EXIT)
            return 1;
        /* ECALL 固定占四字节，恢复点由内核推进。 */
        x[0] += 4;
        x[10] = service_call(config, &x[10]);
        return 0;
    }
    TX_THREAD *self = tx_thread_identify();
    UINT previous = tx_interrupt_control(TX_INT_DISABLE);
    wch_user_fault.thread = self;
    wch_user_fault.cause = cause;
    wch_user_fault.pc = x[0];
    wch_user_fault.address = address;
    wch_user_fault.sp = ctx->sp;
    ++wch_user_fault.count;
    tx_interrupt_control(previous);
    /* 仅终止出错线程。若官方终止路径意外返回，禁止再次跳入故障指令。 */
    tx_thread_terminate(self);
    wch_panic(0xE4);
}
