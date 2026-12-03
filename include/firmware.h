#ifndef MMO_SEC_FIRMWARE_H
#define MMO_SEC_FIRMWARE_H

#include <ntddk.h>

/*
 * Analysis adapters, not the original request layout or ABI. Variable names
 * and GUIDs are native pointers; returned lengths/attributes remain ULONGs.
 */
NTSTATUS
MmoFirmwareQueryLength(PCWSTR Name,
                       LPGUID Vendor,
                       PULONG Length);
NTSTATUS
MmoFirmwareRead(PCWSTR Name,
                LPGUID Vendor,
                ULONG Capacity,
                PULONG Length,
                PULONG Attributes,
                PVOID Buffer);

#endif
