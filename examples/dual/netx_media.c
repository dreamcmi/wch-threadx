/**
 * SPDX-License-Identifier: Apache-2.0
 * @file netx_media.c
 * @brief 时间同步与流媒体示例。
 */
#include "netx_service.h"

#include "nxd_ptp_client.h"
#include "nx_rtp_sender.h"
#include "nx_rtsp_server.h"
#include <string.h>

static NX_RTSP_SERVER control;
static NX_RTP_SENDER sender;
static NX_RTP_SESSION stream;
static NX_RTSP_CLIENT *owner;
static NX_PTP_CLIENT clock_client;
static TX_MUTEX lock;
static _Alignas(16) UCHAR clock_stack[6144], server_stack[10240];
static volatile struct
{
    ULONG setup, masters, syncs, timeouts, seconds, describes, setups, plays, frames, stops, errors;
} app_status;
static UINT playing;
static ULONG timestamp;

/** @brief 记录 PTP 软件时钟事件，不在协议线程内阻塞。 */
static UINT clock_event(NX_PTP_CLIENT *client, UINT event, VOID *data, VOID *arg)
{
    (void)client;
    (void)data;
    (void)arg;
    if (event == NX_PTP_CLIENT_EVENT_MASTER)
        ++app_status.masters;
    if (event == NX_PTP_CLIENT_EVENT_SYNC)
        ++app_status.syncs;
    if (event == NX_PTP_CLIENT_EVENT_TIMEOUT)
        ++app_status.timeouts;
    return NX_SUCCESS;
}

/** @brief 通过 SDP 描述一个 8 kHz、单声道的 PCMU 静音流。 */
static UINT describe(NX_RTSP_CLIENT *client, UCHAR *uri, UINT length)
{
    static UCHAR sdp[] = "v=0\r\no=- 417 1 IN IP4 192.168.41.7\r\ns=H417\r\n"
                         "c=IN IP4 192.168.41.7\r\nt=0 0\r\na=control:*\r\n"
                         "m=audio 0 RTP/AVP 0\r\na=rtpmap:0 PCMU/8000\r\na=control:trackID=0\r\n";
    (void)uri;
    (void)length;
    ++app_status.describes;
    return nx_rtsp_server_sdp_set(client, sdp, sizeof(sdp) - 1);
}

/** @brief 限制为一个直连单播会话，通过 RTSP 协商 RTP/RTCP 端口。 */
static UINT configure(NX_RTSP_CLIENT *client, UCHAR *uri, UINT length, NX_RTSP_TRANSPORT *t)
{
    (void)uri;
    (void)length;
    if (t->transport_mode != NX_RTSP_TRANSPORT_MODE_UNICAST ||
        t->client_ip_address.nxd_ip_version != NX_IP_VERSION_V4 ||
        t->client_ip_address.nxd_ip_address.v4 != WCH_NETX_PEER_IP)
        return NX_INVALID_PARAMETERS;
    tx_mutex_get(&lock, TX_WAIT_FOREVER);
    UINT rc = NX_NOT_SUCCESSFUL;
    if (!owner)
    {
        rc = nx_rtp_sender_session_create(&sender, &stream, 0, 0, &t->client_ip_address,
                                          t->client_rtp_port, t->client_rtcp_port);
        if (!rc)
        {
            UINT rtp, rtcp;
            rc = nx_rtp_sender_port_get(&sender, &rtp, &rtcp);
            if (!rc)
                rc = nx_rtp_sender_session_ssrc_get(&stream, &t->rtp_ssrc);
            if (!rc)
            {
                t->server_rtp_port = (USHORT)rtp;
                t->server_rtcp_port = (USHORT)rtcp;
                owner = client;
                timestamp = 0;
                ++app_status.setups;
            }
            else
                nx_rtp_sender_session_delete(&stream);
        }
    }
    tx_mutex_put(&lock);
    return rc;
}

