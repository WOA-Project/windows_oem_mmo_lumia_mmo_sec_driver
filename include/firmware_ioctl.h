#ifndef MMO_SEC_FIRMWARE_IOCTL_H
#define MMO_SEC_FIRMWARE_IOCTL_H
#include <ntddk.h>
#include <wdf.h>

/*
 * Translates one observed firmware-set handler; it consumes the 32-bit
 * length/attribute fields in the request buffer and is not a dispatcher.
 */
NTSTATUS
MmoFirmwareSetRequest(WDFREQUEST Request);
#endif
