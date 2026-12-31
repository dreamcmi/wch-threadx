/**
 * SPDX-License-Identifier: Apache-2.0
 * @file bus.c
 * @brief WinUsbSerial 的 KMDF USB 父驱动。校验设备，枚举七个子设备并管理 USB 请求。
 */
#include "transport.h"
#include <usb.h>
#include <usbdlib.h>
#include <wdfusb.h>

typedef struct
{
    WDFUSBDEVICE usb;
    WDFWAITLOCK ep0;
    WDFUSBPIPE in[WS_PORTS];
    WDFUSBPIPE out[WS_PORTS];
} WS_BUS;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WS_BUS, BusOf)

typedef struct
{
    WS_BUS *bus;
    UCHAR channel;
} WS_CHILD;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(WS_CHILD, ChildOf)

typedef struct
{
    KEVENT done;
    NTSTATUS status;
    ULONG actual;
} WS_COMPLETION;

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD BusAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE BusPrepare;
static EVT_WDF_REQUEST_COMPLETION_ROUTINE BulkDone;

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, BusAdd);
    return WdfDriverCreate(driver, path, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

/** @brief 串行化短控制请求。端点号和接口号均由驱动决定。 */
static NTSTATUS Control(WS_BUS *bus, UCHAR n, UCHAR command, UCHAR value, PUCHAR data, ULONG size)
{
    WDF_USB_CONTROL_SETUP_PACKET setup;
    WDF_MEMORY_DESCRIPTOR memory;
    WDF_REQUEST_SEND_OPTIONS options;
    ULONG actual = 0;
    WDF_USB_CONTROL_SETUP_PACKET_INIT_VENDOR(
        &setup, command == WS_STATUS ? BmRequestDeviceToHost : BmRequestHostToDevice,
        BmRequestToInterface, command, (USHORT)((n << 8) | value), 0);
    if (size)
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&memory, data, size);
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_SYNCHRONOUS);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&options, WDF_REL_TIMEOUT_IN_SEC(2));
    WdfWaitLockAcquire(bus->ep0, NULL);
    NTSTATUS status = WdfUsbTargetDeviceSendControlTransferSynchronously(
        bus->usb, NULL, &options, &setup, size ? &memory : NULL, &actual);
    WdfWaitLockRelease(bus->ep0);
    if (NT_SUCCESS(status) && actual != size)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    return status;
}

static NTSTATUS PortControl(PVOID ctx, UCHAR command, UCHAR value, UCHAR *coding)
{
    WS_CHILD *child = ChildOf((WDFDEVICE)ctx);
    switch (command)
    {
    case WS_OPEN:
    case WS_CLOSE:
    case WS_PURGE:
        if (value)
            return STATUS_INVALID_PARAMETER;
        break;
    case WS_CONFIG:
        if (!coding || value)
            return STATUS_INVALID_PARAMETER;
        return Control(child->bus, child->channel, command, 0, coding, WS_CODING_SIZE);
    case WS_LINES:
        if (value > (WS_DTR | WS_RTS))
            return STATUS_INVALID_PARAMETER;
        break;
    case WS_BENCH:
        if (value > 1)
            return STATUS_INVALID_PARAMETER;
        break;
    default:
        return STATUS_INVALID_DEVICE_REQUEST;
    }
    return Control(child->bus, child->channel, command, value, NULL, 0);
}

/** @brief 可在 DISPATCH_LEVEL 回调。通知等待者后不再触碰其栈或请求。 */
static VOID BulkDone(WDFREQUEST request, WDFIOTARGET target, PWDF_REQUEST_COMPLETION_PARAMS result,
                     WDFCONTEXT context)
{
    WS_COMPLETION *completion = context;
    UNREFERENCED_PARAMETER(request);
    UNREFERENCED_PARAMETER(target);
    completion->status = result->IoStatus.Status;
    if (NT_SUCCESS(completion->status))
    {
        PWDF_USB_REQUEST_COMPLETION_PARAMS usb = result->Parameters.Usb.Completion;
        if (usb && usb->Type == WdfUsbRequestTypePipeRead)
            completion->actual = (ULONG)usb->Parameters.PipeRead.Length;
        else if (usb && usb->Type == WdfUsbRequestTypePipeWrite)
            completion->actual = (ULONG)usb->Parameters.PipeWrite.Length;
        else
            completion->status = STATUS_DEVICE_PROTOCOL_ERROR;
    }
    KeSetEvent(&completion->done, IO_NO_INCREMENT, FALSE);
}

