#ifndef MMO_SEC_SHARED_MEMORY_H
#define MMO_SEC_SHARED_MEMORY_H

#include <stddef.h>
#include <stdint.h>

#define MMO_SHARED_ARENA_BACKING_SIZE 0x10000U
#define MMO_SHARED_ARENA_FIRST_HEADER_OFFSET 0x1040U
#define MMO_SHARED_ARENA_FIRST_PAYLOAD_OFFSET 0x104cU
#define MMO_SHARED_ARENA_CAPACITY 0xefb4U
#define MMO_SHARED_ARENA_CHUNK_HEADER_SIZE 12U

/*
 * The recovered ARM32 headers used native pointers in their link word.
 * This ARM64-safe projection keeps that word as a backing-relative offset;
 * zero remains the end-of-list sentinel.
 */
typedef struct _MMO_SHARED_ARENA_CHUNK_HEADER
{
    uint32_t NextOffset;
    uint32_t PayloadSize;
    uint8_t Allocated;
    uint8_t Reserved[3];
} MMO_SHARED_ARENA_CHUNK_HEADER;

typedef struct _MMO_SHARED_ARENA
{
    /* Caller-owned mapping; arena operations require caller-side serialization. */
    void *Backing;
    size_t BackingBytes;
} MMO_SHARED_ARENA;

typedef enum _MMO_SHARED_ARENA_STATUS
{
    MmoSharedArenaSuccess = 0,
    MmoSharedArenaInvalidArgument = 1,
    MmoSharedArenaInvalidSize = 2,
    MmoSharedArenaSizeOverflow = 3,
    MmoSharedArenaOutOfMemory = 4,
    MmoSharedArenaInvalidPointer = 5,
    MmoSharedArenaAlreadyFree = 6,
    MmoSharedArenaCorruptMetadata = 7
} MMO_SHARED_ARENA_STATUS;

/*
 * The caller supplies an accessible 64 KiB backing mapping. Calls on the
 * same arena must be serialized by the caller; this API has no internal lock.
 */
MMO_SHARED_ARENA_STATUS
MmoSharedArenaInitialize(MMO_SHARED_ARENA *Arena,
                         void *Backing,
                         size_t BackingBytes);

/* Recovered allocator/free entry points, projected onto the typed arena API. */
MMO_SHARED_ARENA_STATUS
MmoSharedArenaAllocate_00403904(MMO_SHARED_ARENA *Arena,
                                size_t RequestedBytes,
                                void **Allocation);
MMO_SHARED_ARENA_STATUS
MmoSharedArenaFree_004039d4(MMO_SHARED_ARENA *Arena,
                            void *Allocation);

#endif
