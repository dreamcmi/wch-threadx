/**
 * SPDX-License-Identifier: Apache-2.0
 * @file tracex_example_common.c
 * @brief TraceX 示例公共辅助实现：解析片内 .trx 二进制结构、统计事件并生成调试器/串口导出信息。
 */
#include "tracex_example_common.h"

/** @brief 计算缓冲区 32 位 FNV-1a 校验和，用于核对导出 .trx 文件是否与片内内存一致。 */
static ULONG compute_fnv1a(const UCHAR *data, ULONG len)
{
    ULONG hash = 2166136261UL;
    for (ULONG i = 0u; i < len; ++i)
    {
        hash ^= (ULONG)data[i];
        hash *= 16777619UL;
    }
    return hash;
}

/** @brief 安全解析头部并计算对象区和事件区在缓冲区内的字节偏移范围。 */
static UINT parse_layout(const UCHAR *buf, ULONG buf_size, TX_TRACE_HEADER *hdr_out,
                         ULONG *reg_off_out, ULONG *reg_count_out, ULONG *ev_off_out,
                         ULONG *ev_count_out)
{
    if (buf == TX_NULL || buf_size < sizeof(TX_TRACE_HEADER))
    {
        return TX_PTR_ERROR;
    }

    TX_TRACE_HEADER hdr;
    memcpy(&hdr, buf, sizeof(hdr));
    if (hdr.tx_trace_header_id != TX_TRACE_VALID)
    {
        return TX_NOT_DONE;
    }

    ULONG base = hdr.tx_trace_header_trace_base_address;
    if (hdr.tx_trace_header_registry_start_pointer < base ||
        hdr.tx_trace_header_registry_end_pointer < hdr.tx_trace_header_registry_start_pointer ||
        hdr.tx_trace_header_buffer_start_pointer < base ||
        hdr.tx_trace_header_buffer_end_pointer < hdr.tx_trace_header_buffer_start_pointer)
    {
        return TX_NOT_DONE;
    }

    ULONG reg_off = hdr.tx_trace_header_registry_start_pointer - base;
    ULONG reg_end = hdr.tx_trace_header_registry_end_pointer - base;
    ULONG ev_off = hdr.tx_trace_header_buffer_start_pointer - base;
    ULONG ev_end = hdr.tx_trace_header_buffer_end_pointer - base;

    if (reg_end > buf_size || ev_end > buf_size)
    {
        return TX_SIZE_ERROR;
    }

    if (hdr_out != TX_NULL)
    {
        *hdr_out = hdr;
    }
    if (reg_off_out != TX_NULL)
    {
        *reg_off_out = reg_off;
    }
    if (reg_count_out != TX_NULL)
    {
        *reg_count_out = (reg_end - reg_off) / (ULONG)sizeof(TX_TRACE_OBJECT_ENTRY);
    }
    if (ev_off_out != TX_NULL)
    {
        *ev_off_out = ev_off;
    }
    if (ev_count_out != TX_NULL)
    {
        *ev_count_out = (ev_end - ev_off) / (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY);
    }
    return TX_SUCCESS;
}

UINT tracex_example_inspect(const UCHAR *buf, ULONG buf_size, tracex_example_stats_t *out)
{
    if (out == TX_NULL)
    {
        return TX_PTR_ERROR;
    }
    memset(out, 0, sizeof(*out));

    TX_TRACE_HEADER hdr;
    ULONG reg_off = 0u;
    ULONG reg_cap = 0u;
    ULONG ev_off = 0u;
    ULONG ev_cap = 0u;
    UINT status = parse_layout(buf, buf_size, &hdr, &reg_off, &reg_cap, &ev_off, &ev_cap);
    if (status != TX_SUCCESS)
    {
        return status;
    }

    ULONG reg_used = 0u;
    for (ULONG i = 0u; i < reg_cap; ++i)
    {
        TX_TRACE_OBJECT_ENTRY obj;
        memcpy(&obj, buf + reg_off + i * (ULONG)sizeof(TX_TRACE_OBJECT_ENTRY), sizeof(obj));
        if (obj.tx_trace_object_entry_available == (UCHAR)TX_FALSE &&
            obj.tx_trace_object_entry_type != TX_TRACE_OBJECT_TYPE_NOT_VALID)
        {
            ++reg_used;
        }
    }

    ULONG valid_events = 0u;
    for (ULONG i = 0u; i < ev_cap; ++i)
    {
        TX_TRACE_BUFFER_ENTRY ev;
        memcpy(&ev, buf + ev_off + i * (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY), sizeof(ev));
        if (ev.tx_trace_buffer_entry_thread_pointer != 0u &&
            ev.tx_trace_buffer_entry_event_id != TX_TRACE_INVALID_EVENT)
        {
            ++valid_events;
        }
    }

    ULONG cur_idx = 0u;
    if (hdr.tx_trace_header_buffer_current_pointer >= hdr.tx_trace_header_buffer_start_pointer &&
        hdr.tx_trace_header_buffer_current_pointer < hdr.tx_trace_header_buffer_end_pointer)
    {
        cur_idx = (hdr.tx_trace_header_buffer_current_pointer -
                   hdr.tx_trace_header_buffer_start_pointer) /
                  (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY);
    }

    out->header_id = hdr.tx_trace_header_id;
    out->timer_mask = hdr.tx_trace_header_timer_valid_mask;
    out->base_addr = hdr.tx_trace_header_trace_base_address;
    out->buffer_bytes = buf_size;
    out->registry_capacity = reg_cap;
    out->registry_used = reg_used;
    out->event_capacity = ev_cap;
    out->valid_events = valid_events;
    out->current_index = cur_idx;
    out->checksum_fnv1a = compute_fnv1a(buf, buf_size);
    return TX_SUCCESS;
}

