# NBA 2K14 LAN Multiplayer Mod

A drop-in `dinput8.dll` proxy mod that restores **direct P2P LAN multiplayer** to **NBA 2K14 (PC)** after the official 2K servers were shut down — no external servers, no modified game files on disk, and full support for **Online Quick Match**, **Native Online NBA Blacktop (1v1–5v5)**, **Custom `.ROS` Rosters**, and **Live RAM Character Stats Sync**.

---

## Features

- **Dead 2K Server & Age-Gate Bypass:** Unlocks the **Online** tab without the *"You do not meet the requirements to have MyPLAYER Account and play online"* lockout and without hanging on the title screen.
- **Direct P2P LAN Multiplayer (60 FPS):** Automatic UDP LAN host discovery (plus optional `host_ip` for ZeroTier / Radmin VPN / Hamachi / Tailscale), fixes the vanilla 15 FPS online benchmark cap to **60 FPS** lockstep, and supports both separate PCs and **2 windows on 1 PC** for local testing.
- **Native Online NBA Blacktop (1v1–5v5):**
  - Replaces `Online → Quick Match Team-Up` with **`NBA Blacktop`** (patched cleanly in RAM; zero original `.iff` files touched on disk).
  - Opens NBA 2K14's native Blacktop draft UI where each player selects their own character(s) from any team (including custom rosters!).
  - Auto-skips Team 2 selection (`YOUR TEAM` / `OPPONENT`) and previews the Host's pick to Player 2 while still allowing mirror matches.
  - Auto-skips the redundant Online Team Select screen and jumps straight onto the outdoor streetball court.
- **Live RAM Character Stats Sync (`sync_player_stats=1`):**
  - Lets both players use their **own custom `.ROS` saves and edited character stats** without sharing save files.
  - Syncs all 270 non-pointer gameplay bytes per drafted player over UDP before tip-off (ratings, tendencies, dribble/shot/dunk animations, signature skills, hotzones, height/weight, body/playstyles) so both PCs stay bit-for-bit deterministic, then **automatically restores** each PC's original local RAM stats on match exit.
- **Toggleable Player Lock & Live Camera Hotkeys:**
  - `blacktop_player_lock=1/0` works across all Blacktop modes (1v1–5v5) with per-PC local player tracking.
  - Defaults to behind-the-player Blacktop camera (`blacktop_camera=behind`, cam 6) with crash-free live **`F7` / `F8`** cycling in-match.
- **Custom Roster & Gameplay Mod Sync Check:**
  - Preserves your loaded custom `.ROS` roster when entering Online (`keep_custom_roster=1`).
  - Verifies gameplay-affecting files (animations/AI) match between Host and Client while ignoring visual-only mods (cyberfaces, jerseys, courts).
- **Quality of Life:** Skips startup logos/intro movie (`skip_intro=1`) and startup Age/DOB screen (`skip_age_check=1`).

---

## Requirements

- **NBA 2K14 (PC)** (32-bit `nba2k14.exe`)
- **Windows** (7/10/11) or **Linux** via **Wine / Bottles / Proton**

---

## Installation

