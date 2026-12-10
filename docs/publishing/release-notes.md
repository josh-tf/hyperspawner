# Hyperspawner 0.1.1

Faster fluids. Beta: keep a backup of saves you test with.

## Fixed

- **Hyper Fluid Spawner and Hyper Fluid Sink no longer stop at 600 m³ a minute.** The game's machine pipe ports move at most 600 a minute, whatever the pipe can carry. Both buildings now go up to 120,000 a minute, so the pipe sets the pace. A rate you type in is still held exactly: a spawner set to 300 still delivers 300.

Tested on a dedicated server: Fluid Spawner at 0 > a 60,000 m³/min modded pipe > Hyper Fluid Sink measures 60,000 a minute once the pipe has filled. A vanilla Mk.2 pipe still measures 600. Big modded pipes hold a lot of fluid, so give a run a minute or two to fill before you read the rate.

## Install

Download the zip for your platform (`Hyperspawner-0.1.1-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperspawner`, replacing 0.1.0. `Hyperspawner-0.1.1.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client.