/** @brief PLAY 后由应用线程发包，控制线程仍能处理断开。 */
static UINT play(NX_RTSP_CLIENT *client, UCHAR *uri, UINT length, UCHAR *range, UINT size)
{
    (void)uri;
    (void)length;
    (void)range;
    (void)size;
    tx_mutex_get(&lock, TX_WAIT_FOREVER);
    UINT seq, rc = NX_NOT_SUCCESSFUL;
    if (owner == client)
    {
        rc = nx_rtp_sender_session_sequence_number_get(&stream, &seq);
        if (!rc)
            rc = nx_rtsp_server_rtp_info_set(client, (UCHAR *)"trackID=0", 9, seq, timestamp);
        if (!rc)
        {
            playing = 1;
            ++app_status.plays;
        }
    }
    tx_mutex_put(&lock);
    return rc;
}

/** @brief TEARDOWN 和连接异常共用一条释放路径。 */
static UINT drop_stream(NX_RTSP_CLIENT *client)
{
    tx_mutex_get(&lock, TX_WAIT_FOREVER);
    if (owner == client)
    {
        playing = 0;
        owner = NX_NULL;
        nx_rtp_sender_session_delete(&stream);
        ++app_status.stops;
    }
    tx_mutex_put(&lock);
    return NX_SUCCESS;
}

static UINT teardown(NX_RTSP_CLIENT *client, UCHAR *uri, UINT length)
{
    (void)uri;
    (void)length;
    return drop_stream(client);
}

static UINT start_media(NX_IP *ip, NX_PACKET_POOL *pool)
{
    UINT rc = tx_mutex_create(&lock, "RTP", TX_INHERIT);
    if (!rc)
        rc = nx_igmp_enable(ip);
    if (!rc)
        rc = nx_ptp_client_create(&clock_client, ip, 0, pool, 6, clock_stack, sizeof(clock_stack),
                                  nx_ptp_client_soft_clock_callback, NX_NULL);
    if (!rc)
        rc = nx_ptp_client_start(&clock_client, NX_NULL, 0, 0, 0, clock_event, NX_NULL);
    if (!rc)
        rc = nx_rtp_sender_create(&sender, ip, pool, "H417", 4);
    if (!rc)
        rc = nx_rtsp_server_create(&control, "H417", 4, ip, pool, server_stack,
                                   sizeof(server_stack), 7, 554, drop_stream);
    if (!rc)
        rc = nx_rtsp_server_describe_callback_set(&control, describe);
    if (!rc)
        rc = nx_rtsp_server_setup_callback_set(&control, configure);
    if (!rc)
        rc = nx_rtsp_server_play_callback_set(&control, play);
    if (!rc)
        rc = nx_rtsp_server_teardown_callback_set(&control, teardown);
    if (!rc)
        rc = nx_rtsp_server_start(&control);
    return rc;
}

/** @brief 每 20 ms 发一个静音包。PTP 为软件时间戳，不代表硬件授时精度。 */
void netx_service(NX_IP *ip, NX_PACKET_POOL *pool)
{
    static UINT started;
    if (!started)
    {
        started = 1;
        app_status.setup = start_media(ip, pool);
        netx_service_log("media", app_status.setup);
    }
    if (app_status.setup)
        return;
    while (netx_service_link_up())
    {
        NX_PTP_TIME now;
        UINT rc = nx_ptp_client_time_get(&clock_client, &now);
        if (!rc)
            app_status.seconds = now.second_low;
        tx_mutex_get(&lock, TX_WAIT_FOREVER);
        if (playing)
        {
            NX_PACKET *packet;
            rc = nx_rtp_sender_session_packet_allocate(&stream, &packet, NX_NO_WAIT);
            if (!rc)
            {
                UCHAR samples[160];
                memset(samples, 0xff, sizeof(samples));
                rc = nx_packet_data_append(packet, samples, sizeof(samples), pool, NX_NO_WAIT);
                if (!rc)
                    rc = nx_rtp_sender_session_packet_send(&stream, packet, timestamp,
                                                           app_status.seconds + 2208988800UL, 0,
                                                           timestamp == 0);
                if (rc)
                    nx_packet_release(packet);
                else
                {
                    timestamp += sizeof(samples);
                    ++app_status.frames;
                }
            }
            if (rc)
                ++app_status.errors;
        }
        tx_mutex_put(&lock);
        tx_thread_sleep(NX_IP_PERIODIC_RATE / 50);
    }
}
