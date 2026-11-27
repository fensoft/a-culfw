# MAX! Cube browser recovery flasher

A static, dependency-free replacement for the **Cube recovery operations** in
SAM-BA 2.xx. It communicates with the chip's SAM-BA ROM using Web Serial.
Supported targets are AT91SAM7X256 and AT91SAM7X512 MAX! Cube boards.
This is not a general replacement for SAM-BA's other boards and applets.

## Open the page

Use desktop Chrome/Edge or ChromeOS. Serve this directory over HTTPS or localhost;
opening `index.html` as a local file is not supported. For example, from this directory:

```sh
python -m http.server 8765 --bind 127.0.0.1
```

Then visit <http://localhost:8765>. Any static web server works; no build or install
step is required. The repository also includes a manually triggered **Cube web
flasher** GitHub Actions workflow that tests and deploys this folder to GitHub
Pages. Set the repository's Pages source to **GitHub Actions** before running it.
The flasher is also included in firmware release archives. Publishing a release
also deploys the page with that release's firmware. Successful firmware builds
refresh the page from the latest published release as well, including when the
release was created by GitHub Actions. Manual deployment uses the latest published
release. Deployment waits for the firmware ZIP upload to finish.

The default **GitHub release** source loads the bootloader and selected application
with **Load release firmware**, shows the release tag, and verifies SHA-256 before
allowing flashing. No manual ZIP extraction is needed. GitHub's release download
endpoint does not provide reliable browser CORS access, so the deployment downloads
the ZIP, extracts only the three Cube binaries and stages them beside the page.
All firmware requests stay on the page's origin; no third-party proxy is used.

For a local server, download the release ZIP and stage it once before opening the page:

```sh
python stage_release.py /path/to/a-culfw-firmware.zip --tag v9
```

Use the downloaded release's actual tag. The generated `firmware/` directory is
ignored by Git. Without staged firmware, choose **Local files** instead.

Android Chrome and iOS browsers do not expose native Web Serial. Chromium-based
does not by itself guarantee compatibility: the browser must implement Web Serial
and the OS must expose the Cube as a serial port. Windows may need the legacy
Atmel USB CDC driver. Keep its serial driver rather than installing WinUSB.
On Linux, ensure your account has permission to open serial ports.

## Recover / install

1. Note the Cube's RF address before erasing. Disconnect all power and open the case.
2. Short J1, briefly connect USB power, then disconnect USB. **This permanently
   erases the original firmware. An encrypted backup cannot restore it.**
3. Remove the J1 short, reconnect USB, close other serial programs, and select
   the recovery serial port with **Connect Cube**.
4. Keep **GitHub release** selected, choose Cube firmware, Cube x4 firmware or
   bootloader only, then click **Load release firmware**. Check the displayed tag.
   Alternatively select **Local files** and choose the extracted Cube binaries.
5. Check the file confirmation and click **Flash & verify**. Keep this tab active
   and USB connected. Word-by-word programming and read-back can take several minutes.
6. After success, unplug and reconnect USB. With only the bootloader installed,
   hold the underside button while reconnecting, release it, and copy the
   application `.bin` to the Cube's USB drive.

Firmware is downloaded only when you click **Load release firmware** and is never
uploaded. Release downloads are checked against the staged release manifest.
The displayed SHA-256 identifies the selected bytes; it is not a signature. Use trusted release
files. File names and ARM startup checks catch common mistakes, but cannot prove
that an arbitrary binary is correct for the board.

## Home Assistant and MQTT setup

The page's **03 / Home Assistant** section walks through installing a broker,
enabling the MQTT integration/discovery and configuring the Cube over USB.
After flashing, boot the application normally with Ethernet connected and J1
open. Enter the broker's LAN IPv4 address, port and credentials, then click
**Save MQTT settings to Cube** and select the normal firmware's serial port.
Disconnect any recovery session before doing this. No J1 erase is needed.

The browser first probes `qmshow`, stages each value with an acknowledgement,
requires `MQTT saved` from `qmsave` and checks the stored configuration flags
with `qmshow`. It closes the serial session afterward. Credentials are not logged,
uploaded or saved in browser storage; the password field stays unchanged after saving.
Both Save and **Load settings** display the `qmshow` response. Load sends only
`qmshow` and fills the broker and port without saving. It leaves the username and
password fields unchanged because the firmware exposes only credential set/empty
flags, not their values. `qmshow` reports staged values and whether any saved
configuration exists; it does not prove staged values match storage or broker connectivity.
Empty username/password fields explicitly select anonymous access and clear
previous credentials. Validation rejects serial-command injection, invalid IPs,
ports and credentials exceeding the firmware's 96-byte UTF-8 limit.

Saving confirms Cube storage, not broker connectivity. Check discovery in HA
and the retained `max/bridge/info` diagnostic topic. The section includes manual
serial/TCP commands and links to the official
[MQTT guide](https://www.home-assistant.io/integrations/mqtt/) and
[Mosquitto instructions](https://github.com/home-assistant/app-mosquitto/blob/main/mosquitto/DOCS.md).

## Implementation and recovery

- `N#` enters binary mode; `w` and `W` read/write little-endian words.
- Chip ID is read at `0xFFFFF240` before any writes. Flash capacity comes from
  the identified chip, not a user-supplied board selection.
- The Cube's 18.432 MHz oscillator and live PMC PLL/MCK registers determine flash
  timing. The USB monitor's running clock is not changed.
- Bootloader goes at `0x100000`, limited to 16 KiB. An optional application goes
  at `0x104000`. Each page is padded with `0xFF`, written using aligned 32-bit
  accesses, committed through its EFC, and read back in full.
- The 512 KiB variant uses a second EFC beyond `0x140000`, with bank-relative pages.
- GPNVM2 is cleared and checked before programming, then set and checked only
  after all selected images verify. Touched locked regions are unlocked; flash
  is never locked, security is never enabled, and no software erase-all is issued.
- Stop completes the current page and leaves ROM boot selected. Errors close the
  session; reconnect in ROM recovery and reflash. Do not try to boot a partial
  image. If ROM recovery no longer enumerates, repeat the physical J1 procedure.
- Programming touches only the selected internal-flash pages. It does not write
  external DataFlash configuration. J1 itself remains a destructive hardware action.

## Validation

With Node.js 22 or later, run `node --test *.test.mjs` (or `npm test`).
Run `python -m unittest stage_release_test.py` for release archive extraction.
Release tests check variant selection, missing assets and checksum/size failures.
Tests model the serial byte stream and flash page latches, including fragmented
responses, both chip sizes, bank crossing, padding, read-back failures, errors,
cancellation, timeouts, unplug and refusal of unsupported targets.

The UI has been checked in Chromium at desktop and narrow viewport sizes.
**Real Cube USB/ROM operation still needs hardware validation**, including both
chip variants and their host drivers. Mock protocol tests cannot establish that.
Register/flash behavior follows the board headers and EFC implementation in
this repository: [board definitions](../AT91SAM7X256.h),
[clock](../board.h), [flash driver](../../../at91lib/efc/efc.c), and
[bootloader memory map](../bootloader/bootloader_CUBE_flash.lds).
