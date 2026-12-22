/** @file
  Publish the FAT initrd from a Mu-Silicium FDT handoff as a read-only block device.

  SPDX-License-Identifier: BSD-2-Clause
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/DevicePath.h>



// Mu-Silicium SEC stores the incoming x0 value in this HOB as a UINT64.
STATIC CONST EFI_GUID mEntryArgHobGuid = {
  0xDAEE82E6, 0x8090, 0x4E72, { 0xBF, 0xB9, 0x78, 0xC1, 0x3C, 0xD4, 0xE3, 0x59 }
};



// miro: the payload rides in the kernel field right after the DTB, marked MIROPAY1.
STATIC
BOOLEAN
MiroKernelPayload (
  IN  UINT64  Fdt,
  OUT UINT64  *Start,
  OUT UINT64  *Length
  )
{
  UINT64       Cand;
  UINT32       Total;
  CONST UINT8  *P;
  UINT64       Len;

  if (Fdt == 0) {
    return FALSE;
  }

  Total = FdtTotalSize ((CONST VOID *)(UINTN)Fdt);
  if ((Total == 0) || (Total > 0x400000)) {
    return FALSE;
  }

  Cand = ((UINT64)Fdt + Total + 0x1FF) & ~0x1FFULL;
  P    = (CONST UINT8 *)(UINTN)Cand;
  if (CompareMem ((VOID *)P, "MIROPAY1", 8) != 0) {
    return FALSE;
  }

  CopyMem (&Len, (VOID *)(P + 8), sizeof (Len));
  if ((Len == 0) || (Len > 0x4000000)) {
    return FALSE;
  }

  *Start  = Cand + 16;
  *Length = Len;
  return TRUE;
}

STATIC CONST EFI_GUID mPayloadGuid = {
  0x6D49524F, 0x5241, 0x4D44, { 0x9E, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77 }
};

STATIC
EFI_STATUS
ReadEmbeddedPayload (
  OUT UINT8  **Buffer,
  OUT UINTN  *Length
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                       *Handles = NULL;
  UINTN                            Count = 0, i;
  EFI_FIRMWARE_VOLUME2_PROTOCOL    *Fv;
  VOID                             *Data = NULL;
  UINTN                            Size = 0;

  *Buffer = NULL;
  *Length = 0;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiFirmwareVolume2ProtocolGuid,
                                    NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { return Status; }

  for (i = 0; i < Count; i++) {
    Status = gBS->HandleProtocol (Handles[i], &gEfiFirmwareVolume2ProtocolGuid,
                                  (VOID **)&Fv);
    if (EFI_ERROR (Status)) { continue; }

    Status = Fv->ReadSection (Fv, &mPayloadGuid, EFI_SECTION_RAW, 0,
                              &Data, &Size, NULL);
    if (!EFI_ERROR (Status) && (Data != NULL) && (Size > 0)) {
      *Buffer = (UINT8 *)Data;
      *Length = Size;
      FreePool (Handles);
      return EFI_SUCCESS;
    }
  }

  FreePool (Handles);
  return EFI_NOT_FOUND;
}

STATIC CONST EFI_GUID mFdtTableGuid2 = {
  0xB1B621D5, 0xF19C, 0x41A5, { 0x83, 0x0B, 0xD9, 0x15, 0x2C, 0x69, 0xAA, 0xE0 }
};

STATIC
UINT64
GetDtbFromConfigTable (
  VOID
  )
{
  UINTN  i;

  for (i = 0; i < gST->NumberOfTableEntries; i++) {
    if (CompareGuid (&gST->ConfigurationTable[i].VendorGuid, &mFdtTableGuid2)) {
      return (UINT64)(UINTN)gST->ConfigurationTable[i].VendorTable;
    }
  }

  return 0;
}

// LZ4 legacy frame: magic 0x184C2102, then blocks of [u32 size][payload].
// A block with bit31 set is stored uncompressed.
STATIC
INTN
Lz4BlockDecode (
  IN  CONST UINT8  *Src,
  IN  UINTN         SrcLen,
  OUT UINT8        *Dst,
  IN  UINTN         DstCap
  )
{
  UINTN  ip = 0;
  UINTN  op = 0;

  while (ip < SrcLen) {
    UINT32 token = Src[ip++];
    UINTN  lit = token >> 4;

    if (lit == 15) {
      UINT8 b;
      do {
        if (ip >= SrcLen) { return -1; }
        b = Src[ip++];
        lit += b;
      } while (b == 255);
    }

    if ((ip + lit) > SrcLen || (op + lit) > DstCap) { return -1; }
    CopyMem (Dst + op, Src + ip, lit);
    ip += lit;
    op += lit;

    if (ip >= SrcLen) { break; }

    if ((ip + 2) > SrcLen) { return -1; }
    {
      UINTN offset = Src[ip] | ((UINTN)Src[ip + 1] << 8);
      ip += 2;
      if (offset == 0 || offset > op) { return -1; }

      {
        UINTN mlen = token & 0xF;
        if (mlen == 15) {
          UINT8 b;
          do {
            if (ip >= SrcLen) { return -1; }
            b = Src[ip++];
            mlen += b;
          } while (b == 255);
        }
        mlen += 4;

        if ((op + mlen) > DstCap) { return -1; }
        while (mlen-- > 0) {
          Dst[op] = Dst[op - offset];
          op++;
        }
      }
    }
  }

  return (INTN)op;
}

STATIC
UINT8 *
Lz4LegacyDecompress (
  IN  CONST UINT8  *Src,
  IN  UINTN         SrcLen,
  OUT UINTN        *OutLen
  )
{
  UINTN  ip = 0;
  UINTN  cap = 192u * 1024u * 1024u;
  UINTN  pages = EFI_SIZE_TO_PAGES (cap);
  UINT8  *out = AllocatePages (pages);
  UINTN  op = 0;

  if (out == NULL) { return NULL; }

  if (SrcLen < 4 || ReadUnaligned32 (Src) != 0x184C2102u) {
    FreePages (out, pages);
    return NULL;
  }
  ip = 4;

  while ((ip + 4) <= SrcLen) {
    UINT32 bsize = ReadUnaligned32 (Src + ip);
    ip += 4;

    if ((bsize & 0x80000000u) != 0) {
      UINTN raw = bsize & 0x7FFFFFFFu;
      if ((ip + raw) > SrcLen || (op + raw) > cap) { break; }
      CopyMem (out + op, Src + ip, raw);
      ip += raw;
      op += raw;
    } else {
      INTN got;
      if ((ip + bsize) > SrcLen || bsize == 0) { break; }
      got = Lz4BlockDecode (Src + ip, bsize, out + op, cap - op);
      if (got < 0) { break; }
      ip += bsize;
      op += (UINTN)got;
    }
  }

  if (op == 0) { FreePages (out, pages); return NULL; }
  *OutLen = op;
  return out;
}

STATIC
UINT64
ReadCells (
  IN CONST VOID  *Data,
  IN UINT32      Cells
  )
{
  if (Cells == 2) {
    return Fdt64ToCpu (ReadUnaligned64 (Data));
  }

  return Fdt32ToCpu (ReadUnaligned32 (Data));
}

#define RAM_BLOCK_SIZE  512

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} RAM_BLOCK_DEVICE_PATH;
#pragma pack()

STATIC RAM_BLOCK_DEVICE_PATH  mDevicePath = {
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, { (UINT8)sizeof (VENDOR_DEVICE_PATH), (UINT8)(sizeof (VENDOR_DEVICE_PATH) >> 8) } },
    { 0xA9C6827C, 0x1BD8, 0x410C, { 0x88, 0x5A, 0xC4, 0x65, 0x00, 0xF7, 0xD8, 0x36 } }
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

STATIC UINT8                    *mRamBase;
STATIC EFI_BLOCK_IO_MEDIA       mMedia;

STATIC
EFI_STATUS
EFIAPI
RamBlockReset (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN BOOLEAN                ExtendedVerification
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockRead (
  IN  EFI_BLOCK_IO_PROTOCOL  *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                   *Buffer
  )
{
  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (MediaId != mMedia.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if ((BufferSize % RAM_BLOCK_SIZE) != 0) {
    return EFI_BAD_BUFFER_SIZE;
  }

  if ((Lba > mMedia.LastBlock) || ((BufferSize / RAM_BLOCK_SIZE) > (mMedia.LastBlock + 1 - Lba))) {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (Buffer, mRamBase + Lba * RAM_BLOCK_SIZE, BufferSize);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockWrite (
  IN EFI_BLOCK_IO_PROTOCOL  *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                   *Buffer
  )
{
  return EFI_WRITE_PROTECTED;
}

STATIC
EFI_STATUS
EFIAPI
RamBlockFlush (
  IN EFI_BLOCK_IO_PROTOCOL  *This
  )
{
  return EFI_SUCCESS;
}

STATIC EFI_BLOCK_IO_PROTOCOL  mBlockIo = {
  EFI_BLOCK_IO_PROTOCOL_REVISION,
  &mMedia,
  RamBlockReset,
  RamBlockRead,
  RamBlockWrite,
  RamBlockFlush
};

STATIC
VOID
PublishMedia (
  IN UINT64  Start,
  IN UINT64  End
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  Handle;

  mRamBase                = (UINT8 *)(UINTN)Start;
  mMedia.MediaId          = 1;
  mMedia.RemovableMedia   = FALSE;
  mMedia.MediaPresent     = TRUE;
  mMedia.LogicalPartition = FALSE;
  mMedia.ReadOnly         = TRUE;
  mMedia.WriteCaching     = FALSE;
  mMedia.BlockSize        = RAM_BLOCK_SIZE;
  mMedia.IoAlign          = 1;
  mMedia.LastBlock        = (End - Start) / RAM_BLOCK_SIZE - 1;

  Handle = NULL;
  Status = gBS->InstallMultipleProtocolInterfaces (
                  &Handle,
                  &gEfiDevicePathProtocolGuid,
                  &mDevicePath,
                  &gEfiBlockIoProtocolGuid,
                  &mBlockIo,
                  NULL
                  );
  DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: media 0x%lx size 0x%lx %r\\n", Start, End - Start, Status));
}

STATIC
VOID
PublishInitrd (
  IN CONST VOID  *Fdt
  )
{
  INT32       Chosen;
  CONST VOID  *StartProp;
  CONST VOID  *EndProp;
  INT32       StartLength;
  INT32       EndLength;
  UINT64      Start;
  UINT64      End;

  Chosen = FdtPathOffset (Fdt, "/chosen");
  if (Chosen < 0) {
    DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: no /chosen\n"));
    return;
  }

  StartProp = FdtGetProp (Fdt, Chosen, "linux,initrd-start", &StartLength);
  EndProp   = FdtGetProp (Fdt, Chosen, "linux,initrd-end", &EndLength);
  if ((StartProp == NULL) || (EndProp == NULL) ||
      ((StartLength != 4) && (StartLength != 8)) || ((EndLength != 4) && (EndLength != 8)))
  {
    DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: no initrd in /chosen\n"));
    return;
  }

  Start = ReadCells (StartProp, StartLength / 4);
  End   = ReadCells (EndProp, EndLength / 4);

  // miro: the initrd handed over by ABL may be an LZ4 legacy frame.
  if ((Start != 0) && (End > (Start + 8)) &&
      (ReadUnaligned32 ((CONST VOID *)(UINTN)Start) == 0x184C2102u))
  {
    UINTN  DecLen = 0;
    UINT8  *Dec   = Lz4LegacyDecompress ((CONST UINT8 *)(UINTN)Start,
                                         (UINTN)(End - Start), &DecLen);
    if (Dec != NULL) {
      Start = (UINT64)(UINTN)Dec;
      End   = Start + DecLen;
      DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: lz4 -> 0x%lx bytes\n", DecLen));
    }
  }
  if ((End <= Start) || (((End - Start) % RAM_BLOCK_SIZE) != 0)) {
    DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: initrd 0x%lx-0x%lx is not a whole number of sectors\n", Start, End));
    return;
  }

  PublishMedia (Start, End);
}

EFI_STATUS
EFIAPI
UniXNURamDiskDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_HOB_GUID_TYPE  *Hob;
  UINT64             Dtb;

  Dtb = 0;
  (VOID)MiroKernelPayload;   // kept for the kernel-payload variant
  (VOID)ReadEmbeddedPayload;   // kept for diagnostics

  Hob = GetFirstGuidHob (&mEntryArgHobGuid);
  if ((Hob != NULL) && (GET_GUID_HOB_DATA_SIZE (Hob) >= sizeof (UINT64))) {
    Dtb = ReadUnaligned64 ((CONST UINT64 *)GET_GUID_HOB_DATA (Hob));
    if ((Dtb == 0) || ((Dtb & 3) != 0) || (FdtCheckHeader ((VOID *)(UINTN)Dtb) != 0)) {
      Dtb = 0;
    }
  }

  if (Dtb == 0) {
    Dtb = GetDtbFromConfigTable ();
    if ((Dtb == 0) || ((Dtb & 3) != 0) || (FdtCheckHeader ((VOID *)(UINTN)Dtb) != 0)) {
      DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: no usable device tree\n"));
      return EFI_SUCCESS;
    }
  }

  DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: device tree at 0x%lx, %u bytes\n", Dtb, (UINT32)FdtTotalSize ((VOID *)(UINTN)Dtb)));

  {
    UINT8  *Payload = NULL;
    UINTN  PayloadLen = 0;

    {
      // miro: BootShim publishes the appended payload at 0xA7400000:
      //   [0] magic "MIRO", [1] payload address, [2] payload length.
      volatile UINT64  *Handoff = (volatile UINT64 *)(UINTN)0xa7400000;

      if (((UINT32)Handoff[0] == 0x4F52494Du) && (Handoff[1] != 0) && (Handoff[2] > 8)) {
        Payload    = (UINT8 *)(UINTN)Handoff[1];
        PayloadLen = (UINTN)Handoff[2];
        DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: appended payload 0x%lx bytes at 0x%lx\n",
                (UINT64)PayloadLen, Handoff[1]));
      } else {
        // miro test mode: no external payload -> publish nothing, so a visible
        // menu proves the BootShim handoff works.
        Payload    = NULL;
        PayloadLen = 0;
      }
    }

    if (Payload != NULL) {
      UINT64 PStart = (UINT64)(UINTN)Payload;
      UINT64 PEnd   = PStart + PayloadLen;

      if ((PayloadLen > 8) &&
          (ReadUnaligned32 (Payload) == 0x184C2102u))
      {
        UINTN  DecLen = 0;
        UINT8  *Dec   = Lz4LegacyDecompress (Payload, PayloadLen, &DecLen);
        if (Dec != NULL) {
          PStart = (UINT64)(UINTN)Dec;
          PEnd   = PStart + DecLen;

          //
          // miro: a partitioned image (FAT32 with an MBR) must be published
          // from the partition start, because FatDxe wants the filesystem at
          // offset zero.
          //
          if ((DecLen > 512) && (Dec[510] == 0x55) && (Dec[511] == 0xAA)) {
            UINT32  Lba  = ReadUnaligned32 ((CONST UINT32 *)(Dec + 446 + 8));
            UINT32  Secs = ReadUnaligned32 ((CONST UINT32 *)(Dec + 446 + 12));
            if ((Lba != 0) && ((UINT64)Lba * 512 < DecLen) && (Secs != 0)) {
              PStart += (UINT64)Lba * 512;
              PEnd    = PStart + (UINT64)Secs * 512;
              DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: partition at LBA 0x%x, 0x%x sectors\n",
                      Lba, Secs));
            }
          }
          DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: embedded lz4 -> 0x%lx bytes\n", DecLen));
        }
      } else {
        DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: raw payload 0x%lx bytes\n", PayloadLen));

        //
        // miro: a partitioned image (FAT32 with an MBR) must be published from
        // the partition start, because FatDxe wants the filesystem at offset 0.
        //
        if ((PayloadLen > 512) && (Payload[510] == 0x55) && (Payload[511] == 0xAA)) {
          UINT32  Lba  = ReadUnaligned32 ((CONST UINT32 *)(Payload + 446 + 8));
          UINT32  Secs = ReadUnaligned32 ((CONST UINT32 *)(Payload + 446 + 12));
          if ((Lba != 0) && ((UINT64)Lba * 512 < PayloadLen) && (Secs != 0)) {
            PStart += (UINT64)Lba * 512;
            PEnd    = PStart + (UINT64)Secs * 512;
            DEBUG ((DEBUG_ERROR, "UNIXNURAMDISK: raw partition LBA 0x%x, 0x%x sectors\n",
                    Lba, Secs));
          }
        }
      }

      {
        volatile UINT64  *Diag = (volatile UINT64 *)(UINTN)0xa7400010;
        Diag[0] = 0x5256444Du;                 // "MDVR"
        Diag[1] = (UINT64)PayloadLen;
        Diag[2] = PEnd - PStart;
        Diag[3] = 1;                           // 1 = publishing
      }
      PublishMedia (PStart, PEnd);
      ((volatile UINT64 *)(UINTN)0xa7400010)[3] = 2;   // 2 = published
      return EFI_SUCCESS;
    }
  }

  PublishInitrd ((VOID *)(UINTN)Dtb);
  return EFI_SUCCESS;
}
