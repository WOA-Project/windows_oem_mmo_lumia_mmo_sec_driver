#include "shared_memory.h"

/*
 * ARM64-safe projection of the recovered 64 KiB shared arena. The first
 * metadata header starts at backing+0x1040 and its payload at +0x104c; linked
 * headers store relative offsets, while callers serialize access externally.
 */
#define MMO_SHARED_ARENA_ALIGNMENT 8U
#define MMO_SHARED_ARENA_SPLIT_THRESHOLD 0x13U

typedef char MmoSharedChunkHeaderMustBe12Bytes
    [sizeof(MMO_SHARED_ARENA_CHUNK_HEADER) == MMO_SHARED_ARENA_CHUNK_HEADER_SIZE ? 1 : -1];

static void
MmoSharedZero(void *Buffer,
              size_t Bytes)
{
    uint8_t *Cursor = (uint8_t *)Buffer;

    while (Bytes != 0)
    {
        *Cursor++ = 0;
        --Bytes;
    }
}

static MMO_SHARED_ARENA_STATUS
MmoSharedArenaValidate(const MMO_SHARED_ARENA *Arena)
{
    const uint8_t *Backing;
    uint32_t Offset;
    size_t Traversed;

    if (Arena == NULL || Arena->Backing == NULL ||
        Arena->BackingBytes != MMO_SHARED_ARENA_BACKING_SIZE)
    {
        return MmoSharedArenaInvalidArgument;
    }
    if (((uintptr_t)Arena->Backing & (sizeof(uint32_t) - 1U)) != 0)
    {
        return MmoSharedArenaInvalidArgument;
    }
    if ((uintptr_t)Arena->Backing > UINTPTR_MAX - MMO_SHARED_ARENA_BACKING_SIZE)
    {
        return MmoSharedArenaInvalidArgument;
    }

    Backing = (const uint8_t *)Arena->Backing;
    Offset = MMO_SHARED_ARENA_FIRST_HEADER_OFFSET;
    for (Traversed = 0;
         Traversed < MMO_SHARED_ARENA_BACKING_SIZE / MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
         ++Traversed)
    {
        const MMO_SHARED_ARENA_CHUNK_HEADER *Header;
        size_t PayloadOffset;
        size_t ChunkEnd;

        if (Offset < MMO_SHARED_ARENA_FIRST_HEADER_OFFSET ||
            Offset > MMO_SHARED_ARENA_BACKING_SIZE - MMO_SHARED_ARENA_CHUNK_HEADER_SIZE)
        {
            return MmoSharedArenaCorruptMetadata;
        }

        Header = (const MMO_SHARED_ARENA_CHUNK_HEADER *)(Backing + Offset);
        if (Header->Allocated > 1 || Header->PayloadSize == 0)
        {
            return MmoSharedArenaCorruptMetadata;
        }

        PayloadOffset = (size_t)Offset + MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
        if ((size_t)Header->PayloadSize > MMO_SHARED_ARENA_BACKING_SIZE - PayloadOffset)
        {
            return MmoSharedArenaCorruptMetadata;
        }
        ChunkEnd = PayloadOffset + Header->PayloadSize;

        if (Header->NextOffset == 0)
        {
            return ChunkEnd == MMO_SHARED_ARENA_BACKING_SIZE ? MmoSharedArenaSuccess
                                                             : MmoSharedArenaCorruptMetadata;
        }
        if (Header->NextOffset != ChunkEnd || Header->NextOffset <= Offset ||
            Header->NextOffset > MMO_SHARED_ARENA_BACKING_SIZE - MMO_SHARED_ARENA_CHUNK_HEADER_SIZE)
        {
            return MmoSharedArenaCorruptMetadata;
        }

        Offset = Header->NextOffset;
    }

    return MmoSharedArenaCorruptMetadata;
}

