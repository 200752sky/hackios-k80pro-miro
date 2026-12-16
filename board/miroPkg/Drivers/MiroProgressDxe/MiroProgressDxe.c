#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/DebugLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Guid/EventGroup.h>

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL *mGop = NULL;

STATIC VOID
FillScreen (
  IN UINT8 R, IN UINT8 G, IN UINT8 B
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Pixel;
  if (mGop == NULL) return;
  Pixel.Blue = B; Pixel.Green = G; Pixel.Red = R; Pixel.Reserved = 0;
  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  mGop->Blt (mGop, &Pixel, EfiBltVideoFill, 0, 0, 0, 0,
             mGop->Mode->Info->HorizontalResolution,
             mGop->Mode->Info->VerticalResolution, 0);
}

STATIC VOID EFIAPI ReadyToBootHandler (EFI_EVENT Event, VOID *Context)
{
  FillScreen (0x00, 0xFF, 0x00);   // GREEN: BDS ready to boot the OS payload
}

STATIC VOID EFIAPI ExitBootServicesHandler (EFI_EVENT Event, VOID *Context)
{
  FillScreen (0x00, 0x00, 0xFF);   // BLUE: about to hand off to the loader/kernel
}

EFI_STATUS EFIAPI
MiroProgressEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_EVENT  Event;

  Status = gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&mGop);
  if (EFI_ERROR (Status) || (mGop == NULL)) {
    return EFI_SUCCESS;
  }
  // RED: our driver ran => DXE reached this point with a working GOP
  FillScreen (0xFF, 0x00, 0x00);

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ReadyToBootHandler, NULL,
                               &gEfiEventReadyToBootGuid, &Event);
  if (EFI_ERROR (Status)) return EFI_SUCCESS;

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ExitBootServicesHandler, NULL,
                               &gEfiEventExitBootServicesGuid, &Event);
  return EFI_SUCCESS;
}