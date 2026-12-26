#include "fixed_backends.h"
#include "firmware.h"
#include "transport.h"
#ifndef MMO_TEST_FILE_SERVICES
#include <ntdddisk.h>
#endif

/*
 * Native file, volume, registry, and identity services used by fixed-command
 * adapters. The partition and directory records below retain recovered byte
 * offsets and widths; the surrounding file handles and buffers are native.
 */
#define MMO_FILE_BUFFER_OVERFLOW ((NTSTATUS)0x80000005L)
#define MMO_FILE_INVALID_ADDRESS ((NTSTATUS)0xc0000141L)
#define MMO_FILE_INVALID_PARAMETER ((NTSTATUS)0xc000000dL)
#define MMO_FILE_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xc0000225L)
#define MMO_FILE_OBJECT_NAME_COLLISION ((NTSTATUS)0xc0000035L)

#define MMO_FILE_ACCESS_READ 0x80000000UL
#define MMO_FILE_ACCESS_WRITE 0x40000000UL
#define MMO_FILE_ACCESS_DELETE 0x00010000UL
#define MMO_FILE_OPEN 1UL
#define MMO_FILE_CREATE 2UL
#define MMO_FILE_OPEN_IF 3UL
#define MMO_FILE_OVERWRITE_IF 5UL
#define MMO_FILE_DELETE_ON_CLOSE 0x00001000UL
#define MMO_FILE_DIRECTORY_FILE 0x00000001UL
#define MMO_FILE_WRITE_THROUGH 0x00000002UL
#define MMO_FILE_SYNCHRONOUS_IO_NONALERT 0x00000020UL
#define MMO_FILE_SHARE_READ 0x00000001UL
#define MMO_FILE_ATTRIBUTE_DIRECTORY 0x00000010UL
#define MMO_FILE_ATTRIBUTE_NORMAL 0x00000080UL
#define MMO_FILE_INFO_STANDARD 5UL
#define MMO_FILE_INFO_FS_SIZE 3UL
#define MMO_FILE_INFO_BOTH_DIRECTORY 3UL
#define MMO_FILE_STATUS_UNSUCCESSFUL ((NTSTATUS)0xc0000001L)
#define MMO_QCCDI_KEY_ACCESS 0x0002001fUL /* KEY_READ | KEY_WRITE, as in 0x004071d8 */
#define MMO_MEMORY_SSM_DEVICE_TYPE 0xc351u
#define MMO_MEMORY_SSM_IOCTL                                                                       \
    CTL_CODE(MMO_MEMORY_SSM_DEVICE_TYPE, 0x001, METHOD_BUFFERED, FILE_READ_ACCESS)
#define MMO_MEMORY_DIAG_DEVICE_TYPE 0x0200u
/* This command is carried inside the DiagCSI packet, not sent as transport IOCTL. */
#define MMO_MEMORY_DIAG_IOCTL                                                                      \
    CTL_CODE(MMO_MEMORY_DIAG_DEVICE_TYPE, 0x1c1, METHOD_IN_DIRECT, FILE_ANY_ACCESS)
#ifdef MMO_TEST_FILE_SERVICES
#define MMO_MEMORY_DISK_LAYOUT_IOCTL CTL_CODE(0x0007u, 0x014, METHOD_BUFFERED, FILE_ANY_ACCESS)
#else
#define MMO_MEMORY_DISK_LAYOUT_IOCTL IOCTL_DISK_GET_DRIVE_LAYOUT_EX
#endif
#define MMO_MEMORY_LAYOUT_BYTES 0x1c50UL
#define MMO_MEMORY_PARTITION_BYTES 0x90UL
#define MMO_MEMORY_PARTITIONS_OFFSET 0x18UL
#define MMO_MEMORY_PARTITION_STYLE_OFFSET 0x18UL
#define MMO_MEMORY_PARTITION_ID_OFFSET 0x48UL
#define MMO_MEMORY_PARTITION_NAME_OFFSET 0x60UL

#ifndef OBJ_CASE_INSENSITIVE
#define OBJ_CASE_INSENSITIVE 0x00000040UL
#endif
#define MMO_FILE_ENUM_BUFFER_BYTES 0x1000UL
#define MMO_FILE_ENUM_RECORD_BYTES 0x134UL
#define MMO_FILE_ENUM_NAME_BYTES 0x12cUL
#define MMO_FILE_ENUM_NAME_CHARS (MMO_FILE_ENUM_NAME_BYTES / sizeof(WCHAR))
#define MMO_FILE_BOTH_DIRECTORY_NAME_OFFSET 0x5eUL

extern NTSTATUS NTAPI
ZwQueryDirectoryFile(HANDLE FileHandle,
                     HANDLE Event,
                     PVOID ApcRoutine,
                     PVOID ApcContext,
                     IO_STATUS_BLOCK *IoStatusBlock,
                     PVOID FileInformation,
                     ULONG Length,
                     ULONG InformationClass,
                     BOOLEAN ReturnSingleEntry,
                     UNICODE_STRING *FileName,
                     BOOLEAN RestartScan);
