#include "request_backends.h"
#include "hal.h"
#include "transport.h"
#include <string.h>

#define MMO_SSM_IOCTL_0x25 CTL_CODE(0xc351u, 0x025, METHOD_BUFFERED, FILE_READ_ACCESS)

/*
 * Request power gating and product identity lookup. The identity helper reads
 * the bounded LPSN line from product.dat into secure-compatible contiguous
 * storage; its result is a string payload, not a native pointer.
 */
NTSTATUS
MmoRequestPowerInitialize_00411010(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_REQUEST_POWER_CONTEXT *Context = NULL;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_REQUEST_POWER_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (NT_SUCCESS(Status))
    {
        Context->Enabled = 1;
    }
    return Status;
}

/* 0x004110a8: platform policy toggles whether requests gate SSM power. */
NTSTATUS
MmoRequestPowerSetEnabled_004110a8(WDFDEVICE Device,
                                   UCHAR Enabled)
{
    MmoRequestPowerGetContext(Device)->Enabled = Enabled;
    return STATUS_SUCCESS;
}

static NTSTATUS
MmoRequestPowerChange(WDFDEVICE Device,
                      ULONG Enabled)
{
    MMO_HAL_CONTEXT *Hal;
    ULONG *Words;
    WDF_MEMORY_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    if (!MmoRequestPowerGetContext(Device)->Enabled)
    {
        return STATUS_SUCCESS;
    }
    Hal = MmoHalGetContext(Device);
    if (Hal->Mapping == NULL)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    Words = (ULONG *)Hal->Mapping;
    Words[0] = 0;
    Words[1] = Enabled;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Words, 8);
    Status = MmoSsmSendInternalIoctl_0041196c(Device, MMO_SSM_IOCTL_0x25, &Descriptor, NULL);
    Words[0] = 0;
    Words[1] = 0;
    return Status;
}

/* 0x004111c0: request SSM power-on (IOCTL 0xc3514094, words {0, 1}). */
NTSTATUS
MmoRequestEnter_004111c0(WDFDEVICE Device)
{
    return MmoRequestPowerChange(Device, 1);
}

/* 0x00411240: release SSM power (words {0, 0}); failures are only logged. */
VOID
MmoRequestLeave_00411240(WDFDEVICE Device)
{
    NTSTATUS Status = MmoRequestPowerChange(Device, 0);
    if (!NT_SUCCESS(Status))
    {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "mmo_sec: secure power release failed: %08lx\n", Status);
    }
}

/*++
Routine Description:
    Reads the LPSN line from the fixed product.dat path using a bounded
    contiguous buffer. The marker must be followed by ':' and a newline within
    the file; payloads longer than 16 bytes are rejected.

Arguments:
    Identity - receives the extracted identity bytes.
    Length - receives the payload byte count.

Return Value:
    File, marker/length validation, or read status.
--*/
NTSTATUS
MmoRequestIdentity_00408cf8(UCHAR *Identity,
                            PULONG Length)
{
    static const WCHAR Path[] = L"\\DosDevices\\C:\\DPP\\MMO\\product.dat";
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    FILE_STANDARD_INFORMATION Standard;
    IO_STATUS_BLOCK Io;
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    HANDLE File;
    UCHAR *Buffer = NULL;
    char *Marker, *Start, *End;
    ULONG Bytes;
    size_t Count;
    NTSTATUS Status;

    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL,
                               NULL);
    Status = ZwCreateFile(&File, GENERIC_READ, &Attributes, &Io, NULL, FILE_ATTRIBUTE_NORMAL,
                          FILE_SHARE_READ, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status =
        ZwQueryInformationFile(File, &Io, &Standard, sizeof(Standard), FileStandardInformation);
    if (!NT_SUCCESS(Status))
    {
        goto close;
    }
    if (Standard.EndOfFile.QuadPart <= 0 || (ULONGLONG)Standard.EndOfFile.QuadPart >= MAXULONG)
    {
        Status = (NTSTATUS)0xc00000a0U;
        goto close;
    }
    Bytes = (ULONG)Standard.EndOfFile.QuadPart;
    Lowest.QuadPart = 0;
    Highest.QuadPart = MAXULONG;
    Boundary.QuadPart = 0;
    Buffer = (UCHAR *)MmAllocateContiguousMemorySpecifyCache((SIZE_T)Bytes + 1, Lowest, Highest,
                                                             Boundary, MmNonCached);
    if (Buffer == NULL)
    {
        Status = (NTSTATUS)0xc00000a0U;
        goto close;
    }
    Status = ZwReadFile(File, NULL, NULL, NULL, &Io, Buffer, Bytes, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        goto close;
    }
    if (Io.Information > Bytes)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto close;
    }
    Buffer[Io.Information] = 0;
    Marker = strstr((char *)Buffer, "LPSN");
    if (Marker == NULL || (Start = strchr(Marker, ':')) == NULL ||
        (End = strstr(++Start, "\n")) == NULL)
    {
        Status = STATUS_NOT_FOUND;
        goto close;
    }
    Count = (size_t)(End - Start);
    if (Count > 16)
    {
        Status = (NTSTATUS)0x80000005U;
        goto close;
    }
    *Length = (ULONG)Count;
    (void)strncpy_s((char *)Identity, Count, Start, Count);
close:
    if (Buffer != NULL)
    {
        MmFreeContiguousMemory(Buffer);
    }
    ZwClose(File);
    return Status;
}