/** @brief 取消时要等 USB 栈归还缓冲。读管道可无限等待，串口写操作还受超时和 IRP 取消约束。 */
static NTSTATUS Transfer(PVOID ctx, BOOLEAN write, PUCHAR data, ULONG length, PKEVENT stop,
                         PIRP owner, ULONGLONG deadline, PULONG actual)
{
    WS_CHILD *child = ChildOf((WDFDEVICE)ctx);
    ULONG index = child->channel - 1;
    WDFUSBPIPE pipe = write ? child->bus->out[index] : child->bus->in[index];
    WDFIOTARGET target = WdfUsbTargetPipeGetIoTarget(pipe);
    WDFREQUEST request;
    WDFMEMORY buffer;
    WDFMEMORY_OFFSET span = {0, length};
    WDF_OBJECT_ATTRIBUTES attr;
    WS_COMPLETION completion = {0};
    PVOID events[] = {&completion.done, stop};
    *actual = 0;
    if (!length || length > WS_CHUNK || (!write && length % WS_PACKET))
        return STATUS_INVALID_PARAMETER;
    if (KeReadStateEvent(stop) || (owner && owner->Cancel))
        return STATUS_CANCELLED;
    NTSTATUS status = WdfRequestCreate(WDF_NO_OBJECT_ATTRIBUTES, target, &request);
    if (!NT_SUCCESS(status))
        return status;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = request;
    /* 子驱动的两个工作缓冲均为 WS_CHUNK，短包仅提交其中实际有效的区间。 */
    status = WdfMemoryCreatePreallocated(&attr, data, WS_CHUNK, &buffer);
    if (NT_SUCCESS(status))
        status = write ? WdfUsbTargetPipeFormatRequestForWrite(pipe, request, buffer, &span)
                       : WdfUsbTargetPipeFormatRequestForRead(pipe, request, buffer, &span);
    if (!NT_SUCCESS(status))
        goto done;
    KeInitializeEvent(&completion.done, NotificationEvent, FALSE);
    WdfRequestSetCompletionRoutine(request, BulkDone, &completion);
    if (!WdfRequestSend(request, target, NULL))
    {
        status = WdfRequestGetStatus(request);
        goto done;
    }

    for (;;)
    {
        LARGE_INTEGER poll;
        ULONGLONG now = KeQueryInterruptTime();
        ULONGLONG ticks = deadline > now ? deadline - now : 0;
        poll.QuadPart = -(LONGLONG)min(ticks, 100000ull);
        NTSTATUS wait = KeWaitForMultipleObjects(2, events, WaitAny, Executive, KernelMode, FALSE,
                                                 owner ? &poll : NULL, NULL);
        if (wait == STATUS_WAIT_0)
        {
            status = completion.status;
            break;
        }
        if (wait == STATUS_TIMEOUT && owner && !owner->Cancel && KeQueryInterruptTime() < deadline)
            continue;
        status = (wait == STATUS_TIMEOUT && owner && !owner->Cancel) ? STATUS_IO_TIMEOUT
                                                                     : STATUS_CANCELLED;
        WdfRequestCancelSentRequest(request);
        KeWaitForSingleObject(&completion.done, Executive, KernelMode, FALSE, NULL);
        if (NT_SUCCESS(completion.status))
            status = completion.status;
        break;
    }
    if (completion.actual > length)
        status = STATUS_DEVICE_PROTOCOL_ERROR;
    else if (NT_SUCCESS(status))
        *actual = completion.actual;
done:
    WdfObjectDelete(request);
    return status;
}

static VOID ReferenceChild(PVOID context)
{
    WdfObjectReference((WDFDEVICE)context);
}

static VOID DereferenceChild(PVOID context)
{
    WdfObjectDereference((WDFDEVICE)context);
}

