# Optional watchdog and MAX radio recovery

`AUTO_RECOVERY=1` enables the functional recovery policy independently of
[diagnostics](RADIO_DIAGNOSTICS.md). Its default remains0. Diagnostics default0
and do not have to be enabled to use the watchdog.

## Functional profile

Build application and matching Recovery with `AUTO_RECOVERY=1 DIAGNOSTICS=0`.
Recovery leaves write-once WDMR available and services the reset-default watchdog
at finite initialization, authentication, programming and main-loop checkpoints.
It does not feed unbounded SPI/status waits. Application configuration is read
back; an older Recovery that already disabled the watchdog is not mistaken for
active protection. An application-only update cannot upgrade Recovery.

The application requests approximately8s hardware protection. Only completed
outer-loop checkpoints feed it; legacy nested protocol feeds and IRQ feeds are
suppressed. If MAX RX has first been observed, persistent OFF/unhealthy MAX state
causes RX reinitialization after5s, another attempt10s later and processor/
peripheral reset after another10s without recovery. TX/ACK activity resets the
candidate interval; selecting another protocol disarms it. **RF silence is not a
failure condition.** Deliberately selecting OFF is recovered too: this policy is
not appropriate where sustained manual OFF is required.

This profile retains only the12-byte boot guard at its existing address. It has
no trace/heartbeat journal dependency and performs no diagnostic flash writes.
The sealed guard limits repeated unhealthy boots; stable RX clears the streak.

## Diagnostic profile

Both options1 retain the existing80-byte exception/heartbeat handoff and durable
incident archive. Recovery is an archive consumer, not an application tracing
build: enabling its diagnostic option does not link application USB/phase hooks.
Explicit verified journal/staging page configuration is required; application and
Recovery must agree. Never use installation-specific pages as public defaults or
overwrite unknown/non-owned DataFlash pages.

The separate12-byte boot guard starts at0x20f3a4 and the80-byte record at0x20f3b0.
Application stack painting starts above0x20f400; opted-in Recovery starts its stack
below the guard. The same guard is protected in watchdog-only Recovery. Linkers
retain the3KiB application/8KiB Recovery stack floors. Do not mix RAM/layout ABIs
or lower assertions to make a build fit. A stale/invalid archive is not evidence
of a new crash, and a last RF API caller PC is not a faulting instruction.

## Installation and verification

No build option installs firmware automatically. Full Recovery changes require
the reviewed ROM/SAM-BA backup, image authentication and readback workflow, with
identity/credit mode verified and rollback available. Do not make application
updates overwrite protected Recovery. Host tests and successful builds do not
replace hardware timeout, Recovery access and endurance acceptance.

The separate `CUBE_RECOVERY_TRIAL` development image remains Flash-linked; it is
not an executable RAM payload. Do not use it as normal installed Recovery.
