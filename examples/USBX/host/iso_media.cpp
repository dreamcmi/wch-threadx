/**
 * SPDX-License-Identifier: Apache-2.0
 * @file iso_media.cpp
 * @brief 仅打开 USBX 示例对应的音视频端点，按固件合成规则检查主机收到的数据。
 */
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <avrt.h>
#include <cstring>
#include <cstdlib>
#include <cfgmgr32.h>
#include <devguid.h>
#include <devpkey.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <ks.h>
#include <ksmedia.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <cstdint>
#include <cwctype>

using Microsoft::WRL::ComPtr;
using std::wstring;

namespace
{
constexpr wchar_t audioRoot[] = L"USB\\VID_1A86&PID_FE30\\WCHAUD0100";
constexpr wchar_t videoRoot[] = L"USB\\VID_1A86&PID_FE31\\WCHUVC0100";
constexpr wchar_t capturePrefix[] = L"SWD\\MMDEVAPI\\{0.0.1.00000000}.";
constexpr size_t frameBytes = 160u * 120u * 2u;
// 每个进程只做一轮。默认值只用于不打开设备的自检。
unsigned targetFrames = 10;
unsigned targetSamples = 16000;
unsigned expectedFps = 15;
constexpr unsigned levels = 17;
constexpr int gain[levels] = {32768, 29205, 26029, 23198, 20675, 18427, 16423, 14637, 13045,
                              11627, 10362, 9235,  8231,  7336,  6538,  5827,  5193};
constexpr int16_t sine[16] = {0, 3061,  5656,  7391,  8000,  7391,  5656,  3061,
                              0, -3061, -5656, -7391, -8000, -7391, -5656, -3061};

struct Error
{
    const char *what;
    unsigned code;
};

void need(bool valid, const char *what, unsigned code = 0)
{
    if (!valid)
        throw Error{what, code};
}

void check(HRESULT hr, const char *what)
{
    need(SUCCEEDED(hr), what, static_cast<unsigned>(hr));
}

void stage(const char *name)
{
    std::printf("{\"stage\":\"%s\"}\n", name);
    std::fflush(stdout);
}

wstring upper(wstring value)
{
    for (auto &c : value)
        c = static_cast<wchar_t>(std::towupper(c));
    return value;
}

bool starts(const wstring &value, const wstring &prefix)
{
    return value.compare(0, prefix.size(), prefix) == 0;
}

/** @brief 仅接受捕获端点的标准 MMDevice ID。拒绝播放端点、别名和任意传入的标识。 */
bool isCaptureId(const wstring &id)
{
    const size_t n = wcslen(capturePrefix);
    if (!starts(id, capturePrefix) || id.size() != n + 38 || id[n] != L'{' || id.back() != L'}')
        return false;
    for (size_t i = 1; i < 37; ++i)
    {
        bool dash = i == 9 || i == 14 || i == 19 || i == 24;
        if (dash ? id[n + i] != L'-' : !std::iswxdigit(id[n + i]))
            return false;
    }
    return true;
}

bool interfaceNode(const wstring &id, bool video)
{
    const wstring prefix = video ? L"USB\\VID_1A86&PID_FE31&MI_" : L"USB\\VID_1A86&PID_FE30&MI_";
    return starts(id, prefix + L"00\\") || starts(id, prefix + L"01\\");
}

/** @brief 接口链接必须精确指向已核对的 USB 节点，不能仅由名称或 VID/PID 推断。 */
bool sameVideoLink(const wstring &link, wstring owner)
{
    std::replace(owner.begin(), owner.end(), L'\\', L'#');
    return starts(upper(link), L"\\\\?\\" + upper(owner) + L"#{");
}

wstring nodeName(DEVINST node)
{
    wchar_t id[MAX_DEVICE_ID_LEN] = {};
    CONFIGRET code = CM_Get_Device_IDW(node, id, MAX_DEVICE_ID_LEN, 0);
    need(code == CR_SUCCESS, "cm-device-id", code);
    return upper(id);
}

DEVINST exactNode(const wstring &id)
{
    DEVINST node = 0;
    wstring mutableId = id;
    CONFIGRET code = CM_Locate_DevNodeW(&node, mutableId.data(), CM_LOCATE_DEVNODE_NORMAL);
    need(code == CR_SUCCESS, "instance-not-present", code);
    need(nodeName(node) == id, "instance-mismatch");
    return node;
}

void requireStarted(DEVINST node)
{
    ULONG status = 0, problem = 0;
    CONFIGRET code = CM_Get_DevNode_Status(&status, &problem, node, 0);
    need(code == CR_SUCCESS, "cm-status", code);
    need((status & DN_STARTED) != 0 && !(status & DN_HAS_PROBLEM), "driver-not-started", problem);
}

/** @brief 通过当前 PnP 父链再次核实设备仍归属于固件。整个程序都不遍历系统设备树根目录。 */
bool matchesTree(const wstring &id, bool video)
{
    const wstring root = video ? videoRoot : audioRoot;
    if (video ? !(id == root || interfaceNode(id, true)) : !isCaptureId(id))
        return false;
    DEVINST node = exactNode(id);
    for (unsigned level = 0; level <= 2; ++level)
    {
        wstring here = nodeName(node);
        if (here == root)
        {
            requireStarted(node);
            return true;
        }
        if (level != 0 && !interfaceNode(here, video))
            return false;
        DEVINST parent = 0;
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS)
            return false;
        node = parent;
    }
    return false;
}

