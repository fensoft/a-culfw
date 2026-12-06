# Cube firmware contributor and agent guide

## Scope

This repository contains a-culfw firmware. The Home Assistant integration and its
native panel live separately at <https://github.com/fensoft/ha-max-cube>.
The Cube MQTT work has used branch `feature/mqtt-ha`; inspect the current branch
and worktree before editing. Do not mix integration source into this repository.

Primary areas:

- `culfw/Devices/CUBe/`: board/build configuration, firmware documentation and tests.
- `culfw/clib/max_mqtt*`: MQTT MAX! bridge, registry, settings, discovery and queues.
- `culfw/clib/`: radio, Ethernet/uIP, NTP and persistence implementations.
- `culfw/scripts/`: release and metadata tooling/tests.
- `.github/workflows/build_firmware.yml`: firmware build/release workflow.

## Requirements to preserve

- Plain local MQTT, configurable broker IP/port/username/password through runtime
  commands. Never commit credentials or depend on a personal mqtt.local.h.
- `MQTT_MAX_DEVICES` defaults to 64. `HAS_MQTT_HA` controls HA discovery.
- Preserve supported protocols and USB. Keep board configuration diffs focused.
- Keep Normal and No credit variants distinct; installed-mode detection must not
  silently switch variants during update.
- Preserve stored registry/settings, original Cube identity and compatibility.
  Read the actual radio address from the Cube's original flash identity; never
  assume `123456` or infer identity from other Cubes' network/radio traffic.
- Keep missing configuration unknown. Distinguish imported/retained settings from
  values confirmed over radio. Discovery text entities must accept their actual
  empty/unknown initialization state without HA minimum-length errors.
- Do not bump EEPROM magic/layout versions as a software release version change.
  Inspect and migrate persistence layouts deliberately if a change requires it.
- Respect radio queue reservations. Automatic clock sync must defer while the
  queue is at `RADIO_QUEUE - 2`, preserving slots and device command statuses.
- Queue coalescing applies only to eligible unsent/unwoken setpoint jobs. Vacation
  packets share radio type `0x40` and must not be coalesced as simple setpoints.
  A radio ACK is not value confirmation; only a matching post-send report for
  the current sequence can mark a setpoint confirmed.

## Console and hardware precautions

Verify every console command against this board's command table and handler
before sending it. Generic CUL command recollections are not sufficient.

**Never send `en` to request NTP.** On this board the leading `e` selects
`eeprom_factory_reset`; trailing characters do not make that safe.
Before any network write, verify the intended Cube identity. Multiple Cubes may
exist. Keep private addresses and credentials out of public docs and test data.

`Zr` reinitializes CC1101/MAX reception; it is not an EEPROM reset. Diagnose RF
state separately from MQTT: fresh bridge telemetry with a stalled RX counter can
still mean a radio problem. Record evidence before resets; a successful `Zr`
recovery does not establish the underlying cause.

NTP currently uses a stored IPv4 address. Do not assume DNS resolution exists
because a commented resolver reference is present. Read the actual networking
implementation before promising hostname support. Allow for the poll interval
when checking clock synchronization.

Do not flash production hardware or run destructive console commands just to
validate a source edit. Use host tests first and coordinate authorized live work.

## Verification

From the firmware repository root, with Python and a host C compiler:

```sh
python culfw/Devices/CUBe/tests/run.py
python culfw/Devices/CUBe/tests/run_stability.py
python -m unittest discover -s culfw/scripts -p 'test_*.py'
```

The C runners accept a compiler command and arguments, for example
`python culfw/Devices/CUBe/tests/run.py /path/to/zig cc`. Release tests need the
documented cryptography dependency. Test discovery enabled/disabled and No credit
variants where relevant. Compile the target variants for firmware build changes.
Simulated cycles do not prove elapsed hardware endurance or real RF reliability.

## Documentation and releases

Keep Cube docs in English. See `culfw/Devices/CUBe/README.md`, `MQTT.md` and
`RECOVERY.md`. Call the user-facing bootloader **Recovery**, without a version
suffix. Do not promise unsupported original-firmware migration procedures.

Use the existing signing, packaging and release workflow. An authorized tag push
can build successfully while publication waits for approval of the protected
`firmware-release` environment. Do not bypass that protection or call the release
published until GitHub confirms it. Never commit signing keys or private exports.
