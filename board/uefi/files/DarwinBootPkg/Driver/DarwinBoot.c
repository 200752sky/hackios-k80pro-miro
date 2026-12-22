// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Uefi.h>
#include <Guid/FileInfo.h>
#include <Library/BaseLib.h>
#include <Library/DevicePathLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiLib.h>
#include <Protocol/UniXNULoader.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/BlockIo.h>
#include "BootArgs.h"
#include "BootVideo.h"
#include "PackedRamdisk.h"
#include "WindowSize.h"

#define WINDOW_SIZE  SIZE_256MB
#define BLOCK_SIZE   SIZE_2MB
#define MAX_SEGMENTS 64

typedef struct {
  UINT64  Address;
  UINT64  Size;
  UINT64  FileOffset;
  UINT64  FileSize;
  UINT32  Protection;
} SEGMENT;

typedef struct {
  SEGMENT  Segments[MAX_SEGMENTS];
  UINTN    Count;
  UINT64   Base;
  UINT64   End;
  UINT64   Entry;
} KERNEL;

STATIC EFI_HANDLE  mImage;
STATIC UINT32  mMiroPartCount;
STATIC UINT32  mMiroGptStatus;
STATIC UINT64  mMiroBlockPa;
STATIC UINT32  mMiroBlkTotal;
STATIC UINT32  mMiroBlkDisks;
STATIC UINT32  mMiroImages;
STATIC UINT32  mMiroUfsDriverLoaded;
STATIC UINT32  mMiroVendorDrivers;
UINT64 EFIAPI DarwinCurrentEl (VOID);
VOID EFIAPI DarwinEnter (UINT64 Args, UINT64 Entry, UINT64 Memory, UINT64 Size, UINT64 VideoBase, UINT64 VideoBytes);

#define READ_SYSREG(Name)  ({ UINT64 Value_; __asm__ volatile ("mrs %0, " #Name : "=r" (Value_)); Value_; })

STATIC UINT32 U32 (CONST VOID *P) { return ReadUnaligned32 ((CONST UINT32 *)P); }
STATIC UINT64 U64 (CONST VOID *P) { return ReadUnaligned64 ((CONST UINT64 *)P); }

STATIC
EFI_STATUS
ReadBootVideo (UINT64 Video[6])
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL           *Gop;
  EFI_STATUS                            Status;

  ZeroMem (Video, 6 * sizeof (*Video));
  Status = gBS->HandleProtocol (gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid, (VOID **)&Gop);
  if (EFI_ERROR (Status)) {
    Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  }
  if (Status == EFI_NOT_FOUND) { return EFI_SUCCESS; }
  if (EFI_ERROR (Status)) { return Status; }
  //
  // miro: the firmware GOP reports 1200x2670 with rowbytes 4800, but the panel
  // scans 1440 px per line (a readout drawn at a 1440-pixel pitch is clean while
  // the same content at 1200 smears into ~6 repeated copies). Overriding the
  // geometry to 1440x3200 @ 5760 made XNU draw no console output at all, so the
  // override is intentionally NOT applied: keeping the GOP values is the state
  // where the kernel demonstrably boots and prints. See HANDOVER.md.
  //
  Status = DarwinBootVideoFromGop (Gop, Video);
  //
  // miro: keep the GOP width and rowbytes (XNU's video console only initialises
  // with those) but report a taller buffer. XNU maps v_height * v_rowbytes of
  // the framebuffer, and BootProgress draws with the panel's real 1440-pixel
  // pitch, which needs 2670 * 5760 = 15.38 MB while 1200x2670 @ 4800 maps only
  // 12.8 MB - writing past that mapping faults and the kernel dies before it can
  // print anything. 1200x3200 @ 4800 maps 15.36 MB, which covers every row the
  // renderer can reach.
  //
  if (!EFI_ERROR (Status)) {
    Video[4] = 3200;
  }
  return Status;
}