#ifdef MMO_TEST_FILE_SERVICES
extern NTSTATUS NTAPI
ZwDeviceIoControlFile(HANDLE FileHandle,
                      HANDLE Event,
                      PVOID ApcRoutine,
                      PVOID ApcContext,
                      IO_STATUS_BLOCK *IoStatusBlock,
                      ULONG IoControlCode,
                      PVOID InputBuffer,
                      ULONG InputBufferLength,
                      PVOID OutputBuffer,
                      ULONG OutputBufferLength);
extern NTSTATUS NTAPI
RtlStringFromGUID(const GUID *Guid,
                  UNICODE_STRING *UnicodeString);
extern VOID NTAPI
RtlFreeUnicodeString(UNICODE_STRING *UnicodeString);
#endif

typedef struct _MMO_FILE_STANDARD_INFORMATION
{
    LARGE_INTEGER AllocationSize;
    LARGE_INTEGER EndOfFile;
    ULONG NumberOfLinks;
    UCHAR DeletePending;
    UCHAR Directory;
} MMO_FILE_STANDARD_INFORMATION;

typedef struct _MMO_FILE_FS_SIZE_INFORMATION
{
    LARGE_INTEGER TotalAllocationUnits;
    LARGE_INTEGER AvailableAllocationUnits;
    ULONG SectorsPerAllocationUnit;
    ULONG BytesPerSector;
} MMO_FILE_FS_SIZE_INFORMATION;

typedef struct _MMO_FILE_BOTH_DIRECTORY_INFORMATION
{
    ULONG NextEntryOffset;
    ULONG FileIndex;
    LARGE_INTEGER CreationTime;
    LARGE_INTEGER LastAccessTime;
    LARGE_INTEGER LastWriteTime;
    LARGE_INTEGER ChangeTime;
    LARGE_INTEGER EndOfFile;
    LARGE_INTEGER AllocationSize;
    ULONG FileAttributes;
    ULONG FileNameLength;
    ULONG EaSize;
    UCHAR ShortNameLength;
    WCHAR ShortName[12];
    WCHAR FileName[1];
} MMO_FILE_BOTH_DIRECTORY_INFORMATION;

static NTSTATUS
MmoFileOpenWithAttributes(const WCHAR *Path,
                          ULONG Access,
                          ULONG FileAttributes,
                          ULONG Share,
                          ULONG Disposition,
                          ULONG Options,
                          HANDLE *Handle)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;

    if (Path == NULL || Handle == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    *Handle = NULL;
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL,
                               NULL);
    return ZwCreateFile(Handle, Access, &Attributes, &IoStatus, NULL, FileAttributes, Share,
                        Disposition, Options, NULL, 0);
}

static NTSTATUS
MmoFileOpen(const WCHAR *Path,
            ULONG Access,
            ULONG Share,
            ULONG Disposition,
            ULONG Options,
            HANDLE *Handle)
{
    return MmoFileOpenWithAttributes(Path, Access, MMO_FILE_ATTRIBUTE_NORMAL, Share, Disposition,
                                     Options, Handle);
}

static NTSTATUS
MmoFileQueryStandard(HANDLE Handle,
                     MMO_FILE_STANDARD_INFORMATION *Information)
{
    IO_STATUS_BLOCK IoStatus;
    return ZwQueryInformationFile(Handle, &IoStatus, Information, sizeof(*Information),
                                  MMO_FILE_INFO_STANDARD);
}

static NTSTATUS
MmoFileBuildPath(const WCHAR *Base,
                 const WCHAR *Suffix,
                 WCHAR *Output,
                 ULONG OutputBytes)
{
    ULONG Capacity, BaseLength = 0, SuffixLength = 0, Index;

    if (Base == NULL || Suffix == NULL || Output == NULL || OutputBytes < sizeof(WCHAR))
    {
        return MMO_FILE_INVALID_PARAMETER;
    }

    Capacity = OutputBytes / sizeof(WCHAR);
    while (BaseLength < Capacity && Base[BaseLength] != L'\0')
    {
        ++BaseLength;
    }
    if (BaseLength == Capacity)
    {
        Output[0] = L'\0';
        return MMO_FILE_BUFFER_OVERFLOW;
    }

    while (SuffixLength < Capacity && Suffix[SuffixLength] != L'\0')
    {
        ++SuffixLength;
    }
    if (SuffixLength == Capacity)
    {
        Output[0] = L'\0';
        return MMO_FILE_BUFFER_OVERFLOW;
    }
    if (BaseLength + SuffixLength + 1 > Capacity)
    {
        Output[0] = L'\0';
        return MMO_FILE_BUFFER_OVERFLOW;
    }

    for (Index = 0; Index < BaseLength; ++Index)
    {
        Output[Index] = Base[Index];
    }
    for (Index = 0; Index < SuffixLength; ++Index)
    {
        Output[BaseLength + Index] = Suffix[Index];
    }
    Output[BaseLength + SuffixLength] = L'\0';
    return STATUS_SUCCESS;
}

