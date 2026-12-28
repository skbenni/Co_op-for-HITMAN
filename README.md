<div align="center">

# Co_op for HITMAN

**Play the HITMAN World of Assassination story missions with a friend.**

[![Game version](https://img.shields.io/badge/HITMAN-3.300.1%20(latest)-c8102e)](#installation)
[![Release](https://img.shields.io/badge/release-0.15.0--hm5-4fb3ff)](../../releases)
[![Platform](https://img.shields.io/badge/Windows-Steam%20%7C%20Epic-555)](#installation)
[![License](https://img.shields.io/badge/license-GPL--3.0%20with%20additional%20terms-555)](LICENSE)

**[Download](../../releases/tag/v0.15.0-hm5)** | [Installation](#installation) | [What we added](#what-we-added) | [Extra missions](#extra-missions)

<img src="docs/media/hero.jpg" alt="Two Agent 47s on a street in Budapest, with the partner's name tag, status line and radar" width="100%">

</div>

> [!NOTE]
> **Supports the latest game version: HITMAN 3.300.1** (checked on 27 December 2026).

> [!IMPORTANT]
> **This is a changed version, not the official HITMAN Co-op.** It is based on
> [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop) and is not made,
> supported or endorsed by Jordan Rodrigues. Please don't report problems with this version there.
> If you want the official mod, get it from that project.
> This is a fan project and has nothing to do with IO Interactive.

In the game, the mod's window is called **HM Co-op**. Earlier versions were called Story-Koop.

## See it in action

All clips were recorded in the real game, with a test bot as the second player.

| Marks and the 3-2-1 countdown | Partner leaves and comes back |
|:---:|:---:|
| ![Partner marks a civilian, then a countdown runs](docs/media/partner-mark-countdown.webp) | ![Partner leaves the session and rejoins the mission](docs/media/leave-and-rejoin.webp) |
| [Full video](docs/media/partner-mark-countdown.mp4) | [Full video](docs/media/leave-and-rejoin.mp4) |

<div align="center">

**The new window (F2)**

<img src="docs/media/window-tour.webp" alt="The pages of the co-op window: chat, mission, settings, controls and about" width="664">

[Full video](docs/media/window-tour.mp4)

</div>

<div align="center">

**Your friend gets your custom mission by itself**

<img src="docs/media/mission-sharing.jpg" alt="The friend is asked whether to download the host's custom mission; the host's screen waits for them" width="664">

</div>

The version warning in the window appears because the test bot reports a shorter version number.

## What we added

We started from [Aaron3219's fork](https://github.com/Aaron3219/hitman-coop) (commit `07f196e`) of the original mod.
This is what changed since then:

| | Before | Now |
|---|---|---|
| **Saving** | After a load, the partner lost their outfit, items and progress | **The host saves for both**, by hand and with autosaves: the partner's outfit, items and position, plus kills, bodies and mission progress |
| **Dropping out** | The partner came back with nothing | They get their outfit, items and position back |
| **Loading** | One player's load could restart the other's mission | The other player keeps playing |
| **Restarting** | Either player could restart both games | Only the host's restart restarts both |
| **Menus** | One player's menu paused both games | The other player keeps playing (you can switch this back in the settings) |
| **Mission items** | Lost if the partner couldn't take them within 10 seconds | They wait until the partner can |
| **Mission steps** | Could be dropped when many zone messages came in | They have their own message limit |
| **Custom missions** | Both players had to install them | **The guest gets them from the host**: one click, one automatic restart, then back to the host, who waits meanwhile |
| **Look** | The original window and overlay | New window, status line, notices and pause screen, with fixed colours: blue is you, purple is your partner, gold means waiting, red means a problem |

Also changed:

- The freeze after loading a save is shorter.
- The mouse no longer gets stuck in one half of the screen.
- It works in the custom missions of [Traditions of the Trade](#extra-missions).
- Taking items and placing marks on walls work on game 3.300.1. This fix comes from the original's 0.16.0 beta.
- A restart waits until it is safe for the partner. This comes from [axrzw's fork](https://github.com/axrzw/hitman-coop) (`c95d827`).
- **It updates itself.** When a new version is out, the mod downloads it, checks its signature and restarts HITMAN without asking. It only restarts from the main menu, never during a mission or co-op. On Epic, the update is used the next time you start the game. You can turn this off under F2 > About.

### What the original already brought

Seeing each other in the same mission, shared NPCs, kills, bodies, doors and items, Steam invites, marks, radar,
chat, signals, ready check and countdown all come from
[HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop) and the fork above.
The original's 0.16.0 beta also improves Sniper Assassin and Freelancer. Those changes are not in this version.

## Test status

| Tested in the real game, with a bot as the partner | Not tested yet |
|---|---|
| Saving, loading, restarting | Two real players |
| Leaving and rejoining | A whole mission up to the exit |
| Kills and mission targets for both players | Most mission stories |
| Bodies, outfits and items | How fast a mission downloads over Steam |
| Getting a custom mission from the host, including the restart and coming back | |

**Known problems:** a moved body can lie up to about 1 m off, and the mod sends some unneeded door messages.
After the host loads a save, the partner gets their things back once the intro is over. If they were hiding when you saved, they come back in front of the hideout.
Please back up your saves before you play.

## Installation

You need Windows, the Steam or Epic version of the game, and game version 3.300.1. The Game Pass version doesn't work.
**Both players need exactly the same mod version.**

1. Close HITMAN and remove other co-op mods.
2. Download the ZIP from the [release page](../../releases/tag/v0.15.0-hm5) and unpack it.
3. Copy the **contents** of the `Retail` folder into `...\HITMAN 3\Retail`.
   If there is already a `mods.ini`, keep it and only add the line `[HitmanCoop]`.

Or give [PROMPT.md](PROMPT.md) to an AI assistant that can work on your PC.

**To remove it:** delete `Retail\mods\HitmanCoop.dll` and take the line `[HitmanCoop]` out of `Retail\mods.ini`.
If you have no other mods, also delete `Retail\dinput8.dll`.

## How to play

1. Both players start the same mission. Both need to own the location.
2. Press **F2**. One player clicks **Host**, then **Invite** next to their Steam friend.
3. The other player accepts the invite.

Let the host do the saving. The partner's part is stored on the host's PC in `Retail\mods\story-koop-saves`.
Saves made before version story5 don't contain it.

## Extra missions

The mod also runs in **Traditions of the Trade 1.0.0** by TEAM TRADITIONS: three new missions in a hotel in Budapest.
You need to own the Bangkok location. The missions are not part of this project and are not included here.

**Only the host installs them.** When a friend without them joins, the game asks whether to download them:

- Traditions of the Trade is a 349 MB download straight from the host's PC and needs 1.5 GB on the disk.
  Over Steam it runs as fast as the connection allows. Over a join code it takes about 12 minutes, because the server limits the speed.
- Then HITMAN restarts once by itself and goes back to the host. If the host starts the mission before that, it waits.
  On Epic, the friend starts the game again themselves.
- Every file is checked before it is used. No original game files are sent, only what the mission adds or changes.
- To get rid of them: **F2 > Settings > Playing together > Remove**, then start HITMAN again.
- It doesn't work if the friend already has other missions or mods from Simple Mod Framework. The game says so then.

Only take missions from people you know, and only share missions whose authors allow it (Traditions of the Trade is LGPL-3.0).

The friend also has to play offline to see Budapest. The mission's authors describe it like this: in the game's options, go to
Privacy, choose Opt-out, log in again and decline.

The host installs them like this, with the game closed:

1. Get [Simple Mod Framework 3](https://github.com/hitman-rs/simple-mod-framework/releases) (`Windows.zip`), unpack it into a
   new folder inside the game folder, for example `...\HITMAN 3\Simple Mod Framework`, and start it.
2. Add [`mod.framework.7z`](https://github.com/kercyx/Tradition-of-the-Trade/releases) as a mod and enable it.
   Tick **Play offline** in its options, then click Deploy.
3. Play HITMAN **offline**. Online, the game only shows the locations from its server.
   **Budapest** is now under Destinations, right after Hokkaido. The co-op mod itself still needs an internet connection.

If the game always starts online, try disconnecting the internet while it starts and reconnecting afterwards.
We haven't tested this. Tested with framework 3.0.7. After a game update, click Deploy again.

Other custom missions may work, but we haven't tested any.

## Building

See [BUILDING.md](BUILDING.md). The original's setup, installer and CI are not included here.
If the folder is under `%TEMP%`, always build with `--clean-first`, or MSBuild mixes old and new parts.

## License and credits

GPL-3.0 with additional terms: see [LICENSE](LICENSE), [CREDITS.md](CREDITS.md) and [DISCLAIMER.md](DISCLAIMER.md).

- Based on [HITMAN Co-op by Jordan Rodrigues](https://github.com/JordanRodrigues021/hitman-coop)
- With work from [Aaron3219](https://github.com/Aaron3219/hitman-coop) and [axrzw](https://github.com/axrzw/hitman-coop)
- Runs on [ZHMModSDK](https://github.com/OrfeasZ/ZHMModSDK) by OrfeasZ and contributors
