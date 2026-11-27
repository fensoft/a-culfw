# Firmware for the MAX! Cube


## Required tools

SAM-BA 2.xx: https://www.microchip.com/DevelopmentTools/ProductDetails/PartNO/Atmel%20SAM-BA%20In-system%20Programmer
a-culfw: https://www.mediafire.com/folder/iuf7lue8r578c/a-culfw

## Flashing the bootloader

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
- When the bootloader is active, D1 flashes four times per second.
- Copy CUBE_BL.bin to the USB drive provided by the bootloader.
- After a successful transfer, the Cube restarts and D1 flashes once per second.

## MQTT / Home Assistant

Native MQTT without TLS and Home Assistant discovery: [configuration and usage](MQTT.md).