/** @brief 统计事件区间内的有效记录，field 为 0 时不检查载荷。 */
static ULONG count_events(const UCHAR *buf, ULONG buf_size, ULONG min_id, ULONG max_id, UINT field,
                          ULONG value)
{
    ULONG ev_off = 0u;
    ULONG ev_cap = 0u;
    if (parse_layout(buf, buf_size, TX_NULL, TX_NULL, TX_NULL, &ev_off, &ev_cap) != TX_SUCCESS)
    {
        return 0u;
    }

    ULONG hits = 0u;
    for (ULONG i = 0u; i < ev_cap; ++i)
    {
        TX_TRACE_BUFFER_ENTRY ev;
        memcpy(&ev, buf + ev_off + i * (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY), sizeof(ev));
        if (ev.tx_trace_buffer_entry_thread_pointer != 0u &&
            ev.tx_trace_buffer_entry_event_id != TX_TRACE_INVALID_EVENT &&
            ev.tx_trace_buffer_entry_event_id >= min_id &&
            ev.tx_trace_buffer_entry_event_id <= max_id)
        {
#ifdef TX_MISRA_ENABLE
            ULONG info1 = ev.tx_trace_buffer_entry_info_1;
            ULONG info2 = ev.tx_trace_buffer_entry_info_2;
#else
            ULONG info1 = ev.tx_trace_buffer_entry_information_field_1;
            ULONG info2 = ev.tx_trace_buffer_entry_information_field_2;
#endif
            if (field == 0u || (field == 1u && info1 == value) || (field == 2u && info2 == value))
            {
                ++hits;
            }
        }
    }
    return hits;
}

ULONG tracex_example_count_field(const UCHAR *buf, ULONG buf_size, ULONG event_id, UINT field,
                                 ULONG value)
{
    if (field != 1u && field != 2u)
    {
        return 0u;
    }
    return count_events(buf, buf_size, event_id, event_id, field, value);
}

ULONG tracex_example_count_range(const UCHAR *buf, ULONG buf_size, ULONG min_id, ULONG max_id)
{
    return count_events(buf, buf_size, min_id, max_id, 0u, 0u);
}

ULONG tracex_example_count_event(const UCHAR *buf, ULONG buf_size, ULONG event_id)
{
    return tracex_example_count_range(buf, buf_size, event_id, event_id);
}

UINT tracex_example_find_event_info(const UCHAR *buf, ULONG buf_size, ULONG event_id, ULONG *out_i1,
                                    ULONG *out_i2, ULONG *out_i3, ULONG *out_i4)
{
    TX_TRACE_HEADER hdr;
    ULONG ev_off = 0u;
    ULONG ev_cap = 0u;
    if (parse_layout(buf, buf_size, &hdr, TX_NULL, TX_NULL, &ev_off, &ev_cap) != TX_SUCCESS ||
        ev_cap == 0u)
    {
        return TX_NOT_DONE;
    }

    ULONG cur_idx = 0u;
    if (hdr.tx_trace_header_buffer_current_pointer >= hdr.tx_trace_header_buffer_start_pointer &&
        hdr.tx_trace_header_buffer_current_pointer < hdr.tx_trace_header_buffer_end_pointer)
    {
        cur_idx = (hdr.tx_trace_header_buffer_current_pointer -
                   hdr.tx_trace_header_buffer_start_pointer) /
                  (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY);
    }

    /* 从环形缓冲最新写入的前一条记录反向搜索，优先命中最近事件。 */
    for (ULONG step = 1u; step <= ev_cap; ++step)
    {
        ULONG idx = (cur_idx + ev_cap - step) % ev_cap;
        TX_TRACE_BUFFER_ENTRY ev;
        memcpy(&ev, buf + ev_off + idx * (ULONG)sizeof(TX_TRACE_BUFFER_ENTRY), sizeof(ev));
        if (ev.tx_trace_buffer_entry_thread_pointer != 0u &&
            ev.tx_trace_buffer_entry_event_id == event_id)
        {
#ifdef TX_MISRA_ENABLE
            ULONG i1 = ev.tx_trace_buffer_entry_info_1;
            ULONG i2 = ev.tx_trace_buffer_entry_info_2;
            ULONG i3 = ev.tx_trace_buffer_entry_info_3;
            ULONG i4 = ev.tx_trace_buffer_entry_info_4;
#else
            ULONG i1 = ev.tx_trace_buffer_entry_information_field_1;
            ULONG i2 = ev.tx_trace_buffer_entry_information_field_2;
            ULONG i3 = ev.tx_trace_buffer_entry_information_field_3;
            ULONG i4 = ev.tx_trace_buffer_entry_information_field_4;
#endif
            if (out_i1 != TX_NULL)
            {
                *out_i1 = i1;
            }
            if (out_i2 != TX_NULL)
            {
                *out_i2 = i2;
            }
            if (out_i3 != TX_NULL)
            {
                *out_i3 = i3;
            }
            if (out_i4 != TX_NULL)
            {
                *out_i4 = i4;
            }
            return TX_SUCCESS;
        }
    }
    return TX_NOT_DONE;
}