STATIC
EFI_STATUS
ReadFile (
  EFI_FILE_PROTOCOL *Root,
  CONST CHAR16      *Path,
  UINTN             Limit,
  VOID              **Data,
  UINTN             *Size
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL  *File;
  EFI_FILE_INFO      *Info;
  UINTN              InfoSize;
  UINTN              Actual;

  *Data = NULL;
  *Size = 0;
  Status = Root->Open (Root, &File, (CHAR16 *)Path, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR (Status)) { return Status; }
  Info = NULL;
  InfoSize = 0;
  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) { goto Done; }
  Info = AllocatePool (InfoSize);
  if (Info == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  Status = File->GetInfo (File, &gEfiFileInfoGuid, &InfoSize, Info);
  if (EFI_ERROR (Status)) { goto Done; }
  if ((Info->Attribute & EFI_FILE_DIRECTORY) || (Info->FileSize == 0) || (Info->FileSize > Limit)) {
    Print (L"DARWINBOOT: %s attr %lx size %lu limit %lu\n", Path, (UINT64)Info->Attribute, (UINT64)Info->FileSize, (UINT64)Limit);
    Status = EFI_BAD_BUFFER_SIZE;
    goto Done;
  }
  *Size = (UINTN)Info->FileSize;
  *Data = AllocatePool (*Size);
  if (*Data == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  Actual = *Size;
  Status = File->Read (File, &Actual, *Data);
  if (!EFI_ERROR (Status) && (Actual != *Size)) { Status = EFI_DEVICE_ERROR; }
Done:
  if (Info != NULL) { FreePool (Info); }
  File->Close (File);
  if (EFI_ERROR (Status) && (*Data != NULL)) { FreePool (*Data); *Data = NULL; }
  return Status;
}

//
// A kernel collection (MH_FILESET) keeps every kext in one file. Its root image's segments already
// cover all of them - each entry's segments are views into the same bytes - so the loader maps the
// root exactly as it maps a single kernel, and only needs the entry point from com.apple.kernel.
// What a collection adds is the chained fixups that iBoot would have applied: the rebases have to
// be resolved, and the authenticating ones signed with the keys the kernel will run with.
//
#define LC_SEGMENT_64_COMMAND      0x19
#define LC_CHAINED_FIXUPS_COMMAND  0x80000034
#define LC_FILESET_ENTRY_COMMAND   0x80000035
#define FIXUP_FORMAT_ARM64E        7
#define FIXUP_FORMAT_CACHE64       8
#define FIXUP_PAGE_LAST            0xffff
#define FIXUP_PAGE_MULTI           0x8000

//
// The PAC keys the kernel runs with, identical to the words osfmk/arm64/start.s now stores in
// native_pac_keys with its ready flag set. A shared fixed set is what makes loader-side signing
// possible at all: the port otherwise derives fresh keys per boot, and nothing outside the kernel
// could ever match them.
//
STATIC CONST UINT64 mPacKeys[8] = {
  0x0123456789abcdefULL, 0xfedcba9876543210ULL,   // IA
  0x1111111111111111ULL, 0x2222222222222222ULL,   // IB
  0x3333333333333333ULL, 0x4444444444444444ULL,   // DA
  0x5555555555555555ULL, 0x6666666666666666ULL,   // DB
};

STATIC
VOID
ProgramPacKeys (VOID)
{
  __asm__ volatile (
    "ldr x0, [%0, #0]\n\t.inst 0xd5182100\n\t"     // APIAKeyLo_EL1
    "ldr x0, [%0, #8]\n\t.inst 0xd5182120\n\t"     // APIAKeyHi_EL1
    "ldr x0, [%0, #16]\n\t.inst 0xd5182140\n\t"    // APIBKeyLo_EL1
    "ldr x0, [%0, #24]\n\t.inst 0xd5182160\n\t"    // APIBKeyHi_EL1
    "ldr x0, [%0, #32]\n\t.inst 0xd5182200\n\t"    // APDAKeyLo_EL1
    "ldr x0, [%0, #40]\n\t.inst 0xd5182220\n\t"    // APDAKeyHi_EL1
    "ldr x0, [%0, #48]\n\t.inst 0xd5182240\n\t"    // APDBKeyLo_EL1
    "ldr x0, [%0, #56]\n\t.inst 0xd5182260\n\t"    // APDBKeyHi_EL1
    "isb"
    : : "r" (mPacKeys) : "x0", "memory");
}

//
// pacia/pacib/pacda/pacdb x0, x1 as .inst words: the driver is built for a plain AArch64 target,
// where the assembler rejects the named instructions.
//
//
// Pointer authentication is disabled in the firmware (SCTLR_EL1.EnIA/EnIB/EnDA/EnDB clear), so
// pacia/pacda are NOPs and a "signed" fixup would come out as a plain pointer. Turn the four enables
// on for the duration of the fixup pass and put SCTLR back afterwards; the kernel programs its own.
//
STATIC UINT64 mSctlrSaved;

STATIC
VOID
EnablePointerAuth (VOID)
{
  __asm__ volatile ("mrs %0, sctlr_el1" : "=r" (mSctlrSaved));
  __asm__ volatile ("msr sctlr_el1, %0\n\tisb" : : "r" (mSctlrSaved | 0xf0000000ULL) : "memory");
}

STATIC
VOID
RestorePointerAuth (VOID)
{
  __asm__ volatile ("msr sctlr_el1, %0\n\tisb" : : "r" (mSctlrSaved) : "memory");
}

//
// Kept for the day this port can sign again (see the fixup comment below); the kernel currently
// runs with pointer authentication off, so nothing calls it.
//
STATIC
UINT64
__attribute__((unused))
SignPointer (UINT64 Pointer, UINT64 Modifier, UINT32 Key)
{
  register UINT64 Value __asm__ ("x0") = Pointer;
  register UINT64 Diversifier __asm__ ("x1") = Modifier;

  switch (Key) {
  case 0: __asm__ volatile (".inst 0xdac10020" : "+r" (Value) : "r" (Diversifier)); break;
  case 1: __asm__ volatile (".inst 0xdac10420" : "+r" (Value) : "r" (Diversifier)); break;
  case 2: __asm__ volatile (".inst 0xdac10820" : "+r" (Value) : "r" (Diversifier)); break;
  default: __asm__ volatile (".inst 0xdac10c20" : "+r" (Value) : "r" (Diversifier)); break;
  }
  return Value;
}

STATIC
UINTN
VaToFile (KERNEL *Kernel, UINT64 Address)
{
  UINTN  Index;

  for (Index = 0; Index < Kernel->Count; Index++) {
    if ((Address >= Kernel->Segments[Index].Address) &&
        (Address - Kernel->Segments[Index].Address < Kernel->Segments[Index].FileSize)) {
      return (UINTN)(Kernel->Segments[Index].FileOffset + (Address - Kernel->Segments[Index].Address));
    }
  }
  return (UINTN)-1;
}

//
// Resolve the collection's chained fixups in place. Every resolved value is an absolute address
// because the kernel is mapped at its link address, so an unauthenticated rebase is simply
// base + target. An authenticating rebase also carries the key and the diversity the call site will
// authenticate with, and is signed here with the keys above.
//
STATIC
EFI_STATUS
ApplyFixups (CONST UINT8 *Data, UINTN Size, KERNEL *Kernel, UINTN Address)
{
  /* miro plan A: leave chained fixups in place so XNU kernel_collection_slide()
     performs the rebase and PAC signing with the keys the kernel runs with. */
  return EFI_SUCCESS;
  UINTN   Offset;
  UINTN   End;
  UINTN   Index;
  UINTN   Page;
  UINTN   Segment;
  UINTN   Starts;
  UINTN   Info;
  UINTN   File;
  UINT32  Count;
  UINT32  Command;
  UINT32  Length;
  UINT32  DataOffset;
  UINT32  SegmentCount;
  UINT32  Relative;
  UINT16  Format;
  UINT16  PageSize;
  UINT16  Pages;
  UINT16  Start;
  UINT64  SegmentOffset;
  UINT64  Site;
  UINT64  Raw;
  UINT64  Value;
  UINT64  Target;
  UINT64  Step;
  UINT64  Diversity;
  UINT32  Key;

  Offset = 32;
  Count = U32 (Data + 16);
  End = 32 + U32 (Data + 20);
  for (Index = 0; Index < Count; Index++) {
    if (End - Offset < 8) { return EFI_LOAD_ERROR; }
    Command = U32 (Data + Offset);
    Length = U32 (Data + Offset + 4);
    if ((Length < 8) || (Length > End - Offset)) { return EFI_LOAD_ERROR; }
    if (Command != LC_CHAINED_FIXUPS_COMMAND) { Offset += Length; continue; }
    DataOffset = U32 (Data + Offset + 8);
    EnablePointerAuth ();
    ProgramPacKeys ();
    if ((DataOffset + 28 > Size) || (U32 (Data + DataOffset) != 0)) { return EFI_LOAD_ERROR; }
    Starts = DataOffset + U32 (Data + DataOffset + 4);
    if (U32 (Data + DataOffset + 16) != 0) { return EFI_UNSUPPORTED; }   // imports unsupported
    if (Starts + 4 > Size) { return EFI_LOAD_ERROR; }
    SegmentCount = U32 (Data + Starts);
    for (Segment = 0; Segment < SegmentCount; Segment++) {
      Relative = U32 (Data + Starts + 4 + 4 * Segment);
      if (Relative == 0) { continue; }
      Info = Starts + Relative;
      if (Info + 22 > Size) { return EFI_LOAD_ERROR; }
      PageSize = (UINT16)U32 (Data + Info + 4);
      Format = (UINT16)U32 (Data + Info + 6);
      SegmentOffset = U64 (Data + Info + 8);
      Pages = (UINT16)U32 (Data + Info + 20);
      if (Info + 22 + 2 * (UINTN)Pages > Size) { return EFI_LOAD_ERROR; }
      for (Page = 0; Page < Pages; Page++) {
        Start = (UINT16)U32 (Data + Info + 22 + 2 * Page);
        if (Start == FIXUP_PAGE_LAST) { continue; }
        if (Start & FIXUP_PAGE_MULTI) { return EFI_UNSUPPORTED; }
        Site = Kernel->Base + SegmentOffset + Page * (UINTN)PageSize + Start;
        for (;;) {
          if ((Site < Kernel->Base) || (Site - Kernel->Base >= Size)) { return EFI_LOAD_ERROR; }
          File = VaToFile (Kernel, Site);
          if (File == (UINTN)-1) { return EFI_LOAD_ERROR; }
          Raw = U64 (Data + File);
          if (Format == FIXUP_FORMAT_CACHE64) {
            Target = Kernel->Base + (Raw & 0x3fffffffULL);
            Step = (Raw >> 51) & 0xfffULL;
            if ((Raw >> 63) != 0) {
              Key = (UINT32)((Raw >> 49) & 3);
              Diversity = (Raw >> 32) & 0xffffULL;
              if (((Raw >> 48) & 1) != 0) { Diversity = Site; }
              //
              // The kernel runs with pointer authentication disabled (see pac_asm.h), so an
              // authenticating fixup is stored as a plain pointer as well.
              //
              (VOID)Key;
              (VOID)Diversity;
              Value = Target;
            } else {
              Value = Target;
            }
          } else if (Format == FIXUP_FORMAT_ARM64E) {
            Step = (Raw >> 51) & 0x7ffULL;
            if ((Raw >> 63) != 0) {
              Target = Kernel->Base + (Raw & 0xffffffffULL);
              Key = (UINT32)((Raw >> 49) & 3);
              Diversity = (Raw >> 32) & 0xffffULL;
              if (((Raw >> 48) & 1) != 0) { Diversity = Site; }
              //
              // The kernel runs with pointer authentication disabled (see pac_asm.h), so an
              // authenticating fixup is stored as a plain pointer as well.
              //
              (VOID)Key;
              (VOID)Diversity;
              Value = Target;
            } else {
              Target = (Raw & 0x7ffffffffffULL) | (((Raw >> 43) & 0xffULL) << 56);
              Value = Kernel->Base + Target;
            }
          } else {
            return EFI_UNSUPPORTED;
          }
          WriteUnaligned64 ((UINT64 *)(UINTN)(Address + (Site - Kernel->Base)), Value);
          if (Step == 0) { break; }
          Site += Step * 4;
        }
      }
    }
    RestorePointerAuth ();
    return EFI_SUCCESS;
  }
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
ParseKernel (CONST UINT8 *Data, UINTN Size, KERNEL *Kernel)
{
  UINTN    Offset;
  UINTN    End;
  UINTN    Index;
  UINTN    Other;
  UINT32   Count;
  UINT32   Command;
  UINT32   Length;
  SEGMENT  *Segment;
  BOOLEAN  HasEntry;
  BOOLEAN  Executable;
  UINT32   FileType;
  UINT32   NameOffset;
  UINTN    KernelEntry;
  UINTN    EntryOffset;
  UINTN    EntryEnd;

  if ((Size < 32) || (U32 (Data) != 0xfeedfacf) || (U32 (Data + 4) != 0x100000c)) {
    return EFI_UNSUPPORTED;
  }
  //
  // MH_EXECUTE is one kernel, whose subtype has to be 0. MH_FILESET is a collection: its root
  // segments already cover every entry, so only the entry point has to be looked up.
  //
  FileType = U32 (Data + 12);
  if (FileType == 2) {
    //
    // miro: an arm64e kernel keeps CPU_TYPE_ARM64 but carries CPU_SUBTYPE_ARM64E (2) with the
    // ABI64 capability bits in the top byte. Accept both plain arm64 (0) and arm64e (2).
    //
    UINT32 CpuSubType = U32 (Data + 8) & 0x00ffffffu;
    if ((CpuSubType != 0) && (CpuSubType != 2)) { return EFI_UNSUPPORTED; }
  } else if (FileType != 12) {
    return EFI_UNSUPPORTED;
  }
  if (U32 (Data + 20) > Size - 32) { return EFI_LOAD_ERROR; }
  ZeroMem (Kernel, sizeof (*Kernel));
  Count = U32 (Data + 16);
  End = 32 + U32 (Data + 20);
  Offset = 32;
  HasEntry = FALSE;
  for (Index = 0; Index < Count; Index++) {
    if (End - Offset < 8) { return EFI_LOAD_ERROR; }
    Command = U32 (Data + Offset);
    Length = U32 (Data + Offset + 4);
    if ((Length < 8) || (Length & 7) || (Length > End - Offset)) { return EFI_LOAD_ERROR; }
    if (Command == 0x19) {
      if ((Length < 72) || (U32 (Data + Offset + 64) > (Length - 72) / 80) ||
          (Kernel->Count == MAX_SEGMENTS)) { return EFI_LOAD_ERROR; }
      if (U64 (Data + Offset + 32) != 0) {
        Segment = &Kernel->Segments[Kernel->Count++];
        Segment->Address = U64 (Data + Offset + 24);
        Segment->Size = U64 (Data + Offset + 32);
        Segment->FileOffset = U64 (Data + Offset + 40);
        Segment->FileSize = U64 (Data + Offset + 48);
        Segment->Protection = U32 (Data + Offset + 60);
        if ((Segment->Size > WINDOW_SIZE) || (Segment->Address > MAX_UINT64 - Segment->Size) ||
            (Segment->FileSize > Segment->Size) || (Segment->FileOffset > Size) ||
            (Segment->FileSize > Size - Segment->FileOffset)) { return EFI_LOAD_ERROR; }
      }
    } else if ((Command == LC_FILESET_ENTRY_COMMAND) && (FileType == 12)) {
      NameOffset = U32 (Data + Offset + 24);
      if ((NameOffset < Length) &&
          (CompareMem (Data + Offset + NameOffset, "com.apple.kernel", sizeof ("com.apple.kernel")) == 0)) {
        KernelEntry = U64 (Data + Offset + 16);
      }
    } else if ((Command == 5) && (FileType == 2)) {
      if (HasEntry || (Length != 288) || (U32 (Data + Offset + 8) != 6) ||
          (U32 (Data + Offset + 12) != 68)) { return EFI_LOAD_ERROR; }
      Kernel->Entry = U64 (Data + Offset + 272);
      HasEntry = TRUE;
    }
    Offset += Length;
  }
  if (FileType == 12) {
    if (KernelEntry == 0) { return EFI_LOAD_ERROR; }
    HasEntry = FALSE;
    if ((KernelEntry + 32 > Size) || (U32 (Data + KernelEntry) != 0xfeedfacf)) { return EFI_LOAD_ERROR; }
    EntryOffset = KernelEntry + 32;
    EntryEnd = EntryOffset + U32 (Data + KernelEntry + 20);
    if ((EntryEnd > Size) || (U32 (Data + KernelEntry + 16) == 0)) { return EFI_LOAD_ERROR; }
    for (Index = 0; Index < U32 (Data + KernelEntry + 16); Index++) {
      if (EntryEnd - EntryOffset < 8) { return EFI_LOAD_ERROR; }
      Command = U32 (Data + EntryOffset);
      Length = U32 (Data + EntryOffset + 4);
      if ((Length < 8) || (Length & 7) || (Length > EntryEnd - EntryOffset)) { return EFI_LOAD_ERROR; }
      if ((Command == 5) && (Length == 288) && (U32 (Data + EntryOffset + 8) == 6)) {
        Kernel->Entry = U64 (Data + EntryOffset + 272);
        HasEntry = TRUE;
      }
      EntryOffset += Length;
    }
    if (!HasEntry) { return EFI_LOAD_ERROR; }
  }
  if ((Offset != End) || !HasEntry || (Kernel->Count == 0)) { return EFI_LOAD_ERROR; }
  Kernel->Base = MAX_UINT64;
  Executable = FALSE;
  for (Index = 0; Index < Kernel->Count; Index++) {
    Segment = &Kernel->Segments[Index];
    Kernel->Base = MIN (Kernel->Base, Segment->Address);
    Kernel->End = MAX (Kernel->End, Segment->Address + Segment->Size);
    if ((Kernel->Entry >= Segment->Address) && (Kernel->Entry - Segment->Address < Segment->FileSize) &&
        ((Segment->Protection & 4) != 0)) { Executable = TRUE; }
    for (Other = 0; Other < Index; Other++) {
      if ((Segment->Address < Kernel->Segments[Other].Address + Kernel->Segments[Other].Size) &&
          (Kernel->Segments[Other].Address < Segment->Address + Segment->Size)) { return EFI_LOAD_ERROR; }
    }
  }
  if (!Executable || (Kernel->Entry & 3) || (Kernel->Base & EFI_PAGE_MASK) ||
      (Kernel->Base > MAX_UINT64 - WINDOW_SIZE) ||
      (Kernel->End - Kernel->Base > WINDOW_SIZE - SIZE_2MB)) { return EFI_LOAD_ERROR; }
  return EFI_SUCCESS;
}

STATIC
BOOLEAN
AdtNode (CONST UINT8 *Data, UINTN Size, UINTN *Offset, UINTN Depth, UINTN ParentPath, UINTN *RamdiskOffset, UINTN *Ramdisk1Offset, UINTN *TrustCacheOffset, UINTN *AddonOffset, UINT64 *WindowSize, BOOLEAN *KeepPacked)
{
  UINT32 Properties;
  UINT32 Children;
  UINT32 Length;
  UINTN  Index;
  UINTN  Path;
  UINTN  Candidate;
  UINTN  Ramdisk1Candidate;
  UINTN  TrustCandidate;
  UINTN  AddonCandidate;
  UINTN  MemoryCandidate;
  CONST UINT8 *Name;
  UINTN  NameLength;

  Name = NULL;
  NameLength = 0;
  Candidate = MAX_UINTN;
  Ramdisk1Candidate = MAX_UINTN;
  TrustCandidate = MAX_UINTN;
  AddonCandidate = MAX_UINTN;
  MemoryCandidate = MAX_UINTN;
  if ((Depth > 64) || (Size - *Offset < 8)) { return FALSE; }
  Properties = U32 (Data + *Offset);
  Children = U32 (Data + *Offset + 4);
  *Offset += 8;
  if (Properties > (Size - *Offset) / 36) { return FALSE; }
  for (Index = 0; Index < Properties; Index++) {
    if (Size - *Offset < 36) { return FALSE; }
    if (ScanMem8 (Data + *Offset, 32, 0) == NULL) { return FALSE; }
    Length = U32 (Data + *Offset + 32);
    *Offset += 36;
    if (Length > Size - *Offset) { return FALSE; }
    if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "name") == 0) {
      if (Name != NULL) { return FALSE; }
      Name = Data + *Offset;
      NameLength = Length;
    }
    if ((AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "RAMDisk") == 0) ||
        (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "PackedRAMDisk") == 0)) {
      if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "PackedRAMDisk") == 0) {
        if (*KeepPacked) { return FALSE; }
        *KeepPacked = TRUE;
      }
      if ((Candidate != MAX_UINTN) || (Length != 16)) { return FALSE; }
      Candidate = *Offset;
    }
    if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "RAMDisk1") == 0) {
      if ((Ramdisk1Candidate != MAX_UINTN) || (Length != 16)) { return FALSE; }
      Ramdisk1Candidate = *Offset;
    }
    if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "TrustCache") == 0) {
      if ((TrustCandidate != MAX_UINTN) || (Length != 16)) { return FALSE; }
      TrustCandidate = *Offset;
    }
    if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "GpuAddon") == 0) {
      if ((AddonCandidate != MAX_UINTN) || (Length != 16)) { return FALSE; }
      AddonCandidate = *Offset;
    }
    if (AsciiStrCmp ((CONST CHAR8 *)(Data + *Offset - 36), "darwinboot-memory-size") == 0) {
      if ((MemoryCandidate != MAX_UINTN) || (Length != 8)) { return FALSE; }
      MemoryCandidate = *Offset;
    }
    *Offset += Length;
    if (ALIGN_VALUE (*Offset, 4) > Size) { return FALSE; }
    *Offset = ALIGN_VALUE (*Offset, 4);
  }
  Path = 3;
  if (Depth == 0) { Path = 0; }
  if ((Depth == 1) && (ParentPath == 0) && (NameLength == 7) && (CompareMem (Name, "chosen", 7) == 0)) { Path = 1; }
  if ((Depth == 2) && (ParentPath == 1) && (NameLength == 11) && (CompareMem (Name, "memory-map", 11) == 0)) { Path = 2; }
  if ((Path == 2) && (Candidate != MAX_UINTN)) {
    if (*RamdiskOffset != MAX_UINTN) { return FALSE; }
    *RamdiskOffset = Candidate;
  }
  if ((Path == 2) && (Ramdisk1Candidate != MAX_UINTN)) {
    if (*Ramdisk1Offset != MAX_UINTN) { return FALSE; }
    *Ramdisk1Offset = Ramdisk1Candidate;
  }
  if ((Path == 2) && (TrustCandidate != MAX_UINTN)) {
    if (*TrustCacheOffset != MAX_UINTN) { return FALSE; }
    *TrustCacheOffset = TrustCandidate;
  }
  if ((Path == 2) && (AddonCandidate != MAX_UINTN)) {
    if (*AddonOffset != MAX_UINTN) { return FALSE; }
    *AddonOffset = AddonCandidate;
  }
  if (MemoryCandidate != MAX_UINTN) {
    if ((Path != 1) || (*WindowSize != 0)) { return FALSE; }
    *WindowSize = U64 (Data + MemoryCandidate);
    if (!DarwinWindowSizeValid (*WindowSize)) { return FALSE; }
  }
  if (Children > (Size - *Offset) / 8) { return FALSE; }
  for (Index = 0; Index < Children; Index++) {
    if (!AdtNode (Data, Size, Offset, Depth + 1, Path, RamdiskOffset, Ramdisk1Offset, TrustCacheOffset, AddonOffset, WindowSize, KeepPacked)) { return FALSE; }
  }
  return TRUE;
}

