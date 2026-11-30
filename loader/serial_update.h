#ifndef JCOS_SERIAL_UPDATE_H
#define JCOS_SERIAL_UPDATE_H

#include "uefi.h"

/* Run before loading either boot artifact and before ExitBootServices.
 * Paths refer to one verified generation, or the legacy installation. */
EFI_STATUS jup_prepare(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, CHAR16 **kernel, CHAR16 **rootfs);

#endif
