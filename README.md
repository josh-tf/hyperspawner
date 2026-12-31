# Hyperspawner

![Hyperspawner](docs/media/banner.png)

[![Get it on ficsit.app](https://img.shields.io/badge/Get%20it%20on-ficsit.app-f28a1e?style=for-the-badge)](https://ficsit.app/mod/Hyperspawner)

An unofficial [Satisfactory](https://www.satisfactorygame.com/) mod: unlimited items and fluids for testing builds. Spawners put any item on a belt, or any fluid in a pipe, at a rate you type in: up to 240,000 items a minute, or as fast as the belt or pipe takes them. Sinks take everything they're given, or up to a limit, and show the rate they measure. Made for testing fast logistics such as [Hyperbelt](https://github.com/josh-tf/hyperbelt) and [Teleport Logistics](https://github.com/josh-tf/teleport-logistics). Get it from [GitHub releases](https://github.com/josh-tf/hyperspawner/releases/latest).

Built for Satisfactory 1.2.6 (CL520140) with SML 3.12.1. Windows client, plus Windows and Linux dedicated servers.

<img alt="Hyper Item Spawner, Hyper Fluid Spawner, Hyper Item Sink and Hyper Fluid Sink, with what each moves" src="docs/media/lineup.png" width="860">

## Get started

1. Build menu > **Production** > **Spawners**. All four buildings are free and unlocked in every save. Prefer them in one place? Pause menu > **Mods** > **Hyperspawner** > **Show in the Hyper build menu tab** moves them to their own **Hyper** tab, shared with the other Hyper mods when installed.
2. Connect a belt or pipe to the port on the front.
3. Use the building (the interact key) to set it up:
   - **Spawners:** pick an item or fluid, type a rate and press **Set**. A rate of 0 means as fast as the belt or pipe takes it.
   - **Sinks:** type a limit, or 0 for no limit. The window shows the rate it's taking, updated every 3 seconds, and the total since it was built.
4. The interact key, Esc or the × closes the window. Tab moves between its buttons and fields, and Enter or Space presses the button with the white outline. Look at a building to see what it's doing.

| Building | Moves | Rate |
| --- | --- | --- |
| Hyper Item Spawner | any solid item, onto a belt | up to 240,000 a minute, or as fast as the belt takes |
| Hyper Fluid Spawner | any liquid or gas, into a pipe | m³ a minute, or as fast as the pipe takes (600 on a Mk.2 pipe) |
| Hyper Item Sink | whatever its belt brings | everything, or up to a limit |
| Hyper Fluid Sink | whatever its pipe brings | everything, or up to a limit |

Rates are counted against game time, so a spawner set to 240,000 delivers 240,000 a minute, not a little under. Any player can change any building, and settings are saved with the game.

[Report a problem](https://github.com/josh-tf/hyperspawner/issues)

Use the same mod version on host and clients, and keep a backup of saves you test with.

## Works with

None of these are needed, but they work well together:

- **[Hyperbelt](https://github.com/josh-tf/hyperbelt)**: a spawner fills a Hyperbelt Flux at 240,000 items a minute.
- **[Hyperpipes](https://github.com/josh-tf/hyperpipes)**: Fluid Spawners deliver as fast as the pipe takes it.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: from Hypermonitors 0.5.2 and Hyperspawner 0.3.1, a monitor on a spawner or sink shows its item, its rate against the one you set, and why it has stopped.

## Help translate

Versions after 0.1.3 follow your game's language. Hyperspawner comes in English, German, French, Italian, Spanish, Brazilian Portuguese, Polish, Russian, Ukrainian, Japanese, Korean, and Simplified and Traditional Chinese.

The translations are AI-made, so some lines may sound wrong. Fixes and new languages are welcome:

- **On GitHub:** edit your language's file in [translations](https://github.com/josh-tf/hyperspawner/tree/main/translations) and open a pull request. For a new language, copy `en.po` and fill in each `msgstr`.
- **By email:** send the English line and your better version to `satisfactory (at) josh.tf`.

## See also

Hyperspawner is part of **[the Hyper series](https://github.com/josh-tf/hyper-series)**. That page shows all the mods and how they work together.

- **[Hyperbelt](https://ficsit.app/mod/Hyperbelt)** ([GitHub](https://github.com/josh-tf/hyperbelt)): six tiers of belt and lift plus the Flux, up to 240,000 items a minute.
- **[Hyperpipes](https://ficsit.app/mod/Hyperpipes)** ([GitHub](https://github.com/josh-tf/hyperpipes)): six tiers of pipe plus the Flux, up to 60,000 m³ of fluid a minute.
- **[Hypermachines](https://ficsit.app/mod/Hypermachines)** ([GitHub](https://github.com/josh-tf/hypermachines)): every production machine, extractor and generator in six tiers plus the Flux, up to 240,000 items a minute.
- **[Hyperdrones](https://github.com/josh-tf/hyperdrones)**: drone ports and drones in six tiers plus the Flux, with routes of many stops.
- **[Hypermonitors](https://github.com/josh-tf/hypermonitors)**: monitors for belts, pipes, machines, power and drone ports, and screens that list them all.
- **[Teleport Logistics](https://ficsit.app/mod/TeleportLogistics)** ([GitHub](https://github.com/josh-tf/teleport-logistics)): send items and fluids between distant factories, and travel between your outposts.
- **[Hypertweaks](https://ficsit.app/mod/Hypertweaks)** ([GitHub](https://github.com/josh-tf/hypertweaks)): 27 quality of life settings, all off until you change one.
- **[Hyperdepot](https://ficsit.app/mod/Hyperdepot)** ([GitHub](https://github.com/josh-tf/hyperdepot)): put items from the Dimensional Depot onto belts, and upload or restock with a key.

## Development

```sh
bash scripts/build.sh
```

`scripts/build.sh --editor-only` compiles the Linux editor build only (about 2 minutes), to check the code. The build imports the models and icons with `scripts/make-assets.py`.

`scripts/self-test.sh` builds a Linux server version with in-game checks (`Private/SelfTest.inl`) into `out/`, after a full build. On a new game it joins spawners to sinks with belts and pipes and counts what they move; on that game saved and loaded again it checks the settings came back. The results are the `SELFTEST` lines in the server's log. Never ship that build.

The models and the build-menu icons are committed as exported ([provenance](assets/PROVENANCE.md)). The banner, logo and lineup come from `node scripts/make-banner.mjs`, and the mod icon from `scripts/make-art.py`.

`translations/` holds the text of the mod, one `.po` file per language. English comes from the source, so change it there and run `python3 scripts/localize.py`. To add a language, copy `en.po` to its code (`de.po`, `pt-BR.po`) and translate each `msgstr`. The build compiles them into the mod.

## Credits

The banner is set in Big Shoulders ([licence](assets/vendor/BigShoulders/OFL.txt)). Satisfactory and FICSIT belong to Coffee Stain.
