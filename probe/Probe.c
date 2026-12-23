// Minimal non-persistent protocol check for the Poco F1.
#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

static VOID Say(EFI_SYSTEM_TABLE *St, CHAR16 *Text)
{
    if (St->ConOut)
        St->ConOut->OutputString(St->ConOut, Text);
    St->BootServices->Stall(250000);
}

EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image, EFI_SYSTEM_TABLE *St)
{
    EFI_BOOT_SERVICES *Bs = St->BootServices;
    EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = NULL;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Color = { 40, 180, 30, 0 };
    EFI_LOADED_IMAGE_PROTOCOL *Loaded = NULL;
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    VOID *Pointer = NULL;
    EFI_STATUS Ret;

    Say(St, L"PROBE 1: EFI entry reached\r\n");
    Ret = Bs->HandleProtocol(Image, &gEfiLoadedImageProtocolGuid,
                             (VOID **)&Loaded);
    if (!EFI_ERROR(Ret) && Loaded) {
        Say(St, L"PROBE 2: Loaded Image OK\r\n");
        if (Loaded->DeviceHandle)
            Ret = Bs->HandleProtocol(Loaded->DeviceHandle,
                       &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
        Say(St, Fs ? L"PROBE 3: Simple FS present\r\n" :
                     L"PROBE 3: Simple FS absent\r\n");
    } else {
        Say(St, L"PROBE 2: Loaded Image missing\r\n");
    }
    Ret = Bs->LocateProtocol(&gEfiGraphicsOutputProtocolGuid, NULL,
                             (VOID **)&Gop);
    if (!EFI_ERROR(Ret) && Gop && Gop->Mode && Gop->Mode->Info) {
        Say(St, L"PROBE 4: GOP present, testing BLT\r\n");
        Ret = Gop->Blt(Gop, &Color, EfiBltVideoFill, 0, 0, 0, 0,
                       100, 100, 0);
        Say(St, EFI_ERROR(Ret) ? L"PROBE 5: BLT failed\r\n" :
                               L"PROBE 5: BLT OK\r\n");
    } else {
        Say(St, L"PROBE 4: GOP unavailable\r\n");
    }
    Ret = Bs->LocateProtocol(&gEfiAbsolutePointerProtocolGuid,
                             NULL, &Pointer);
    Say(St, EFI_ERROR(Ret) ? L"PROBE 6: no EFI touch\r\n" :
                           L"PROBE 6: EFI touch present\r\n");
    Say(St, L"PROBE PASS: returning to U-Boot\r\n");
    return EFI_SUCCESS;
}
