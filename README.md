# Hyperspawner

![Hyperspawner](docs/media/banner.png)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) testing mod. The **Item Spawner** puts any solid item on its belt at the rate you type in, up to 240,000 items a minute, or as fast as the belt takes them; the **Fluid Spawner** does the same for any liquid or gas in a pipe. The **Item Sink** and **Fluid Sink** take everything they're given, or up to a limit, and show the rate they measure. It keeps up with [Hyperbelt](https://github.com/josh-tf/hyperbelt) belts (up to the Flux's 240,000 a minute) and [Teleport Logistics](https://github.com/josh-tf/teleport-logistics) inputs.

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers.

## What you get

<img alt="Hyper Item Spawner, Hyper Fluid Spawner, Hyper Item Sink and Hyper Fluid Sink, with what each moves" src="docs/media/lineup.png" width="860">

All four are in the build menu under **Production > Spawners**, free and unlocked from the start.

## Use

1. Build menu > Organization > Storage > **Item Spawner**. It's free and unlocked in every save.
2. Connect a belt to its output (the storage container's output side).
3. Press the interact key on it, pick an item, type a rate and press **Set**. A rate of 0 means as fast as the belt takes.

Every player can change any spawner. The setting is saved with the game.

## Build

```sh
systemd-run --user --scope -p MemoryHigh=16G -p MemoryMax=18G -p MemorySwapMax=2G bash scripts/build.sh
```

`scripts/build.sh --editor-only` compiles the Linux editor build only (about 2 minutes), to check the code.