struct EndPoint
{
    wstring node;
    wstring path;
};

/** @brief 将接口枚举严格限制到已匹配的单个 USB 节点，拒绝跨节点的链接。 */
void videoInterfaces(const wstring &owner, const GUID &category, std::vector<EndPoint> &out)
{
    GUID cls = category;
    ULONG length = 0;
    wstring id = owner;
    CONFIGRET code = CM_Get_Device_Interface_List_SizeW(&length, &cls, id.data(),
                                                        CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    need(code == CR_SUCCESS, "video-list-size", code);
    if (length <= 1)
        return;
    std::vector<wchar_t> paths(length + 1, 0);
    code = CM_Get_Device_Interface_ListW(&cls, id.data(), paths.data(), length,
                                         CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    need(code == CR_SUCCESS, "video-list", code);
    for (const wchar_t *p = paths.data(); *p; p += wcslen(p) + 1)
    {
        need(sameVideoLink(p, owner), "video-link-mismatch");
        out.push_back({owner, p});
    }
}

/** @brief 只遍历已知串号设备的直接子节点，以及属于该 USB 复合设备的接口子节点。 */
void gather(DEVINST node, bool video, unsigned depth, const GUID &category,
            std::vector<EndPoint> &out)
{
    wstring here = nodeName(node);
    if (video)
        videoInterfaces(here, category, out);
    DEVINST child = 0;
    CONFIGRET code = CM_Get_Child(&child, node, 0);
    while (code == CR_SUCCESS)
    {
        wstring id = nodeName(child);
        if (depth == 0 && interfaceNode(id, video))
            gather(child, video, 1, category, out);
        else if (!video && isCaptureId(id))
            out.push_back({id, id.substr(wcslen(L"SWD\\MMDEVAPI\\"))});
        DEVINST sibling = 0;
        code = CM_Get_Sibling(&sibling, child, 0);
        child = sibling;
    }
    need(code == CR_NO_SUCH_DEVNODE, "cm-children", code);
}

EndPoint selectEndpoint(bool video)
{
    const wstring root = video ? videoRoot : audioRoot;
    DEVINST parent = exactNode(root);
    requireStarted(parent);
    std::vector<EndPoint> found;
    gather(parent, video, 0, KSCATEGORY_VIDEO_CAMERA, found);
    if (video && found.empty())
        gather(parent, true, 0, KSCATEGORY_CAPTURE, found);
    need(found.size() == 1, found.empty() ? "no-matching-endpoint" : "ambiguous-endpoint",
         static_cast<unsigned>(found.size()));
    need(matchesTree(found.front().node, video), "wrong-ancestor");
    requireStarted(exactNode(found.front().node));
    return found.front();
}

/** @brief WASAPI 可能按任意相位交付首个样本。要求全部有效样本符合唯一固定相位。 */
struct AudioStats
{
    unsigned packets = 0, frames = 0, lead = 0, valid = 0, flags = 0;
    unsigned silent = 0, discontinuities = 0, badTime = 0, gaps = 0;
    std::array<unsigned, 16 * levels> bad{};
    UINT64 next = 0;
    bool haveNext = false;
    unsigned toneDiff = 0, toneFirst = 0, toneLast = 0, zeros = 0, maxZeros = 0, leadingGood = 0,
             zeroDiff = 0;

    void add(const int16_t *p, UINT32 count, DWORD bufferFlags, UINT64 position)
    {
        ++packets;
        flags |= bufferFlags;
        if (bufferFlags & AUDCLNT_BUFFERFLAGS_SILENT)
            ++silent;
        if (bufferFlags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)
            ++discontinuities;
        if (bufferFlags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR)
            ++badTime;
        if (haveNext && position != next)
        {
            if (!gaps)
                std::printf("{\"gap_index\":%u,\"expected_position\":%llu,\"actual_position\":%llu,"
                            "\"gap_count\":%u}\n",
                            packets, static_cast<unsigned long long>(next),
                            static_cast<unsigned long long>(position), count);
            ++gaps;
        }
        next = position + count;
        haveNext = true;
        frames += count;
        for (UINT32 i = 0; i < count; ++i)
        {
            const int16_t x = (bufferFlags & AUDCLNT_BUFFERFLAGS_SILENT) ? 0 : p[i];
            if (valid == 0 && x == 0)
            {
                ++lead;
                continue;
            }
            /* 整段必须使用同一个增益及相位，逐样本复现固件里的整数除法。 */
            if (x != (sine[(valid + 1) % 16] * gain[2]) / 32768)
            {
                if (!toneDiff)
                    toneFirst = valid;
                ++toneDiff;
                toneLast = valid;
                if (!x)
                    ++zeroDiff;
            }
            if (!x)
                maxZeros = (std::max)(maxZeros, ++zeros);
            else
                zeros = 0;
            if (!toneDiff)
                ++leadingGood;
            for (unsigned db = 0; db < levels; ++db)
                for (unsigned shift = 0; shift < 16; ++shift)
                    bad[db * 16 + shift] += x != (sine[(valid + shift) % 16] * gain[db]) / 32768;
            ++valid;
        }
    }
    unsigned mismatch() const
    {
        return *std::min_element(bad.begin(), bad.end());
    }
    unsigned attenuation() const
    {
        return static_cast<unsigned>(std::min_element(bad.begin(), bad.end()) - bad.begin()) / 16;
    }
    bool passed() const
    {
        return valid >= targetSamples && !mismatch() && !toneDiff && attenuation() == 2 && !gaps &&
               !discontinuities && !badTime && !silent && lead <= 1 && maxZeros == 1;
    }
    void print() const
    {
        std::printf("{\"first_diff\":%u,\"last_diff\":%u,\"tone_diff\":%u,\"max_zeros\":%u,\"zero_"
                    "diff\":%u,\"correct_lead\":%u}\n",
                    toneFirst, toneLast, toneDiff, maxZeros, zeroDiff, leadingGood);
        std::printf("{\"packets\":%u,\"pcm_frames\":%u,\"bytes\":%u,\"leading_zeros\":%u,"
                    "\"checked_samples\":%u,\"bad_samples\":%u,\"periods\":%u,\"flags\":%u,"
                    "\"silent_packets\":%u,\"discontinuities\":%u,\"position_gaps\":%u,"
                    "\"timestamp_errors\":%u,\"attenuation_db\":%u}\n",
                    packets, frames, frames * 2, lead, valid, mismatch(), valid / 16, flags, silent,
                    discontinuities, gaps, badTime, attenuation());
        std::fflush(stdout);
    }
};

/** @brief 检查所有 YUY2 字节，亮度按每 15 行一带递增，两路色度固定为 128。 */
struct VideoStats
{
    unsigned frames = 0, good = 0, lengthErrors = 0, badBytes = 0, badTime = 0;
    unsigned ticks = 0, fpsN = 0, fpsD = 0;
    uint64_t bytes = 0;
    LONGLONG first = 0, last = 0;
    void add(const BYTE *data, DWORD size, LONGLONG stamp)
    {
        if (frames == 0)
            first = stamp;
        else if (stamp <= last)
            ++badTime;
        last = stamp;
        ++frames;
        bytes += size;
        if (size != frameBytes)
        {
            ++lengthErrors;
            return;
        }
        unsigned diff = 0;
        for (unsigned i = 0; i < size; ++i)
        {
            BYTE expected = (i & 1) ? 128 : static_cast<BYTE>(16 + 31 * (i / 4800));
            diff += data[i] != expected;
        }
        badBytes += diff;
        good += diff == 0;
    }
    bool passed() const
    {
        return good == targetFrames && frames == targetFrames && !badTime && !lengthErrors &&
               bytes == frameBytes * targetFrames;
    }
    void print() const
    {
        std::printf("{\"frames\":%u,\"good_frames\":%u,\"bytes\":%llu,\"bad_length\":%u,"
                    "\"bad_bytes\":%u,\"fps_num\":%u,\"fps_den\":%u,\"stream_ticks\":%u,"
                    "\"non_monotonic\":%u,\"span_100ns\":%lld}\n",
                    frames, good, static_cast<unsigned long long>(bytes), lengthErrors, badBytes,
                    fpsN, fpsD, ticks, badTime, last - first);
        std::fflush(stdout);
    }
};

/** @brief 按原生 PCM 格式打开已确认身份的特定采集设备。独占不支持时停止。 */
void captureAudio(const EndPoint &target, AudioStats &stats)
{
    ComPtr<IMMDeviceEnumerator> mm;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&mm)),
          "mmdevice-init");
    ComPtr<IMMDevice> device;
    check(mm->GetDevice(target.path.c_str(), &device), "audio-exact-endpoint");
    LPWSTR id = nullptr;
    check(device->GetId(&id), "audio-endpoint-id");
    bool same = id && upper(id) == upper(target.path);
    CoTaskMemFree(id);
    need(same && matchesTree(target.node, false), "audio-identity");
    ComPtr<IMMEndpoint> endpoint;
    check(device.As(&endpoint), "audio-flow-interface");
    EDataFlow flow = eAll;
    check(endpoint->GetDataFlow(&flow), "audio-direction");
    need(flow == eCapture, "audio-wrong-direction");
    stage("audio-identity-verified");

    struct EventScope
    {
        HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        ~EventScope()
        {
            if (handle)
                CloseHandle(handle);
        }
    } ready;
    need(ready.handle != nullptr, "audio-create-event");
    ComPtr<IAudioClient> client;
    auto activate = [&]()
    {
        client.Reset();
        check(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr,
                               reinterpret_cast<void **>(client.GetAddressOf())),
              "audio-activate");
    };
    activate();
    WAVEFORMATEX simple = {WAVE_FORMAT_PCM, 1, 16000, 32000, 2, 16, 0};
    WAVEFORMATEXTENSIBLE ext{};
    ext.Format = simple;
    ext.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
    ext.Format.cbSize = static_cast<WORD>(sizeof(ext) - sizeof(simple));
    ext.Samples.wValidBitsPerSample = 16;
    ext.dwChannelMask = SPEAKER_FRONT_CENTER;
    ext.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;

    WAVEFORMATEX *format = &simple;
    HRESULT hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, format, nullptr);
    if (hr != S_OK)
    {
        format = &ext.Format;
        hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, format, nullptr);
        need(hr == S_OK, "audio-format-unsupported", static_cast<unsigned>(hr));
    }
    REFERENCE_TIME def = 0, min = 0;
    check(client->GetDevicePeriod(&def, &min), "audio-period");
    // 固定 40 ms，按 100 ns 计。独占事件模式的周期必须与缓冲时长相等。
    constexpr REFERENCE_TIME period = 400000;
    hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK, period,
                            period, format, nullptr);
    if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED)
    {
        UINT32 aligned = 0;
        check(client->GetBufferSize(&aligned), "audio-align");
        activate();
        REFERENCE_TIME duration = static_cast<REFERENCE_TIME>(aligned) * 625;
        hr = client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                                duration, duration, format, nullptr);
    }
    check(hr, "audio-exclusive-init");
    check(client->SetEventHandle(ready.handle), "audio-set-event");
    UINT32 requested = 0;
    check(client->GetBufferSize(&requested), "audio-buffer-size");
    std::printf(
        "{\"requested_ms\":40,\"default_100ns\":%lld,\"min_100ns\":%lld,\"buffer_samples\":%u}\n",
        def, min, requested);
    need(requested == 640, "audio-buffer-not-40ms", requested);
    ComPtr<IAudioCaptureClient> capture;
    check(client->GetService(IID_PPV_ARGS(&capture)), "audio-capture");
    need(matchesTree(target.node, false), "audio-unplugged");
    stage("audio-pcm16-mono-16000");
    // 在本线程使用 Windows 的音频调度类别，退出时恢复。先把一包复制出来，再归还驱动缓冲。
    std::vector<int16_t> scratch(16000, 0);
    struct AudioPriority
    {
        DWORD index = 0;
        HANDLE task = AvSetMmThreadCharacteristicsW(L"Pro Audio", &index);
        ~AudioPriority()
        {
            if (task)
                AvRevertMmThreadCharacteristics(task);
        }
    } priority;
    need(priority.task != nullptr, "audio-mmcss");
    UINT64 lastQpc = 0, prevPos = 0;
    DWORD priorFrames = 0;
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    UINT64 priorRead = 0;
    check(client->Start(), "audio-start");
    auto start = GetTickCount64();
    try
    {
        while (stats.valid < targetSamples && stats.lead <= 32000 &&
               GetTickCount64() - start < 8000u + (targetSamples / 16u))
        {
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            UINT64 pos = 0, qpc = 0;
            need(WaitForSingleObject(ready.handle, 3000) == WAIT_OBJECT_0, "audio-ready-timeout");
            hr = capture->GetBuffer(&data, &frames, &flags, &pos, &qpc);
            if (hr == AUDCLNT_S_BUFFER_EMPTY)
            {
                Sleep(1);
                continue;
            }
            check(hr, "audio-get-buffer");
            bool ok = frames != 0 && frames <= 16000 &&
                      (data != nullptr || (flags & AUDCLNT_BUFFERFLAGS_SILENT));
            if (ok && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                std::memcpy(scratch.data(), data, 2ull * frames);
            check(capture->ReleaseBuffer(frames), "audio-release");
            need(ok, "audio-invalid-buffer");
            if (!stats.packets)
                std::printf("{\"first_frames\":%u,\"first_position\":%llu,\"first_offset_ms\":%llu,"
                            "\"first_flag\":%u,\"target\":%u}\n",
                            frames, pos, GetTickCount64() - start, flags, targetSamples);
            LARGE_INTEGER counter;
            QueryPerformanceCounter(&counter);
            UINT64 now = static_cast<UINT64>(counter.QuadPart);
            if (priorFrames && (pos != prevPos + priorFrames) && stats.gaps < 4)
            {
                std::printf("{\"prev_pos\":%llu,\"curr_pos\":%llu,\"qpc_delta_100ns\":%lld,\"read_"
                            "delta_us\":%llu,\"previous_frames\":%u}\n",
                            prevPos, pos, static_cast<long long>(qpc - lastQpc),
                            (now - priorRead) * 1000000ull / static_cast<UINT64>(freq.QuadPart),
                            priorFrames);
            }
            priorRead = now;
            prevPos = pos;
            lastQpc = qpc;
            priorFrames = frames;
            stats.add(scratch.data(), frames, flags, pos);
            if (stats.packets == 1 || stats.packets % 250 == 0)
                stats.print();
        }
    }
    catch (...)
    {
        client->Stop();
        throw;
    }
    check(client->Stop(), "audio-stop");
    need(matchesTree(target.node, false), "audio-changed");
    need(stats.valid >= targetSamples, "audio-short-or-muted");
    need(stats.passed(), "audio-content-or-gap");
}

