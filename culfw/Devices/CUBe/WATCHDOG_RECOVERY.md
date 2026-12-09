# Optional watchdog and radio recovery

Build the CUBe application and its matching Recovery with `AUTO_RECOVERY=1`.
The default is unchanged. An older Recovery may have disabled write-once WDMR;
application initialization reads back the requested mode instead of assuming it
was applied. Updating protected Recovery requires the existing ROM/SAM-BA
workflow and a verified backup/full readback, not an ordinary application UF2.

The hardware watchdog is approximately eight seconds. Only a completed outer
application iteration feeds it; legacy nested protocol/clock/PHY feeds are
suppressed, and idle does not pause it. Recovery leaves WDMR untouched and feeds
only at completed startup, authentication, programming and main-loop progress.
Unbounded SPI/status waits must not keep feeding.

After MAX RX has been observed, persistent OFF or an unhealthy MAX radio state
causes RX reinitialization after five seconds, another attempt ten seconds later,
then a processor/peripheral reset if recovery still fails for ten more seconds.
Both current and saved RF selectors return to MAX. TX/ACK activity resets the
candidate interval; another selected protocol disarms it. Silence is not a fault.
This always-listening MAX option also recovers explicitly requested console OFF;
leave it disabled where sustained manual OFF is intentional.

A sealed 12-byte boot counter at `0x20f3a4` survives warm resets. Both linker
layouts exclude it from initialized data and Recovery's stack. Three consecutive
watchdog/marked failed-radio resets keep the Cube in Recovery. After more than
three failures, external-Flash initialization is skipped to avoid retrying a
stuck initializer indefinitely; that limited mode cannot stage updates. A cold
reset retries hardware. Sixty seconds of healthy RX clears the streak.

The application retains its 3 KiB stack floor and Recovery its 8 KiB floor.
No EEPROM/settings layout, credit variant or signing key changes. Test native
policy/guard/register/progress cases and build both credit variants plus Recovery
before coordinating hardware timeout/reboot/endurance acceptance.
