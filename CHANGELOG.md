# Changelog

All notable changes to **NBA 2K14 LAN Multiplayer Mod** are documented here.

## v3.0.3 (2026-12-18)
- **Fixed lockstep desync with heavily customized `.ROS` players** (`sync_player_stats=1`):
  - Expanded UDP RAM stat sync (`2K14STS2`, single unfragmented 1,381-byte packet) to cover all 270 non-pointer gameplay bytes per drafted player, including signature dribble/iso/crossover/spin/hesitation/shot/dunk/layup animations (`+0x094..+0x0f7`), wingspan/body/OVR/playstyle (`+0x158..+0x16f`), gameplay bitfields, height/weight, hotzones, signature skills, all 43 ratings, and all 57 tendencies.
  - Added per-player `fullHash` parity logging to verify bit-for-bit identical RAM state between Host and Client.
  - Original local RAM stats are still automatically backed up and restored on match exit.

## v3.0.2
- **Client Opponent preview:** When joining a Host's Blacktop draft, Player 2 sees the Host's actual drafted character under `OPPONENT` (cloned into a separate struct so mirror matches are still allowed).
- **Host placeholder:** Host sees `1. Waiting for P2` under `OPPONENT` instead of duplicating their own pick.

## v3.0.1
- Fixed in-RAM `english.iff` string table patching for `YOUR TEAM` / `OPPONENT` labels during Online Blacktop (automatically restored to `TEAM 1` / `TEAM 2` in Singleplayer Blacktop).
- Added live UDP RAM character stats sync (`sync_player_stats=1`) with automatic restore on match exit.

## v2.9.1
- Renamed `Quick Match Team-Up` → `NBA Blacktop` in RAM (`english.iff` string patch).
- Fixed simultaneous dual-host search deadlock via staggered tie-breaker + `HOST_BYE` cleanup packets.
- Fixed cancelling search returning cleanly to Online Blacktop instead of Singleplayer Blacktop.
- Set default Blacktop camera to behind-player (`blacktop_camera=behind`, cam 6).

## v2.8.1
- Fixed `F7` / `F8` live camera cycling crash by restricting hotkeys to verified safe gameplay cameras (`{6, 5, 7, 20, 18, 2, 1, 3, 4}`).
- Fixed per-PC local locked player tracking (`UpdateLockedPlayer`) for 2-player Online Blacktop.

## v2.7.3
- Added toggleable Player Lock (`blacktop_player_lock=1/0`) across all Blacktop modes (1v1–5v5).
- Auto-skip redundant Online Team Select screen after native Blacktop draft.

## v2.6
- Added **Native Online Blacktop Draft** (`Online → NBA Blacktop`): pick 1v1–5v5, target score, Make-It-Take-It, and any players from any team (including custom `.ROS` rosters). Each player picks their own character(s).

## v2.4 – v2.5
- Added Custom `.ROS` roster preservation in Online (`keep_custom_roster=1`) and gameplay-file sync verification (`check_mod_sync=1`, ignores visual-only `.iff` mods).
- Added startup intro skip (`skip_intro=1`) and startup Age/DOB screen skip (`skip_age_check=1`).
- Fixed vanilla 15 FPS online cap → 60 FPS P2P lockstep.
- Bypassed dead 2K server & MyPLAYER/underage Online menu gate with direct LAN P2P UDP discovery (works across separate PCs and 2 windows on 1 PC).