STATIC
BOOLEAN
ValidTrustCaches (CONST UINT8 *Data, UINTN Size)
{
  UINTN Count;
  UINTN Index;
  UINTN Start;
  UINTN End;
  UINTN Entries;
  UINTN Entry;

  if (Size < 8) { return FALSE; }
  Count = U32 (Data);
  if ((Count == 0) || (Count > 128) || (Count > (Size - 4) / 4)) { return FALSE; }
  for (Index = 0; Index < Count; Index++) {
    Start = U32 (Data + 4 + Index * 4);
    End = (Index + 1 < Count) ? U32 (Data + 8 + Index * 4) : Size;
    if ((Start < 4 + Count * 4) || (Start & 3) || (End > Size) ||
        (End < Start) || (End - Start < 24) || (U32 (Data + Start) != 2)) { return FALSE; }
    Entries = U32 (Data + Start + 20);
    if ((Entries > (End - Start - 24) / 24) || (End - Start != 24 + Entries * 24)) { return FALSE; }
    for (Entry = 0; Entry < Entries; Entry++) {
      CONST UINT8 *Hash = Data + Start + 24 + Entry * 24;
      if ((Hash[20] < 1) || (Hash[20] > 4) ||
          ((Entry != 0) && (CompareMem (Hash - 24, Hash, 20) >= 0))) { return FALSE; }
    }
  }
  return TRUE;
}

STATIC
EFI_STATUS
GetMap (EFI_MEMORY_DESCRIPTOR **Map, UINTN *Capacity, UINTN *Size, UINTN *Key, UINTN *Stride)
{
  EFI_STATUS Status;
  UINT32     Version;
  UINTN      Attempt;

  for (Attempt = 0; Attempt < 3; Attempt++) {
    *Size = *Capacity;
    Status = gBS->GetMemoryMap (Size, *Map, Key, Stride, &Version);
    if (Status != EFI_BUFFER_TOO_SMALL) { return Status; }
    if (*Map != NULL) { FreePool (*Map); }
    *Capacity = *Size + 32 * sizeof (EFI_MEMORY_DESCRIPTOR);
    *Map = AllocatePool (*Capacity);
    if (*Map == NULL) { return EFI_OUT_OF_RESOURCES; }
  }
  return EFI_OUT_OF_RESOURCES;
}

// End of the run of EfiConventionalMemory that begins at Start: the UEFI map often lists physically
// adjacent free ranges as separate descriptors, so extend over every descriptor that continues the run.
STATIC
UINT64
RunEnd (EFI_MEMORY_DESCRIPTOR *Map, UINTN Size, UINTN Stride, UINT64 Start, UINT64 End)
{
  EFI_MEMORY_DESCRIPTOR *Descriptor;
  UINTN                 Offset;
  BOOLEAN               Extended;

  do {
    Extended = FALSE;
    for (Offset = 0; Offset + Stride <= Size; Offset += Stride) {
      Descriptor = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);
      if ((Descriptor->Type == EfiConventionalMemory) && (Descriptor->PhysicalStart == End) &&
          (Descriptor->NumberOfPages != 0) && (Descriptor->NumberOfPages < (MAX_UINT64 - End) / EFI_PAGE_SIZE)) {
        End += EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages);
        Extended = TRUE;
      }
    }
  } while (Extended);
  (VOID)Start;
  return End;
}

// Large diagnostic text straight into the GOP framebuffer: the UEFI text console font is too small to
// photograph. 5x12 glyphs from DiagFont.h scaled 4x, white on a black box; wraps at the right edge.
#include "DiagFont.h"



// miro: fill the whole framebuffer with a colour; the colour identifies the stage.
STATIC
VOID
MiroTrace (
  IN UINTN  Stage
  )
{
  volatile UINT32  *Fb = (volatile UINT32 *)(UINTN)0xFC800000;
  static CONST UINT32  Palette[] = {
    0x00808080, 0x00800000, 0x00008080, 0x00008000, 0x00808000,
    0x00800080, 0x0000FFFF, 0x00FF0000, 0x00000000, 0x00FF00FF,
    0x00FFFFFF, 0x00FFFF00
  };
  UINTN            i;
  UINT32           Bgra = Palette[(Stage < 12) ? Stage : 0];

  for (i = 0; i < (UINTN)1440 * 3200; i++) {
    Fb[i] = Bgra;
  }
}

// miro: geometry readout + calibration squares were instruments for measuring
// the panel pitch; set to 1 to bring them back for display debugging.
#define MIRO_DIAG_OVERLAY 0

// miro: the pitch the firmware UI already draws correctly with.
enum { kDiagPitch = 1440 };

STATIC CONST UINT64 mDiagFont[] = GLYPH_FONT;