1. Download the latest release zip from the **[Releases](https://github.com/4yellowflash/nba2k14-lan-multiplayer/releases)** page.
2. Extract **`dinput8.dll`** and **`nba2k14_lan.ini`** directly into your NBA 2K14 game folder (next to `nba2k14.exe`).
3. **Linux (Wine / Bottles / Proton) only:** Make sure Wine loads the local `dinput8.dll` by adding a DLL override `dinput8=n,b` (in Bottles: *Bottle Settings → DLL Overrides → Add `dinput8` → Native then Builtin*).
4. Launch the game normally!

### Uninstall
Delete `dinput8.dll`, `nba2k14_lan.ini`, and `nba2k14_lan.log` from your NBA 2K14 folder. No original game files are ever modified on disk.

---

## How to Play Over LAN / VPN

### Native Online Blacktop (1v1 – 5v5)
1. *(Optional)* Load your custom `.ROS` roster in **Options → Load/Save**.
2. Go to **Online → NBA Blacktop**:
   - **Player 1 (Host):** Pick mode (1v1–5v5), target score, Make-It-Take-It, and your player(s) → press Continue to start hosting.
   - **Player 2 (Client):** Click **Online → NBA Blacktop** → you'll see P1's drafted player under **OPPONENT**, pick your own player(s) under **YOUR TEAM** → press Continue to automatically connect and tip off!
3. Press **`F7` / `F8`** in-match to cycle camera angles on your PC without affecting your opponent.

### Standard 5v5 Quick Match
1. Set `mode=quickmatch` in `nba2k14_lan.ini` (Host setting automatically syncs to Client).
2. Both players go to **Online → Quick Match** — the first player hosts and the second joins automatically.

### Playing Over Virtual LAN (ZeroTier / Radmin VPN / Hamachi / Tailscale)
If UDP broadcast discovery is blocked across your VPN subnet, set the Host's VPN IP in the Client's `nba2k14_lan.ini`:
```ini
host_ip=10.x.x.x
```

---

## Configuration (`nba2k14_lan.ini`)

| Option | Default | Description |
|---|---|---|
| `role` | `auto` | `auto` (search then host), `host`, or `client` |
| `online_fps` | `60` | Lockstep gameplay FPS (fixes vanilla 15 FPS cap) |
| `mode` | `blacktop_1v1` | Mode for Quick Match (`quickmatch`, `blacktop_1v1`, `blacktop_2v2`, `blacktop_3v3`) |
| `blacktop_court` | `outdoor` | `outdoor`, `street2`, `arena`, or custom stadium ID (e.g. `614`) |
| `blacktop_player_lock` | `1` | `1` = lock each controller to drafted player; `0` = free team switching |
| `blacktop_camera` | `behind` | `behind` (cam 6), `2k`, `turbo`, `player_lock`, `street_alt`, `broadcast`, `default` |
| `keep_custom_roster` | `1` | Keep custom `.ROS` loaded in Online instead of resetting to `roster.iff` |
| `sync_player_stats` | `1` | Sync each player's custom RAM character stats over UDP & restore on exit |
| `check_mod_sync` | `1` | Check gameplay file hashes between Host & Client (ignores visual mods) |
| `strict_mod_sync` | `1` | Block join with warning popup on gameplay mod mismatch |
| `skip_intro` | `1` | Skip startup logos and `boot_movie.mov` |
| `skip_age_check` | `1` | Skip startup birthdate/age verification screen |
| `host_ip` | *(empty)* | Optional direct Host IP for VPN / routed networks |
| `p2p_port` | `12311` | UDP P2P gameplay port (auto-offsets if 2 copies run on 1 PC) |
| `discovery_port` | `12312` | UDP LAN discovery & stats-sync port (must match on both PCs) |

---

## Troubleshooting

- **Log file:** Every session writes detailed diagnostics to `nba2k14_lan.log` in the NBA 2K14 folder.
- **Mod doesn't load on Linux/Wine:** Verify `dinput8=n,b` DLL override is active and `dinput8.dll` is in the same folder as `nba2k14.exe`.
- **Client can't find Host:** Allow UDP ports `12311` and `12312` through your firewall, or set `host_ip=<Host LAN/VPN IP>` in the Client's `nba2k14_lan.ini`.
- **Gameplay desync popup:** Ensure both PCs use the same gameplay animation/AI files (`nba_animations.iff`, `siganims_generic.iff`, `aistreet.bin`, etc.). Visual-only mods (faces, jerseys, courts) are safe and do not cause desyncs.

---

## Building from Source

Requires 32-bit MinGW-w64 (`i686-w64-mingw32-g++`):

```bash
make
```

This produces a statically linked, dependency-free `dinput8.dll`.

---

## Credits & Disclosure

- Created for **NBA 2K14 (PC)** by **4yellowflash**.
- Reverse-engineered and developed with **Google Antigravity** (AI coding assistant).
- Licensed under the [MIT License](LICENSE). This repository contains **only original C++ proxy source code and configuration** — no game assets, binaries, or decompiled code are included.
