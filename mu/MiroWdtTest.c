/** @file
  miro WDT test app: UEFI-side watchdog experiments.
  Loaded by UniXNU as a toml entry of type "efi"; args = "mode=N".
**/
#include <Uefi.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Protocol/LoadedImage.h>

#define APSS_WDT_PA 0x16410000ULL
#define WDT_RST_OFF   0x04
#define WDT_EN_OFF    0x08
#define WDT_BARK_OFF  0x10
#define WDT_BITE_OFF  0x14

STATIC UINTN ParseMode (EFI_HANDLE ImageHandle)
{
  EFI_LOADED_IMAGE_PROTOCOL *Loaded = NULL;
  CHAR16                    *Text;
  CHAR16                    *At;
  UINTN                      Value = 0;

  if (EFI_ERROR (gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Loaded)) ||
      (Loaded->LoadOptions == NULL) || (Loaded->LoadOptionsSize < 12)) {
    return 0;
  }
  Text = (CHAR16 *)Loaded->LoadOptions;
  At = StrStr (Text, L"mode=");
  if (At == NULL) { return 0; }
  At += 5;
  while (*At >= L'0' && *At <= L'9' && Value < 1000) { Value = Value * 10 + (*At - L'0'); At++; }
  return Value;
}

STATIC UINT32 MmioRead (UINTN Offset)
{
  return *((volatile UINT32 *)(UINTN)(APSS_WDT_PA + Offset));
}

STATIC VOID MmioWrite (UINTN Offset, UINT32 Value)
{
  *((volatile UINT32 *)(UINTN)(APSS_WDT_PA + Offset)) = Value;
}

STATIC VOID DumpWdt (VOID)
{
  Print (L"MiroWdtTest: WDT en=%08x bark=%08x bite=%08x rst=%08x\n",
         MmioRead (WDT_EN_OFF), MmioRead (WDT_BARK_OFF), MmioRead (WDT_BITE_OFF), MmioRead (WDT_RST_OFF));
}

EFI_STATUS EFIAPI UefiMain (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  UINTN Mode = ParseMode (ImageHandle);
  UINTN Index;

  Print (L"MiroWdtTest: mode %d, APSS_WDT pa 0x%lx\n", Mode, (UINT64)APSS_WDT_PA);

  if ((Mode == 1) || (Mode == 3) || (Mode == 5)) {
    EFI_STATUS Status = gBS->SetWatchdogTimer (0, 0, 0, NULL);
    Print (L"MiroWdtTest: SetWatchdogTimer(0) -> %r\n", Status);
  }

  if ((Mode == 4) || (Mode == 5)) {
    DumpWdt ();
  }

  if ((Mode == 2) || (Mode == 3)) {
    for (Index = 0; Index < 40; Index++) {
      MmioWrite (WDT_RST_OFF, 1);
      gBS->Stall (1000000);
    }
    Print (L"MiroWdtTest: 40 mmio pets done\n");
    DumpWdt ();
  } else if (Mode == 10) {
    gBS->Stall (5 * 1000000);
  } else if (Mode == 11) {
    gBS->Stall (60 * 1000000);
  } else if (Mode == 9) {
    /* immediate reset: proves this app runs and measures loader time */
  } else {
    gBS->Stall (40 * 1000000);
  }

  Print (L"MiroWdtTest: resetting\n");
  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  gRT->ResetSystem (EfiResetWarm, EFI_SUCCESS, 0, NULL);
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
  CpuDeadLoop ();
  return EFI_SUCCESS;
}