/** @brief 将读取器固定到固件唯一的原生视频格式，不使用颜色转换或其他摄像头。 */
void captureVideo(const EndPoint &target, VideoStats &stats)
{
    ComPtr<IMFAttributes> attrs;
    check(MFCreateAttributes(&attrs, 2), "mf-properties");
    check(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                         MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID),
          "mf-camera");
    check(attrs->SetString(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                           target.path.c_str()),
          "mf-exact-link");
    need(sameVideoLink(target.path, target.node) && matchesTree(target.node, true),
         "video-identity");
    stage("video-identity-verified");
    ComPtr<IMFMediaSource> source;
    check(MFCreateDeviceSource(attrs.Get(), &source), "mf-open-exact-device");
    struct ShutdownSource
    {
        IMFMediaSource *p;
        ~ShutdownSource()
        {
            p->Shutdown();
        }
    } shutdown{source.Get()};

    ComPtr<IMFAttributes> opts;
    check(MFCreateAttributes(&opts, 2), "mf-reader-options");
    check(opts->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE), "mf-disable-converters");
    check(opts->SetUINT32(MF_SOURCE_READER_DISCONNECT_MEDIASOURCE_ON_SHUTDOWN, TRUE),
          "mf-lifetime");
    ComPtr<IMFSourceReader> reader;
    check(MFCreateSourceReaderFromMediaSource(source.Get(), opts.Get(), &reader), "mf-source");
    constexpr DWORD stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    check(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE),
          "mf-deselect");
    check(reader->SetStreamSelection(stream, TRUE), "mf-video-stream");
    ComPtr<IMFMediaType> selected;
    for (DWORD i = 0; i < 128; ++i)
    {
        ComPtr<IMFMediaType> native;
        HRESULT hr = reader->GetNativeMediaType(stream, i, &native);
        if (hr == MF_E_NO_MORE_TYPES)
            break;
        check(hr, "mf-list-native-types");
        GUID subtype{};
        UINT32 w = 0, h = 0, n = 0, d = 0;
        if (FAILED(native->GetGUID(MF_MT_SUBTYPE, &subtype)) || subtype != MFVideoFormat_YUY2 ||
            FAILED(MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w != 160 ||
            h != 120 || FAILED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &n, &d)) || !d)
            continue;
        const double fps = static_cast<double>(n) / d;
        if (std::abs(fps - expectedFps) > .02)
            continue;
        selected = native;
        stats.fpsN = n;
        stats.fpsD = d;
        break;
    }
    need(selected.Get() != nullptr, "mf-no-native-yuy2-160x120");
    check(reader->SetCurrentMediaType(stream, nullptr, selected.Get()), "mf-select-yuy2");
    need(matchesTree(target.node, true), "video-unplugged");
    stage("video-yuy2-160x120");
    auto start = GetTickCount64();
    while (stats.frames < targetFrames &&
           GetTickCount64() - start < 8000u + 1000u * targetFrames / expectedFps)
    {
        DWORD actual = 0, flags = 0;
        LONGLONG stamp = 0;
        ComPtr<IMFSample> sample;
        check(reader->ReadSample(stream, 0, &actual, &flags, &stamp, &sample), "mf-read");
        need(!(flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM |
                        MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED |
                        MF_SOURCE_READERF_NATIVEMEDIATYPECHANGED)),
             "mf-stream-change", flags);
        if (flags & MF_SOURCE_READERF_STREAMTICK)
            ++stats.ticks;
        if (!sample)
            continue;
        ComPtr<IMFMediaBuffer> buffer;
        check(sample->ConvertToContiguousBuffer(&buffer), "mf-buffer");
        BYTE *ptr = nullptr;
        DWORD cap = 0, size = 0;
        check(buffer->Lock(&ptr, &cap, &size), "mf-lock");
        if (ptr && size <= cap)
            stats.add(ptr, size, stamp);
        check(buffer->Unlock(), "mf-unlock");
        need(ptr && size <= cap, "mf-invalid-buffer");
        if (stats.frames == 1 || stats.frames % expectedFps == 0)
            stats.print();
    }
    need(matchesTree(target.node, true), "video-changed");
    need(stats.frames == targetFrames, "video-short");
    need(stats.passed(), "video-content-length-or-time");
}

