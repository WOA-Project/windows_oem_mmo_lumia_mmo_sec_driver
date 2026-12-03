#include "firmware.h"

/*
 * Kernel firmware-variable wrappers. Names and GUIDs are passed through to the
 * Windows firmware environment APIs; lengths and attributes remain ULONGs as
 * required by the recovered 32-bit request buffers.
 */
NTSTATUS
MmoFirmwareQueryLength(PCWSTR Name,
                       LPGUID Vendor,
                       PULONG Length)
{
    UNICODE_STRING UnicodeName;
    ULONG Actual = 0, Attributes;
    NTSTATUS Status;
    RtlInitUnicodeString(&UnicodeName, Name);
    Status = ExGetFirmwareEnvironmentVariable(&UnicodeName, Vendor, NULL, &Actual, &Attributes);
    if (NT_SUCCESS(Status) || Status == STATUS_BUFFER_TOO_SMALL)
    {
        *Length = Actual;
        return STATUS_SUCCESS;
    }
    return Status;
}

NTSTATUS
MmoFirmwareRead(PCWSTR Name,
                LPGUID Vendor,
                ULONG Capacity,
                PULONG Length,
                PULONG Attributes,
                PVOID Buffer)
{
    UNICODE_STRING UnicodeName;
    ULONG Actual = Capacity;
    NTSTATUS Status;
    RtlInitUnicodeString(&UnicodeName, Name);
    Status = ExGetFirmwareEnvironmentVariable(&UnicodeName, Vendor, Buffer, &Actual, Attributes);
    if (NT_SUCCESS(Status))
    {
        *Length = Actual;
    }
    return Status;
}
