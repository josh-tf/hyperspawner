# Hyperspawner 0.1.0

Spawners and sinks for testing fast belts and pipes. Beta: keep a backup of saves you test with.

## What you get

- **Hyper Item Spawner:** puts any solid item on its belt at a rate you type in, up to 240,000 a minute, or as fast as the belt takes it (rate 0). Counted against game time, so 240,000 delivers 240,000 a minute.
- **Hyper Fluid Spawner:** puts any liquid or gas in its pipe, in m³ a minute, or as fast as the pipe takes it.
- **Hyper Item Sink** and **Hyper Fluid Sink:** take everything their belt or pipe brings, or up to a limit you type in. Their window and the look-at text show the rate they're taking and the total since they were built.
- **Free and unlocked from the start**, in the build menu under Production > Spawners, each with its own model and icon.
- **Native prompt:** "Press [E] to configure" with your bound key, like the game's own buildings. The same key, Esc or the × closes the window.

Tested on a dedicated server: Item Spawner at 240,000 > Hyperbelt Flux > Teleport Logistics route > Flux > Hyper Item Sink holds 240,000 a minute with no backup.

## Install

Download the zip for your platform (`Hyperspawner-0.1.0-Windows.zip`, `-WindowsServer.zip` or `-LinuxServer.zip`) and extract it into `FactoryGame/Mods/Hyperspawner`. `Hyperspawner-0.1.0.zip` holds all three and is the one mod managers use.

Built for Satisfactory 1.2.6 with SML 3.12.1. Use the same mod version on the server and every client.