//
// miro: the xnuloader return contract (osfmk/arm64/loader_return.c). The kernel carries a "XNULDRST"
// slot that a loader patches with the physical address of a return stub; when the kernel hands control
// back (a checkpoint, a panIC, or the loader_return_after timer) the stub below restores the firmware's
// translation regime -- captured by DarwinSaveLoaderCtx before the branch -- and the firmware prints
// whatever the kernel had logged. This is the only way the kernel's log can be read on this phone,
// which has no serial port and a panel the kernel does not drive yet.
//
STATIC VOID DiagDraw (CONST CHAR16 *Text, UINTN Row);   // defined below, after the font
// miro: large text through cached framebuffer parameters, with no GOP or boot-services call at all.
// The return stub can arrive long after the branch, when the kernel has had the machine for a while,
// and the only state that is certainly still ours is what we wrote down before the jump.
//
STATIC UINT32  *mFbBase;
STATIC UINTN    mFbPitch;
STATIC UINTN    mFbWidth;
STATIC UINTN    mFbHeight;
// miro: 2 gives 12x28 pixel cells: 120 characters per line and about 85 lines below the banner.
#define MIRO_TEXT_SCALE  2

STATIC
VOID
DarwinDrawText (
  IN CONST CHAR16  *Text,
  IN UINTN         Row
  )
{
  UINTN   Scale = MIRO_TEXT_SCALE, X = 0, Y, Index, Gx, Gy, Dx, Dy, Cell, Line;
  UINT64  Glyph, Data;
  CHAR16  Ch;

  if (mFbBase == NULL) { return; }
  Cell = 6 * Scale;
  Line = 14 * Scale;
  Y = (mFbHeight / 4) + Row * Line;
  for (Index = 0; Text[Index] != 0; Index++) {
    Ch = Text[Index];
    if ((Ch < 32) || (Ch > 126)) { continue; }
    if (X + Cell > mFbWidth) { X = 0; Y += Line; }
    if (Y + Line > mFbHeight) { return; }
    Glyph = mDiagFont[Ch - 32];
    for (Gy = 0; Gy < 14 * Scale; Gy++) {
      for (Gx = 0; Gx < Cell; Gx++) { mFbBase[(Y + Gy) * mFbPitch + X + Gx] = 0xFF000000; }
    }
    for (Gy = 0; Gy < 12; Gy++) {
      Data = (Gy < 6) ? ((Glyph >> 32) >> (Gy * 5)) : ((Glyph & 0xFFFFFFFFULL) >> ((Gy - 6) * 5));
      for (Gx = 0; Gx < 5; Gx++) {
        if ((Data >> Gx) & 1) {
          for (Dy = 0; Dy < Scale; Dy++) {
            for (Dx = 0; Dx < Scale; Dx++) { mFbBase[(Y + Gy * Scale + Dy) * mFbPitch + X + Gx * Scale + Dx] = 0xFFFFFFFF; }
          }
        }
      }
    }
    X += Cell;
  }
}


UINT64  mLoaderCtx[4];   // TTBR0, TCR, SCTLR, SP captured before the branch
UINT64  mLoaderRet[5];   // x0..x4 the kernel left for the return stub

VOID  DarwinSaveLoaderCtx (VOID);
VOID  DarwinReturnStub (VOID);

// 1 = an early checkpoint, taken at the kernel's first instruction: the cheapest proof that this side
// of the contract works. 0 = no checkpoint.
#define MIRO_CHECKPOINT      0
// Seconds after the branch at which the kernel hands control back for good; 0 = never (only a panic
// or an orderly end would return). A timed return is how the log of a kernel that merely waits gets out.
#define MIRO_RETURN_AFTER    90

STATIC
VOID
DrawLogTail (
  IN UINT64  Log,
  IN UINT64  Length,
  IN UINTN   FirstRow,
  IN UINTN   Rows
  )
{
  CONST CHAR8  *Text = (CONST CHAR8 *)(UINTN)Log;
  UINT64       Start, At;
  UINTN        Line, Column;
  CHAR16       Buffer[128];

  if (Length > (4u << 20)) { Length = 4u << 20; }
  Start = Length;
  for (Line = 0; (Line < Rows) && (Start > 0); Line++) {
    while ((Start > 0) && ((Text[Start - 1] == '\n') || (Text[Start - 1] == '\r'))) { Start--; }
    while ((Start > 0) && (Text[Start - 1] != '\n')) { Start--; }
  }
  At = Start;
  for (Line = 0; (At < Length) && (Line < Rows); Line++) {
    Column = 0;
    while ((At < Length) && (Text[At] != '\n') && (Column < 118)) {
      CHAR8  C = Text[At++];
      Buffer[Column++] = (CHAR16)(((C >= 32) && (C < 127)) ? C : '.');
    }
    while ((At < Length) && (Text[At] != '\n')) { At++; }
    if (At < Length) { At++; }
    Buffer[Column] = 0;
    DarwinDrawText (Buffer, FirstRow + Line);
  }
}

VOID
DarwinLoaderReturn (
  VOID
  )
{
  UINT64  X0 = mLoaderRet[0], X1 = mLoaderRet[1], X2 = mLoaderRet[2];
  UINT64  X3 = mLoaderRet[3];
  UINT64  Reason, Code, Log, Length;
  CHAR16  Text[96];

  // loader_return.c's asm hands over: x0 = log PA, x1 = log length, x2 = reason, x3 = code,
  // x4 = intent. An early checkpoint is just reason 2 with an empty log.
  Log    = X0;
  Length = X1;
  Reason = X2;
  Code   = X3;
  MiroTrace (9);                                          // the firmware is back (distinct colour)
  DarwinDrawText (L"KERNEL CAME BACK", 0);
  UnicodeSPrint (Text, sizeof (Text), L"reason %lu  code %lu", Reason, Code);
  DarwinDrawText (Text, 1);
  UnicodeSPrint (Text, sizeof (Text), L"log %lx bytes", Length);
  DarwinDrawText (Text, 2);
  UnicodeSPrint (Text, sizeof (Text), L"parts %lu  pa %lx  gpt %lu",
                (UINT64)mMiroPartCount, mMiroBlockPa, (UINT64)mMiroGptStatus);
  DarwinDrawText (Text, 5);
  /*
   * miro: lock-free progress marks. The kernel stores one word per boot step at Log+0x4000
   * (the far end of the log buffer, past everything it uses), so the boot position is readable
   * even when a print itself no longer returns.
   */
  if (Log != 0) {
    UINT32  *Marks = (UINT32 *)(UINTN)(Log + 0x4000);
    UINTN   Row, Col;
    CHAR16  MarkLine[96];
    for (Row = 0; Row < 2; Row++) {
      UINTN   Used = 0;
      for (Col = 0; Col < 8; Col += 2) {
        Used += (UINTN)UnicodeSPrint (MarkLine + Used, sizeof (MarkLine) - Used * sizeof (CHAR16),
                                    L"%08x %08x  ", Marks[Row * 8 + Col], Marks[Row * 8 + Col + 1]);
      }
      DarwinDrawText (MarkLine, 3 + Row);
    }
  }
  if ((Log != 0) && (Length != 0)) {
    DrawLogTail (Log, Length, 6, 80);
  }
  for (;;) {
    gBS->Stall (1000000);
  }
}


STATIC
VOID
DiagDraw (CONST CHAR16 *Text, UINTN Row)
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  UINT64                       Video[6];
  UINTN                        Scale = 4, X = 0, Y, Index, Gx, Gy, Dx, Dy, Cell, Line;
  UINT32                       *Fb;
  UINT64                       Glyph, Data;
  CHAR16                       Ch;

  if (EFI_ERROR (gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop)) ||
      EFI_ERROR (DarwinBootVideoFromGop (Gop, Video))) { return; }
  Cell = 6 * Scale;
  Line = 14 * Scale;
  Y = Video[4] / 4 + Row * Line;
  Fb = (UINT32 *)(UINTN)Video[0];
  for (Index = 0; Text[Index] != 0; Index++) {
    Ch = Text[Index];
    if ((Ch < 32) || (Ch > 126)) { continue; }
    if (X + Cell > Video[3]) { X = 0; Y += Line; }
    if (Y + Line > Video[4]) { return; }
    Glyph = mDiagFont[Ch - 32];
    for (Gy = 0; Gy < 14 * Scale; Gy++) {
      for (Gx = 0; Gx < Cell; Gx++) {
        Fb[(Y + Gy) * kDiagPitch + X + Gx] = 0xFF000000;
      }
    }
    for (Gy = 0; Gy < 12; Gy++) {
      Data = (Gy < 6) ? ((Glyph >> 32) >> (Gy * 5)) : ((Glyph & 0xFFFFFFFFULL) >> ((Gy - 6) * 5));
      for (Gx = 0; Gx < 5; Gx++) {
        if ((Data >> Gx) & 1) {
          for (Dy = 0; Dy < Scale; Dy++) {
            for (Dx = 0; Dx < Scale; Dx++) {
              Fb[(Y + Gy * Scale + Dy) * kDiagPitch + X + Gx * Scale + Dx] = 0xFFFFFFFF;
            }
          }
        }
      }
    }
    X += Cell;
  }
}

STATIC
EFI_STATUS
AllocateWindow (KERNEL *Kernel, UINT64 WindowSize, EFI_PHYSICAL_ADDRESS *Address)
{
  EFI_MEMORY_DESCRIPTOR *Map;
  EFI_MEMORY_DESCRIPTOR *Descriptor;
  EFI_STATUS            Status;
  UINTN                 Capacity;
  UINTN                 Size;
  UINTN                 Key;
  UINTN                 Stride;
  UINTN                 Offset;
  UINT64                End;
  UINT64                Candidate;
  UINT64                BestStart;
  UINT64                BestBytes;
  UINT64                RunBytes;

  *Address = 0;
  Map = NULL;
  Capacity = 0;
  BestStart = 0;
  BestBytes = 0;
  Status = GetMap (&Map, &Capacity, &Size, &Key, &Stride);
  if (EFI_ERROR (Status)) { if (Map != NULL) { FreePool (Map); } return Status; }
  Status = EFI_OUT_OF_RESOURCES;
  for (Offset = 0; Offset + Stride <= Size; Offset += Stride) {
    Descriptor = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);
    if ((Descriptor->Type != EfiConventionalMemory) || (Descriptor->NumberOfPages == 0)) { continue; }
    End = RunEnd (Map, Size, Stride, Descriptor->PhysicalStart,
                  Descriptor->PhysicalStart + EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages));
    RunBytes = End - Descriptor->PhysicalStart;
    if (RunBytes > BestBytes) { BestBytes = RunBytes; BestStart = Descriptor->PhysicalStart; }
    Candidate = ALIGN_VALUE (Descriptor->PhysicalStart, BLOCK_SIZE) + (Kernel->Base & (BLOCK_SIZE - 1));
    if ((Candidate < Descriptor->PhysicalStart) || (End < Candidate) || (End - Candidate < WindowSize)) { continue; }
    Status = gBS->AllocatePages (AllocateAddress, EfiLoaderCode, EFI_SIZE_TO_PAGES (WindowSize), &Candidate);
    if (!EFI_ERROR (Status)) { *Address = Candidate; break; }
  }
  if (EFI_ERROR (Status)) {
    CHAR16 Line[96];
    UINTN  Row = 1;
    UnicodeSPrint (Line, sizeof (Line), L"NO WINDOW %lx BIG RUN %lx @ %lx", WindowSize, BestBytes, BestStart);
    DiagDraw (Line, 0);
    for (Offset = 0; Offset + Stride <= Size; Offset += Stride) {
      Descriptor = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + Offset);
      if ((Descriptor->Type == EfiConventionalMemory) && (Descriptor->NumberOfPages >= 0x400) && (Row < 8)) {
        UnicodeSPrint (Line, sizeof (Line), L"FREE %lx + %lx", Descriptor->PhysicalStart, EFI_PAGES_TO_SIZE (Descriptor->NumberOfPages));
        DiagDraw (Line, Row++);
      }
    }

  }
  FreePool (Map);
  return Status;
}