/** @brief 静态枚举。实例号只由通道号决定，父设备序列号由 PnP 管理器纳入设备路径。 */
static NTSTATUS AddChannel(WDFDEVICE parent, UCHAR n)
{
    DECLARE_CONST_UNICODE_STRING(id, WS_CHILD_ID);
    DECLARE_CONST_UNICODE_STRING(location, L"WinUsbSerial USBHS");
    DECLARE_UNICODE_STRING_SIZE(instance, 12);
    DECLARE_UNICODE_STRING_SIZE(hardwareId, 32);
    DECLARE_UNICODE_STRING_SIZE(description, 48);
    WDF_OBJECT_ATTRIBUTES attr;
    WDFDEVICE child = NULL;
    WDF_QUERY_INTERFACE_CONFIG config;
    WS_TRANSPORT api = {0};
    PWDFDEVICE_INIT init = WdfPdoInitAllocate(parent);
    if (!init)
        return STATUS_INSUFFICIENT_RESOURCES;
    NTSTATUS status = RtlUnicodeStringPrintf(&instance, L"CH%02u", (unsigned)n);
    if (NT_SUCCESS(status))
        status = RtlUnicodeStringPrintf(&description, L"WinUsbSerial CH%u", (unsigned)n);
    if (NT_SUCCESS(status))
        status = RtlUnicodeStringPrintf(&hardwareId, WS_CHILD_ID L"%u", (unsigned)n);
    if (NT_SUCCESS(status))
        status = WdfPdoInitAssignDeviceID(init, &id);
    /* Ports 类用匹配的 INF 描述生成名称。优先匹配通道号，保留原设备 ID 与实例路径。 */
    if (NT_SUCCESS(status))
        status = WdfPdoInitAddHardwareID(init, &hardwareId);
    if (NT_SUCCESS(status))
        status = WdfPdoInitAddHardwareID(init, &id);
    if (NT_SUCCESS(status))
        status = WdfPdoInitAssignInstanceID(init, &instance);
    if (NT_SUCCESS(status))
        status = WdfPdoInitAddDeviceText(init, &description, &location, 0x409);
    if (!NT_SUCCESS(status))
        goto done;
    WdfPdoInitSetDefaultLocale(init, 0x409);
    WdfDeviceInitSetDeviceType(init, FILE_DEVICE_SERIAL_PORT);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, WS_CHILD);
    status = WdfDeviceCreate(&init, &attr, &child);
    if (!NT_SUCCESS(status))
        goto done;
    ChildOf(child)->channel = n;
    ChildOf(child)->bus = BusOf(parent);
    api.header.Size = sizeof(api);
    api.header.Version = WS_INTERFACE_VERSION;
    api.header.Context = child;
    api.header.InterfaceReference = ReferenceChild;
    api.header.InterfaceDereference = DereferenceChild;
    api.channel = n;
    api.control = PortControl;
    api.transfer = Transfer;
    WDF_QUERY_INTERFACE_CONFIG_INIT(&config, (PINTERFACE)&api, &WsTransportGuid, NULL);
    status = WdfDeviceAddQueryInterface(child, &config);
    if (NT_SUCCESS(status))
        status = WdfFdoAddStaticChild(parent, child);
done:
    if (init)
        WdfDeviceInitFree(init);
    if (!NT_SUCCESS(status) && child)
        WdfObjectDelete(child);
    return status;
}

