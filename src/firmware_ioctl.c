#include "firmware_ioctl.h"

/*++
Routine Description:
    Translates the firmware-set request using the observed buffer layout:
    UTF-16 name at +0, vendor GUID at +0x50, data length at +0x60, attributes
    at +0x64, and data at +0x68. The second input retrieval validates the
    complete variable payload before calling the firmware API.

Arguments:
    Request - WDF request containing the firmware variable record.

Return Value:
    Buffer validation or firmware environment API status.
--*/
NTSTATUS
MmoFirmwareSetRequest(WDFREQUEST Request)
{
    UCHAR *Input;
    ULONG Length;
    UNICODE_STRING Name;
    NTSTATUS Status;
    Status = WdfRequestRetrieveInputBuffer(Request, 0x6c, (PVOID *)&Input, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Length = *(ULONG *)(Input + 0x60);
    if (Length > MAXULONG - 0x6bU)
    {
        return STATUS_INTEGER_OVERFLOW;
    }
    Status = WdfRequestRetrieveInputBuffer(Request, (ULONG)(Length + 0x6bU), (PVOID *)&Input, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    RtlInitUnicodeString(&Name, (PCWSTR)Input);
    return ExSetFirmwareEnvironmentVariable(&Name, (LPGUID)(Input + 0x50), Input + 0x68,
                                            *(ULONG *)(Input + 0x60), *(ULONG *)(Input + 0x64));
}
