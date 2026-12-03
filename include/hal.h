#ifndef MMO_SEC_HAL_H
#define MMO_SEC_HAL_H

#include "driver.h"
#include "shared_memory.h"

/*
 * Native secure-HAL state. Mapping backs the shared 64 KiB arena; the two
 * mutexes serialize arena metadata and secure command traffic independently.
 * HandshakeComplete gates ordinary raw commands on the SCM 0xf0000030 probe.
 */
typedef struct _MMO_HAL_CONTEXT
{
    WDFDEVICE Device;
    PVOID Mapping;
    MMO_SHARED_ARENA Arena;
    KMUTEX AllocationMutex;
    KMUTEX CommandMutex;
    BOOLEAN HandshakeComplete;
    ULONG State;
    BOOLEAN Enabled;
} MMO_HAL_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_HAL_CONTEXT,
                                   MmoHalGetContext);

NTSTATUS
MmoHalInitialize(WDFDEVICE Device);
NTSTATUS
MmoHalAttachSharedMemory(WDFDEVICE Device,
                         PVOID Backing,
                         ULONG Bytes);
PVOID
MmoHalAllocate(WDFDEVICE Device,
               ULONG Bytes);
VOID
MmoHalFree(WDFDEVICE Device,
           PVOID Allocation);
NTSTATUS
MmoHalCheckAllocation(WDFDEVICE Device,
                      PVOID Allocation);
NTSTATUS
MmoHalPhysical32(PVOID Address,
                 PULONG PhysicalAddress);
ULONG
MmoHalInvoke(WDFDEVICE Device,
             const char *Applet,
             ULONG Command,
             ULONG Argument,
             PVOID Input,
             PVOID Output);
NTSTATUS
MmoHalComplete(ULONG Primary,
               ULONG Secondary);
ULONG
MmoHalInvokeRaw(WDFDEVICE Device,
                ULONG Operation,
                ULONG First,
                ULONG Second,
                ULONG Third,
                ULONG Fourth,
                ULONG Fifth);

#endif
