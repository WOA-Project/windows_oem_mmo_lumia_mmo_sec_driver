#ifndef MMO_SEC_MEMORY_BACKEND_H
#define MMO_SEC_MEMORY_BACKEND_H
#include "driver.h"

typedef struct _MMO_SHARED_MEMORY_CONTEXT
{
    /* Four 4-KiB views into StateBacking; ArenaBacking is the 64-KiB arena. */
    PVOID PageViews[4];
    PVOID ArenaBacking;
    ULONG ArenaBytes;
    PVOID StateBacking;
    ULONG StateBytes;
    /* Requested SD/SWD file extent recorded for native allocation cleanup. */
    ULONG SwdFileBytes;
} MMO_SHARED_MEMORY_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(MMO_SHARED_MEMORY_CONTEXT,
                                   MmoGetSharedMemoryContext);

NTSTATUS
MmoInitializeSharedMemory_0041235c(WDFDEVICE Device);
NTSTATUS
MmoAllocateSharedMemory_00407770(WDFDEVICE Device);
NTSTATUS
MmoRegisterSharedMemory_0040787c(WDFDEVICE Device);
PVOID
MmoAllocateContiguous32(SIZE_T Bytes);
#endif
