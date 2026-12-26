#include "memory_backend.h"
#include "hal.h"
#include "selftest.h"

/*
 * Shared-memory backing for the secure arena and native worker state. The
 * arena registers a 0xf000002e descriptor containing 32-bit physical fields;
 * native virtual pointers and WDF objects are never written into it.
 */
/* Allocate physical backing below the largest representable secure address. */
PVOID
MmoAllocateContiguous32(SIZE_T Bytes)
{
    PHYSICAL_ADDRESS Lowest, Highest, Boundary;
    Lowest.QuadPart = 0;
    Highest.QuadPart = MAXULONG;
    Boundary.QuadPart = 0;
    return MmAllocateContiguousMemorySpecifyCache(Bytes, Lowest, Highest, Boundary, MmNonCached);
}

/* 0x0041235c: allocate and zero the shared-memory context. */
NTSTATUS
MmoInitializeSharedMemory_0041235c(WDFDEVICE Device)
{
    WDF_OBJECT_ATTRIBUTES Attributes;
    MMO_SHARED_MEMORY_CONTEXT *Context;
    NTSTATUS Status;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attributes, MMO_SHARED_MEMORY_CONTEXT);
    Status = WdfObjectAllocateContext(Device, &Attributes, (PVOID *)&Context);
    if (NT_SUCCESS(Status) && Status != STATUS_OBJECT_NAME_EXISTS)
    {
        RtlZeroMemory(Context, sizeof(*Context));
    }
    return Status;
}

/* 0x00407770: allocate arena and state backing, then register both. */
NTSTATUS
MmoAllocateSharedMemory_00407770(WDFDEVICE Device)
{
    MMO_SHARED_MEMORY_CONTEXT *Context = MmoGetSharedMemoryContext(Device);
    NTSTATUS Status;
    /* The 64-KiB command arena and 16-KiB state backing are separate regions. */
    Context->ArenaBytes = 0x10000;
    Context->ArenaBacking = MmoAllocateContiguous32(Context->ArenaBytes);
    if (Context->ArenaBacking != NULL)
    {
        Status = MmoHalAttachSharedMemory(Device, Context->ArenaBacking, Context->ArenaBytes);
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
        MmoSetSelftestFlags_00412214(Device, 0, 1);
    }
    Context->StateBytes = 0x4000;
    Context->StateBacking = MmoAllocateContiguous32(Context->StateBytes);
    if (Context->StateBacking != NULL)
    {
        Context->PageViews[0] = Context->StateBacking;
        Context->PageViews[1] = (UCHAR *)Context->StateBacking + 0x1000;
        Context->PageViews[2] = (UCHAR *)Context->StateBacking + 0x2000;
        Context->PageViews[3] = (UCHAR *)Context->StateBacking + 0x3000;
    }
    if (Context->ArenaBacking == NULL || Context->StateBacking == NULL)
    {
        return STATUS_MEMORY_NOT_ALLOCATED;
    }
    return MmoRegisterSharedMemory_0040787c(Device);
}

/* 0x0040787c: raw 0xf000002e registration of the page-aligned regions. */
NTSTATUS
MmoRegisterSharedMemory_0040787c(WDFDEVICE Device)
{
    MMO_SHARED_MEMORY_CONTEXT *Context = MmoGetSharedMemoryContext(Device);
    ULONG *Request = NULL;
    ULONG FirstPhysical, SecondPhysical, Primary;
    NTSTATUS Status;
    if (((ULONG_PTR)Context->ArenaBacking & 0xfff) != 0 ||
        ((ULONG_PTR)Context->StateBacking & 0xfff) != 0)
    {
        return STATUS_MAPPED_ALIGNMENT;
    }
    if (Context->ArenaBacking == NULL || Context->StateBacking == NULL)
    {
        return STATUS_MEMORY_NOT_ALLOCATED;
    }
    Request = (ULONG *)MmoHalAllocate(Device, 0x1c);
    Status = MmoHalCheckAllocation(Device, Request);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    Status = MmoHalPhysical32((UCHAR *)Context->ArenaBacking + 0x1000, &FirstPhysical);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    Status = MmoHalPhysical32(Context->StateBacking, &SecondPhysical);
    if (!NT_SUCCESS(Status))
    {
        goto cleanup;
    }
    /*
     * Descriptor words at arena+0x1000: operation/selector, physical arena
     * base and length, then physical state base and length. Keep these 32-bit
     * values distinct from the host's virtual addresses.
     */
    Request[1] = 1;
    Request[2] = FirstPhysical;
    Request[3] = Context->ArenaBytes - 0x1000;
    Request[4] = SecondPhysical;
    Request[5] = Context->StateBytes;
    Primary = MmoHalInvokeRaw(Device, 0xf000002e, Request[1], Request[2], Request[3], Request[4],
                              Request[5]);
    /* The recovered registration path normalizes this one result to success. */
    if (Primary == 0x80040002)
    {
        Primary = 1;
    }
    Status = MmoHalComplete(Primary, 1);
cleanup:
    MmoHalFree(Device, Request);
    return Status;
}