//
// miro: hand the kernel LUN 0's partition table.  bsd/dev/annibale/annibale_ufs.c reads this page
// when "ufs=2 ufs_shared_pa=<pa>" are on the command line and publishes every partition as
// /dev/ufs_NAME; the layout is the kernel's struct loader_block (BLOCK_MAGIC "ANNBLOCK",
// BLOCK_VERSION 3), so keep the two in step.
//
#define MIRO_BLOCK_MAGIC    0x4b434f4c424e4e41ULL
#define MIRO_BLOCK_VERSION  3
#define MIRO_MAX_PARTS      160
#define MIRO_BUFFER_BYTES   (1ULL << 20)
#define MIRO_BLOCK_PA_MAX   0x80000000ULL

typedef struct {
  char      name[36];
  UINT32    block_size;
  UINT64    blocks;
  UINT64    start_lba;
  UINT16    unit;
  UINT8     lun;
  UINT8     flags;
  UINT32    reserved;
} MIRO_PART;

typedef struct {
  UINT64    magic;
  UINT32    version;
  UINT32    size;
  UINT32    parts;
  UINT32    buffer_size;
  UINT64    buffer_pa;
  UINT32    write_part_plus_one;
  UINT32    write_reserved;
  UINT64    write_first;
  struct {
    volatile UINT32 request;
    UINT32          part;
    UINT64          lba;
    UINT64          count;
    UINT32          op;
    UINT32          reserved;
  } ask __attribute__((aligned(128)));
  struct {
    volatile UINT32 answered;
    UINT32          reserved;
    INT64           status;
    UINT64          served;
    UINT64          failed;
    UINT64          bytes;
    UINT64          ticks;
  } answer __attribute__((aligned(128)));
  MIRO_PART part[MIRO_MAX_PARTS] __attribute__((aligned(128)));
  struct {
    UINT64 hc_pa;
    UINT64 area_pa;
    UINT32 area_size;
    UINT32 ucd_offset;
    UINT32 ucd_size;
    UINT32 slots;
    UINT32 uefi_utrlba;
    UINT32 uefi_utrlbau;
  } native __attribute__((aligned(128)));
  struct {
    volatile UINT32 take_back;
  } loader_native __attribute__((aligned(128)));
  struct {
    volatile UINT32 list_in;
    UINT32          switched_in;
    UINT32          switched_out;
    volatile UINT32 cnr_at_switch;
  } kernel_native __attribute__((aligned(128)));
} MIRO_BLOCK;

STATIC_ASSERT (OFFSET_OF (MIRO_BLOCK, ask) == 128, "loader block ABI");
STATIC_ASSERT (OFFSET_OF (MIRO_BLOCK, answer) == 256, "loader block ABI");
STATIC_ASSERT (OFFSET_OF (MIRO_BLOCK, part) == 384, "loader block ABI");
STATIC_ASSERT (sizeof (MIRO_PART) == 64, "loader block part ABI");

STATIC
VOID
MiroAppendText (
  IN OUT CHAR8   *Line,
  IN UINTN       Capacity,
  IN CONST CHAR8 *Text
  )
{
  UINTN N = 0;
  UINTN K = 0;

  while ((N < Capacity - 1) && (Line[N] != 0)) { N++; }
  while ((N < Capacity - 1) && (Text[K] != 0)) { Line[N++] = Text[K++]; }
  Line[N] = 0;
}

STATIC
VOID
MiroAppendValue (
  IN OUT CHAR8   *Line,
  IN UINTN       Capacity,
  IN CONST CHAR8 *Prefix,
  IN UINT64      Value
  )
{
  CHAR8 Digits[24];
  UINTN Digit = 0;
  UINTN N = 0;
  UINTN K = 0;

  MiroAppendText (Line, Capacity, Prefix);
  MiroAppendText (Line, Capacity, "0x");
  do {
    Digits[Digit++] = "0123456789abcdef"[Value & 0xf];
    Value >>= 4;
  } while (Value != 0);
  while (Digit > 0) {
    Digits[N++] = Digits[--Digit];
  }
  Digits[N] = 0;
  MiroAppendText (Line, Capacity, Digits);
  (VOID)K;
}

STATIC
BOOLEAN
MiroNameIs (
  IN CONST CHAR8 *Name,
  IN CONST CHAR8 *Want
  )
{
  UINTN Index = 0;

  while ((Name[Index] != 0) && (Want[Index] != 0) && (Name[Index] == Want[Index])) { Index++; }
  return (BOOLEAN)((Name[Index] == 0) && (Want[Index] == 0));
}

STATIC
VOID
MiroGptName (
  IN  CONST UINT8 *Entry,
  OUT CHAR8       *Ascii,
  IN  UINTN       Capacity
  )
{
  UINTN Ch;
  CHAR16 Ch16;

  for (Ch = 0; (Ch + 1 < Capacity) && (Ch < 36); Ch++) {
    Ch16 = (CHAR16)ReadUnaligned16 ((UINT16 *)(Entry + 56 + 2 * Ch));
    if (Ch16 == 0) { break; }
    Ascii[Ch] = (Ch16 < 0x80) ? (CHAR8)Ch16 : '?';
  }
  Ascii[Ch] = 0;
}

//
// The disk carrying a GPT that names a partition "userdata" is LUN 0; the firmware and modem LUNs
// have no such table.
//


//
// miro: the UFS branch clocks are gated when XNU starts, and its NativeUfs refuses to adopt a
// controller it believes is unpowered. Bring the AXI/AHB/aggregate branches up here (the same
// enable bits the clock driver uses) and report what the registers said before and after.
//
STATIC VOID MiroUfsPowerBranches (VOID)
{
  volatile UINT32 *Gcc = (volatile UINT32 *)(UINTN)0x177000;
  UINT32  Gdsc, Axi, Ahb, Aggre;
  UINT32  Axi2, Ahb2, Aggre2;
  CHAR16  Line[96];

  Gdsc  = Gcc[0x4 / 4];
  Axi   = Gcc[0x18 / 4];
  Ahb   = Gcc[0x28 / 4];
  Aggre = Gcc[0xf0 / 4];
  if ((Axi & 3) != 3)   { Gcc[0x18 / 4] = Axi | 3; }
  if ((Ahb & 3) != 3)   { Gcc[0x28 / 4] = Ahb | 3; }
  if ((Aggre & 3) != 3) { Gcc[0xf0 / 4] = Aggre | 3; }
  Axi2   = Gcc[0x18 / 4];
  Ahb2   = Gcc[0x28 / 4];
  Aggre2 = Gcc[0xf0 / 4];
  if (mFbBase != NULL) {
    UnicodeSPrint (Line, sizeof (Line), L"UFS gcc before: gdsc %08x axi %08x ahb %08x aggr %08x",
                  (UINT64)Gdsc, (UINT64)Axi, (UINT64)Ahb, (UINT64)Aggre);
    DarwinDrawText (Line, 8);
    UnicodeSPrint (Line, sizeof (Line), L"UFS gcc after:  axi %08x ahb %08x aggr %08x",
                  (UINT64)Axi2, (UINT64)Ahb2, (UINT64)Aggre2);
    DarwinDrawText (Line, 10);
  }
#if 0   /* diagnostic: set to 1 to stop and show the GCC state */
  DarwinDrawText (L"MIRO_UFS_HALT: stopped to read the GCC state", 12);
  for (;;) { gBS->Stall (1000000); }
#endif
}

