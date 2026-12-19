/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MW_UEFI_EFI_H
#define MW_UEFI_EFI_H

/* src/boot/uefi/efi.h -- the few UEFI definitions MiniWin's boot loader (loader.c) needs, written out by hand (no gnu-efi, no EDK II: the loader
 * is as freestanding as the kernel). Only the parts of each table the loader calls are named; the others are `void *` placeholders that keep the
 * offsets right. Everything is from the UEFI specification, 2.x. The loader is built as a PE32+ image (clang --target=<arch>-unknown-windows,
 * lld-link /subsystem:efi_application), so the default calling convention of that target IS the UEFI one (Microsoft x64 on x86-64, AAPCS64 on
 * AArch64) and EFIAPI needs no attribute. */

typedef unsigned char       UINT8;
typedef unsigned short      UINT16;
typedef unsigned int        UINT32;
typedef unsigned long long  UINT64;
typedef UINT64              UINTN;                 /* both loaders are 64-bit */
typedef UINT64              EFI_STATUS;
typedef UINT64              EFI_PHYSICAL_ADDRESS;
typedef void               *EFI_HANDLE;
typedef unsigned short      CHAR16;
typedef UINT8               BOOLEAN;

#define EFI_SUCCESS            0ull
#define EFI_ERROR_BIT          0x8000000000000000ull
#define EFI_BUFFER_TOO_SMALL   (EFI_ERROR_BIT | 5)
#define EFI_NOT_FOUND          (EFI_ERROR_BIT | 14)
#define EFI_IS_ERR(s)          (((s) & EFI_ERROR_BIT) != 0)

typedef struct { UINT32 a; UINT16 b, c; UINT8 d[8]; } EFI_GUID;

typedef struct { UINT64 Signature; UINT32 Revision, HeaderSize, CRC32, Reserved; } EFI_TABLE_HEADER;

/* ---- memory ---- */
typedef enum { AllocateAnyPages, AllocateMaxAddress, AllocateAddress } EFI_ALLOCATE_TYPE;
enum {
    EfiReservedMemoryType, EfiLoaderCode, EfiLoaderData, EfiBootServicesCode, EfiBootServicesData, EfiRuntimeServicesCode,
    EfiRuntimeServicesData, EfiConventionalMemory, EfiUnusableMemory, EfiACPIReclaimMemory, EfiACPIMemoryNVS,
    EfiMemoryMappedIO, EfiMemoryMappedIOPortSpace, EfiPalCode, EfiPersistentMemory
};
typedef struct {
    UINT32 Type, Pad;
    EFI_PHYSICAL_ADDRESS PhysicalStart, VirtualStart;
    UINT64 NumberOfPages, Attribute;
} EFI_MEMORY_DESCRIPTOR;                           /* walk the map with the DescriptorSize GetMemoryMap returns, NOT sizeof this */

/* ---- console (only OutputString) ---- */
typedef struct EFI_SIMPLE_TEXT_OUTPUT {
    void *Reset;
    EFI_STATUS (*OutputString)(struct EFI_SIMPLE_TEXT_OUTPUT *, const CHAR16 *);
    void *TestString, *QueryMode, *SetMode, *SetAttribute, *ClearScreen, *SetCursorPosition, *EnableCursor, *Mode;
} EFI_SIMPLE_TEXT_OUTPUT;

/* ---- boot services (the table is long; only the entries used are typed) ---- */
typedef struct EFI_BOOT_SERVICES {
    EFI_TABLE_HEADER Hdr;
    void *RaiseTPL, *RestoreTPL;
    EFI_STATUS (*AllocatePages)(EFI_ALLOCATE_TYPE, UINT32 MemoryType, UINTN Pages, EFI_PHYSICAL_ADDRESS *Memory);
    EFI_STATUS (*FreePages)(EFI_PHYSICAL_ADDRESS, UINTN);
    EFI_STATUS (*GetMemoryMap)(UINTN *Size, EFI_MEMORY_DESCRIPTOR *Map, UINTN *Key, UINTN *DescSize, UINT32 *DescVersion);
    EFI_STATUS (*AllocatePool)(UINT32 Type, UINTN Size, void **Buffer);
    EFI_STATUS (*FreePool)(void *);
    void *CreateEvent, *SetTimer, *WaitForEvent, *SignalEvent, *CloseEvent, *CheckEvent;
    void *InstallProtocolInterface, *ReinstallProtocolInterface, *UninstallProtocolInterface;
    EFI_STATUS (*HandleProtocol)(EFI_HANDLE, const EFI_GUID *, void **Interface);
    void *Reserved, *RegisterProtocolNotify, *LocateHandle, *LocateDevicePath, *InstallConfigurationTable;
    void *LoadImage, *StartImage, *Exit, *UnloadImage;
    EFI_STATUS (*ExitBootServices)(EFI_HANDLE, UINTN MapKey);
    void *GetNextMonotonicCount;
    EFI_STATUS (*Stall)(UINTN Microseconds);
    EFI_STATUS (*SetWatchdogTimer)(UINTN Timeout, UINT64 Code, UINTN DataSize, const CHAR16 *Data);
    void *ConnectController, *DisconnectController, *OpenProtocol, *CloseProtocol, *OpenProtocolInformation, *ProtocolsPerHandle, *LocateHandleBuffer;
    EFI_STATUS (*LocateProtocol)(const EFI_GUID *, void *Registration, void **Interface);
} EFI_BOOT_SERVICES;

