/**
 * SPDX-License-Identifier: Apache-2.0
 * @file port.c
 * @brief 每个通道对应一个 Ports 类功能设备。COM 号由 Windows 分配。
 */
#include "transport.h"
#include <initguid.h>
#include "port.h"

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD PortAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE PortPrepare;
static EVT_WDF_DEVICE_RELEASE_HARDWARE PortRelease;
static EVT_WDF_DEVICE_D0_ENTRY EnterD0;
static EVT_WDF_DEVICE_D0_EXIT ExitD0;
static EVT_WDF_DEVICE_FILE_CREATE OpenPort;
static EVT_WDF_FILE_CLEANUP CleanupPort;
static EVT_WDF_IO_QUEUE_IO_READ QueueRead;
static EVT_WDF_IO_QUEUE_IO_WRITE QueueWrite;

NTSTATUS DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, PortAdd);
    return WdfDriverCreate(driver, path, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}

/** @brief 同时发布标准 COM 接口和传统 DOS 设备名。拒绝注册表中的非 COM 名称。 */
static NTSTATUS Publish(WDFDEVICE device, WS_PORT *p)
{
    DECLARE_CONST_UNICODE_STRING(value, L"PortName");
    DECLARE_UNICODE_STRING_SIZE(link, 64);
    WDFKEY key;
    ULONG type, bytes;
    NTSTATUS status =
        WdfDeviceOpenRegistryKey(device, PLUGPLAY_REGKEY_DEVICE, KEY_QUERY_VALUE, NULL, &key);
    if (!NT_SUCCESS(status))
        return status;
    status = WdfRegistryQueryValue(key, &value, sizeof(p->portName), p->portName, &bytes, &type);
    WdfRegistryClose(key);
    if (!NT_SUCCESS(status))
        return status;
    if (type != REG_SZ || bytes < 5 * sizeof(WCHAR) || bytes % sizeof(WCHAR) ||
        bytes > sizeof(p->portName) || p->portName[bytes / sizeof(WCHAR) - 1] ||
        !RtlEqualMemory(p->portName, L"COM", 3 * sizeof(WCHAR)))
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    for (ULONG i = 3; i + 1 < bytes / sizeof(WCHAR); ++i)
        if (p->portName[i] < L'0' || p->portName[i] > L'9')
            return STATUS_DEVICE_CONFIGURATION_ERROR;
    status = RtlUnicodeStringPrintf(&link, L"\\DosDevices\\%ws", p->portName);
    if (NT_SUCCESS(status))
        status = WdfDeviceCreateSymbolicLink(device, &link);
    if (NT_SUCCESS(status))
        status = WdfDeviceCreateDeviceInterface(device, &GUID_DEVINTERFACE_COMPORT, NULL);
    return status;
}

/** @brief 兼容仍通过 SERIALCOMM 枚举端口的应用，只维护本设备自己的值。 */
static NTSTATUS SerialMap(WDFDEVICE device, WS_PORT *p, BOOLEAN add)
{
    DECLARE_CONST_UNICODE_STRING(map, L"SERIALCOMM");
    UNICODE_STRING name, port;
    WDFKEY key;
    NTSTATUS status = WdfDeviceOpenDevicemapKey(device, &map, KEY_SET_VALUE, NULL, &key);
    if (!NT_SUCCESS(status))
        return status;
    RtlInitUnicodeString(&name, p->deviceName);
    RtlInitUnicodeString(&port, p->portName);
    status = add ? WdfRegistryAssignUnicodeString(key, &name, &port)
                 : WdfRegistryRemoveValue(key, &name);
    WdfRegistryClose(key);
    return status;
}

static NTSTATUS PortPrepare(WDFDEVICE device, WDFCMRESLIST raw, WDFCMRESLIST translated)
{
    WS_PORT *p = PortOf(device);
    UNREFERENCED_PARAMETER(raw);
    UNREFERENCED_PARAMETER(translated);
    WS_TRANSPORT api = {0};
    NTSTATUS status = WdfFdoQueryForInterface(device, &WsTransportGuid, &api.header, sizeof(api),
                                              WS_INTERFACE_VERSION, NULL);
    if (!NT_SUCCESS(status))
        return status;
    p->bus = api;
    if (!api.channel || api.channel > WS_PORTS || !api.control || !api.transfer)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    status = SerialMap(device, p, TRUE);
    p->mapped = NT_SUCCESS(status);
    return status;
}

static NTSTATUS PortRelease(WDFDEVICE device, WDFCMRESLIST translated)
{
    WS_PORT *p = PortOf(device);
    UNREFERENCED_PARAMETER(translated);
    WdfWaitLockAcquire(p->gate, NULL);
    if (p->mapped)
    {
        (void)SerialMap(device, p, FALSE);
        p->mapped = FALSE;
    }
    if (p->bus.header.InterfaceDereference)
        p->bus.header.InterfaceDereference(p->bus.header.Context);
    RtlZeroMemory(&p->bus, sizeof(p->bus));
    WdfWaitLockRelease(p->gate);
    return STATUS_SUCCESS;
}

static NTSTATUS EnterD0(WDFDEVICE device, WDF_POWER_DEVICE_STATE previous)
{
    WS_PORT *p = PortOf(device);
    UNREFERENCED_PARAMETER(previous);
    WdfWaitLockAcquire(p->gate, NULL);
    NTSTATUS status = p->opened ? WsStart(p) : STATUS_SUCCESS;
    p->powered = NT_SUCCESS(status);
    WdfWaitLockRelease(p->gate);
    return status;
}

