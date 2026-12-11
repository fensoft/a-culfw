# Firmware for the MAX! Cube

## User manuals

- English: [MQTT setup](https://github.com/fensoft/ha-max-cube/blob/main/README.md#connect-your-cube) · [Firmware updates](https://github.com/fensoft/ha-max-cube/blob/main/README.md#firmware-updates)
- Français : [Configuration MQTT](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/fr.md#connect-your-cube) · [Mises à jour du micrologiciel](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/fr.md#firmware-updates)
- Español: [Configuración MQTT](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/es.md#connect-your-cube) · [Actualizaciones del firmware](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/es.md#firmware-updates)
- Italiano: [Configurazione MQTT](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/it.md#connect-your-cube) · [Aggiornamenti del firmware](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/it.md#firmware-updates)
- Deutsch: [MQTT-Einrichtung](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/de.md#connect-your-cube) · [Firmware-Updates](https://github.com/fensoft/ha-max-cube/blob/main/docs/manual/de.md#firmware-updates)

The remaining build, migration and protocol references are technical English
documentation. Wire commands and payloads are language-independent.

**Recovery-v3 hardware status, 2026-12-01:** production cold boot, Ethernet updating and
USB updating passed on the physical SAM7X256 at `10.68.69.121`. Remote `B01`,
signed Ethernet update to `net3-hw6`, USB UF2 copy and automatic application
restart were verified. `B02` ROM entry and full flash readback also passed.
Deliberate power-cut testing remains outstanding. See [RECOVERY.md](RECOVERY.md).

## Ethernet and USB recovery bootloader (v4 signatures)

Recovery v4 replaces the shared HMAC secret with ECDSA P-256/SHA-256. Firmware
contains only the public key; the signing private key stays outside the checkout
and in a protected GitHub environment secret for releases. On 2026-12-01 the
physical Cube was migrated to v11-dev-4 / recovery v4 with complete flash
readback, rejected an invalid signature, and passed Ethernet and USB updates
with automatic restart. Following the user's power-cycle and normal-startup
retry without the button, Ethernet and USB both reported v11-dev-4 / recovery v4.
Initial probes timed out; repeat checks passed without a firmware change.
Migrating from v3 requires a complete B02/ROM installation; subsequent updates
use USB or Ethernet with the public verification key. See [RECOVERY.md](RECOVERY.md).

The current Cube bootloader supports Ethernet HTTP uploads and USB mass storage
at the same time. Both paths accept a signed `CUBE_RECOVERY.uf2` package, stage
it in external flash, verify it, and install it without overwriting the bootloader.
An interrupted installation is retried from staging on the next boot.

**Migration from the legacy USB loader changes the application address from
`0x104000` to `0x110000`; v3-to-v4 keeps `0x110000`.**
Install the matching bootloader and application together using the generated
`CUBE_RECOVERY_FULL.bin` through ROM SAM-BA at flash offset `0` (CPU address
`0x00100000`). Legacy `.bin` files and the old USB bootloader are not compatible
with this layout. Do not copy the full installation image to a USB drive.

Commands on the running application:

- `B00`: normal reset.
- `B01`: enter Ethernet + USB recovery. Holding the underside button during
  power-up also enters recovery. An invalid application enters it automatically.
- `B02`: select ROM SAM-BA and reset, without erasing internal or external flash.
  This command reports an error and stays in the application if ROM selection fails.

For your one-time migration, send `B02`, close the serial connection, connect
with desktop SAM-BA 2.x (select the actual SAM7X board), unlock internal flash,
write and verify `CUBE_RECOVERY_FULL.bin`, execute **Boot from Flash (GPNVM2)**,
and reconnect power. A working `B02` avoids the J1 erase procedure. If the running
application is broken, J1 remains the hardware ROM recovery path; it erases the
internal firmware. ROM SAM-BA has no Ethernet service.

See [RECOVERY.md](RECOVERY.md) for building, local signing-key provisioning,
Ethernet upload commands, USB updates, flash layout and recovery limits.
The new bootloader has host tests and cross-build validation. Interrupted-power
behavior is tested in simulation; deliberate hardware power-cut testing remains.

## Configuration over USB serial

1. Connect USB and Ethernet, then let the firmware start normally.
2. On Windows, open [KiTTY](https://www.9bis.net/kitty/?zone=en), select **Serial**
   and the Cube's COM port from Device Manager (e.g. `COM4`). Disable flow control;
   the baud rate does not matter for USB CDC.
3. Replace the credentials below and send each command followed by Enter:

   ```text
   qmip192.168.1.xxx
   qmport1883
   qmuserYOUR_USERNAME
   qmpassYOUR_PASSWORD
   qmsave
   ```

Use no separator or quotes around values. For anonymous access, send `qmuser`
and `qmpass` without values. `qmsave` applies and persists the settings; `qmshow`
shows the pending configuration without revealing credentials.

See [MQTT.md](MQTT.md) for more options.

Single-radio MQTT builds use the bounded two-stage [MAX RX pipeline](RX_PIPELINE.md),
including packet-length validation, priority ACK handling and optional diagnostics.

Investigation instrumentation is disabled by default. Use `DIAGNOSTICS=1` only
for an explicitly chosen debug build; see [RADIO_DIAGNOSTICS.md](RADIO_DIAGNOSTICS.md).
The functional watchdog/recovery option remains independent.