static WCHAR
MmoFileUpperAscii(WCHAR Character)
{
    if (Character >= L'a' && Character <= L'z')
    {
        return (WCHAR)(Character - (L'a' - L'A'));
    }
    return Character;
}

static BOOLEAN
MmoFileNamesEqual(const WCHAR *Left,
                  ULONG LeftCapacity,
                  const WCHAR *Right)
{
    ULONG Index;

    if (Left == NULL || Right == NULL)
    {
        return FALSE;
    }
    for (Index = 0; Index < LeftCapacity; ++Index)
    {
        WCHAR LeftCharacter = Left[Index];
        WCHAR RightCharacter = Right[Index];
        if (RightCharacter == L'\0')
        {
            return LeftCharacter == L'\0';
        }
        if (MmoFileUpperAscii(LeftCharacter) != MmoFileUpperAscii(RightCharacter))
        {
            return FALSE;
        }
        if (LeftCharacter == L'\0')
        {
            return FALSE;
        }
    }
    return FALSE;
}

static NTSTATUS
MmoFileFindVolumePath(WCHAR *Destination,
                      const WCHAR *PartitionName)
{
    UCHAR *Layout;
    HANDLE Handle = NULL;
    IO_STATUS_BLOCK IoStatus;
    ULONG PartitionCount, Index;
    NTSTATUS Status;

    /*
     * Query PhysicalDrive0's layout and match the fixed partition-name field;
     * the volume GUID is at +0x48 in each 0x90-byte record.
     */
    Layout = (UCHAR *)ExAllocatePoolWithTag(NonPagedPool, MMO_MEMORY_LAYOUT_BYTES, 'fomM');
    if (Layout == NULL)
    {
        return (NTSTATUS)0xc00000a0L;
    }
    RtlZeroMemory(Layout, MMO_MEMORY_LAYOUT_BYTES);

    Status = MmoFileOpen(L"\\DosDevices\\PhysicalDrive0", MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ,
                         MMO_FILE_OPEN, MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
    if (!NT_SUCCESS(Status))
    {
        goto Exit;
    }

    Status =
        ZwDeviceIoControlFile(Handle, NULL, NULL, NULL, &IoStatus, MMO_MEMORY_DISK_LAYOUT_IOCTL,
                              NULL, 0, Layout, MMO_MEMORY_LAYOUT_BYTES);
    if (!NT_SUCCESS(Status))
    {
        goto Exit;
    }

    RtlCopyMemory(&PartitionCount, Layout + sizeof(ULONG), sizeof(ULONG));
    if (PartitionCount >
        (MMO_MEMORY_LAYOUT_BYTES - MMO_MEMORY_PARTITIONS_OFFSET) / MMO_MEMORY_PARTITION_BYTES)
    {
        Status = MMO_FILE_INVALID_PARAMETER;
        goto Exit;
    }

    Status = MMO_FILE_OBJECT_NAME_NOT_FOUND;
    for (Index = 0; Index < PartitionCount; ++Index)
    {
        UCHAR *Partition =
            Layout + MMO_MEMORY_PARTITIONS_OFFSET + Index * MMO_MEMORY_PARTITION_BYTES;
        WCHAR *Name = (WCHAR *)(Partition + MMO_MEMORY_PARTITION_NAME_OFFSET);
        UNICODE_STRING VolumeGuid;

        if (*(ULONG *)(Partition + MMO_MEMORY_PARTITION_STYLE_OFFSET) != 1 ||
            !MmoFileNamesEqual(Name, 36, PartitionName))
        {
            continue;
        }

        RtlZeroMemory(&VolumeGuid, sizeof(VolumeGuid));
        Status =
            RtlStringFromGUID((GUID *)(Partition + MMO_MEMORY_PARTITION_ID_OFFSET), &VolumeGuid);
        if (NT_SUCCESS(Status))
        {
            Status = MmoFileBuildPath(L"\\??\\Volume", VolumeGuid.Buffer, Destination, 0x208);
        }
        RtlFreeUnicodeString(&VolumeGuid);
        break;
    }

Exit:
    if (Handle != NULL)
    {
        ZwClose(Handle);
    }
    ExFreePoolWithTag(Layout, 'fomM');
    return Status;
}

/*++
Routine Description:
    Creates one directory (0x0040fb4c). The original uses FILE_CREATE and
    treats STATUS_OBJECT_NAME_COLLISION (directory already present) as success.

IRQL:
    PASSIVE_LEVEL.
--*/
static NTSTATUS
MmoFileEnsureDirectory(const WCHAR *Path)
{
    HANDLE Handle;
    NTSTATUS Status;

    Status = MmoFileOpen(Path, MMO_FILE_ACCESS_WRITE, 0, MMO_FILE_CREATE, MMO_FILE_DIRECTORY_FILE,
                         &Handle);
    if (Status == MMO_FILE_OBJECT_NAME_COLLISION)
    {
        return STATUS_SUCCESS;
    }
    if (NT_SUCCESS(Status))
    {
        ZwClose(Handle);
    }
    return Status;
}

NTSTATUS
MmoFixedUefiRead_0040ed00(const WCHAR *Base,
                          const WCHAR *Suffix,
                          PVOID Unused,
                          WCHAR *Output)
{
    UNREFERENCED_PARAMETER(Unused);
    return MmoFileBuildPath(Base, Suffix, Output, 0x208);
}

NTSTATUS
MmoFixedEsnPrepare_0040f038(WDFDEVICE Device,
                            WCHAR *Buffer,
                            ULONG Bytes,
                            const WCHAR *Path)
{
    MMO_FILE_SERVICES_CONTEXT *Context;

    if (Device == NULL || Buffer == NULL || Path == NULL)
    {
        return MMO_FILE_INVALID_PARAMETER;
    }
    Context = MmoGetFileServicesContext(Device);
    /* 0x0040f038 requires the DPP volume only; the EFIESP flag is not consulted. */
    if (Context == NULL || Context->Bytes[MMO_FILE_SERVICES_DPP_READY] == 0)
    {
        return MMO_FILE_OBJECT_NAME_NOT_FOUND;
    }
    return MmoFileBuildPath((const WCHAR *)Context->Bytes, Path, Buffer, Bytes);
}

NTSTATUS
MmoFixedEsnEnvironment_0040f6f4(WCHAR *Path,
                                PVOID PreviousBuffer,
                                PVOID State,
                                ULONG Bytes,
                                PULONG OutputBytes)
{
    HANDLE Handle;
    LARGE_INTEGER Offset;
    MMO_FILE_STANDARD_INFORMATION Information;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(PreviousBuffer);
    if (Path == NULL || State == NULL || OutputBytes == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    *OutputBytes = 0;
    Status = MmoFileOpen(Path, MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                         MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Status = MmoFileQueryStandard(Handle, &Information);
    if (NT_SUCCESS(Status))
    {
        if (Information.EndOfFile.QuadPart < 0 || (ULONGLONG)Information.EndOfFile.QuadPart > Bytes)
        {
            Status = MMO_FILE_BUFFER_OVERFLOW;
        }
        else
        {
            *OutputBytes = (ULONG)Information.EndOfFile.QuadPart;
            Offset.QuadPart = 0;
            Status =
                ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, State, *OutputBytes, &Offset, NULL);
        }
    }
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedUefiQuerySize_0040f5d4(const WCHAR *Path,
                               PULONG Bytes)
{
    HANDLE Handle;
    MMO_FILE_STANDARD_INFORMATION Information;
    NTSTATUS Status;

    if (Bytes == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    *Bytes = 0;
    Status = MmoFileOpen(Path, MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                         MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoFileQueryStandard(Handle, &Information);
    if (NT_SUCCESS(Status))
    {
        *Bytes = (ULONG)Information.EndOfFile.QuadPart;
    }
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedUefiGetValue_0040f838(const WCHAR *Path,
                              ULONG OffsetBytes,
                              ULONG Bytes,
                              PVOID Buffer)
{
    HANDLE Handle;
    LARGE_INTEGER Offset;
    MMO_FILE_STANDARD_INFORMATION Information;
    IO_STATUS_BLOCK IoStatus;
    NTSTATUS Status;

    if (Buffer == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    Status = MmoFileOpen(Path, MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                         MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoFileQueryStandard(Handle, &Information);
    if (NT_SUCCESS(Status))
    {
        if (Information.EndOfFile.QuadPart < 0 ||
            (ULONGLONG)OffsetBytes > (ULONGLONG)Information.EndOfFile.QuadPart ||
            (ULONGLONG)Bytes > (ULONGLONG)Information.EndOfFile.QuadPart - OffsetBytes)
        {
            Status = MMO_FILE_INVALID_PARAMETER;
        }
        else
        {
            Offset.QuadPart = OffsetBytes;
            Status = ZwReadFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, Bytes, &Offset, NULL);
        }
    }
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedUefiWrite_0040f978(const WCHAR *Path,
                           ULONG Bytes,
                           PVOID Buffer,
                           ULONG Mode)
{
    HANDLE Handle;
    IO_STATUS_BLOCK IoStatus;
    ULONG Access, Disposition;
    NTSTATUS Status;

    /* 0x0040f978 rejects only a NULL buffer; zero-length writes reach ZwWriteFile. */
    if (Buffer == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    if (Mode == 1)
    {
        Access = MMO_FILE_ACCESS_WRITE;
        Disposition = MMO_FILE_OVERWRITE_IF;
    }
    else if (Mode == 2)
    {
        Access = 4;
        Disposition = MMO_FILE_OPEN_IF;
    }
    else
    {
        return MMO_FILE_INVALID_PARAMETER;
    }

    Status = MmoFileOpen(Path, Access, 0, Disposition,
                         MMO_FILE_SYNCHRONOUS_IO_NONALERT | MMO_FILE_WRITE_THROUGH, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    /* The original passes no ByteOffset; the synchronous handle starts at offset zero. */
    Status = ZwWriteFile(Handle, NULL, NULL, NULL, &IoStatus, Buffer, Bytes, NULL, NULL);
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedUefiDelete_0040fab4(const WCHAR *Path)
{
    HANDLE Handle;
    NTSTATUS Status = MmoFileOpen(Path, MMO_FILE_ACCESS_DELETE, 0, MMO_FILE_OPEN,
                                  MMO_FILE_DELETE_ON_CLOSE, &Handle);
    if (NT_SUCCESS(Status))
    {
        ZwClose(Handle);
    }
    return Status;
}

NTSTATUS
MmoFixedUefiQueryState_0040fbf0(const WCHAR *Path,
                                PULONG Value)
{
    HANDLE Handle;
    IO_STATUS_BLOCK IoStatus;
    MMO_FILE_FS_SIZE_INFORMATION Information;
    NTSTATUS Status;

    if (Value == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    *Value = 0;
    Status = MmoFileOpen(Path, MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                         MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = ZwQueryVolumeInformationFile(Handle, &IoStatus, &Information, sizeof(Information),
                                          MMO_FILE_INFO_FS_SIZE);
    if (NT_SUCCESS(Status))
    {
        /* Free bytes: low 32 bits of AvailableAllocationUnits, 32-bit product as in 0x0040fbf0. */
        *Value = (ULONG)Information.AvailableAllocationUnits.QuadPart *
                 Information.SectorsPerAllocationUnit * Information.BytesPerSector;
    }
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedUefiCheckState_0040ed74(const WCHAR *Base,
                                const WCHAR *RelativePath)
{
    WCHAR Path[0x104];
    ULONG BaseChars = 0, ComponentStart = 0, Index;
    NTSTATUS Status;

    if (Base == NULL || RelativePath == NULL || RelativePath[0] != L'\\')
    {
        return MMO_FILE_INVALID_PARAMETER;
    }
    while (BaseChars < RTL_NUMBER_OF(Path) && Base[BaseChars] != L'\0')
    {
        ++BaseChars;
    }
    if (BaseChars == RTL_NUMBER_OF(Path))
    {
        return MMO_FILE_BUFFER_OVERFLOW;
    }
    for (Index = 0; Index < BaseChars; ++Index)
    {
        Path[Index] = Base[Index];
    }
    Path[BaseChars] = L'\0';

    /*
     * Create each intermediate directory named before a backslash. The final
     * component is the file itself and is not created (0x0040ed74 stops once
     * no further separator remains).
     */
    for (Index = 1; RelativePath[Index] != L'\0'; ++Index)
    {
        if (RelativePath[Index] != L'\\')
        {
            continue;
        }
        if (Index > ComponentStart + 1)
        {
            Status = MmoFileBuildPath(Base, RelativePath, Path, sizeof(Path));
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            Path[BaseChars + Index] = L'\0';
            Status = MmoFileEnsureDirectory(Path);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
        }
        ComponentStart = Index;
    }
    return STATUS_SUCCESS;
}

/*++
Routine Description:
    Enumerates one directory (0x0040eaa8) into fixed 0x134-byte records: a
    NUL-terminated UTF-16 name field of 0x12c bytes, the low ULONG of
    EndOfFile at +0x12c, and FileAttributes at +0x130.

    The original issues a single FileBothDirectoryInformation query into a
    0x1000-byte buffer (ReturnSingleEntry and RestartScan FALSE) and walks
    every returned entry. Any query failure, including STATUS_NO_MORE_FILES
    for an empty directory, is returned unchanged. A name of 0x96 or more
    characters aborts with STATUS_BUFFER_OVERFLOW.

    Recovery deviations: the directory is opened for synchronous I/O instead
    of waiting on a private event, and OutputCapacity bounds the record
    writes (the original trusts the caller-sized buffer and copies the name
    with an unbounded NUL scan).

Arguments:
    Path - directory path to enumerate.
    Output - optional destination for the fixed-width records.
    OutputCapacity - bytes available at Output; ignored when Output is NULL.
    Bytes, Count - optional result counts, written only on success.

Return Value:
    STATUS_SUCCESS, STATUS_BUFFER_OVERFLOW, or the open/query status.

IRQL:
    PASSIVE_LEVEL.
--*/
NTSTATUS
MmoFixedUefiEnumerate_0040eaa8(const WCHAR *Path,
                               PVOID Output,
                               ULONG OutputCapacity,
                               PULONG Bytes,
                               PULONG Count)
{
    HANDLE Handle;
    IO_STATUS_BLOCK IoStatus;
    MMO_FILE_BOTH_DIRECTORY_INFORMATION *Entries;
    MMO_FILE_BOTH_DIRECTORY_INFORMATION *Entry;
    UCHAR *Record = (UCHAR *)Output;
    ULONG RecordCount = 0, OutputBytes = 0, Offset = 0;
    ULONG NameChars;
    NTSTATUS Status;

    Status = MmoFileOpenWithAttributes(Path, MMO_FILE_ACCESS_READ, MMO_FILE_ATTRIBUTE_DIRECTORY,
                                       MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                                       MMO_FILE_DIRECTORY_FILE | MMO_FILE_SYNCHRONOUS_IO_NONALERT,
                                       &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    Entries = (MMO_FILE_BOTH_DIRECTORY_INFORMATION *)ExAllocatePoolWithTag(
        NonPagedPool, MMO_FILE_ENUM_BUFFER_BYTES, 'fomM');
    if (Entries == NULL)
    {
        ZwClose(Handle);
        return STATUS_NO_MEMORY;
    }
    RtlZeroMemory(Entries, MMO_FILE_ENUM_BUFFER_BYTES);

    Status = ZwQueryDirectoryFile(Handle, NULL, NULL, NULL, &IoStatus, Entries,
                                  MMO_FILE_ENUM_BUFFER_BYTES, MMO_FILE_INFO_BOTH_DIRECTORY, FALSE,
                                  NULL, FALSE);
    if (!NT_SUCCESS(Status))
    {
        goto Exit;
    }

    for (;;)
    {
        Entry = (MMO_FILE_BOTH_DIRECTORY_INFORMATION *)((UCHAR *)Entries + Offset);
        OutputBytes += MMO_FILE_ENUM_RECORD_BYTES;
        ++RecordCount;

        if (Output != NULL)
        {
            NameChars = Entry->FileNameLength / sizeof(WCHAR);
            if (NameChars >= MMO_FILE_ENUM_NAME_CHARS ||
                OutputBytes > OutputCapacity)
            {
                Status = MMO_FILE_BUFFER_OVERFLOW;
                goto Exit;
            }
            RtlCopyMemory(Record, Entry->FileName, NameChars * sizeof(WCHAR));
            ((WCHAR *)Record)[NameChars] = L'\0';
            /* Low ULONG of EndOfFile (little-endian), as the original stores it. */
            RtlCopyMemory(Record + MMO_FILE_ENUM_NAME_BYTES, &Entry->EndOfFile, sizeof(ULONG));
            RtlCopyMemory(Record + MMO_FILE_ENUM_NAME_BYTES + sizeof(ULONG),
                          &Entry->FileAttributes, sizeof(ULONG));
            Record += MMO_FILE_ENUM_RECORD_BYTES;
        }

        if (Entry->NextEntryOffset == 0)
        {
            break;
        }
        Offset += Entry->NextEntryOffset;
        if (Offset >= MMO_FILE_ENUM_BUFFER_BYTES - MMO_FILE_BOTH_DIRECTORY_NAME_OFFSET)
        {
            /* Defensive: a malformed chain cannot walk past the query buffer. */
            break;
        }
    }

    if (Bytes != NULL)
    {
        *Bytes = OutputBytes;
    }
    if (Count != NULL)
    {
        *Count = RecordCount;
    }

Exit:
    ExFreePoolWithTag(Entries, 'fomM');
    ZwClose(Handle);
    return Status;
}

NTSTATUS
MmoFixedMemoryOperation_00403bd0(WDFDEVICE Device,
                                 PVOID Buffer,
                                 ULONG Bytes)
{
    MMO_HAL_CONTEXT *HalContext;
    ULONG *Packet;
    ULONG Physical;
    NTSTATUS Status;

    if (Device == NULL || Buffer == NULL || Bytes == 0)
    {
        return MMO_FILE_INVALID_PARAMETER;
    }
    Status = MmoHalCheckAllocation(Device, Buffer);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = MmoHalPhysical32(Buffer, &Physical);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    HalContext = MmoHalGetContext(Device);
    if (HalContext == NULL || HalContext->Mapping == NULL)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    Packet = (ULONG *)HalContext->Mapping;

    if (HalContext->Enabled != FALSE)
    {
        WDF_MEMORY_DESCRIPTOR Descriptor;

        RtlZeroMemory(Packet, 0x28);
        Packet[0] = 0x28;
        Packet[1] = 0x10;
        Packet[2] = 0x18;
        Packet[3] = 0x1c05;
        Packet[4] = Physical;
        Packet[5] = Bytes;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&Descriptor, Packet, 0x28);
        Status = MmoSsmSendInternalIoctl_0041196c(Device, MMO_MEMORY_SSM_IOCTL, &Descriptor,
                                                  &Descriptor);
        if (NT_SUCCESS(Status) && (Packet[8] != 1 || Packet[9] != 0))
        {
            Status = MMO_FILE_STATUS_UNSUCCESSFUL;
        }
        RtlZeroMemory(Packet, 0x28);
        return Status;
    }
    else
    {
        /*
         * DiagCSI path (0x00403d98). The first 0x30 bytes are the same transport
         * envelope the HAL uses for SCM: four reserved words, then 64-bit
         * native virtual addresses and sizes of the 0x58-byte command at +0x40
         * and the 0x20-byte response at +0x98. The command itself carries the
         * buffer's 32-bit physical address widened to 64 bits.
         */
        WDF_MEMORY_DESCRIPTOR InputDescriptor, OutputDescriptor;
        UCHAR *Wire = (UCHAR *)Packet;
        ULONG *Response = Packet + 0x26;
        ULONGLONG Field;

        RtlZeroMemory(Packet, 0xb8);
        Field = (ULONGLONG)(ULONG_PTR)(Packet + 0x10);
        RtlCopyMemory(Wire + 0x10, &Field, sizeof(Field));
        Packet[6] = 0x58;
        Field = (ULONGLONG)(ULONG_PTR)Response;
        RtlCopyMemory(Wire + 0x20, &Field, sizeof(Field));
        Packet[10] = 0x20;
        Packet[0x10] = MMO_MEMORY_DIAG_IOCTL;
        Packet[0x11] = 0x22;
        Packet[0x12] = Physical;
        Packet[0x13] = 0;
        Packet[0x14] = Bytes;
        Packet[0x15] = 0;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&InputDescriptor, Packet, 0x30);
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&OutputDescriptor, Packet + 0x0c, 0x10);
        Status = MmoDiagCsiSendIoctl_004134e0(Device, &InputDescriptor, &OutputDescriptor);
        if (NT_SUCCESS(Status) &&
            (Response[0] != 1 || Response[1] != 0 || Response[2] != 0 || Response[3] != 0))
        {
            Status = MMO_FILE_STATUS_UNSUCCESSFUL;
        }
        RtlZeroMemory(Packet, 0xb8);
        return Status;
    }
}

NTSTATUS
MmoFixedFileServiceInstall_0040f134(WCHAR *Destination,
                                    PVOID Context,
                                    const WCHAR *DevicePath,
                                    const WCHAR *Alias)
{
    ULONG Index, PathCapacity = 0x104;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Context);

    if (Destination == NULL || DevicePath == NULL || Alias == NULL)
    {
        return MMO_FILE_INVALID_PARAMETER;
    }
    for (Index = 0; Index < PathCapacity && DevicePath[Index] != L'\0'; ++Index)
    {
        Destination[Index] = DevicePath[Index];
    }
    if (Index == PathCapacity)
    {
        Destination[PathCapacity - 1] = L'\0';
        Status = MMO_FILE_BUFFER_OVERFLOW;
    }
    else
    {
        Destination[Index] = L'\0';

        HANDLE Handle;
        Status = MmoFileOpen(Destination, MMO_FILE_ACCESS_READ, MMO_FILE_SHARE_READ, MMO_FILE_OPEN,
                             MMO_FILE_SYNCHRONOUS_IO_NONALERT, &Handle);
        if (NT_SUCCESS(Status))
        {
            ZwClose(Handle);
            return Status;
        }
    }
    return MmoFileFindVolumePath(Destination, Alias);
}

NTSTATUS
MmoFixedIdentityProbe_00404818(WDFDEVICE Device,
                               const WCHAR *Name,
                               const GUID *Vendor,
                               PULONG Length)
{
    if (Device == NULL || Name == NULL || Vendor == NULL || Length == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    return MmoFirmwareQueryLength(Name, (LPGUID)Vendor, Length);
}

/*++
Routine Description:
    Reports the recovered identity-missing flag. A completed HAL handshake
    makes it false; otherwise the presence of any successful PK/KEK/db/dbx
    firmware-variable length query also clears it. This is a presence probe,
    not cryptographic validation.

Arguments:
    Device - device with initialized HAL state.
    Input - unused by this command.
    Output - receives one byte containing the missing flag.

Return Value:
    Firmware-probe status or STATUS_SUCCESS after writing the flag.
--*/
NTSTATUS
MmoFixedIdentity_00404720(WDFDEVICE Device,
                          PVOID Input,
                          PVOID Output)
{
    static const GUID EfiGlobalVariable = {
        0x8be4df61, 0x93ca, 0x11d2, {0xaa, 0x0d, 0x00, 0xe0, 0x98, 0x03, 0x2b, 0x8c}};
    static const GUID MicrosoftSecureBoot = {
        0xd719b2cb, 0x3d3a, 0x4596, {0xa3, 0xbc, 0xda, 0xd0, 0x0e, 0x67, 0x65, 0x6f}};
    static const WCHAR *const VariableNames[] = {L"PK", L"KEK", L"db", L"dbx"};
    UCHAR State = 0, Missing = 0;
    ULONG Length = 0, Index;
    NTSTATUS Status;
    if (Output == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    /* A completed handshake short-circuits the firmware-variable probes. */
    Status = MmoFixedRequestIdentity_004040e0(Device, &State, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (State == 0)
    {
        Missing = 1;
        for (Index = 0; Index < RTL_NUMBER_OF(VariableNames); ++Index)
        {
            const GUID *Vendor = Index < 2 ? &EfiGlobalVariable : &MicrosoftSecureBoot;
            Status = MmoFixedIdentityProbe_00404818(Device, VariableNames[Index], Vendor, &Length);
            if (NT_SUCCESS(Status))
            {
                Missing = 0;
                break;
            }
        }
    }
    *(UCHAR *)Output = Missing;
    UNREFERENCED_PARAMETER(Input);
    return STATUS_SUCCESS;
}

NTSTATUS
MmoFixedRequestIdentity_004040e0(WDFDEVICE Device,
                                 PVOID Input,
                                 PVOID Output)
{
    MMO_HAL_CONTEXT *Context;
    UNREFERENCED_PARAMETER(Output);
    if (Input == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    Context = MmoHalGetContext(Device);
    if (Context == NULL)
    {
        return STATUS_INVALID_DEVICE_STATE;
    }
    *(UCHAR *)Input = (UCHAR)Context->HandshakeComplete;
    return STATUS_SUCCESS;
}

NTSTATUS
MmoFixedRegistryDispatch_0041134c(WDFDEVICE Device,
                                  PVOID Input,
                                  PVOID Output)
{
    ULONG Action, Bytes, Type;
    WCHAR *Key, *Name;
    NTSTATUS Status;
    UCHAR *Record = (UCHAR *)Input;
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Output);

    if (Input == NULL)
    {
        return MMO_FILE_INVALID_ADDRESS;
    }
    RtlCopyMemory(&Action, Record, sizeof(Action));
    RtlCopyMemory(&Bytes, Record + sizeof(ULONG), sizeof(Bytes));
    Key = NULL;
    Name = NULL;
    Type = 0;

    switch (Action)
    {
    case 0:
    case 1:
        /* The parent keys are created before the DWORD size is validated. */
        (void)RtlCreateRegistryKey(0, L"\\Registry\\Machine\\Software\\Microsoft");
        (void)RtlCreateRegistryKey(0, L"\\Registry\\Machine\\Software\\Microsoft\\Cellular");
        (void)RtlCreateRegistryKey(
            0, L"\\Registry\\Machine\\Software\\Microsoft\\Cellular\\MVSettings");
        (void)RtlCreateRegistryKey(
            0, L"\\Registry\\Machine\\Software\\Microsoft\\Cellular\\MVSettings\\IMSISpecific");
        (void)RtlCreateRegistryKey(
            0,
            L"\\Registry\\Machine\\Software\\Microsoft\\Cellular\\MVSettings\\IMSISpecific\\Default");
        Key =
            L"\\Registry\\Machine\\Software\\Microsoft\\Cellular\\MVSettings\\IMSISpecific\\Default\\CellUX";
        Name = Action == 0 ? L"HideAPN" : L"HideMMSAPN";
        Type = 4;
        if (Bytes != sizeof(ULONG))
        {
            return MMO_FILE_INVALID_PARAMETER;
        }
        break;
    case 2:
    case 3:
        (void)RtlCreateRegistryKey(0, L"\\Registry\\Machine\\System\\Messaging");
        Key = L"\\Registry\\Machine\\System\\Messaging\\MMS";
        (void)RtlCreateRegistryKey(0, Key);
        Name = Action == 2 ? L"UserAgentString" : L"UAProf";
        Type = 1;
        break;
    default:
        return MMO_FILE_INVALID_PARAMETER;
    }

    Status = RtlWriteRegistryValue(0, Key, Name, Type, Record + 8, Bytes);
    return Status;
}

/*++
Routine Description:
    Writes one REG_DWORD under the QCCDI service Parameters key using the
    same WdfRegistryCreateKey(KEY_READ | KEY_WRITE) / AssignULong / Close
    sequence as 0x00406f50 and 0x004071d8 (the original inlines it in both).
    Failures are ignored by both callers, so this helper returns nothing.

IRQL:
    PASSIVE_LEVEL.
--*/
VOID
MmoWriteQccdiParameter(const WCHAR *ValueName,
                           ULONG Value)
{
    UNICODE_STRING KeyPath, Name;
    WDFKEY Key;

    RtlInitUnicodeString(
        &KeyPath, L"\\Registry\\Machine\\SYSTEM\\ControlSet001\\services\\QCCDI\\Parameters");
    if (NT_SUCCESS(WdfRegistryCreateKey(NULL, &KeyPath, MMO_QCCDI_KEY_ACCESS, 0, NULL,
                                        WDF_NO_OBJECT_ATTRIBUTES, &Key)))
    {
        RtlInitUnicodeString(&Name, ValueName);
        (void)WdfRegistryAssignULong(Key, &Name, Value);
        WdfRegistryClose(Key);
    }
}

/*++
Routine Description:
    Issues secure call 0xf0000037 (0x004071d8). On success it clears
    SkipEbootFuseStatus and CrashDumpDbgFlags; the registry writes are best
    effort and never change the returned secure-call status.

Arguments:
    Device - device with initialized HAL state.
    Input, Output - unused.

Return Value:
    Completion status of the secure call.

IRQL:
    PASSIVE_LEVEL.
--*/
NTSTATUS
MmoFixedDeviceRegistry_004071d8(WDFDEVICE Device,
                                PVOID Input,
                                PVOID Output)
{
    ULONG Primary;
    NTSTATUS Status;
    UNREFERENCED_PARAMETER(Input);
    UNREFERENCED_PARAMETER(Output);

    Primary = MmoHalInvokeRaw(Device, 0xf0000037, 0, 0, 0, 0, 0);
    Status = MmoHalComplete(Primary, 1);
    if (NT_SUCCESS(Status))
    {
        MmoWriteQccdiParameter(L"SkipEbootFuseStatus", 0);
        MmoWriteQccdiParameter(L"CrashDumpDbgFlags", 0);
    }
    return Status;
}