static NTSTATUS ExitD0(WDFDEVICE device, WDF_POWER_DEVICE_STATE target)
{
    WS_PORT *p = PortOf(device);
    UNREFERENCED_PARAMETER(target);
    WdfWaitLockAcquire(p->gate, NULL);
    p->powered = FALSE;
    WsStop(p, FALSE);
    WdfWaitLockRelease(p->gate);
    return STATUS_SUCCESS;
}

static VOID OpenPort(WDFDEVICE device, WDFREQUEST request, WDFFILEOBJECT file)
{
    WS_PORT *p = PortOf(device);
    UNREFERENCED_PARAMETER(file);
    WdfWaitLockAcquire(p->gate, NULL);
    NTSTATUS status = STATUS_DEVICE_NOT_READY;
    if (p->opened)
        status = STATUS_SHARING_VIOLATION;
    else if (p->powered)
    {
        WsDefaults(p);
        status = WsStart(p);
        p->opened = NT_SUCCESS(status);
    }
    WdfWaitLockRelease(p->gate);
    WdfRequestComplete(request, status);
}

static VOID CleanupPort(WDFFILEOBJECT file)
{
    WS_PORT *p = PortOf(WdfFileObjectGetDevice(file));
    WdfWaitLockAcquire(p->gate, NULL);
    WsStop(p, p->powered);
    p->opened = FALSE;
    WdfWaitLockRelease(p->gate);
}

static VOID QueueRead(WDFQUEUE queue, WDFREQUEST request, size_t length)
{
    WsEnqueue(PortOf(WdfIoQueueGetDevice(queue)), request, FALSE, length);
}

static VOID QueueWrite(WDFQUEUE queue, WDFREQUEST request, size_t length)
{
    WsEnqueue(PortOf(WdfIoQueueGetDevice(queue)), request, TRUE, length);
}

static NTSTATUS PortAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDFDEVICE device;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_FILEOBJECT_CONFIG file;
    WDF_IO_QUEUE_CONFIG queue;
    WDFMEMORY storage;
    PVOID bytes = NULL;
    UNREFERENCED_PARAMETER(driver);
    WdfDeviceInitSetDeviceType(init, FILE_DEVICE_SERIAL_PORT);
    WdfDeviceInitSetCharacteristics(init, FILE_DEVICE_SECURE_OPEN, TRUE);
    WdfDeviceInitSetIoType(init, WdfDeviceIoDirect);
    WdfDeviceInitSetExclusive(init, TRUE);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = PortPrepare;
    pnp.EvtDeviceReleaseHardware = PortRelease;
    pnp.EvtDeviceD0Entry = EnterD0;
    pnp.EvtDeviceD0Exit = ExitD0;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
    WDF_FILEOBJECT_CONFIG_INIT(&file, OpenPort, NULL, CleanupPort);
    WdfDeviceInitSetFileObjectConfig(init, &file, NULL);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, WS_PORT);
    attr.ExecutionLevel = WdfExecutionLevelPassive;
    attr.SynchronizationScope = WdfSynchronizationScopeNone;
    NTSTATUS status = WdfDeviceCreate(&init, &attr, &device);
    if (!NT_SUCCESS(status))
        return status;
    WS_PORT *p = PortOf(device);
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = device;
    status = WdfWaitLockCreate(&attr, &p->gate);
    if (NT_SUCCESS(status))
        status = WdfWaitLockCreate(&attr, &p->data);
    /* FDO 无名。SERIALCOMM 与框架的 COM 符号链接都使用 PnP 分配的 PDO 名。 */
    ULONG length = 0;
    if (NT_SUCCESS(status))
        status = WdfDeviceQueryProperty(device, DevicePropertyPhysicalDeviceObjectName,
                                        sizeof(p->deviceName), p->deviceName, &length);
    if (!NT_SUCCESS(status))
        return status;
    if (length < 2 * sizeof(WCHAR) || length > sizeof(p->deviceName) || length % sizeof(WCHAR) ||
        p->deviceName[length / sizeof(WCHAR) - 1])
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    status =
        WdfMemoryCreate(&attr, NonPagedPoolNx, '7scW', WS_RING + WS_CHUNK * 2, &storage, &bytes);
    if (!NT_SUCCESS(status))
        return status;
    p->ring = bytes;
    p->in = p->ring + WS_RING;
    p->out = p->in + WS_CHUNK;
    WsInitStream(p);
    WDF_IO_QUEUE_CONFIG_INIT(&queue, WdfIoQueueDispatchManual);
    queue.PowerManaged = WdfFalse;
    status = WdfIoQueueCreate(device, &queue, NULL, &p->reads);
    queue.EvtIoCanceledOnQueue = WsCancelWrite;
    if (NT_SUCCESS(status))
        status = WdfIoQueueCreate(device, &queue, NULL, &p->writes);
    queue.EvtIoCanceledOnQueue = NULL;
    if (NT_SUCCESS(status))
        status = WdfIoQueueCreate(device, &queue, NULL, &p->waits);
    if (!NT_SUCCESS(status))
        return status;
    /* 按提交顺序分流。转入手动队列后即派发下一笔，读、写和事件互不等待。 */
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.PowerManaged = WdfFalse;
    queue.EvtIoRead = QueueRead;
    queue.EvtIoWrite = QueueWrite;
    queue.EvtIoDeviceControl = WsIoctl;
    status = WdfIoQueueCreate(device, &queue, NULL, NULL);
    return NT_SUCCESS(status) ? Publish(device, p) : status;
}