STATIC VOID MiroSurveyLoadedImages (VOID)
{
  EFI_STATUS  Status;
  EFI_HANDLE  *Handles;
  UINTN       Count, Index;
  EFI_LOADED_IMAGE_PROTOCOL *Image;
  EFI_DEVICE_PATH_PROTOCOL  *Path;

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiLoadedImageProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) { return; }
  mMiroImages = (UINT32)Count;
  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiLoadedImageProtocolGuid, (VOID **)&Image))) { continue; }
    Path = Image->FilePath;
    if (Path == NULL) { continue; }
    while (!IsDevicePathEnd (Path)) {
      if ((DevicePathType (Path) == MEDIA_DEVICE_PATH) && (DevicePathSubType (Path) == MEDIA_FILEPATH_DP)) {
        CHAR16 *Name = (CHAR16 *)((UINT8 *)Path + 4);
        UINTN   Len = 0;
        BOOLEAN HasUfs = FALSE;
        BOOLEAN HasVendor = FALSE;
        while (Name[Len] != 0 && Name[Len + 1] != 0 && Name[Len + 2] != 0) {
          if (((Name[Len] | 0x20) == L'u') && ((Name[Len + 1] | 0x20) == L'f') && ((Name[Len + 2] | 0x20) == L's')) { HasUfs = TRUE; }
          if ((Name[Len] == L'D' || Name[Len] == L'd') && (Name[Len + 1] == L'x' || Name[Len + 1] == L'X') &&
              (Name[Len + 2] == L'e' || Name[Len + 2] == L'E')) { HasVendor = TRUE; }
          Len++;
        }
        if (HasUfs) { mMiroUfsDriverLoaded++; }
        if (HasVendor) { mMiroVendorDrivers++; }
      }
      Path = NextDevicePathNode (Path);
    }
  }
  FreePool (Handles);
}
STATIC
EFI_STATUS
MiroPublishPartitions (
  IN OUT CHAR8 *CommandLine,
  IN UINTN     Capacity
  )
{
  EFI_STATUS             Status;
  EFI_HANDLE             *Handles;
  UINTN                  HandleCount;
  UINTN                  Index;
  EFI_BLOCK_IO_PROTOCOL  *Io;
  EFI_BLOCK_IO_MEDIA     *Media;
  UINT8                  *Header;
  UINT8                  *Entries;
  UINT64                 EntriesLba;
  UINT32                 EntryCount;
  UINT32                 EntrySize;
  UINTN                  Sector;
  BOOLEAN                Found;
  MIRO_BLOCK             *Block;
  EFI_PHYSICAL_ADDRESS   BlockPa;
  EFI_PHYSICAL_ADDRESS   BufferPa;
  UINT32                 Used;
  UINT32                 Entry;
  CHAR8                  Ascii[37];

  Header = AllocatePool (SIZE_4KB);
  Entries = AllocatePool (SIZE_64KB);
  if ((Header == NULL) || (Entries == NULL)) {
    if (Header != NULL) { FreePool (Header); }
    if (Entries != NULL) { FreePool (Entries); }
    return EFI_OUT_OF_RESOURCES;
  }
  MiroSurveyLoadedImages ();
  mMiroGptStatus = 2;
  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &HandleCount, &Handles);
  if (EFI_ERROR (Status)) {
    FreePool (Entries);
    FreePool (Header);
    return Status;
  }

  Found = FALSE;
  Io = NULL;
  EntriesLba = 0;
  EntryCount = 0;
  EntrySize = 0;
  Sector = 0;
  for (Index = 0; Index < HandleCount; Index++) {
    mMiroBlkTotal++;
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&Io))) { continue; }
    Media = Io->Media;
    mMiroBlkDisks++;
    if ((Media == NULL) || Media->LogicalPartition ||
        (Media->BlockSize < 512) || (Media->BlockSize > SIZE_4KB)) {
      continue;
    }
    if (EFI_ERROR (Io->ReadBlocks (Io, Media->MediaId, 1, Media->BlockSize, Header))) { continue; }
    if (CompareMem (Header, "EFI PART", 8) != 0) { continue; }
    EntriesLba = ReadUnaligned64 ((UINT64 *)(Header + 72));
    EntryCount = ReadUnaligned32 ((UINT32 *)(Header + 80));
    EntrySize = ReadUnaligned32 ((UINT32 *)(Header + 84));
    if ((EntryCount == 0) || (EntryCount > 256) || (EntrySize < 128) || (EntrySize > 1024) ||
        ((UINT64)EntryCount * EntrySize > SIZE_64KB)) {
      continue;
    }
    if (EFI_ERROR (Io->ReadBlocks (Io, Media->MediaId, EntriesLba, EntryCount * EntrySize, Entries))) { continue; }
    for (Entry = 0; Entry < EntryCount; Entry++) {
      UINT8 *E = Entries + (UINTN)Entry * EntrySize;
      if (CompareMem (E, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16) == 0) { continue; }
      MiroGptName (E, Ascii, sizeof (Ascii));
      if (MiroNameIs (Ascii, "userdata")) {
        Found = TRUE;
        Sector = Media->BlockSize;
        break;
      }
    }
    if (Found) { break; }
  }
  if (!Found) {
    mMiroGptStatus = 3;
    FreePool (Entries);
    FreePool (Handles);
    FreePool (Header);
    return EFI_NOT_FOUND;
  }

  BlockPa = MIRO_BLOCK_PA_MAX;
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiRuntimeServicesData,
                               EFI_SIZE_TO_PAGES (sizeof (MIRO_BLOCK)), &BlockPa);
  if (EFI_ERROR (Status)) {
    FreePool (Entries);
    FreePool (Handles);
    FreePool (Header);
    return Status;
  }
  BufferPa = MIRO_BLOCK_PA_MAX;
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiRuntimeServicesData,
                               EFI_SIZE_TO_PAGES (MIRO_BUFFER_BYTES), &BufferPa);
  if (EFI_ERROR (Status)) {
    FreePool (Entries);
    FreePool (Handles);
    FreePool (Header);
    return Status;
  }
  Block = (MIRO_BLOCK *)(UINTN)BlockPa;
  ZeroMem (Block, sizeof (*Block));
  Block->magic = MIRO_BLOCK_MAGIC;
  Block->version = MIRO_BLOCK_VERSION;
  Block->size = (UINT32)sizeof (MIRO_BLOCK);
  Block->buffer_size = (UINT32)MIRO_BUFFER_BYTES;
  Block->buffer_pa = (UINT64)BufferPa;
  Used = 0;
  for (Entry = 0; (Entry < EntryCount) && (Used < MIRO_MAX_PARTS); Entry++) {
    UINT8     *E = Entries + (UINTN)Entry * EntrySize;
    UINT64    First;
    UINT64    Last;
    MIRO_PART *Part;
    UINTN     Ch;

    if (CompareMem (E, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16) == 0) { continue; }
    MiroGptName (E, Ascii, sizeof (Ascii));
    if (Ascii[0] == 0) { continue; }
    First = ReadUnaligned64 ((UINT64 *)(E + 32));
    Last = ReadUnaligned64 ((UINT64 *)(E + 40));
    if (Last < First) { continue; }
    Part = &Block->part[Used++];
    for (Ch = 0; (Ch < sizeof (Part->name)) && (Ascii[Ch] != 0); Ch++) { Part->name[Ch] = Ascii[Ch]; }
    Part->block_size = (UINT32)Sector;
    Part->blocks = Last - First + 1;
    Part->start_lba = First;
    Part->unit = 0;
    Part->lun = 0xff;
    Part->flags = 0;
  }
  Block->parts = Used;
  mMiroPartCount = Used;
  mMiroBlockPa = (UINT64)BlockPa;
  mMiroGptStatus = 1;
  MiroAppendValue (CommandLine, Capacity, " ufs_shared_pa=", (UINT64)BlockPa);

  FreePool (Entries);
  FreePool (Handles);
  FreePool (Header);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Boot (
  IN UNIXNU_LOADER_PROTOCOL    *This,
  IN CONST UNIXNU_LOADER_BOOT_REQUEST *Request
  )
{
  MiroTrace (1);
  EFI_STATUS                      Status;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL  *Fs;
  EFI_FILE_PROTOCOL               *Root;
  VOID                            *Image;
  VOID                            *Tree;
  VOID                            *TrustCaches;
  VOID                            *Addon;
  UINTN                           ImageSize;
  UINTN                           TreeSize;
  UINTN                           TrustCacheSize;
  UINTN                           AddonSize;
  CHAR16                          *TreePath;
  UINTN                           Length;
  UINTN                           Index;
  UINTN                           Offset;
  KERNEL                          Kernel;
  EFI_PHYSICAL_ADDRESS            Address;
  UINT64                          ArgsAddress;
  UINT64                          TreeAddress;
  UINT64                          Used;
  UINT64                          WindowSize;
  UINT64                          RamdiskAddress;
  UINTN                           RamdiskOffset;
  UINTN                           Ramdisk1Offset;
  UINT64                          Ramdisk1Address;
  VOID                            *Ramdisk1;
  UINTN                           Ramdisk1Size;
  UINTN                           RamdiskBytes;
  UINTN                           RamdiskExpandedSize;
  BOOLEAN                         RamdiskPacked;
  BOOLEAN                         KeepPacked;
  UINTN                           TrustCacheOffset;
  UINT64                          TrustCacheAddress;
  UINTN                           AddonOffset;
  UINT64                          AddonAddress;
  DARWIN_BOOT_ARGS                *Args;
  EFI_MEMORY_DESCRIPTOR           *Map;
  UINTN                           Capacity;
  UINTN                           MapSize;
  UINTN                           Key;
  UINTN                           Stride;
  UINT32                          Version;
  UINTN                           Attempt;
  CHAR8                           CommandLine[1024];
  UINT64                          Video[6];

  (VOID)This;
  if ((Request == NULL) || (Request->Volume == NULL) || (Request->KernelPath == NULL)) { return EFI_INVALID_PARAMETER; }
  if ((Request->KextCount != 0) || (Request->DeviceTree != NULL) || (Request->DeviceTreeSize != 0) ||
      (DarwinCurrentEl () != 4)) {
    Print (L"DARWINBOOT reject: kexts=%lu tree=%lx treeSize=%lx el=%lx\n",
           (UINT64)Request->KextCount, (UINT64)(UINTN)Request->DeviceTree,
           (UINT64)Request->DeviceTreeSize, (UINT64)DarwinCurrentEl ());
    for (;;) {
      __asm__ volatile ("yield");
    }
  }
  if (!RamdiskLayout (Request->Ramdisk, Request->RamdiskSize, &RamdiskExpandedSize, &RamdiskPacked)) {
    Print (L"DARWINBOOT: ramdisk layout rejected, %lu bytes\n", (UINT64)Request->RamdiskSize);
    return EFI_BAD_BUFFER_SIZE;
  }
  ZeroMem (CommandLine, sizeof (CommandLine));
  if (Request->BootArgs != NULL) {
    for (Index = 0; Request->BootArgs[Index] != 0; Index++) {
      if ((Index >= sizeof (CommandLine) - 1) || (Request->BootArgs[Index] > 0x7f)) {
        Print (L"DARWINBOOT: boot args rejected at %lu\n", (UINT64)Index);
        return EFI_BAD_BUFFER_SIZE;
      }
      CommandLine[Index] = (CHAR8)Request->BootArgs[Index];
    }
  }
  //
  // miro: ask the kernel to hand control back after a while (loader_return.c parses this), so the log
  // of a kernel that does not panic still reaches the screen.
  //
  if (MIRO_RETURN_AFTER > 0) {
    UINTN   N = 0;
    UINT32  Value = MIRO_RETURN_AFTER;
    CHAR8   Digits[12];
    UINTN   DigitsN = 0;

    while ((CommandLine[N] != 0) && (N < sizeof (CommandLine) - 1)) { N++; }
    if (N + 32 < sizeof (CommandLine)) {
      CommandLine[N++] = ' ';
      for (CONST CHAR8 *K = "loader_return_after="; *K != 0; K++) { CommandLine[N++] = *K; }
      do { Digits[DigitsN++] = (CHAR8)('0' + (Value % 10)); Value /= 10; } while (Value != 0);
      while (DigitsN > 0) { CommandLine[N++] = Digits[--DigitsN]; }
      CommandLine[N] = 0;
    }
  }
  (VOID)MiroPublishPartitions (CommandLine, sizeof (CommandLine));

  //
  Root = NULL;
  Image = NULL;
  Ramdisk1 = NULL;
  Ramdisk1Size = 0;
  Tree = NULL;
  TrustCaches = NULL;
  Addon = NULL;
  AddonSize = 0;
  TreePath = NULL;
  Map = NULL;
  Address = 0;
  Capacity = 0;
  Status = gBS->HandleProtocol (Request->Volume, &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
  if (EFI_ERROR (Status)) { return Status; }
  MiroTrace (2);
  Status = Fs->OpenVolume (Fs, &Root);
  if (EFI_ERROR (Status)) { return Status; }
  MiroTrace (3);
  Status = ReadFile (Root, Request->KernelPath, SIZE_128MB, &Image, &ImageSize);
  if (EFI_ERROR (Status)) { goto Fail; }
  MiroTrace (4);
  Status = ParseKernel (Image, ImageSize, &Kernel);
  if (EFI_ERROR (Status)) { goto Fail; }
  Length = StrSize (Request->KernelPath);
  TreePath = AllocatePool (Length + 11 * sizeof (CHAR16));
  if (TreePath == NULL) { Status = EFI_OUT_OF_RESOURCES; goto Fail; }
  CopyMem (TreePath, Request->KernelPath, Length);
  StrCatS (TreePath, Length / sizeof (CHAR16) + 11, L".adt");
  Status = ReadFile (Root, TreePath, SIZE_16MB, &Tree, &TreeSize);
  if (EFI_ERROR (Status)) { goto Fail; }
  Offset = 0;
  RamdiskOffset = MAX_UINTN;
  Ramdisk1Offset = MAX_UINTN;
  TrustCacheOffset = MAX_UINTN;
  AddonOffset = MAX_UINTN;
  WindowSize = 0;
  KeepPacked = FALSE;
  if (!AdtNode (Tree, TreeSize, &Offset, 0, 3, &RamdiskOffset, &Ramdisk1Offset, &TrustCacheOffset, &AddonOffset, &WindowSize, &KeepPacked) || (Offset != TreeSize)) { Status = EFI_COMPROMISED_DATA; goto Fail; }
  if (KeepPacked && (!RamdiskPacked || (RamdiskOffset == MAX_UINTN))) { Status = EFI_COMPROMISED_DATA; goto Fail; }
  if (WindowSize == 0) { WindowSize = WINDOW_SIZE; }
  if (Kernel.Base > MAX_UINT64 - WindowSize) { Status = EFI_LOAD_ERROR; goto Fail; }
  if (Request->Ramdisk != NULL) {
    if ((RamdiskOffset == MAX_UINTN) || (U64 ((UINT8 *)Tree + RamdiskOffset) != 0) ||
        (U64 ((UINT8 *)Tree + RamdiskOffset + 8) != 0)) { Status = EFI_COMPROMISED_DATA; goto Fail; }
  } else if (RamdiskOffset != MAX_UINTN) {
    // Distinguishable status: "Access Denied" in the loader UI (the loader passed no initrd).
    Status = EFI_ACCESS_DENIED;
    goto Fail;
  }
  CopyMem (TreePath, Request->KernelPath, Length);
  StrCatS (TreePath, Length / sizeof (CHAR16) + 11, L".trustcache");
  Status = ReadFile (Root, TreePath, SIZE_16MB, &TrustCaches, &TrustCacheSize);
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) { goto Fail; }
  if (TrustCaches != NULL) {
    if ((TrustCacheOffset == MAX_UINTN) || (U64 ((UINT8 *)Tree + TrustCacheOffset) != 0) ||
        (U64 ((UINT8 *)Tree + TrustCacheOffset + 8) != 0) || !ValidTrustCaches (TrustCaches, TrustCacheSize)) {
      Status = EFI_COMPROMISED_DATA;
      goto Fail;
    }
  } else if (TrustCacheOffset != MAX_UINTN) {
    Status = EFI_COMPROMISED_DATA;
    goto Fail;
  }
  //
  // The GPU addon (kernel.macho.gpuaddon, scripts/make-gpu-addon.py): files the kernel writes into the Data volume before its addon
  // mounts. Only its header is checked here; the kernel validates every entry.
  //
  CopyMem (TreePath, Request->KernelPath, Length);
  StrCatS (TreePath, Length / sizeof (CHAR16) + 11, L".gpuaddon");
  Status = ReadFile (Root, TreePath, SIZE_64MB, &Addon, &AddonSize);
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) { goto Fail; }
  if (Addon != NULL) {
    if ((AddonOffset == MAX_UINTN) || (U64 ((UINT8 *)Tree + AddonOffset) != 0) || (U64 ((UINT8 *)Tree + AddonOffset + 8) != 0) ||
        (AddonSize < 24) || (CompareMem (Addon, "NGPUADD2", 8) != 0) || (U64 ((UINT8 *)Addon + 16) != AddonSize)) {
      Status = EFI_COMPROMISED_DATA;
      goto Fail;
    }
  } else if (AddonOffset != MAX_UINTN) {
    Status = EFI_COMPROMISED_DATA;
    goto Fail;
  }
  //
  // A second RAM disk for user space: <kernel>.aux, published as /chosen/memory-map/RAMDisk1 so the
  // kernel makes it /dev/md1. Nothing roots on it; it is the volume stage 0 mounts.
  //
  CopyMem (TreePath, Request->KernelPath, Length);
  StrCatS (TreePath, Length / sizeof (CHAR16) + 11, L".aux");
  Status = ReadFile (Root, TreePath, SIZE_64MB, &Ramdisk1, &Ramdisk1Size);
  if (Status == EFI_NOT_FOUND) {
    //
    // Long names are not universal on every FAT implementation: keep a plain 8.3 fallback so the
    // second RAM disk can always be delivered.
    //
    Status = ReadFile (Root, L"\\EFI\\UniXNU\\AUXD.IMG", SIZE_64MB, &Ramdisk1, &Ramdisk1Size);
  }
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) { goto Fail; }
  if (Ramdisk1 != NULL) {
    if ((Ramdisk1Offset == MAX_UINTN) || (U64 ((UINT8 *)Tree + Ramdisk1Offset) != 0) ||
        (U64 ((UINT8 *)Tree + Ramdisk1Offset + 8) != 0)) { Status = EFI_COMPROMISED_DATA; goto Fail; }
  } else if (Ramdisk1Offset != MAX_UINTN) {
    // Distinguishable status: "Not Found" in the loader UI.
    Status = EFI_NOT_FOUND;
    goto Fail;
  }
  Status = ReadBootVideo (Video);
  if (EFI_ERROR (Status)) { goto Fail; }
  // miro: the storage report was a diagnostic; the kernel can bring UFS up itself, so
  // booting must not stop here.
  MiroTrace (5);
  Status = AllocateWindow (&Kernel, WindowSize, &Address);
  if (EFI_ERROR (Status)) { goto Fail; }
  ArgsAddress = ALIGN_VALUE (Address + Kernel.End - Kernel.Base, SIZE_16KB);
  TreeAddress = ArgsAddress + EFI_PAGE_SIZE;
  RamdiskAddress = ALIGN_VALUE (TreeAddress + TreeSize, EFI_PAGE_SIZE);
  RamdiskBytes = ALIGN_VALUE (KeepPacked ? Request->RamdiskSize : RamdiskExpandedSize, EFI_PAGE_SIZE);
  TrustCacheAddress = RamdiskAddress + RamdiskBytes;
  AddonAddress = ALIGN_VALUE (TrustCacheAddress + TrustCacheSize, SIZE_16KB);
  Ramdisk1Address = ALIGN_VALUE (AddonAddress + AddonSize, SIZE_16KB);
  Used = ALIGN_VALUE (Ramdisk1Address + ALIGN_VALUE (Ramdisk1Size, EFI_PAGE_SIZE), SIZE_16KB) - Address;
  if (Used > WindowSize - BLOCK_SIZE) {
    Print (L"DARWINBOOT: used %lu window %lu kernel %lu ramdisk %lu\n", (UINT64)Used, (UINT64)WindowSize, (UINT64)(Kernel.End - Kernel.Base), (UINT64)RamdiskBytes);
    Status = EFI_BAD_BUFFER_SIZE;
    goto Fail;
  }
  ZeroMem ((VOID *)(UINTN)Address, (UINTN)Used);
  for (Index = 0; Index < Kernel.Count; Index++) {
    CopyMem ((VOID *)(UINTN)(Address + Kernel.Segments[Index].Address - Kernel.Base),
             (UINT8 *)Image + Kernel.Segments[Index].FileOffset, (UINTN)Kernel.Segments[Index].FileSize);
  }
  Status = ApplyFixups (Image, ImageSize, &Kernel, Address);
  if (EFI_ERROR (Status)) { goto Fail; }
  Args = (DARWIN_BOOT_ARGS *)(UINTN)ArgsAddress;
  Args->Revision = 2;
  Args->Version = 2;
  // MIRO_IDENTITY: make the kernel's virtual base equal its physical base so
  // the early V=P tables describe exactly where the code really is.
  // MIRO_SMALL_MEM: claim only what we actually occupy so the early page
  // tables stay small and the running code is certainly mapped.
  Args->VirtualBase = Kernel.Base;
  Args->PhysicalBase = Address;
  Args->MemorySize = WindowSize;
  Args->MemorySizeActual = WindowSize;
  Args->TopOfKernelData = Address + Used;
  CopyMem (Args->Video, Video, sizeof (Video));
  Args->DeviceTree = Kernel.Base + TreeAddress - Address;
  Args->DeviceTreeLength = (UINT32)TreeSize;
  CopyMem (Args->CommandLine, CommandLine, sizeof (CommandLine));
  CopyMem ((VOID *)(UINTN)TreeAddress, Tree, TreeSize);
  if (Request->Ramdisk != NULL) {
    if (KeepPacked) { CopyMem ((VOID *)(UINTN)RamdiskAddress, Request->Ramdisk, Request->RamdiskSize); }
    else { CopyRamdisk ((VOID *)(UINTN)RamdiskAddress, Request->Ramdisk, Request->RamdiskSize, RamdiskPacked); }
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + RamdiskOffset), RamdiskAddress);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + RamdiskOffset + 8), KeepPacked ? Request->RamdiskSize : RamdiskBytes);
  }
  if (TrustCaches != NULL) {
    CopyMem ((VOID *)(UINTN)TrustCacheAddress, TrustCaches, TrustCacheSize);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + TrustCacheOffset), TrustCacheAddress);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + TrustCacheOffset + 8), TrustCacheSize);
    FreePool (TrustCaches); TrustCaches = NULL;
  }
  if (Addon != NULL) {
    CopyMem ((VOID *)(UINTN)AddonAddress, Addon, AddonSize);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + AddonOffset), AddonAddress);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + AddonOffset + 8), AddonSize);
    FreePool (Addon); Addon = NULL;
  }
  if (Ramdisk1 != NULL) {
    CopyMem ((VOID *)(UINTN)Ramdisk1Address, Ramdisk1, Ramdisk1Size);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + Ramdisk1Offset), Ramdisk1Address);
    WriteUnaligned64 ((UINT64 *)(UINTN)(TreeAddress + Ramdisk1Offset + 8), Ramdisk1Size);
    FreePool (Ramdisk1); Ramdisk1 = NULL;
  }
  FreePool (Image); Image = NULL;
  FreePool (Tree); Tree = NULL;
  FreePool (TreePath); TreePath = NULL;
  Root->Close (Root); Root = NULL;
  MiroTrace (6);
  Status = GetMap (&Map, &Capacity, &MapSize, &Key, &Stride);
  if (EFI_ERROR (Status)) { goto Fail; }
  // miro: the UEFI console path hangs on this firmware; no Print/DEBUG here.
  MiroTrace (7);   // memory map obtained
