# Hyperspawner 0.2.1

Fixes for the rate box and the item list. Beta: keep a backup of saves you test with.

## Fixed

- **Decimal rates** are read as decimals: typing 7.5 now sets 8 a minute (rates are whole numbers), not 75. Thousands separators such as 1,200 or 1 200 still work. If the box holds something that isn't a number, such as -5, Set does nothing and the window stays open.
- **The item list** no longer offers build gun customizations (patterns, materials, paint finishes, skins) or player customizations as items to put on a belt.

## Install

Download the zip for your platform (`Hyperspawner-0.2.1-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperspawner`, replacing 0.2.0. `Hyperspawner-0.2.1.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client.
