# Firmware for the MAX! Cube


## Cube web flasher — flash and configure from your browser

**[Open the Cube web flasher →](https://fensoft.github.io/a-culfw/)**

Install the Cube bootloader and a-culfw, then configure Home Assistant/MQTT from
one web page. Use **desktop Chrome, Edge or ChromeOS** with a USB data cable.
The page communicates directly with the Cube through Web Serial, replacing the
Cube recovery steps in SAM-BA 2.xx. Android Chrome and iOS are not supported.

### Flash firmware from a GitHub release

**J1 recovery permanently erases the original firmware.** Note your Cube's RF
address first. The original firmware cannot be restored from an encrypted backup.

1. Open the web flasher and follow **01 / Prepare**: disconnect power, short J1,
   briefly connect and disconnect USB, then **remove the J1 short** and reconnect.
2. Click **Connect Cube** and select the ROM recovery serial port.
3. In **02 / Install**, select **GitHub release**, choose standard Cube, Cube x4
   or bootloader only, then click **Load release firmware**. The page loads the
   release files and verifies their SHA-256 checksums; no manual ZIP extraction
   is needed. Local `.bin` files are also supported.
4. Confirm the selected files and click **Flash & verify**. Keep USB connected
   until the page reports success. It reads back the programmed data and enables
   boot-from-flash only after verification completes.
5. Unplug and reconnect USB to start the application. If you chose bootloader
   only, finish with the [USB drive procedure](#flashing-a-culfw) below.

The flasher detects AT91SAM7X256 and SAM7X512 Cube chips. It writes the bootloader
at `0x100000` and the optional application at `0x104000`.
**Real-board validation is still required**; see the
[flasher documentation](web-flasher/README.md) for test status and recovery details.

### Set up Home Assistant and MQTT

After booting the application normally, connect Ethernet and use **03 / Home
Assistant** on the same page. It explains broker setup and MQTT discovery, and
lets you enter the broker's IPv4 address, port, username and password.

- **Save MQTT settings to Cube** opens the running firmware's USB serial port,
  saves the configuration, then runs and displays `qmshow`.
- **Load settings** runs `qmshow` without saving and fills the broker and port.
  The firmware reports only whether credentials are set, so username/password
  fields remain unchanged. Saving also keeps the password in the form.

No further J1 erase is needed for MQTT configuration. Credentials are excluded
from the session log. See [MQTT.md](MQTT.md) for the full firmware documentation.

### Publish or host the web flasher

To publish the page after committing and pushing, set the repository's
**Settings → Pages → Source** to **GitHub Actions**, then run
**Actions → Cube web flasher → Run workflow**. This deploys the page with the
latest published release firmware. Subsequent published releases and successful
firmware builds also refresh the deployment.

For local hosting, serve the included [web-flasher directory](web-flasher/)
over HTTPS or localhost. See the [setup instructions](web-flasher/README.md).

## Required tools for desktop flashing

SAM-BA 2.xx: https://www.microchip.com/DevelopmentTools/ProductDetails/PartNO/Atmel%20SAM-BA%20In-system%20Programmer

## Firmware downloads for manual flashing

Download `a-culfw-firmware.zip` from the [GitHub releases](https://github.com/fensoft/a-culfw/releases).
The `.bin` files are inside the archive under `culfw/Devices/CUBe/`
(`a-culfw-firmware.zip\culfw\Devices\CUBe`). Extract them before flashing.

## Flashing the bootloader with desktop SAM-BA

Both browser and desktop workflows require the same destructive J1 procedure
below. The desktop SAM-BA instructions remain available as a fallback.

- Disconnect power and open the Cube case to access the J1 pins inside.
- Short the J1 pins on the Cube, then briefly connect and disconnect the USB cable to erase the existing firmware and unlock the flash memory.

**Warning:** This erases the original firmware permanently. It cannot be restored because no unencrypted version is available!

- Remove the short across J1 and reconnect the USB cable.
- On Windows, a new COM port appears in Device Manager.
- Run SAM-BA as administrator.
- Select the new COM port under "Select the connection".
- Under "Select your Board", select at91sam7x256-ek or at91sam7x512-ek, depending on the installed microcontroller.
- Click Connect.
- Select the Flash tab.
- Under "Send File Name", select bootloader_CUBE.bin.
- Click Send File.
- When asked whether to lock the flash memory, select No.
- In the Scripts field, select "Boot from Flash (GPNVM2)".
- Click Execute.
- Close SAM-BA and disconnect the USB cable.

Alternative to SAM-BA on Linux: https://forum.fhem.de/index.php/topic,38404.msg378455.html#msg378455

## Flashing a-culfw

- To activate the bootloader, press and hold the button on the underside of the Cube.
- Connect the USB cable.
- Release the button.
- If a-culfw is already installed on the Cube, the bootloader can also be activated through a terminal connection using the "B01" command.
- When the bootloader is active, the D1 power LED flashes four times per second.
- Copy CUBE_BL.bin to the USB drive provided by the bootloader.
- After a successful transfer, the Cube restarts and the D1 power LED flashes once per second.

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

## Home Assistant dashboard

The optional [MAX! Cube dashboard](homeassistant/README.md) provides an overview,
everyday controls, detailed diagnostics and maintenance confirmations. No firmware
change is required. Its files are included under `culfw/Devices/CUBe/homeassistant/`
in the firmware release archive.