#if 0 // miro: console output hangs
  Print (L"DARWINBOOT: ARM64 va=0x%lx pa=0x%lx args=0x%lx entry=0x%lx owned=0x%lx\n",
         Kernel.Base, Address, ArgsAddress, Address + Kernel.Entry - Kernel.Base, (UINT64)WindowSize);
  Print (L"DARWINBOOT: video base=0x%lx display=%lu row=%lu width=%lu height=%lu depth=%lu\n",
         Video[0], Video[1], Video[2], Video[3], Video[4], Video[5]);
  Print (L"DARWINBOOT: command line: %a\n", CommandLine);
  Print (L"DARWINBOOT: inputs validated; exiting boot services\n");

  //
  // The same facts in large type over the whole screen. The firmware's log
  // draws far larger than the text console, and the form feed clears the
  // screen first. This is what stays visible if the kernel never draws.
  //
  DEBUG ((DEBUG_ERROR, "\fDARWINBOOT: hand-off to the kernel\n\n"));
  DEBUG ((DEBUG_ERROR, "kernel   va 0x%lx  pa 0x%lx\n", Kernel.Base, Address));
  DEBUG ((DEBUG_ERROR, "entry    pa 0x%lx\n", Address + Kernel.Entry - Kernel.Base));
  DEBUG ((DEBUG_ERROR, "args     pa 0x%lx  window 0x%lx bytes\n", ArgsAddress, (UINT64)WindowSize));
  DEBUG ((DEBUG_ERROR, "video    base 0x%lx  %lux%lu  row %lu bytes  %lu bpp\n", Video[0], Video[3], Video[4], Video[2], Video[5]));
  DEBUG ((DEBUG_ERROR, "entry words %08x %08x %08x %08x\n",
          ReadUnaligned32 ((CONST UINT32 *)(UINTN)(Address + Kernel.Entry - Kernel.Base)),
          ReadUnaligned32 ((CONST UINT32 *)(UINTN)(Address + Kernel.Entry - Kernel.Base + 4)),
          ReadUnaligned32 ((CONST UINT32 *)(UINTN)(Address + Kernel.Entry - Kernel.Base + 8)),
          ReadUnaligned32 ((CONST UINT32 *)(UINTN)(Address + Kernel.Entry - Kernel.Base + 12))));
  DEBUG ((DEBUG_ERROR, "CurrentEL %lu  SCTLR_EL1 0x%lx  TCR_EL1 0x%lx\n", DarwinCurrentEl () >> 2, READ_SYSREG (sctlr_el1), READ_SYSREG (tcr_el1)));
  DEBUG ((DEBUG_ERROR, "ID_AA64MMFR0_EL1 0x%lx  (PARange %lu, 4 KiB granule %a)\n", READ_SYSREG (id_aa64mmfr0_el1),
          READ_SYSREG (id_aa64mmfr0_el1) & 0xF, (((READ_SYSREG (id_aa64mmfr0_el1) >> 28) & 0xF) == 0xF) ? "NOT supported" : "supported"));
  DEBUG ((DEBUG_ERROR, "ID_AA64PFR0_EL1  0x%lx\n", READ_SYSREG (id_aa64pfr0_el1)));
  DEBUG ((DEBUG_ERROR, "\nExiting boot services. A green bar across the top\nmarks the loader handoff before the kernel branch.\n"));