/*++
Routine Description:
    Initializes the first free chunk in a caller-supplied accessible mapping.
    The logical arena is exactly 64 KiB even when the caller provides a larger
    buffer.

Arguments:
    Arena - arena descriptor to initialize.
    Backing - aligned mapping that remains owned by the caller.
    BackingBytes - accessible size; must cover at least the arena.

Return Value:
    An arena validation status.
--*/
MMO_SHARED_ARENA_STATUS
MmoSharedArenaInitialize(MMO_SHARED_ARENA *Arena,
                         void *Backing,
                         size_t BackingBytes)
{
    MMO_SHARED_ARENA_CHUNK_HEADER *FirstHeader;

    if (Arena == NULL || Backing == NULL || BackingBytes < MMO_SHARED_ARENA_BACKING_SIZE)
    {
        return MmoSharedArenaInvalidArgument;
    }
    if (((uintptr_t)Backing & (sizeof(uint32_t) - 1U)) != 0 ||
        (uintptr_t)Backing > UINTPTR_MAX - MMO_SHARED_ARENA_BACKING_SIZE)
    {
        return MmoSharedArenaInvalidArgument;
    }

    Arena->Backing = Backing;
    Arena->BackingBytes = MMO_SHARED_ARENA_BACKING_SIZE;
    FirstHeader = (MMO_SHARED_ARENA_CHUNK_HEADER *)((uint8_t *)Backing +
                                                    MMO_SHARED_ARENA_FIRST_HEADER_OFFSET);
    FirstHeader->NextOffset = 0;
    FirstHeader->PayloadSize = MMO_SHARED_ARENA_CAPACITY;
    FirstHeader->Allocated = 0;
    FirstHeader->Reserved[0] = 0;
    FirstHeader->Reserved[1] = 0;
    FirstHeader->Reserved[2] = 0;
    return MmoSharedArenaSuccess;
}

/*++
Routine Description:
    Finds a free chunk for an eight-byte-rounded allocation, splits only when
    the remainder can hold metadata and the recovered minimum slack, then
    zeroes the complete allocated payload.

Arguments:
    Arena - initialized arena; caller must serialize concurrent operations.
    RequestedBytes - nonzero requested payload size.
    Allocation - receives the payload pointer or NULL on failure.

Return Value:
    Success or the specific invalid-size, corrupt-metadata, overflow, or
    out-of-memory status.
--*/
MMO_SHARED_ARENA_STATUS
MmoSharedArenaAllocate_00403904(MMO_SHARED_ARENA *Arena,
                                size_t RequestedBytes,
                                void **Allocation)
{
    MMO_SHARED_ARENA_CHUNK_HEADER *Header;
    MMO_SHARED_ARENA_STATUS Status;
    uint32_t Offset;
    uint32_t AlignedBytes;
    size_t Traversed;

    if (Allocation == NULL)
    {
        return MmoSharedArenaInvalidArgument;
    }
    *Allocation = NULL;
    Status = MmoSharedArenaValidate(Arena);
    if (Status != MmoSharedArenaSuccess)
    {
        return Status;
    }
    if (RequestedBytes == 0)
    {
        return MmoSharedArenaInvalidSize;
    }
    if (RequestedBytes > SIZE_MAX - (MMO_SHARED_ARENA_ALIGNMENT - 1U) ||
        RequestedBytes > UINT32_MAX - (MMO_SHARED_ARENA_ALIGNMENT - 1U))
    {
        return MmoSharedArenaSizeOverflow;
    }

    AlignedBytes = (uint32_t)((RequestedBytes + (MMO_SHARED_ARENA_ALIGNMENT - 1U)) &
                              ~(size_t)(MMO_SHARED_ARENA_ALIGNMENT - 1U));

    Offset = MMO_SHARED_ARENA_FIRST_HEADER_OFFSET;
    for (Traversed = 0;
         Traversed < MMO_SHARED_ARENA_BACKING_SIZE / MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
         ++Traversed)
    {
        uint32_t OldSize;
        uint32_t Remainder;

        Header = (MMO_SHARED_ARENA_CHUNK_HEADER *)((uint8_t *)Arena->Backing + Offset);
        if (!Header->Allocated && Header->PayloadSize >= AlignedBytes)
        {
            OldSize = Header->PayloadSize;
            Remainder = OldSize - AlignedBytes;
            Header->Allocated = 1;
            if (Remainder > MMO_SHARED_ARENA_SPLIT_THRESHOLD)
            {
                uint32_t NextOffset = Offset + AlignedBytes + MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
                MMO_SHARED_ARENA_CHUNK_HEADER *SplitHeader =
                    (MMO_SHARED_ARENA_CHUNK_HEADER *)((uint8_t *)Arena->Backing + NextOffset);

                SplitHeader->NextOffset = Header->NextOffset;
                SplitHeader->PayloadSize = Remainder - MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
                SplitHeader->Allocated = 0;
                SplitHeader->Reserved[0] = 0;
                SplitHeader->Reserved[1] = 0;
                SplitHeader->Reserved[2] = 0;
                Header->NextOffset = NextOffset;
                Header->PayloadSize = AlignedBytes;
            }

            *Allocation = (uint8_t *)Header + MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
            MmoSharedZero(*Allocation, Header->PayloadSize);
            return MmoSharedArenaSuccess;
        }

        if (Header->NextOffset == 0)
        {
            break;
        }
        Offset = Header->NextOffset;
    }

    return MmoSharedArenaOutOfMemory;
}

