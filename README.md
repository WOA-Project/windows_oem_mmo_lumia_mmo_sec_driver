# MMO security driver

`mmo_sec_driver.sys` is a standalone ARM64 KMDF reconstruction of the Lumia
OEM security driver. It exposes a device-control interface for secure
provisioning and platform services, then translates those requests into the
recovered shared-memory, firmware, storage, and peer-driver protocols. It is
not a generic security framework: many request layouts and operation values
remain device-specific, address-anchored projections of the available binary
evidence rather than recovered private-PDB declarations.

## Device lifetime and request flow

[`src/driver.c`](src/driver.c) creates the KMDF device interface and
`\DosDevices\NokiaSec` symbolic link, registers shutdown notification, and
installs a sequential default queue. During hardware preparation,
[`src/lifecycle.c`](src/lifecycle.c) starts a system worker. The worker runs
the explicit initializer list in [`src/worker.c`](src/worker.c); each
initializer failure is logged, but does not stop later initialization steps.
Once the list finishes it marks initialization complete and releases the
device semaphore. Shutdown stops the recovered SSM timer before completing
the shutdown IRP.

The queue callback saves the request and its 32-bit control code in a
device-parented work item. [`src/dispatch.c`](src/dispatch.c) handles the
caller-context notification before queueing ordinary requests: its
`0x9c412524` IOCTL requires a 12-byte record of three `ULONG`s. Other requests
are serialized in [`src/ioctl.c`](src/ioctl.c) behind the startup semaphore,
with a recovered ten-second relative wait. Dispatch validates fixed and
variable buffer lengths, including overflow checks, before invoking command
adapters. The route table retains dozens of recovered code/length/handler
associations; an address suffix identifies a binary location, not a claimed
original symbol name.

The private device-control family uses device type `0x9c41`, buffered method,
and any-access semantics. Important special requests are firmware set
(`0x9c4124a8`), firmware query/read (`0x9c4124a4` / `0x9c4124bc`), last-result
retrieval (`0x9c4124b0`), and debug setting (`0x9c412454`). Firmware records
carry a UTF-16 name, vendor GUID, and fixed-width length/attribute fields;
[`src/firmware_ioctl.c`](src/firmware_ioctl.c) checks the full variable input
before [`src/firmware.c`](src/firmware.c) calls the Windows firmware
environment APIs. The last-results request returns status plus the two raw
secure result words. Several other codes deliberately retain
`STATUS_NOT_SUPPORTED` or legacy failure paths.

## Secure and platform backends

[`src/hal.c`](src/hal.c) implements the secure-call bridge. Its raw operation
IDs (including `0xf0000012` for applet invocation and `0xf0000030` for the
SCM handshake) are secure-protocol values, **not Windows IOCTLs**. A seven-
`ULONG` descriptor at shared mapping +`0x1000` carries a raw operation,
reserved word, and five arguments. Secure applet names are resolved through
[`src/recovered.c`](src/recovered.c); [`src/fixed_commands.c`](src/fixed_commands.c)
and [`src/request_backends.c`](src/request_backends.c) build their individual
fixed or variable packet formats for applets such as `PA_OTP`, `PA_CA`,
`PA_SIMLOC30`, `PA_PVK`, and `PA_UEFIVAR`. Completion preserves both raw
result words and translates the first failing result to an NT status.

The address domains in those packets matter. The secure descriptor contains
32-bit physical addresses; `MmoHalPhysical32` rejects values above `MAXULONG`.
[`src/memory_backend.c`](src/memory_backend.c) allocates separate contiguous
64-KiB command-arena and 16-KiB state regions below 4 GiB. The portable arena
implementation in [`src/shared_memory.c`](src/shared_memory.c) uses
backing-relative links and a recovered header/payload layout instead of
writing native pointers into the wire format. HAL allocation and command
mutexes protect arena updates and secure calls independently. The SCM
transport envelope is a different 48-byte structure with 64-bit native
virtual-address fields; it must not be confused with the physical-address
descriptor.

[`src/transport.c`](src/transport.c) registers for three distinct interface
arrival channels—SSM, DiagCSI, and SCM—and owns a separate WDF target for each.
It opens targets on arrival and reports not-ready when the required peer is
absent. Their IOCTLs belong to different layers: the interface transport uses
`0x00568004`; SSM state uses `0x80092408`, `0x80092414`, or `0x8009241c`;
DiagCSI NV setup/exchange uses `0x80092440` / `0x80092444`. The memory service
also sends SSM code `0xc3514004`, while `0x02000705` is a command embedded in a
DiagCSI packet, not its transport IOCTL. The SSM backend reads NV state,
applies transitions through `PA_OTP`, and manages its shutdown timer in
[`src/ssm_backend.c`](src/ssm_backend.c) and
[`src/ssm_diag.c`](src/ssm_diag.c).

Other production paths include registry, file, volume/partition, identity,
and UEFI-variable operations in [`src/file_services.c`](src/file_services.c);
SIM-lock and power protocols in [`src/simlock_power.c`](src/simlock_power.c);
SD/SWD support in [`src/sd_swd.c`](src/sd_swd.c); and event registration in
[`src/notifications.c`](src/notifications.c). Notifications retain references
to at most three event objects under a wait lock. The route for IOCTL
`0x9c412410` exposes the built-in two-mode self-test: rerun initialization or
exercise the SIM-lock path with its recovered public buffer extents. This is
production behavior, distinct from a development test suite.

## Build and release boundaries

Requires EWDK 16299, MSVC 14.13.26128, Windows SDK 10.0.16299.0, and KMDF 1.15.
From this depot root, run:

```powershell
.\Build.ps1 -EwdkRoot E:\ -Configuration Release
.\Build.ps1 -EwdkRoot E:\ -Configuration Debug
```

`Build.ps1` builds the single [solution](mmo_sec_driver.sln), which contains
[mmo_sec_driver.vcxproj](mmo_sec_driver.vcxproj). Both configurations target
ARM64; images are written to
`build\ARM64\<configuration>\mmo_sec_driver.sys`. The project links a native
KMDF driver with `/kernel` and `/GS`, with signing disabled. This depot is
source/project-only and has no sibling-depot or parent-build dependency.

The image is unsigned and is neither original private source nor a
hardware-certified replacement. Original WPP instrumentation, optional
startup dumps, and debug-file logging are omitted. Malformed-input handling
and failed-object-creation safety behavior intentionally differ from the
original. The SCM/SSM/DiagCSI peers, firmware services, and device hardware
still require integration validation; in particular, secure physical
addresses must remain below 4 GiB. No development tests, fixtures, signing
material, or original binary are included.