/** @brief 纯内存正反例。不初始化 COM、PnP、WASAPI 或 Media Foundation。 */
void selftest()
{
    const wstring fakeCapture =
        L"SWD\\MMDEVAPI\\{0.0.1.00000000}.{01234567-0123-4567-89AB-CDEF01234567}";
    need(
        isCaptureId(fakeCapture) && !isCaptureId(L"DEFAULT") &&
            !isCaptureId(L"SWD\\MMDEVAPI\\{0.0.0.00000000}.{01234567-0123-4567-89AB-CDEF01234567}"),
        "test-endpoint");
    const wstring path = L"\\\\?\\USB#VID_1A86&PID_FE31#WCHUVC0100#{X}";
    need(sameVideoLink(path, videoRoot) && !sameVideoLink(path, audioRoot) &&
             !sameVideoLink(path, L"USB\\VID_1A86&PID_FE31\\WCHUVC0101") &&
             !sameVideoLink(path, L"USB\\VID_1A86&PID_FE31\\WCHUVC010"),
         "test-identity");
    AudioStats a;
    int16_t normal[16]{};
    for (unsigned n = 0; n < 16; ++n)
        normal[n] = static_cast<int16_t>(sine[n] * gain[2] / 32768);
    for (unsigned i = 0; i < targetSamples / 16 + 1; ++i)
        a.add(normal, 16, 0, i * 16);
    need(a.passed(), "test-audio-good");
    auto skip = a;
    skip.add(normal, 16, 0, skip.next + 16);
    need(!skip.passed() && skip.gaps == 1 && skip.mismatch() == 0, "test-position-gap");
    auto flag = a;
    flag.add(normal, 16, AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR, flag.next);
    need(!flag.passed(), "test-timestamp-error");
    auto drop = a;
    drop.add(normal, 16, AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY, drop.next);
    need(!drop.passed(), "test-discontinuity");
    a.add(nullptr, 16, AUDCLNT_BUFFERFLAGS_SILENT, a.next);
    need(!a.passed() && a.mismatch() == 14, "test-audio-corrupt");
    for (unsigned db = 0; db < levels; ++db)
    {
        AudioStats scaled;
        int16_t shifted[16];
        for (unsigned n = 0; n < 16; ++n)
            shifted[n] = static_cast<int16_t>(sine[(n + 3) % 16] * gain[db] / 32768);
        for (unsigned i = 0; i < targetSamples / 16; ++i)
            scaled.add(shifted, 16, 0, i * 16);
        need(!scaled.passed() && !scaled.mismatch() && scaled.attenuation() == db, "test-gain");
    }
    AudioStats silence;
    silence.add(nullptr, targetSamples, AUDCLNT_BUFFERFLAGS_SILENT, 0);
    need(!silence.passed(), "test-muted");
    std::array<BYTE, frameBytes> picture{};
    for (int y = 0; y < 120; ++y)
        for (int x = 0; x < 160; ++x)
        {
            picture[(y * 160 + x) * 2] = static_cast<BYTE>(16 + (y / 15) * 31);
            picture[(y * 160 + x) * 2 + 1] = 128;
        }
    VideoStats v;
    for (unsigned i = 0; i < targetFrames; ++i)
        v.add(picture.data(), frameBytes, i * 2000000LL);
    need(v.passed(), "test-video-good");
    picture.back() ^= 1;
    VideoStats bad;
    bad.add(picture.data(), frameBytes, 0);
    bad.add(picture.data(), frameBytes - 1, 2000000);
    need(!bad.passed() && bad.badBytes == 1 && bad.lengthErrors == 1, "test-video-bad");
    auto delayed = v;
    delayed.add(picture.data(), frameBytes, delayed.last);
    need(delayed.badTime == 1, "test-duplicate-timestamp");
    std::printf("{\"offline_cases\":28,\"pcm_samples\":%u,\"video_frames\":%u}\n", a.valid - 16,
                v.frames);
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2)
        return 64;
    const wstring mode = argv[1];
    const bool video = mode == L"video";
    const bool audio = mode == L"audio";
    const bool offline = mode == L"selftest";
    if (!((offline && argc == 2) || (audio && argc == 3) || (video && argc == 4)))
        return 64;
    if (!offline)
    {
        wchar_t *end = nullptr;
        const auto count = std::wcstoul(argv[2], &end, 10);
        if (*end || !count)
            return 64;
        if (audio)
        {
            if (count > 300)
                return 64;
            targetSamples = count * 16000u;
        }
        else
        {
            const wstring fps = argv[3];
            if (fps != L"1" && fps != L"5" && fps != L"15")
                return 64;
            expectedFps = std::wcstoul(argv[3], nullptr, 10);
            if (count > 300u * expectedFps)
                return 64;
            targetFrames = count;
        }
    }
    bool com = false, mf = false;
    AudioStats a;
    VideoStats v;
    int result = 1;
    try
    {
        if (offline)
        {
            selftest();
        }
        else
        {
            stage("target-only-pnp");
            EndPoint endpoint = selectEndpoint(video);
            stage("exact-usb-ancestor");
            check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "com");
            com = true;
            if (video)
            {
                check(MFStartup(MF_VERSION), "mf-startup");
                mf = true;
                captureVideo(endpoint, v);
            }
            else
                captureAudio(endpoint, a);
        }
        result = 0;
    }
    catch (const Error &e)
    {
        std::printf("{\"error\":\"%s\",\"native_code\":%u}\n", e.what, e.code);
    }
    catch (...)
    {
        std::printf("{\"error\":\"exception\"}\n");
    }
    if (audio)
        a.print();
    if (video)
        v.print();
    if (mf)
        MFShutdown();
    if (com)
        CoUninitialize();
    std::printf("{\"passed\":%d}\n", !result);
    return result;
}