/*++
Routine Description:
    Frees only an exact payload pointer, rejects double frees, then coalesces
    adjacent free chunks in the list.

Arguments:
    Arena - initialized arena; caller must serialize concurrent operations.
    Allocation - payload pointer returned by the allocator.

Return Value:
    Success or invalid-pointer, already-free, or corrupt-metadata status.
--*/
MMO_SHARED_ARENA_STATUS
MmoSharedArenaFree_004039d4(MMO_SHARED_ARENA *Arena,
                            void *Allocation)
{
    MMO_SHARED_ARENA_CHUNK_HEADER *Header;
    MMO_SHARED_ARENA_CHUNK_HEADER *Previous = NULL;
    MMO_SHARED_ARENA_STATUS Status;
    uintptr_t BaseAddress;
    uintptr_t AllocationAddress;
    uintptr_t OffsetValue;
    uint32_t Offset;
    size_t Traversed;

    if (Allocation == NULL)
    {
        return MmoSharedArenaInvalidPointer;
    }
    Status = MmoSharedArenaValidate(Arena);
    if (Status != MmoSharedArenaSuccess)
    {
        return Status;
    }

    BaseAddress = (uintptr_t)Arena->Backing;
    AllocationAddress = (uintptr_t)Allocation;
    if (AllocationAddress < BaseAddress || AllocationAddress - BaseAddress >= Arena->BackingBytes)
    {
        return MmoSharedArenaInvalidPointer;
    }

    OffsetValue = AllocationAddress - BaseAddress;
    if (OffsetValue < MMO_SHARED_ARENA_FIRST_PAYLOAD_OFFSET)
    {
        return MmoSharedArenaInvalidPointer;
    }

    Offset = MMO_SHARED_ARENA_FIRST_HEADER_OFFSET;
    for (Traversed = 0;
         Traversed < MMO_SHARED_ARENA_BACKING_SIZE / MMO_SHARED_ARENA_CHUNK_HEADER_SIZE;
         ++Traversed)
    {
        Header = (MMO_SHARED_ARENA_CHUNK_HEADER *)((uint8_t *)Arena->Backing + Offset);
        if ((uintptr_t)Offset + MMO_SHARED_ARENA_CHUNK_HEADER_SIZE == OffsetValue)
        {
            if (!Header->Allocated)
            {
                return MmoSharedArenaAlreadyFree;
            }
            Header->Allocated = 0;

            if (Header->NextOffset != 0)
            {
                MMO_SHARED_ARENA_CHUNK_HEADER *Next =
                    (MMO_SHARED_ARENA_CHUNK_HEADER *)((uint8_t *)Arena->Backing +
                                                      Header->NextOffset);
                if (!Next->Allocated)
                {
                    Header->PayloadSize += MMO_SHARED_ARENA_CHUNK_HEADER_SIZE + Next->PayloadSize;
                    Header->NextOffset = Next->NextOffset;
                }
            }

            if (Previous != NULL && !Previous->Allocated)
            {
                Previous->PayloadSize += MMO_SHARED_ARENA_CHUNK_HEADER_SIZE + Header->PayloadSize;
                Previous->NextOffset = Header->NextOffset;
            }
            return MmoSharedArenaSuccess;
        }

        if (Header->NextOffset == 0)
        {
            break;
        }
        Previous = Header;
        Offset = Header->NextOffset;
    }

    return MmoSharedArenaInvalidPointer;
}