#endif

  // miro: Mu's ExitBootServices hangs on this device, so branch into the
  // kernel with boot services still live; XNU brings up its own world.
  (VOID)Version; (VOID)Attempt; (VOID)Map; (VOID)MapSize; (VOID)Key; (VOID)Stride;  // _miro_unused
  MiroTrace (8);   // branching into the kernel
#if MIRO_DIAG_OVERLAY
  // miro: paint the real GOP geometry in the big diagnostic font so a photo
  // settles the panel width/pitch instead of guesswork.
  {
    CHAR16  Geometry[8][96];
    UINTN   Line;
    UnicodeSPrint (Geometry[0], sizeof (Geometry[0]), L"vbase %lx", Video[0]);
    UnicodeSPrint (Geometry[1], sizeof (Geometry[1]), L"w %lu  h %lu", Video[3], Video[4]);
    UnicodeSPrint (Geometry[2], sizeof (Geometry[2]), L"rowbytes %lu  bpp %lu", Video[2], Video[5]);
    UnicodeSPrint (Geometry[3], sizeof (Geometry[3]), L"pitch/4 %lu", Video[2] / 4);
    UnicodeSPrint (Geometry[4], sizeof (Geometry[4]), L"kernel pa %lx", Address);
    UnicodeSPrint (Geometry[5], sizeof (Geometry[5]), L"kernel va %lx", Kernel.Base);
    for (Line = 0; Line < 6; Line++) {
      DiagDraw (Geometry[Line], Line);
    }
  }
#endif
#if MIRO_DIAG_OVERLAY
  // miro: calibration pattern. Four 300x300 squares with the fixed 1440-pixel
  // pitch; where they land on the panel pins the write->scanout mapping.
  {
    static CONST UINT32  Colors[5] = { 0x00FF0000, 0x000000FF, 0x00FFFF00, 0x00FF00FF, 0x0000FFFF };
    static CONST UINTN   PX[5]     = { 0, 600, 0, 600, 300 };
    static CONST UINTN   PY[5]     = { 0, 0, 1500, 1500, 2600 };
    UINTN                K, CX, CY;
    for (K = 0; K < 5; K++) {
      for (CY = 0; CY < 300; CY++) {
        volatile UINT32 *Row = (volatile UINT32 *)(UINTN)Video[0] +
                               (PY[K] + CY) * kDiagPitch + PX[K];
        for (CX = 0; CX < 300; CX++) { Row[CX] = Colors[K]; }
      }
    }
  }

#endif

  //
  // miro: arm the firmware watchdog before the branch. XNU programs its own watchdog once it is
  // far enough along; this covers a kernel that hangs before that and never comes back on its own,
  // so every test image returns to Android by itself.
  //
  //
  // miro: hand the kernel our return stub. It looks for the magic in the slot the kernel image carries
  // (osfmk/arm64/start.s: "XNULDRST"), takes q[1] as the stub's physical address, q[2] as the
  // checkpoint to stop at and q[3] as (physical - virtual) of the static image.
  //
  {
    UINT64  *Slot;
    UINT64  *End = (UINT64 *)(UINTN)(Address + (Kernel.End - Kernel.Base));
    UINT64  Slide = Address - Kernel.Base;

    for (Slot = (UINT64 *)(UINTN)Address; Slot + 4 <= End; Slot++) {
      if (*Slot == 0x545352444C554E58ULL) {          // "XNULDRST"
        Slot[1] = (UINT64)(UINTN)DarwinReturnStub;
        Slot[2] = MIRO_CHECKPOINT;
        Slot[3] = Slide;
        break;
      }
    }
  }
  mFbBase = (UINT32 *)(UINTN)Video[0];
  mFbPitch = (UINTN)kDiagPitch;
  mFbWidth = (UINTN)Video[3];
  mFbHeight = (UINTN)Video[4];
  MiroUfsPowerBranches ();
  DarwinSaveLoaderCtx ();
  gBS->SetWatchdogTimer (150, 0, 0, NULL);
  ProgramPacKeys ();
  DarwinEnter (ArgsAddress, Address + Kernel.Entry - Kernel.Base, Address,
               WindowSize, Video[0], Video[2] * Video[4]);
  CpuDeadLoop ();
  return EFI_ABORTED;
Fail:
  if (Root != NULL) { Root->Close (Root); }
  if (Image != NULL) { FreePool (Image); }
  if (Tree != NULL) { FreePool (Tree); }
  if (TrustCaches != NULL) { FreePool (TrustCaches); }
  if (Addon != NULL) { FreePool (Addon); }
  if (Ramdisk1 != NULL) { FreePool (Ramdisk1); }
  if (TreePath != NULL) { FreePool (TreePath); }
  if (Map != NULL) { FreePool (Map); }
  if (Address != 0) { gBS->FreePages (Address, EFI_SIZE_TO_PAGES (WindowSize)); }
  Print (L"DARWINBOOT: boot refused: %r; firmware retained\n", Status);
  //
  // miro: encode the failure as a cold reset after a status-specific delay. An unattended run then
  // reads the reason from "how long until Android came back" instead of needing the screen, and the
  // phone never stays parked at the loader menu.
  //
  {
    UINTN Delay = 90;
    switch (Status) {
    case EFI_UNSUPPORTED:       Delay = 10; break;
    case EFI_NOT_FOUND:         Delay = 20; break;
    case EFI_ACCESS_DENIED:     Delay = 30; break;
    case EFI_COMPROMISED_DATA:  Delay = 40; break;
    case EFI_BAD_BUFFER_SIZE:   Delay = 50; break;
    case EFI_LOAD_ERROR:        Delay = 60; break;
    case EFI_OUT_OF_RESOURCES:  Delay = 70; break;
    case EFI_DEVICE_ERROR:      Delay = 80; break;
    default:                    Delay = 90; break;
    }
    gBS->Stall ((UINTN)Delay * 1000000U);
    gST->RuntimeServices->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
  }
  return Status;
}

STATIC UNIXNU_LOADER_PROTOCOL mLoader = { UNIXNU_LOADER_REVISION, Boot };

STATIC
EFI_STATUS
EFIAPI
Unload (EFI_HANDLE ImageHandle)
{
  return gBS->UninstallMultipleProtocolInterfaces (ImageHandle, &gUniXNULoaderProtocolGuid, &mLoader, NULL);
}

EFI_STATUS
EFIAPI
DarwinBootEntry (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_LOADED_IMAGE_PROTOCOL *Loaded;
  EFI_STATUS               Status;
  VOID                     *Existing;


  (VOID)SystemTable;
  Status = gBS->LocateProtocol (&gUniXNULoaderProtocolGuid, NULL, &Existing);
  if (!EFI_ERROR (Status)) { return EFI_ALREADY_STARTED; }
  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded);
  if (EFI_ERROR (Status)) { return Status; }
  mImage = ImageHandle;
  Status = gBS->InstallMultipleProtocolInterfaces (&ImageHandle, &gUniXNULoaderProtocolGuid, &mLoader, NULL);
  if (!EFI_ERROR (Status)) {
    Loaded->Unload = Unload;
    Print (L"DARWINBOOT: loader v2 installed EL%u\n", (UINT32)(DarwinCurrentEl () >> 2));
  }
  return Status;
}