typedef struct { EFI_GUID VendorGuid; void *VendorTable; } EFI_CONFIGURATION_TABLE;

typedef struct {
    EFI_TABLE_HEADER Hdr;
    CHAR16 *FirmwareVendor; UINT32 FirmwareRevision, Pad;
    EFI_HANDLE ConsoleInHandle; void *ConIn;
    EFI_HANDLE ConsoleOutHandle; EFI_SIMPLE_TEXT_OUTPUT *ConOut;
    EFI_HANDLE StandardErrorHandle; EFI_SIMPLE_TEXT_OUTPUT *StdErr;
    void *RuntimeServices;
    EFI_BOOT_SERVICES *BootServices;
    UINTN NumberOfTableEntries;
    EFI_CONFIGURATION_TABLE *ConfigurationTable;
} EFI_SYSTEM_TABLE;

/* ---- protocols ---- */
typedef struct {
    UINT32 Revision; EFI_HANDLE ParentHandle; EFI_SYSTEM_TABLE *SystemTable; EFI_HANDLE DeviceHandle;
    void *FilePath, *Reserved; UINT32 LoadOptionsSize; void *LoadOptions; void *ImageBase; UINT32 ImageCodeType, ImageDataType; void *Unload;
} EFI_LOADED_IMAGE;

typedef struct EFI_FILE {
    UINT64 Revision;
    EFI_STATUS (*Open)(struct EFI_FILE *, struct EFI_FILE **New, const CHAR16 *Name, UINT64 Mode, UINT64 Attr);
    EFI_STATUS (*Close)(struct EFI_FILE *);
    void *Delete;
    EFI_STATUS (*Read)(struct EFI_FILE *, UINTN *Size, void *Buffer);
    void *Write, *GetPosition, *SetPosition;
    EFI_STATUS (*GetInfo)(struct EFI_FILE *, const EFI_GUID *, UINTN *Size, void *Buffer);
} EFI_FILE;
#define EFI_FILE_MODE_READ 1ull

typedef struct { UINT64 Revision; EFI_STATUS (*OpenVolume)(void *This, EFI_FILE **Root); } EFI_SIMPLE_FILE_SYSTEM;

typedef struct { UINT64 Size, FileSize, PhysicalSize; UINT8 Times[48]; UINT64 Attribute; CHAR16 FileName[1]; } EFI_FILE_INFO;

typedef struct { UINT32 RedMask, GreenMask, BlueMask, ReservedMask; } EFI_PIXEL_BITMASK;
typedef struct {
    UINT32 Version, HorizontalResolution, VerticalResolution, PixelFormat;
    EFI_PIXEL_BITMASK PixelInformation; UINT32 PixelsPerScanLine;
} EFI_GOP_MODE_INFO;
enum { PixelRedGreenBlueReserved8BitPerColor, PixelBlueGreenRedReserved8BitPerColor, PixelBitMask, PixelBltOnly };
typedef struct { UINT32 MaxMode, Mode; EFI_GOP_MODE_INFO *Info; UINTN SizeOfInfo; EFI_PHYSICAL_ADDRESS FrameBufferBase; UINTN FrameBufferSize; } EFI_GOP_MODE;
typedef struct EFI_GOP {
    EFI_STATUS (*QueryMode)(struct EFI_GOP *, UINT32 Mode, UINTN *SizeOfInfo, EFI_GOP_MODE_INFO **Info);
    EFI_STATUS (*SetMode)(struct EFI_GOP *, UINT32 Mode);
    void *Blt;
    EFI_GOP_MODE *Mode;
} EFI_GOP;

static const EFI_GUID EFI_GOP_GUID          = { 0x9042a9de, 0x23dc, 0x4a38, { 0x96, 0xfb, 0x7a, 0xde, 0xd0, 0x80, 0x51, 0x6a } };
static const EFI_GUID EFI_LOADED_IMAGE_GUID = { 0x5B1B31A1, 0x9562, 0x11d2, { 0x8E, 0x3F, 0x00, 0xA0, 0xC9, 0x69, 0x72, 0x3B } };
static const EFI_GUID EFI_SIMPLE_FS_GUID    = { 0x964e5b22, 0x6459, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
static const EFI_GUID EFI_FILE_INFO_GUID    = { 0x09576e92, 0x6d3f, 0x11d2, { 0x8e, 0x39, 0x00, 0xa0, 0xc9, 0x69, 0x72, 0x3b } };
static const EFI_GUID EFI_ACPI20_GUID       = { 0x8868e871, 0xe4f1, 0x11d3, { 0xbc, 0x22, 0x00, 0x80, 0xc7, 0x3c, 0x88, 0x81 } };

#endif