/** @brief 同时核对 VID/PID、序列号、管道方向、包长及协议，拒绝普通 WinUSB 回显固件。 */
static NTSTATUS BusPrepare(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    WS_BUS *bus = BusOf(device);
    USB_DEVICE_DESCRIPTOR descriptor;
    WDF_USB_DEVICE_SELECT_CONFIG_PARAMS config;
    WDF_USB_DEVICE_CREATE_CONFIG create;
    DECLARE_CONST_UNICODE_STRING(expected, L"WCHSER0701");
    WCHAR serial[32];
    USHORT count = RTL_NUMBER_OF(serial);
    NTSTATUS status;
    UNREFERENCED_PARAMETER(raw);
    UNREFERENCED_PARAMETER(translated);
    if (!bus->usb)
    {
        WDF_USB_DEVICE_CREATE_CONFIG_INIT(&create, USBD_CLIENT_CONTRACT_VERSION_602);
        status = WdfUsbTargetDeviceCreateWithParameters(device, &create, NULL, &bus->usb);
        if (!NT_SUCCESS(status))
            return status;
    }
    WdfUsbTargetDeviceGetDeviceDescriptor(bus->usb, &descriptor);
    if (descriptor.idVendor != 0x1a86 || descriptor.idProduct != 0xfe65 ||
        !descriptor.iSerialNumber || WdfUsbTargetDeviceGetNumInterfaces(bus->usb) != 1)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    status = WdfUsbTargetDeviceQueryString(bus->usb, NULL, NULL, serial, &count,
                                           descriptor.iSerialNumber, 0x409);
    if (NT_SUCCESS(status) && count && count <= RTL_NUMBER_OF(serial) && !serial[count - 1])
        --count;
    if (!NT_SUCCESS(status) || count * sizeof(WCHAR) != expected.Length ||
        !RtlEqualMemory(serial, expected.Buffer, expected.Length))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    WDF_USB_DEVICE_SELECT_CONFIG_PARAMS_INIT_SINGLE_INTERFACE(&config);
    status = WdfUsbTargetDeviceSelectConfig(bus->usb, NULL, &config);
    if (!NT_SUCCESS(status))
        return status;
    WDFUSBINTERFACE itf = config.Types.SingleInterface.ConfiguredUsbInterface;
    USB_INTERFACE_DESCRIPTOR desc;
    WdfUsbInterfaceGetDescriptor(itf, 0, &desc);
    if (desc.bInterfaceNumber || desc.bInterfaceClass != 0xff ||
        WdfUsbInterfaceGetNumConfiguredPipes(itf) != 2 * WS_PORTS)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    RtlZeroMemory(bus->in, sizeof(bus->in));
    RtlZeroMemory(bus->out, sizeof(bus->out));
    for (UCHAR i = 0; i < 2 * WS_PORTS; ++i)
    {
        WDF_USB_PIPE_INFORMATION info;
        WDF_USB_PIPE_INFORMATION_INIT(&info);
        WDFUSBPIPE pipe = WdfUsbInterfaceGetConfiguredPipe(itf, i, &info);
        UCHAR n = info.EndpointAddress & 0x7f;
        if (!pipe || !n || n > WS_PORTS || info.PipeType != WdfUsbPipeTypeBulk ||
            info.MaximumPacketSize != WS_PACKET)
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        WDFUSBPIPE *slot = (info.EndpointAddress & 0x80) ? bus->in : bus->out;
        if (slot[n - 1])
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        slot[n - 1] = pipe;
    }
    UCHAR state[WS_STATUS_SIZE];
    status = Control(bus, 1, WS_STATUS, 0, state, sizeof(state));
    if (!NT_SUCCESS(status) || state[0] != 1 || state[11] != WS_VERSION)
        return STATUS_DEVICE_PROTOCOL_ERROR;
    return STATUS_SUCCESS;
}

static NTSTATUS BusAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_PNPPOWER_EVENT_CALLBACKS events;
    WDFDEVICE device;
    UNREFERENCED_PARAMETER(driver);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&events);
    events.EvtDevicePrepareHardware = BusPrepare;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &events);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, WS_BUS);
    attr.ExecutionLevel = WdfExecutionLevelPassive;
    NTSTATUS status = WdfDeviceCreate(&init, &attr, &device);
    if (!NT_SUCCESS(status))
        return status;
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = device;
    status = WdfWaitLockCreate(&attr, &BusOf(device)->ep0);
    if (!NT_SUCCESS(status))
        return status;
    PNP_BUS_INFORMATION bus = {WsTransportGuid, PNPBus, 0};
    WdfDeviceSetBusInformationForChildren(device, &bus);
    for (UCHAR n = 1; n <= WS_PORTS; ++n)
    {
        status = AddChannel(device, n);
        if (!NT_SUCCESS(status))
            return status;
    }
    return STATUS_SUCCESS;
}
