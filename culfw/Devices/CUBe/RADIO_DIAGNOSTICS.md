# Optional CUBe diagnostics

Investigation instrumentation is **disabled by default**. It is not required for
the MAX RX pipeline, packet validation, temperature freshness, watchdog or radio
recovery. Host collection can affect timing; these tools do not prove a root cause
or hardware endurance merely because a snapshot looks healthy.

## Build selection

```sh
make -C culfw/Devices/CUBe DIAGNOSTICS=0 all
make -C culfw/Devices/CUBe DIAGNOSTICS=1 all
```

The canonical C/assembly switch is `CUBE_DIAGNOSTICS=0` or `=1`; an absent switch
means0. Make passes it consistently to C and startup assembly. Historical
`RADIO_DIAGNOSTICS=1`/`CUBE_RADIO_DIAGNOSTICS` remain compatibility aliases;
explicit0 disables and the historical empty C define means enabled. Invalid or
conflicting values are rejected. Make tracks option changes to rebuild objects;
use fresh outputs when changing toolchains or custom builders.

Normal and No credit remain separate variants. Diagnostics do not change EEPROM
magic, configuration/registry schemas or release version numbers. The `V` reply
advertises `(Diagnostics: 4)` and, on supported single-radio builds,
`(RX pipeline: 1)`. Collectors also recognize older `-radio-diag*` version suffixes.
Durable export is advertised separately as `(Incident journal: 1)`; RAM-only
builds are never probed for an unsupported journal command.

## Independent watchdog and optional persistence

`AUTO_RECOVERY=1 DIAGNOSTICS=0` keeps functional watchdog/RF recovery without
heartbeat traces, fault capture or journal writes. Its existing default is not
changed by this feature. See [WATCHDOG_RECOVERY.md](WATCHDOG_RECOVERY.md).

`DIAGNOSTICS=1 AUTO_RECOVERY=0` provides RAM observation and exception recording,
not automatic incident persistence. Without matching Recovery, reset or power
loss can destroy evidence. The fault handler halts; it cannot answer TCP while
halted. An enabled hardware watchdog can reset it, but is a separate option.

Enabling both options adds the diagnostic journal/handoff. This requires an
explicitly verified `INCIDENT_PAGE` in both builds, application
`RECOVERY_STAGE_PAGE` matching Recovery `STAGE_PAGE`, and matching Recovery
installed through the reviewed full-image workflow. There are no installation-
specific page defaults. Unknown/non-owned journal storage is not overwritten.
An application-only update does not replace Recovery or migrate its RAM ABI.
It also cannot remove diagnostics from an already-installed diagnostic Recovery;
each image keeps the profile it was built with.

## What is observed

| Read-only query | Evidence |
| --- | --- |
| `qd` | RX/TX state, FIFO status, radio progress and recovery counters |
| `ql` | Loop phases/max duration, IRQ/USB progress, stack watermark/guards |
| `qe0` through `qe7` | Eight live trace entries; sequential reads are not atomic |
| `qg`, `qj0` through `qj7` | Frozen prolonged-OFF frame and caller/source context |
| `qx` | Candidate80-byte ARM7 undefined/prefetch/data-abort record |
| `qr` | Optional [RX pipeline](RX_PIPELINE.md) reject/drop/queue/timing counters |
| `qs`, `qhSSCC` | Journal status and checked chunks, only with diagnostic recovery |

The ARM7 recorder uses no stack, follows no saved pointers and performs no flash
writes from an exception. It captures exception-visible registers, LR/mode and a
completion seal. Same-bank exception SP/LR and interrupted FIQ registers have
limitations. SWI, default-interrupt loops and ordinary deadlocks are not converted
into exceptions. Decode a private80-byte dump with `culfw/scripts/decode_cube_crash.py`
and the exact matching ELF/map; the last RF caller PC is not a faulting PC.

The small warm-reset record is not a power-loss guarantee. With diagnostic
recovery, linkers protect the fixed80-byte record and separate12-byte boot guard;
the3KiB application/8KiB Recovery stack floors must not be reduced to fit a build.
Disabled builds contain no diagnostic state, exception vectors, stack painting,
profiling counters or journal exports. Ordinary RX rejection accounting remains.

## Host capture

Keep `capture_cube_radio.py` beside `capture_cube_lean.py`. The lean collector
defaults to60s snapshots, spaces queries by500ms, drains asynchronous socket data
while idle and requests details on anomalies. It requests QR only when advertised.
The full collector is available for explicitly chosen higher-rate investigation.
Never start two collectors for the same Cube unintentionally.

Both verify MAC/version, use a read-only command allowlist, enforce bounded
duration/size and preserve protocol failures instead of silently treating them
as valid samples. Identity, partial errors and CRC-checked incident exports are
flushed/fsynced. The hard limits are72h and32MiB per session; reconnect backoff
never extends the original deadline. Neither collector resets or reflashes a Cube.

Captures contain private installation/device/temperature/control metadata. Keep
them private and do not attach raw files to public issues. Startup/build failures,
stale telemetry or recovered RX alone do not establish which task caused a freeze.
