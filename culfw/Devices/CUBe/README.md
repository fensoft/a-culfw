# Firmware for the MAX! Cube



## Required tools for desktop flashing

SAM-BA 2.xx: https://www.microchip.com/DevelopmentTools/ProductDetails/PartNO/Atmel%20SAM-BA%20In-system%20Programmer

## Firmware downloads for manual flashing

Download `a-culfw-firmware.zip` from the [GitHub releases](https://github.com/fensoft/a-culfw/releases).
The `.bin` files are inside the archive under `culfw/Devices/CUBe/`
(`a-culfw-firmware.zip\culfw\Devices\CUBe`). Extract them before flashing.

## Flashing the bootloader with desktop SAM-BA

The bootloader installation procedure below requires J1 recovery.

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

## Entering ROM SAM-BA from the application

Send `B02` followed by Enter on the running firmware's command connection.
The Cube selects its built-in ROM SAM-BA loader and resets; USB disconnects
and reappears as the SAM-BA device. This does not erase the application or
the custom bootloader, and does not require the J1 jumper. `B01` still enters
the custom USB mass-storage bootloader; `B00` still performs a normal reset.
If selecting ROM fails, the command reports an error without resetting.

Connect using desktop SAM-BA as described above. Unlock flash regions if
needed before writing. Use the correct image and address: the custom
bootloader (or a standalone `CUBE.bin`) starts at flash offset `0`, while
`CUBE_BL.bin` starts at offset `0x4000` (CPU address `0x00104000`) and requires
the custom bootloader to remain installed.

After programming and verification, execute **Boot from Flash (GPNVM2)** in
SAM-BA, then reset or reconnect power. Until that bit is set again, resets
continue to enter ROM SAM-BA. This command requires working application
firmware; J1 remains the recovery method when the application cannot run.
The software entry sequence still needs verification on a physical Cube.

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