const char *tracex_example_object_type_str(UCHAR obj_type)
{
    switch (obj_type)
    {
    case TX_TRACE_OBJECT_TYPE_THREAD:
        return "THREAD";
    case TX_TRACE_OBJECT_TYPE_TIMER:
        return "TIMER";
    case TX_TRACE_OBJECT_TYPE_QUEUE:
        return "QUEUE";
    case TX_TRACE_OBJECT_TYPE_SEMAPHORE:
        return "SEM";
    case TX_TRACE_OBJECT_TYPE_MUTEX:
        return "MUTEX";
    case TX_TRACE_OBJECT_TYPE_EVENT_FLAGS:
        return "FLAGS";
    case TX_TRACE_OBJECT_TYPE_BLOCK_POOL:
        return "BLOCK";
    case TX_TRACE_OBJECT_TYPE_BYTE_POOL:
        return "BYTE";
    default:
        return "UNKNOWN";
    }
}

void tracex_example_log_objects(const char *tag, const UCHAR *buf, ULONG buf_size)
{
    ULONG reg_off = 0u;
    ULONG reg_cap = 0u;
    if (parse_layout(buf, buf_size, TX_NULL, &reg_off, &reg_cap, TX_NULL, TX_NULL) != TX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(tag, "object registry unavailable");
        return;
    }

    for (ULONG i = 0u; i < reg_cap; ++i)
    {
        TX_TRACE_OBJECT_ENTRY obj;
        memcpy(&obj, buf + reg_off + i * (ULONG)sizeof(TX_TRACE_OBJECT_ENTRY), sizeof(obj));
        if (obj.tx_trace_object_entry_available == (UCHAR)TX_FALSE &&
            obj.tx_trace_object_entry_type != TX_TRACE_OBJECT_TYPE_NOT_VALID)
        {
            char name_buf[TX_TRACE_OBJECT_REGISTRY_NAME + 1u];
            memcpy(name_buf, obj.tx_trace_object_entry_name, TX_TRACE_OBJECT_REGISTRY_NAME);
            name_buf[TX_TRACE_OBJECT_REGISTRY_NAME] = '\0';
            EXAMPLE_LOG_INFO(tag, "  obj[%02lu] %s ptr=0x%08lX name=%s", i,
                             tracex_example_object_type_str(obj.tx_trace_object_entry_type),
                             obj.tx_trace_object_entry_thread_pointer, name_buf);
        }
    }
}

void tracex_example_log_summary(const char *tag, const UCHAR *buf, ULONG buf_size)
{
    tracex_example_stats_t st;
    UINT status = tracex_example_inspect(buf, buf_size, &st);
    if (status != TX_SUCCESS)
    {
        EXAMPLE_LOG_WARN(tag, "trace buffer not ready (status=%s)", example_tx_status_str(status));
        return;
    }

    ULONG end_addr = st.base_addr + st.buffer_bytes;
    EXAMPLE_LOG_INFO(tag, "trx magic=0x%08lX base=0x%08lX size=%lu B fnv1a=0x%08lX", st.header_id,
                     st.base_addr, st.buffer_bytes, st.checksum_fnv1a);
    EXAMPLE_LOG_INFO(tag, "trx objs=%lu/%lu events=%lu/%lu cursor=%lu timer_mask=0x%08lX",
                     st.registry_used, st.registry_capacity, st.valid_events, st.event_capacity,
                     st.current_index, st.timer_mask);
    EXAMPLE_LOG_INFO(tag, "GDB: dump binary memory trace.trx 0x%08lX 0x%08lX", st.base_addr,
                     end_addr);
}

void tracex_example_dump_hex(const char *tag, const UCHAR *buf, ULONG buf_size, ULONG max_bytes)
{
    if (buf == TX_NULL || buf_size == 0u)
    {
        return;
    }
    ULONG dump_len = (max_bytes == 0u || max_bytes > buf_size) ? buf_size : max_bytes;
    ULONG csum = compute_fnv1a(buf, dump_len);

    EXAMPLE_LOG_INFO(tag, "TRX_HEX_BEGIN addr=0x%08lX dump=%lu total=%lu fnv1a=0x%08lX",
                     (ULONG)(uintptr_t)buf, dump_len, buf_size, csum);
    example_log_hex(tag, buf, (size_t)dump_len);
    EXAMPLE_LOG_INFO(tag, "TRX_HEX_END dump=%lu fnv1a=0x%08lX", dump_len, csum);
}
