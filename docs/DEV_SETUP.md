# Windows development setup

Everything needed to build both halves of AhShitRim, deploy them into your game installs and read their logs. Follow it top to bottom on a fresh Windows 10/11 machine.

The toolchain is one install: **Build Tools for Visual Studio 2022** (compiler only, no IDE) builds both the 64-bit SKSE plugin and the 32-bit ASI plugin. Visual Studio itself is optional.

## 1. Games

You need your own copies of both games. Nothing from them is ever committed to this repo.

### Skyrim Anniversary Edition (or Special Edition)

1. Install **The Elder Scrolls V: Skyrim Special Edition** from Steam, with the Anniversary upgrade if you own it. Keep it on the latest Steam version. To test Special Edition 1.5.97 as well, see [Testing on Skyrim Special Edition 1.5.97](#testing-on-skyrim-special-edition-1597).
2. Stop Steam from updating it behind your back: Steam > Skyrim > Properties > Updates > "Only update this game when I launch it", and launch through SKSE, not Steam.
3. Install **SKSE64** for your runtime from <https://skse.silverlock.org/> (the "Current Anniversary Edition build"). Copy `skse64_loader.exe`, `skse64_*.dll` and the `Data` folder contents next to `SkyrimSE.exe`.
4. Install **Address Library for SKSE Plugins** from <https://www.nexusmods.com/skyrimspecialedition/mods/32444>, the "All in one (Anniversary Edition)" file. Its `versionlib-*.bin` files go into `Data\SKSE\Plugins`.
5. Launch `skse64_loader.exe` once, quit, and confirm `Documents\My Games\Skyrim Special Edition\SKSE\skse64.log` exists.

Already set up for PerkeleRim? Then Skyrim is ready as it is.

### GTA: San Andreas 1.0 US

AhShitRim supports exactly one San Andreas exe, **1.0 US**: one exe means one set of memory addresses. The Steam copy is a later build, so it is downgraded once. The Definitive Edition is a different engine and won't work.

1. Install the legacy Steam **Grand Theft Auto: San Andreas** (app 12120, not the Definitive Edition). Steam > Properties > Updates: only update when launched.
2. Copy the whole game folder (`steamapps\common\Grand Theft Auto San Andreas`) somewhere outside Steam, e.g. `C:\Games\Grand Theft Auto San Andreas`, so Steam never touches the downgraded copy. Keep a backup.
3. Download `gtasa-open-downgrader-windows.exe` from the latest release of <https://github.com/xxanqw/gtasa-open-downgrader> (open source). Run it, point it at the copied folder, check it identifies the current Steam build (NewSteam R2), and downgrade to **1.0 US**.
4. In the same app, install the **ASI Loader** and **SilentPatch**, and apply the 4GB flag. Skip GInput, SkyGFX, 2DFX, widescreen and frame rate mods: fewer variables, and AhShitRim caps San Andreas at 30 fps itself.
5. Start `gta_sa.exe` directly (not through Steam). The mouse should work in the menu and a new game should load.

The downgraded folder has `gta_sa.exe` (1.0 US, the one to start). A `gta-sa.exe` may sit next to it: that's the old Steam exe, don't use it. If Steam ever updates or verifies a copy you play from, run the downgrader again.

The ASI loader loads `.asi` files from the game folder and its `scripts` folder; `scripts/deploy-local.ps1` puts AhShitRim's there.

## 2. Build tools

Run these from an elevated PowerShell. Every tool has a winget package.

```powershell
# Git (CommonLibSSE-NG and plugin-sdk are submodules, and vcpkg fetches its registry with git)
winget install --id Git.Git -e

# Build Tools for VS 2022: MSVC (x64 and x86), Windows SDK, CMake, Ninja and vcpkg. Compiler only, no IDE.
winget install --id Microsoft.VisualStudio.2022.BuildTools -e --override "--passive --wait --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended --add Microsoft.VisualStudio.Component.Vcpkg"
```

Already have Build Tools? Open **Visual Studio Installer** > Build Tools 2022 > Modify, tick **Desktop development with C++**, and make sure "C++ CMake tools for Windows" and "vcpkg package manager" are ticked on the right. The workload's "MSVC v143 x64/x86 build tools" covers both the 64-bit and the 32-bit build.

You don't need to put CMake, Ninja or vcpkg on your PATH. The scripts find the Build Tools install with `vswhere`, enter its developer shell, and use the copies bundled there (that shell also sets `VCPKG_ROOT`; an existing `VCPKG_ROOT` pointing at a standalone vcpkg is respected).

plugin-sdk needs no separate setup: no `PLUGIN_SDK_DIR` variable and no premake step. It's a submodule, and `sa/cmake/plugin_sa.cmake` compiles its `plugin_sa` library directly.

## 3. Clone and configure

```powershell
git clone --recurse-submodules git@github.com:rackmarten/AhShitRim.git
cd AhShitRim
Copy-Item local.props.example local.props
```

Edit `local.props` (gitignored) and set:

| Property | Example |
|---|---|
| `SkyrimPath` | `C:\Program Files (x86)\Steam\steamapps\common\Skyrim Special Edition` |
| `SaPath` | `C:\Games\Grand Theft Auto San Andreas` (the downgraded folder with `gta_sa.exe`) |

If you cloned without `--recurse-submodules`, `scripts/build.ps1` initialises the submodules for you.

If PowerShell refuses to run the scripts, allow local scripts once for your user:

```powershell
Set-ExecutionPolicy -Scope CurrentUser RemoteSigned
```

## 4. Build, deploy, check logs

```powershell
scripts/build.ps1                  # both halves, Release
scripts/build.ps1 -Target skse     # SKSE plugin only (-Configuration Debug for a debug build)
scripts/build.ps1 -Target sa       # San Andreas ASI only
scripts/test.ps1                   # game-free unit tests: protocol layout, link, rings, input mapping, pose, collision chunks, floating origin, fall rescue, CJ's model, skinning, interpolation, texture decoding (doctest), and the launcher's checks and install steps (Pester 5)
scripts/deploy-local.ps1           # copy both plugins into the games (close the games first)
scripts/logs.ps1                   # tail of the plugin logs and the SKSE loader log
scripts/launch-sa.ps1              # start San Andreas hidden (minimized), wait until CJ waits for Skyrim's ground
scripts/launch-sa.ps1 -Visible     # the same in a small visible window, to watch CJ
scripts/fake-weapons.ps1           # with San Andreas running and Skyrim closed: give the weapon sets, switch through every weapon on the mouse wheel, aim and fire each, and check the weapon is in CJ's hand with its model, the shots are counted, twin pistols come in two hands and a loadout set and cleared comes back as sent
scripts/fake-vehicles.ps1          # with San Andreas running and Skyrim closed: ride an NRG-500 and a BMX (and bunny hop it on Left Ctrl), see a boat refused, fly a Hunter (its weapons on the mouse and on Left Alt and Left Ctrl) and a Hydra (hover, forward flight), fire their guns and the Rhino's, fly up on the jetpack and come down on the parachute, then ram a parked car with BSXSGGC on and spawn four planes flying with AIR (AHSHITRIM_ONLY=cheats runs only those; AHSHITRIM_ONLY=handling drives the Rhino and a Sandking over flat ground, humps and boulders and prints how they turn and ride; AHSHITRIM_ONLY=exit gets CJ out of a Sandking, a ZR-350 and a Sanchez and logs his body every frame, which must go out through the door without a jump; AHSHITRIM_ONLY=drive drives a Sandking for 60 s and a Sanchez for 20 s, his body in the vehicle every frame as San Andreas has it and as Skyrim draws them, which must stay in his seat)
scripts/hit-test.ps1               # on a hidden test session (see Test sessions): CJ in a Sandking at Riverwood, a giant and two guards on him (-Scenario hits) or two stars (bust); checks, CSV results and the logs, never saves
scripts/restart-games.ps1          # the whole loop: close both games, build, deploy, start San Andreas, then Skyrim (-NoBuild skips the build)
scripts/package.ps1                # the player release zip, out/release/AhShitRim-<version>.zip (after a Release build)
scripts/radar-map.ps1              # paint the radar's map of Skyrim from your plugins into Documents\My Games\AhShitRim (-Force to paint it again, -NoMods for the base game only)
scripts/fake-skyrim.ps1            # with San Andreas running and Skyrim closed: hand over, send flat ground, hold W, check CJ walks on it, and that his model arrives and skins to a man's height with moving bones; then spawn a Sandking, drive it, ride a Sanchez, spawn a ZR-350, check a new handover takes CJ out and removes them, and drive 1.3 km through a floating origin move
```

From WSL, call the same scripts through Windows PowerShell, e.g. `powershell.exe -File scripts/build.ps1`.

The first SKSE build takes a while (often 15 to 25 minutes): vcpkg builds the dependencies and CommonLibSSE-NG compiles from source. The first San Andreas build compiles plugin-sdk's few hundred files once. Later builds are incremental. Outputs:

- `skse/build/release/AhShitRim.dll` (+ `.pdb`), deployed to `<SkyrimPath>\Data\SKSE\Plugins\`, next to an `AhShitRim.ini` the deploy writes with `[SanAndreas] Path=<SaPath>`: the plugin reads San Andreas's fonts and HUD sprites from there at startup
- `sa/build/Release/AhShitRim.asi` (+ `.pdb`), deployed to `<SaPath>\scripts\`

### The radar map

`scripts/radar-map.ps1` builds `protocol/tools/radar_map.exe` (the `tools` preset: Release, in `protocol/build/tools`) and runs it on `SkyrimPath` from `local.props`. It reads your load order (`%LOCALAPPDATA%\Skyrim Special Edition\plugins.txt`), paints Tamriel and writes `radar-map.png` and `radar-map.json` to `Documents\My Games\AhShitRim` (`-Out <folder>` elsewhere). It needs neither game running and takes about 5 to 8 seconds; it skips the painting while the plugins haven't changed since the last map (`-Force` paints it anyway). The exe takes the same as arguments (`--skyrim <folder> --out <folder> --force --no-mods`) and finds Skyrim through the registry without `--skyrim`. How it reads and paints is in [DESIGN.md](DESIGN.md#the-radars-map). Never commit the image: it's made from Bethesda's data.

### Handshake check

1. Start Skyrim with `skse64_loader.exe` and wait for the main menu.
2. Start San Andreas with `scripts/launch-sa.ps1` (or `<SaPath>\gta_sa.exe`, which starts minimized as well). The order doesn't matter.
3. Run `scripts/logs.ps1`. Expect, in both `AhShitRim.log` files:
   - `AhShitRim loaded (...)`: the Skyrim runtime version on one side, `1.0 US` (compact or HOODLUM) on the other
   - `link: started (protocol v4)`, then `created shared memory` on whichever started first and `joined shared memory` on the other
   - `link: link up: San Andreas plugin pid N, protocol v4` (Skyrim's log) and `link: link up: Skyrim plugin pid N, protocol v4` (San Andreas's log)
4. Quit San Andreas: Skyrim's log shows `link down: the San Andreas plugin detached` (or `no heartbeat ... for 2000 ms` if it didn't exit cleanly). Start it again and the link comes back up.

On any San Andreas exe other than 1.0 US, its log says which version it found and that it isn't starting.

### Driving CJ from Skyrim

1. `scripts/restart-games.ps1` (add `-SaVisible` to watch San Andreas in a small window).
2. Load a save in Skyrim, outdoors or in.
3. Press F10: Skyrim switches to first person and streams its collision around you to San Andreas; CJ waits at your spot until the ground under him is in (a fraction of a second), then WASD, the mouse, Shift (sprint), Space (jump), C (crouch) and Alt (walk) drive CJ on Skyrim's terrain and statics, and his movement moves you. F10 again gives the player back.
4. `scripts/logs.ps1` shows `player sync:` once a second and `collision:` per chunk on the Skyrim side, and `ground:` and `runner:` every 5 s on the San Andreas side (chunks built, frames, inputs, CJ's position).

### Picking CJ's lines

CJ's lines for his keys, conversations and shouts are picked by ear on a local page: `node scripts/voice-picker/extract.mjs` builds it from your San Andreas install, `uv run scripts/voice-picker/transcribe.py` (optional; [uv](https://docs.astral.sh/uv/) and an NVIDIA GPU) transcribes every line with Whisper so the page can search what he says, and `node scripts/voice-picker/apply.mjs` writes the downloaded picks into `protocol/cpp/voice_lines.h`. Everything extracted or transcribed stays in the gitignored `extracted/`. See [`scripts/voice-picker/README.md`](../scripts/voice-picker/README.md).

Milestone 1's ground check: from the stables outside Whiterun, walk up the road to the gate, over the rough tundra beside it, and (F10 again inside the city) up the steps to Dragonsreach. CJ should never fall through or hover, and San Andreas's log should show no `below the ground` line on normal ground.

### Load test

`scripts/load-test.ps1` runs hundreds of loads unattended on a hidden test session (see Test sessions; it takes the
games lock, so nobody else may be using the games) and counts the crashes: copy any two saves to `StressA` and
`StressB` (both files, `.ess` and `.skse`) in Skyrim's `Saves` folder, then run it. It starts a session into `StressA`
and runs cycle after cycle of the plugin's `asr.load` (`skse/src/debug/LoadTest.cpp`): the other save loaded through
the console, the game settled, the player handed to San Andreas, then one scenario per cycle (idle, people scared, a
6-star chase loaded through, ASNAEB, a coc, AEZAKMI, an F10 hand-back), logging every step and who is in a fight before
each load. A crash (a new crash log), a hang (no frame for `-HangSeconds`, 180) or Skyrim gone is recorded with its
cycle and the plugin's last step, the session is started again and the test goes on. Results:
`Documents/My Games/AhShitRim/loadtest-results.csv` (one line per run event) and `loadtest.csv` (every step).
`-Scenarios chase` runs only some scenarios; `-Dll` tests another build (one that links the kit; the games' own files
come back at the end, as after any session); `-SaveAs <name>` saves the last cycle's game under that name once its load has settled (a
save cleaned of the police's leftovers); `-Keep` leaves the session up. A start that fails (it loads a save, which can
crash too) is recorded and tried again, up to five times.

### Test sessions

`scripts/skytest.ps1` starts Skyrim hidden and never focused, straight into a test state, with San Andreas beside it,
so an agent (or you) can check a change without Skyrim taking over the desktop. It comes from
[skse-test-kit](https://github.com/rackmarten/skse-test-kit), a submodule at `skse/extern/skse-test-kit` that clones
never fetch by themselves (`update = none` in `.gitmodules`; the kit is private for now, so CI and the release build
never need it). To use it:

1. Fetch the kit: `git submodule update --init --checkout skse/extern/skse-test-kit`.
2. In `local.props`, `GamesLock` names the folder every session on this machine locks the games with (see
   `local.props.example`). Without it the kit uses its own default under `%LOCALAPPDATA%`, which other test sessions
   share but scripts that lock the games another way don't.
3. `scripts/build.ps1`: with the submodule there, the SKSE plugin links the kit (the CMake option
   `AHSHITRIM_TEST_KIT`, `-NoTestKit` to leave it out). The kit does nothing unless `AhShitRim.ini` has a `[Test]`
   section, which only `skytest` writes, and takes out again as soon as Skyrim has read it.
4. `scripts/skytest.ps1 start`: takes the games lock, deploys (`scripts/test-deploy.ps1`: the games' own files kept,
   then `scripts/deploy-local.ps1`), starts San Andreas hidden
   (`scripts/launch-sa.ps1`) and Skyrim hidden into `coc:Riverwood` with a new character, hands the player to San
   Andreas (`[Test] CJ=1`) and returns once CJ has it, about 20 s after the command. `-Start save:<name>` (or
   `save:latest`, `cow:<worldspace> <x> <y>`, `newgame`, `menu`) starts elsewhere, `-NoPartner` leaves San Andreas
   out, `-Set CJ=0` keeps the player in Skyrim, `-Lean` renders one frame in 30.
5. Work with it running: `scripts/skytest.ps1 session` does the start once per build and reuses the session after
   that, until `skytest.psd1`'s `Build` files (the SKSE plugin and the ASI) change. `scripts/skytest.ps1 status` shows
   its state, `scripts/skytest.ps1 stop` closes both games and releases the lock.
6. Drive it with commands, each answered in a frame (about 16 ms): `scripts/skytest.ps1 cmd <command>` prints the
   answer as one line of JSON, `scripts/skytest.ps1 run scenarios/<file>.json` runs a file of steps and checks and
   writes `out/<time>-<name>/results.csv`. The kit's own commands (`state`, `node`, `console`, `wait`, `time`,
   `weather`, `pause`, `step`, ...) are in its `docs/COMMANDS.md`. AhShitRim adds (`skse/src/debug/TestKit.cpp`):

   | Command | What it does | Example |
   |---|---|---|
   | `asr.cj [on]` | hands the player to San Andreas (or back, `on=false`) as F10 does; answers once done | `asr.cj` |
   | `asr.spawn <model> [in=<bool>] [tries=<n>]` | a San Andreas vehicle by model id where a cheat puts it, in front of CJ (`in=true`: CJ in a new one; `tries`: with no clear spot there, CJ walks on a second and it's asked for again); answers with its slot and offset from the player | `asr.spawn 562` |
   | `asr.give <weapon> [ammo=<n>]` | a weapon by San Andreas's weapon type; answers with CJ's loadout once San Andreas has it | `asr.give 22 ammo=120` |
   | `asr.night [hour]` | sets the game's hour (default 23) | `asr.night` |
   | `asr.camera` | San Andreas's camera: its mode (`firstPerson`), how far it is from CJ's feet on the ground and how high, and in a vehicle where it is in the vehicle's frame from its middle (`forward`, `right`, `up`; `looksAhead` 1 straight ahead), the `scope` San Andreas's HUD puts up (`rocket` for the armed aircraft's sight), and `ahead`: how far the rendered camera sees along that way before land, a tree or a building (3000 when nothing within 3000 units) | `asr.camera` |
   | `asr.view [settle=] [untilFirstPerson=] [presses=]` | presses San Andreas's camera key (V) once and answers `settle` seconds (1.5) later with `asr.camera`'s numbers, `before` (the distance before) and `changed`; `untilFirstPerson=true` presses until the first-person view is up (at most `presses`, 6) | `asr.view untilFirstPerson=true` |
   | `asr.track [frames]` | a scenario: CJ's position from the handover's anchor and his vehicle, a row a frame | `asr.track 120` |
   | `asr.drive [steer=] [gas=] [handbrake=] [seconds=] [minSpeed=]` | a scenario: CJ drives with the keys held for `seconds` (3): `steer` -1 (A) to 1 (D), `gas` `forward` (W), `back` (S) or `none`, the handbrake (Space); a row a frame of the driven vehicle (position, heading, pitch, roll, tilt, speed, slip off its heading), answering with the leg (`turned`, `path`, `moved`, `radius` and `radiusM`, `topSpeed`, mean `slip`, `medianSlip`, `maxSlip`, `slipSamples`, `impacts` (stopped short by something), `maxTilt`, `maxRoll`, `maxPitch`, `heightRange`, `maxRise`; `protocol/cpp/ride.h`). It times the samples by real seconds, so a session hitching under load reads slow speeds and rises | `asr.drive steer=1 seconds=4` |
   | `asr.walk <points> [gait=] [arrive=] [stuck=] [untilZone=]` | walks CJ (San Andreas's stick, from its camera) through waypoints `x,y; x,y` at `walk`, `run` or `sprint`; fails when he gets no closer for `stuck` seconds; `untilZone=true` stops him (and answers with the `zone`) as soon as Skyrim names a location he walks into | `asr.walk "17400,-47000; 17200,-46800" gait=walk` |
   | `asr.hud` | San Andreas's zone name, vehicle name and help box as drawn last frame (text, alpha, phase) and what became of Skyrim's HUD messages so far (`zones`, `helps`, `hidden`, `kept` (left to Skyrim by `[Hud] RestyleSkyrimText=0`), the last of each (`lastKept` too), `lastRule`, and `restyled`), and the player's Skyrim location (`location`); for `wait until=... for=asr.hud` | `asr.hud` |
   | `asr.restyle [on=<bool>]` | `[Hud] RestyleSkyrimText` until the game closes (`on=false`: Skyrim's text stays in Skyrim's HUD and font); answers it and Skyrim's subtitle settings as they are | `asr.restyle on=false` |
   | `asr.cleo [on=<bool>]` | `[Experimental] CleoScripts` until the game closes (`on=true`: San Andreas runs the player's CLEO scripts while CJ has the player); answers it as it is | `asr.cleo on=true` |
   | `asr.rename <ref> <name...>` | gives a reference another display name (a translated name for the activation prompt); a save keeps it, so don't save in a session that used it; answers its name | `asr.rename 1348C Şahin Ağaoğlu` |
   | `asr.places` | every hold's and city's location Wasted's temples and the guards' holds go by (`wasted.h`, `wanted.h`): its form id, whether this game has it, its name, parent, temple and hold; the player's location chain, the temple Wasted would use now (`temple`), the player's cell, the Helgen intro quest (`introQuest` MQ101, `introRunning`) and `wasted` | `asr.places` |
   | `asr.vitals` | the player's life as Wasted goes by: `level`, `health`, `maxHealth`, `bleedout`, `dead`, its base's essential flag (`essential`), whether that flag is AhShitRim's (`ours`), `cj`, `wasted` and `inCombat` | `asr.vitals` |
   | `asr.notify <text...>` | shows a Skyrim notification through Skyrim's HUD; answers `action` `hidden`, `help` or `kept`, with the rule | `asr.notify Iron Sword added` |
   | `asr.vehicles [within=]` | San Andreas's vehicles drawn now, a parked one too: `count`, and each one's slot, model (ModelView's id), position and distance from the player; `within` counts only those that close (units) | `asr.vehicles within=7000` |
   | `asr.fire [weapon] [hand=] [aim=] [shots=] [settle=] [hold=]` | CJ takes the weapon, aims `settle` seconds (1) and fires; answers in the flash's frame with `asr.muzzle`'s numbers; `hold=true` keeps that flash from running out | `asr.fire weapon=22 hold=true` |
   | `asr.muzzle [hand] [release=]` | the drawn gun's barrel end (its farthest vertex along the barrel) against the flash: `along` (past the end), `across` (off its line), units, while the flash shows, and `weapon.roll` (degrees the gun's top leans right of up about its barrel; `weapon.turned`: a model whose first part faces back along the barrel, the sawn-off's, read turned round while CJ aims); `release=true` lets a held flash go | `asr.muzzle` |
   | `asr.lamps <on\|off\|brake\|nobrake>` | every vehicle drawn and lit as if its lamps were out (`off`), or its driver braked (`brake`) or didn't (`nobrake`), for A/B shots; `on` gives San Andreas's back (needs the headlights, v36) | `asr.lamps brake` |
   | `asr.lamptune [key] [value]` | sets one of `AhShitRim.ini`'s `[Headlights]` values (metres for the distances) until the game closes, for trying values; answers them all | `asr.lamptune Intensity 6` |
   | `asr.pedals [gas=] [brake=] [handbrake=] [steer=] [seconds=]` | holds CJ's vehicle controls (W, S, Space, the stick sideways) for `seconds` (10, at most 30) or until the next `asr.pedals`; none of them lets go | `asr.pedals brake=true` |
   | `asr.lampfit <lamp> [slot]` | a vehicle's corona against its lamp as drawn: the middle of the lamp's posed mesh (or, for a model with none, the lamp's point and the nearest vertex of the posed vehicle), in units and in pixels on screen, and where the lamp is in the vehicle's upright frame | `asr.lampfit rearRight` |
   | `asr.oil [seconds=]` | places three fresh oil pools on Bleak Falls Barrow's first floor (the player there first), lights them by a bullet, a Molotov and a rocket through `ObjectHits`, answers once they burnt out: per pool its lowest health and whether it burned | `asr.oil` |
   | `asr.exit`, `asr.cheat <code>` | CJ gets out of his vehicle; a cheat typed for him | `asr.cheat CPKTNWT` |
   | `asr.look [mouse=] [pad=] [reset=] [mark=] [keep=] [vs=]` | Skyrim's look sensitivity sliders (live values, ends) and the scales CJ's look gets from them, `[Input] LookReset`; sets a slider, replays the one-time move to the middle (`reset=true`; its SkyrimPrefs.ini write goes to a copy in the temp folder, read back as `prefsCopy`, never to the player's file), and measures CJ's camera turn since `mark=true` (`vs=` over a kept one's) | `asr.look mouse=0.01` |
   | `asr.crew [recruit=] [thanes=]` | the Grove Street crew (built in once it's there, v39): plays a Thane of `thanes` holds, has the nearest `recruit` homies join; answers with the followers, each with what he carries and runs (`gear`, `hands`, `weaponDrawn`, `followPackage`, `canTalk`, `rides`, `target`), and how many ride with CJ (`riding`) | `asr.crew recruit=3 thanes=2` |
   | `asr.victim [meters] [toward=]` | a calm Whiterun guard `meters` (1.05) ahead of CJ, his back to him (the one placed before taken out) | `asr.victim 0.9` |
   | `asr.seated [radius] [lean=]`, `asr.behind [ref] [meters]` | the nearest person on a chair or a bench (`lean=true`: or leaning on a counter, the same sit state) a stealth kill may take, with room behind (no guards: they lean on walls); Skyrim's player put `meters` behind them, before `asr.cj` | `asr.seated 6000 lean=true` |
   | `asr.stealth [until] [crouch=] [aim=]` | the knife stealth kill as a player does it (crouch, the right button held `aim` s, the left clicked): answers at the `grab`, the `stab` or once it's `over`, with the victim and CJ against where they stood at the grab | `asr.stealth until=grab crouch=true` |
   | `asr.swing [ref] [crouch=]` | one knife blow on the victim, crouched or not: the health it took, the sneak attack multiplier, and `vsLast` against the last swing's | `asr.swing crouch=true` |
   | `asr.kill <ref> [all=<radius>]` | the player kills an actor as CJ's blow would (the player's kill, Skyrim's death event, from SKSE's task queue), `all=` every living one of that name within that many units too; answers once they're dead, with each one's Respawns verdict and keeps them for `asr.killed` | `asr.kill name:Bandit all=3000` |
   | `asr.judge <ref>` | what a kill by CJ would do to an actor, as Respawns judges it (nobody killed), and what it read: aggression, faction reaction, Skyrim's hostility, a crime faction | `asr.judge 0x00035534` |
   | `asr.killed [forget=]` | everyone `asr.kill` killed: dead or up, waiting to come back, held in view, how far from their editor spot; with the counts | `asr.killed` |
   | `asr.later <hours>` | Skyrim's clock that many game hours on (days passed and the hour), as a wait would | `asr.later 1.1` |
   | `asr.turf [location] [take=] [attack=] [clear=] [days=] [hours=] [fresh=]` | Grove Street's turf: the zones and places held, the other gangs' squares (`rivals`), the green squares (`squares`, of them `cities` by a Thane title and filled `gaps`) and one place in detail; `clear=true` lets every zone and title go, `take=true` takes it as if CJ had cleared it, `attack=true` starts a counter-attack on its zone, `hours=`/`days=` move the clock on; with the attack under way (its place, hours left, waves sent and standing, hours to the next, the seconds of play it takes too (`rest`), the zone attacked last, the spots of ground round the place (`ground`), the longest walk in (`farthest`), attackers put back in (`broughtBack`)), how its homies stand and move (`feet`: metres between the nearest two, walks begun and arrived) and the help box's text (`scenarios/turf.json`, `scenarios/turf-attack.json`, `scenarios/turf-walk.json`) | `asr.turf "Embershard Mine" take=true attack=true` |
   | `asr.turf.noreset <location> [on=] [cleared=] [persist=] [days=]` | a location's encounter zones and their NeverResets flag, set or cleared; the location marked cleared or not; the clock moved days on; with the player's cell's living and dead (a spike for turf's "No reset", `scenarios/turf-noreset.json`) | `asr.turf.noreset 0x000B712C on=true` |
   | `asr.objectives <quest>` | a quest as Respawns reads it: running, its stage, each objective's index, state and the references its target aliases hold | `asr.objectives DB01` |
   | `asr.key <keys> [frames=] [close=]` | presses keys through Skyrim's own input as the keyboard sends them, each with the user event of the input context on top, or while a menu has the input of the first from the top that maps it (Tab is a crafting menu's Cancel) (letters, digits, `/`, `dik:<code>`); answers whether the wait menu opened and what the help box says; `close=true` (the default) closes the wait menu again | `asr.key /` |
   | `asr.keyhold <key> [seconds=]` | holds one key through Skyrim's own input for `seconds` (2), a press, a repeat a frame and the release, as the keyboard sends them (`asr.key`'s keys, `shift`, `dik:<code>`); answers CJ's height over the handover spot as it went down, at its highest and at the release (`rise`); a hold cut short is let go by the next `asr.keyhold`, `asr.key` or `asr.cj` | `asr.keyhold shift seconds=2` |
   | `asr.station <kind> [radius] [meters=] [bearing=] [base=]` | the nearest loaded crafting station of a kind (`enchanting`, `alchemy`, `forge`, `smelter`, `tanning`, `grindstone`, `workbench`, `cooking`, `chair`, or `name:<text>`, a furniture whose name has it) within `radius` (6000), or of the furniture `base` (a form id in hex, one placed with the console's `placeatme`); Skyrim's player (`asr.cj on=false` first) put `meters` (1) from it, from where it stood or from `bearing` (degrees from north), facing it | `asr.station enchanting radius=20000 meters=1.2` |
   | `asr.use [third=]` | the player uses the station `asr.station` found, through Skyrim's activation as E does (`third=true`: Skyrim's camera in third person first) | `asr.use` |
   | `asr.sit` | the player's sit state (0 normal, 1 to 4 getting on, seated, standing up), the furniture it uses, who moves it (`CJ`, `seated`, `scripted`, `dashing`), whether CJ has it, Skyrim's open menus (asr.pose's, the crafting menu too) and its camera state (`firstPerson`, `animated` for a crafting station's) | `wait until="sitState == 0" for=asr.sit` |
   | `asr.benches` | every loaded furniture form with a workbench type: form id, name, bench type and keywords (all of them, base game and DLC, opened a crafting menu when tried: the crafting watch's rule) | `asr.benches` |
   | `asr.answer [button] [ifOpen=true]` | answers Skyrim's open message box with the button of that text (`Yes`): the kit's keys and pad don't reach a message box. `ifOpen` passes with none open (a prompt that may come late, like Survival Mode's, which pauses the game) | `asr.answer Yes` |
   | `asr.map [what] [name]` | Skyrim's world map and the territory map on it: `state` (the default: `open`, `picture` whether the territory map is what it shows, `zones` Grove Street's squares and `rivals` the others', `square` what it says about the one under the cursor (`shown`, `title`, `line`, `places`), `localMap`, `flat` (no perspective), the camera and Tamriel's camera `data`), `open`, `close`, `markers [match]` (each on the screen and on the picture, `off` the farthest apart in pixels), `cursor <marker>` or `cursor x= y= z=` (the menu cursor there, for a click half a second later), `waypoint` (the player's own marker), `project x= y= z=` | `asr.map cursor Whiterun` |
   | `asr.jetpack` | the jetpack on CJ: on, his height over the handover spot, whether San Andreas has him standing, each jet's way down in degrees below level (`jetsDown` the lowest; 90 straight down) | `asr.jetpack` |
   | `asr.crewkey [at] [aim=]` | G as if pressed on foot: `aim` (true) says CJ aims along the way from the player to `at` (a target, `asr.homie:0`, `asr.free:0`), and the crew's own pick by the aim line decides; answers with how many follow and stand about, before and after | `asr.crewkey at=asr.free:0` |
   | `asr.crewleft [metres=] [make=]` | actors made from the homies' soldier within `metres` (150) of the player that the crew doesn't track (`strays`, `refs`; `frozen` with their AI off; `leftovers` in the player's faction or named a homie), and homies nobody tracked taken out so far (`taken`); `make=true` first makes a homie 3 m ahead and forgets him, as a save could leave one | `asr.crewleft make=true` |
   | `asr.backup [most=]` | the homies who come when CJ fights on Grove Street's turf: how many help now (`helping`), stand about after (`after`), the calls (`calls`, `out` while one is on), who fights CJ (`people`, `animals`), whether he's on green ground (`ours`), the homies riding with him (`riding`), the crew (`following`) and every homie (`about`); `most=0` keeps them away for a test that counts its own homies, `most=3` has them back and the next call due at once | `asr.backup most=0` |
   | `asr.stroll` | every homie standing about is due a stroll now (one in four of a group sets off); `asr.turf`'s `feet.strolling` and `feet.strolls` count them and `feet.lastStroll` is how far the last one went (m) | `asr.stroll` |
   | `asr.crewstats [reset=]` | whether GROVE4LIFE is on (`immortal`) and the crew's counters since the last reset: Skyrim subtitles of theirs taken off (`hushedLines`, each a line Skyrim started), voices stopped, follow package puts, gear taken off, frames a homie had a Skyrim weapon drawn or in hand (`drawnFrames`), the crew's bullets and those that hit someone (`shots`, `hits`, `hitShare`), and everyone a homie had as his target (`targeted`, `targetedDead`) | `asr.crewstats reset=true` |
   | `asr.ride [seconds] [steer=] [throttle=] [hold=]` | CJ drives the vehicle he's in for `seconds` (3), the stick at `throttle` (1) and `steer` (-1 to 1, right positive), still held after with `hold=true` (a screenshot in a turn) till the next `asr.ride`; with a homie or a Skyrim follower riding, every frame's lean (`asr.lean`) is sampled (a follower's `homieLeanMax` and `diff*` stay 0; `cjLeanMax`, `homieLeanMax`, `pelvisLeanMax`, `vehicleLeanMax`; `diffMax`, `diffMean`: the homie's upper body off CJ's; `pelvisDiffMax`, `pelvisDiffMean`: his pelvis off the vehicle's roll; `seatSpread`, `seatDistMax`: how far his pelvis moved on the seat and the furthest it was from it, metres) | `asr.ride 2 steer=0.9` |
   | `asr.lean` | the homie riding with CJ against CJ and CJ's vehicle, degrees to the side: the vehicle by its seat's up (a bike's lean matrix, as drawn), CJ's and the homie's upper bodies by the upper torso bone, `diff` (the homie's off CJ's), his `pelvis` by its bone's up and `pelvisDiff` (off the seat's); where his pelvis bone sits in the seat's frame as Skyrim draws them (him at his actor, the seat on the vehicle), metres (`seatRight`, `seatForward`, `seatUp`, `seatDist`). The bones are skinning transforms (bind pose to world), so turns are read from their rotations, a body's up being the model axis its pelvis turns nearest the seat's up. A Skyrim follower riding (`follower`: true) is read from her own skeleton's pelvis node instead, with no upper body set against CJ's (`diff` null) | `asr.lean` |
   | `asr.stray [metres]` | puts CJ's first follower `metres` (70) behind the player, as a car ride leaves one, for the regroup | `asr.stray 70` |
   | `asr.hurt <ref> [damage=]` | CJ's pistol shot on an actor (`Shots::Hurt`, the player the aggressor): an animal runs from him | `asr.hurt name:Elk` |
   | `asr.damage <amount> [ref=] [follower=]` | takes health off an actor (`ref`) or the nth follower (from 0, lowest form id first) as Skyrim's own damage does (no attacker, no hit); answers with what is left and whether he died | `asr.damage 1000 follower=0` |
   | `asr.enter [until=]`, `asr.exit [until=]` | CJ gets into the vehicle San Andreas picks near him, or out of his; `until=start` answers in the frame the get-in or get-out begins, to pause on it | `asr.enter until=start` |
   | `asr.cruise [seconds] [points=] [circle=] [speed=] [stop=]`, `asr.ahead [distance]` | CJ drives round a circle (radius `circle` units, to his right) from where he starts, then brakes to a stop; or runs straight on (out of the way of a vehicle he got off) | `asr.drive 120 circle=2500` |
   | `asr.hold <weapon>`, `asr.cjpose` | CJ takes a weapon he carries into his hands; CJ now: in a vehicle, getting in or out, his weapon, and the drawn gun's grip (units from his drawn right hand's joint) | `wait until="in == true" for=asr.pose` |
   | `asr.follower [base] [right=]` | an actor (Lydia by default) placed beside the player as a teammate, who rides with CJ | `asr.follower` |
   | `asr.gunwatch <start\|stop>` | every frame from start to stop, after it's drawn: the gun against CJ's hand (and a gun in his hand that isn't drawn), his pelvis in his vehicle's frame, his riders; stop answers with a row a frame and a summary of the get-ins (`getIns`: frame to frame, off their own path), the get-outs and his seat in each vehicle | `asr.watch stop expect="gun.gripSpread < 10"` |
   | `asr.pose` | CJ as San Andreas has him: on foot or in a vehicle, getting in or out, grounded, crouching, where, speed (km/h; `ahead` along the way he faces), headings, weapon, aiming, shots, radio station; whether San Andreas has the player, and Skyrim's open menus (with the stacked branches also the gun lock's `gunTarget`, `padCheats` and the driven vehicle's `vehiclePitch`) | `asr.pose` |
   | `asr.burn [seconds]` | Skyrim's fire (Flames) on the player while CJ has it: whether Skyrim's effect was on him (`inSkyrim`), whether San Andreas had CJ on fire (`burned`), `inVehicle` and the vehicle's `carHealth` | `asr.burn 4 expect="burned == false"` |
   | `asr.garage` | CJ's garage as the save keeps it: each place's vehicle, colours, paint job and parts | `asr.garage` |
   | `asr.arms` | the weapons CJ carries and the one in his hands | `asr.arms` |
   | `asr.models` | what Skyrim keeps of San Andreas's models: how many, and how many textures they share | `asr.models` |
   | `asr.menus [close=]` | Skyrim's open menus a pad opens; `close=true` closes them first (a run that stopped early left one open: a menu pauses San Andreas) | `asr.menus close=true` |
   | `asr.equipshout <form>` | equips a shout the player knows as its power (the console has no command for it); answers whether it's equipped and its words' ids, for the console's `teachword` and `unlockword` | `asr.equipshout 2F7BA` |
   | `asr.activation` | what E would act on now: the target, whether the crosshair is on it, its prompt, what the crosshair's ray hit first (reference, distance, collision layer), and every candidate round CJ with its kind, its box and where the ray enters and leaves it; recorded from the first call on, so that one answers empty | `asr.activation` |
   | `asr.salog [lines] [match=]` | the last lines of San Andreas's own `AhShitRim.log` (found through the link's header), as the kit's `log` does for Skyrim's: what only San Andreas says, such as the line CJ shouted | `asr.salog match=CJ shouts` |
   | `asr.mark`, `asr.since [keep=] [vs=]` | what changed between two steps: seconds, moved and climbed (m), the camera's turn (degrees), CJ's or his vehicle's turn, Skyrim's camera's turn (`cameraTurned`: a vehicle's look behind), shots, speed, weapon and station then and now; `keep=` a result by name, `vs=` each number over a kept one's | `asr.since vs=walk` |
   | `asr.watch [seconds] [keep=] [vs=]` | the same over the next seconds, with their peaks: how high he rose, top and lowest speed, the lowest and highest along the way he faces (`aheadLow`, `aheadHigh`), the most the camera turned, whether he left the ground, the menus seen; in a vehicle how far its nose rose and dropped from where it started (`pitchUp`, `pitchDown`) | `asr.watch 1.2 keep=run` |
   | `asr.place [count] [base=] [ref=] [distance=] [angle=] [spread=] [combat=] [still=] [clear=]` | actors (a Whiterun guard) in front of San Andreas's camera (`angle` degrees right of its middle), facing CJ, set on him with `combat=true`, kept where they're put with `still=true`; `ref=` moves an existing one there instead; `clear=true` takes away the ones placed before | `asr.place 2 distance=700 combat=true` |

   Targets for the cameras, probes and the recorder, besides `asr.vehicle:`: `asr.flash:[hand]` (the muzzle flash, its
   light inside), `asr.weapon:[hand]` (the drawn gun's muzzle, facing along its barrel), `asr.lamp:<frontRight|frontLeft|
   rearRight|rearLeft>[@slot]` (a vehicle's lamp dummy in its whole frame, slope included) and `asr.homie:<n>` (CJ's nth
   follower, with his character controller's numbers and what he carries and runs in its details, since the kit records
   a target by its place); `asr.free:<n>` (the nth nearest homie standing about); `asr.cj:` (CJ's feet in Skyrim's world)
   and `asr.victim:` (the stealth kill's victim's feet, with dead, in a kill move and ragdolled in its details).

   `scenarios/test-kit-smoke.json` runs them all with checks. The in-game tests are scenarios too (`scenarios/README.md`
   lists them, their starts and saves); their commands (`skse/src/debug/`, game logic kept apart from the kit):

   | Command | What it does | Example |
   |---|---|---|
   | `asr.hits [bust=<bool>] [seconds=<s>]` | the hit test: with CJ in a vehicle, a giant and two guards set on him, or two stars (`bust=true`) so a guard busts him at the door; a row every 2 s (car and player health, in the car, wasted, busted), then the attackers go | `asr.hits seconds=60` |
   | `asr.load <save> <scenario> [saveAs=<name>]` | one load-test cycle: the save loaded through the console, settled, handed to San Andreas, then `idle`, `flee`, `chase`, `asnaeb`, `travel`, `aezakmi` or `handback`; a row per step | `asr.load StressB chase` |
   | `asr.stream <speed> [heading=] [height=] [seconds=]` | flies Skyrim's player (`asr.cj on=false` first) at speed m/s; a row a second: frames, the worst frame, the land loaded under and ahead | `asr.stream 87 heading=45 seconds=38` |
   | `asr.intro` | CJ's intro line, as if Ralof's had just ended; answers with the cue San Andreas was given | `asr.intro` |
   | `asr.quest <command...>` | runs a console command and answers once San Andreas's HUD shows the mission title or mission passed, with the quest's name and the cue | `asr.quest setstage MQ103 10` |

   `scripts/skytest.ps1 run scenarios/<file>.json` exits 0 when every check passed, 1 when one failed, 2 when Skyrim
   crashed, exited or hung on the way (the kit names the crash log). Check in-game behaviour this way, with a scenario
   file of your own when it's worth keeping, rather than by hand or with `restart-games.ps1`.
7. Look at it: `scripts/skytest.ps1 cmd screenshot` saves the frame as a PNG (Skyrim stays minimized), and
   `scripts/skytest.ps1 shot <name> -Camera '<camera>' -Scene '<presets>'` from a shot camera in a scene, both into
   `out/shots/`; the kit's `docs/COMMANDS.md` ("Screenshots") has the cameras and scenes. San Andreas's vehicles aren't
   Skyrim references, so AhShitRim gives the cameras a target for them, `asr.vehicle:` (the one `asr.spawn` made
   last; `asr.vehicle:<slot>` one slot, `asr.vehicle:driven` CJ's), facing the vehicle's way:
   `-Camera 'orbit asr.vehicle: yaw=90 distance=550'` looks at its left side. Shots hide San Andreas's HUD with
   Skyrim's unless `-Hud`. Named shot sets are in `shots/`: `scripts/skytest.ps1 shots` lists them,
   `scripts/skytest.ps1 shots zr350` (a ZR-350 by day and at night, from behind, beside and above) writes
   `out/shots/zr350/`.
8. Measure it: the kit's probes (its `docs/COMMANDS.md`, "Probes") take `asr.vehicle:` too, with the 3D ModelView draws
   the vehicle under: `cmd node asr.vehicle:` lists its shapes, `cmd probe effects asr.vehicle:` its glowing ones,
   `cmd probe lights asr.vehicle: radius=600` the lights round it, and `offset=<forward>,<right>,<up>` points at a part
   of it in `project`, `pixels`, `compare` and `ab` (`at=asr.vehicle: offset=-200,0,40` is about the ZR-350's back).
   `record start player,asr.vehicle:` records it as it moves. The answers carry its `details`: slot, model, wrecked, and with the headlights (v36) its lamps (which burn, the dummies) and its two scene lights with where they sit in its frame.

The session's settings are in `skytest.psd1`, the AhShitRim side in `skse/src/debug/TestKit.cpp`, and how it all works
in the kit's own `docs/USAGE.md`. Test sessions swap in windowed 1280x720, muted prefs and always put the player's
`SkyrimPrefs.ini` back byte for byte. `start` refuses while a Skyrim or San Andreas that isn't a test session's runs
(someone may be playing; `-CloseGames` closes it), and `stop` closes only the session's own.

The games come back as they were. `skytest.psd1`'s `Deploy` is `scripts/test-deploy.ps1 deploy`: before
`deploy-local.ps1` writes over them it keeps a copy of every file it writes (`AhShitRim.dll`, its `.pdb` and
`AhShitRim.ini` in `Data/SKSE/Plugins`, Sweetroll FM's tracks in `Data/Music/AhShitRim`, `AhShitRim.asi` and its `.pdb`
in San Andreas's `scripts`), notes the ones that weren't there, and sets PerkeleRim's SKSE plugin aside (both mods take
over the player). Its `Undeploy`, `test-deploy.ps1 restore`, puts all of it back once no Skyrim runs: on `stop`, after a
failed start, and on the next `stop` after a shell that was killed mid-session (a `start` in between keeps the first
copies). That matters for `AhShitRim.ini`: `deploy-local.ps1` rewrites it and drops keys it doesn't know (one a held
branch added), and the kit puts back only what the deploy wrote. The copies are in
`%LOCALAPPDATA%\AhShitRim\test-session` until then; a session restarted for a new build keeps the first ones, and the
folders the deploy made go again once empty. Should the games' files change while a session is deployed (someone
installed another AhShitRim before `stop`), the restore refuses and says so: look, then `scripts/test-deploy.ps1
restore-anyway` (the old ones back all the same) or `forget` (keep what's there). `scripts/test-deploy.ps1 status` lists
what's kept.
`restart-games.ps1` and a plain `deploy-local.ps1` still deploy straight into the games, for playing.
Neither game takes the foreground: San Andreas's window is created hidden and never activated (`sa/src/window.cpp`),
as Skyrim's is.
`hit-test.ps1` and `load-test.ps1` run on test sessions and take the games lock; `restart-games.ps1` (the play loop)
doesn't: don't run it while a test session holds the lock.

A release never carries the kit: CI never fetches the submodule, and `scripts/package.ps1` builds the SKSE plugin
again with `-NoTestKit` and refuses a DLL that still has the kit's strings in it.

### CLEO test installs

`scenarios/cleo-scripts.json` checks the experimental CLEO switch and needs CLEO 4 in the test San Andreas (the one `SaPath` in `local.props` names; never the copy you play). Get CLEO only from [its release page](https://github.com/cleolibrary/CLEO4/releases) (`CLEO4.zip`, 4.4.4 was tried). Copy `CLEO.asi`, `bass.dll` and the `cleo` folder into it (the game already has its own ASI loader, so not `vorbisFile.dll` and `vorbisHooked.dll`), and write the test script with `python scripts/cleo-test-script.py <San Andreas>\cleo` (no CLEO compiler needed: it is assembled byte by byte). Take a hash list of the folder first and compare it after, since a test session's own files (`AhShitRim.log`, which the game rewrites every run) are the only ones allowed to differ: delete `CLEO.asi`, `bass.dll`, `cleo`, `cleo.log` and anything else CLEO wrote, and stop the session (`scripts/skytest.ps1 stop`).

### Testing on Skyrim Special Edition 1.5.97

The same `AhShitRim.dll` loads on SE 1.5.97 and AE (CommonLibSSE-NG picks each address for the running game; see [Skyrim SE and AE](#skyrim-se-and-ae)), so there is no separate SE build. Test SE on a second copy of the game so the AE install stays as it is. A copy set up for PerkeleRim's SE test works as it is.

1. Copy the whole Skyrim folder somewhere outside the Steam library so Steam never updates it, and downgrade the copy to 1.5.97 (a Skyrim downgrade patcher from Nexus, or Steam's `download_depot` with the 1.5.97 manifests). `SkyrimSE.exe` > Properties > Details > File version reads `1.5.97.0`.
2. In the copy: SKSE64's **Special Edition build** (2.0.20, `skse64_1_5_97.dll`) instead of the AE one, and Address Library's **Special Edition** file (`version-1-5-97-0.bin` in `Data\SKSE\Plugins`).
3. Point `SkyrimPath` in `local.props` at the copy and run `scripts/restart-games.ps1` (it deploys there). Set `SkyrimPath` back when you're done. Other SKSE plugins in the copy (PerkeleRim's) load too; move them out for a clean test. SE and AE share `Documents\My Games\Skyrim Special Edition`, so saves and logs land in the same place, and AE saves with Creation Club content may not load on SE: use an SE save or a new game.
4. Run the release launcher against the copy once: it must name `version-1-5-97-0.bin`, not `versionlib-*`, if Address Library is missing.
5. The test kit (and so `scripts/hit-test.ps1`) runs on AE only: on SE, check Skyrim's hits on CJ's car and the bust at its door by hand (CJ in a car near Whiterun's guards, two stars).

Then check:

- [ ] `AhShitRim.log` says `Skyrim runtime 1.5.97.0`, `link up`, `people: ... lines about the magic spoken` (SpeakSound found) and `hits go through Skyrim's own hit` (the melee hit's call site found).
- [ ] F10 hands over to San Andreas and back; walking, looking and the camera follow CJ (PlayerCharacter `Update` hook, vfunc `0xAD`), and Skyrim's own movement keys stay blocked (input handler hooks, vfunc `0x1`).
- [ ] Drive a vehicle and shoot; Skyrim's people take the hits and fight back, and a hit on CJ in a car comes off San Andreas's health (`HandleHealthDamage`, vfunc `0x104`).
- [ ] Talk to someone: the subtitle shows in San Andreas's style (`HUDMenu` and `SetDialogueWithPlayer` hooks); get busted and pay a fine (`GoToPrison` `0xB9`, `PayFine` `0xBB`).

Anything that fails here is an SE vs AE difference: note which check failed and the last lines of `AhShitRim.log`.

## CI

Every pull request and every push to `main` or `production` that touches more than `docs/` and Markdown files, and every manual run (Actions > build > Run workflow), builds on **arcade**, a self-hosted runner (a Debian VM in the homelab, runner name `arcade`, label `msvc-wine`). It keeps its build folders, so it's much faster than a fresh GitHub runner. A first job, `changes`, on GitHub's free `ubuntu-latest`, looks at a PR's files: on a docs-only PR the two arcade jobs are skipped, which GitHub counts as passed, so the required checks (see "Branches and releases") don't hold it up. Two jobs, one after the other on the one runner:

- `protocol-tests-linux`: `scripts/test.sh` (below) with gcc, as a headless session runs it.
- `build`: `scripts/wine/build.sh` (below): both plugins with the real MSVC under Wine, then the whole doctest suite under Wine, the link's tests included. The checkout and build folders stay on the runner (`clean: false`), so a typical PR builds in a minute or two; the first build after a fresh runner or a CommonLib bump takes about 25 minutes. If it fails or hangs (`cl.exe` under Wine now and then spins forever on one file), the job stops Wine and runs it once more. It uploads `AhShitRim-<commit>` with `AhShitRim.dll`, `AhShitRim.asi` and `AhShitRim.map`, kept for 7 days.

A newer push to the same branch cancels the run in progress. While someone streams or plays on arcade, `cue-gpu` stops the runner (a job in progress is cancelled: re-run it from the PR once they're done) and jobs wait in the queue. The runner is set up with `scripts/wine/setup-msvc-wine.sh` and then `scripts/wine/setup-runner.sh` (its header has the one command to run from the desktop); the arcade repo's README, "AhShitRim CI runner", covers it from the machine's side.

A healthcheck (`scripts/wine/runner-healthcheck.sh`, installed by `setup-runner.sh` as a user timer) restarts a stopped or frozen runner; a runner that hangs inside a job is left to the workflow's timeouts. Its setup and upkeep on the machine are in the arcade repo's README.

PRs from forks don't build: on a public repo anyone can open one, and arcade never runs code from outside the repo. The workflow skips both jobs for them (the `if:` on each), and the repo's Settings > Actions > General asks for approval before any outside contributor's workflow runs. A maintainer who wants a fork's PR built pushes its branch to this repo.

What arcade doesn't do: the launcher's Pester tests (`scripts/test.ps1`) and the player release zip (`scripts/package.ps1`) need PowerShell on Windows. For those, run the workflow by hand with **Also build on GitHub's windows-latest** ticked. That `build-windows` job builds both plugins on GitHub's `windows-latest` (Visual Studio 2026; `scripts/build.ps1` switches the San Andreas build to its generator) with the desktop's scripts: `scripts/build.ps1 -Target skse`, `scripts/build.ps1 -Target sa -PluginSaCache .plugin-sa`, `scripts/test.ps1`, then `scripts/package.ps1`, and uploads `AhShitRim-windows-<commit>` (`AhShitRim.dll` + `.pdb`, `AhShitRim.asi` + `.map`) and `AhShitRim-release-<commit>` (the release zip). It uses Actions minutes. There's no `local.props` there, so the HUD test that reads a real San Andreas install skips itself. vcpkg's binary archives are cached between its runs, and so is plugin-sdk's `plugin_sa.lib`, keyed on the plugin-sdk commit, `sa/cmake/plugin_sa.cmake` and the MSVC toolset (`-PluginSaCache` links the cached one when it's there and keeps a fresh build there otherwise; `PLUGIN_SA_LIB` in CMake, Release only). Caches GitHub hasn't seen used for a week are dropped, so a manual run after a quiet spell builds from scratch (about 30 minutes).

To try a PR in game, either:

- build it: `git fetch && git switch <branch>`, then `scripts/build.ps1` and `scripts/deploy-local.ps1` (or `scripts/restart-games.ps1`), or
- download its artifact (`gh run download <run-id>`), put the files where a local build would (`AhShitRim.dll` in `skse/build/release/`, `AhShitRim.asi`/`.map` in `sa/build/Release/`) and run `scripts/deploy-local.ps1`, which also writes `AhShitRim.ini`, or
- run the workflow by hand with windows-latest ticked and install its release zip (the `AhShitRim-release-<commit>` artifact) as a player would, following [INSTALL.md](INSTALL.md).

### Protocol tests on Linux

The game-free doctest cases also build natively on Linux with gcc or clang, through the `linux-tests` preset in `protocol/CMakePresets.json` (Ninja, Debug). It needs no vcpkg: CMake downloads a pinned doctest release itself (`AHSR_FETCH_DOCTEST`). The link (`link.cpp`, `test_link.cpp`, `fake_skyrim`) is Windows' shared memory and is left out, and so are the launcher's Pester tests. You need CMake 3.21 or later, Ninja and a C++23 compiler (gcc 13 or clang 18 do; on Ubuntu 24.04, `sudo apt install cmake ninja-build g++`). Then:

```bash
scripts/test.sh                                  # configure, build and ctest the linux-tests preset
AHSR_SA_PATH=/path/to/san-andreas scripts/test.sh   # also read a real install's fonts and HUD textures
CXX=clang++ scripts/test.sh                      # clang instead (on a fresh build directory)
```

### Building on Linux with msvc-wine

Both plugins and the whole doctest suite (the link's tests too) build on Linux with the real MSVC running under Wine ([mstorsjo/msvc-wine](https://github.com/mstorsjo/msvc-wine)), so a Linux box can check what otherwise needs the Windows CI. Tried on a Debian 13 VM (`arcade`: 10 cores, 16 GB, Wine 10).

```bash
scripts/wine/setup-msvc-wine.sh     # once: apt packages (sudo), MSVC + Windows SDK into ~/msvc, vcpkg into ~/vcpkg
scripts/wine/build.sh               # SKSE plugin, San Andreas plugin, then the tests under Wine
scripts/wine/build.sh tests         # any of: skse sa tests
```

Downloading MSVC accepts Microsoft's Visual Studio licence, and the toolchain stays on that machine. The setup script installs the newest Visual Studio 2026 toolset (14.51, what `windows-latest` builds with); `MSVC_VERSION=17.14` gets 14.44 instead. `build.sh` uses Ninja for both plugins (the Visual Studio generator needs MSBuild), vcpkg with an overlay `x64-windows-static-md` triplet that chainloads `scripts/wine/msvc-wine.cmake`, and runs DirectXTK's shader batch file under Wine's `cmd` (`scripts/wine/bin/`). `lib` and `link` go through `scripts/wine/long-args.sh`, which moves a command line too long for Windows into a response file with its paths rewritten for Wine, and the tests find the debug CRT DLLs through `WINEPATH`. It refuses to start while someone holds the machine's GPU for a game stream (a file in `$XDG_RUNTIME_DIR/cue-gpu/holders`, `BUSY_DIR` to change it, `FORCE=1` to skip), and prints each target's time and the outputs' machine type and exports at the end.

What happened (2026-10-23, MSVC 14.51, `-j 5`):

| Run | SKSE | San Andreas | Tests | Total |
| --- | --- | --- | --- | --- |
| Cold: fresh clone, empty vcpkg binary cache | ~22 min (vcpkg ports ~5, CommonLibSSE most of the rest) | ~3 min | ~1 min | ~26 min |
| Nothing changed | 13 s | 2 s | 7 s | 22 s |
| `protocol/ahshitrim_protocol.h` touched | 34 s | 29 s | 28 s | ~1.5 min |

- The SKSE DLL is the same size as CI's build of the same code (1,184,256 bytes), x64, with `SKSEPlugin_Load`, `SKSEPlugin_Query` and `SKSEPlugin_Version` exported. The ASI is x86 and 512 bytes smaller than CI's (1,254,400 against 1,254,912; Ninja's flags against the Visual Studio generator's). All doctest cases pass under Wine, the link's included. Neither binary has been tried in game yet.
- So it's a go for a self-hosted runner that keeps its build folders: a typical PR is a minute or two instead of the Windows runner's 7 to 10 (billed double).

Known gaps:

- `cl.exe` under Wine sometimes spins forever on one file (100% of a core, no output): once in four full builds, on a plugin-sdk file that compiled fine in the other runs. Killing that `cl.exe` and running `build.sh` again finishes the build. A runner needs a job timeout and `wineserver -k` (with this `WINEPREFIX`) before a retry.
- Compiling with every core (`-j 10`) on 16 GB once crashed `c2.dll` (an `int3`) partway through CommonLibSSE, most likely out of memory, so `build.sh` defaults to half the cores (`JOBS` overrides). If a compile crashes, run it again; ninja carries on where it stopped.
- Fixed along the way: CommonLibSSE's `lib.exe` call never started, because CMake on a Linux host puts all ~520 objects on one command line, over Windows' 32767 characters, and msvc-wine's wrapper then waits on its pipes forever (`long-args.sh` now). Forcing Ninja response files instead broke every compile (msvc-wine never rewrites the `/home/...` paths inside them). Then `lib.exe` couldn't open its 300th object (`LNK1104`): Wine holds a few file descriptors per mapped object, past the soft limit of 1024, so `build.sh` raises it.
- The launcher's Pester tests (`scripts/test.ps1`) and `scripts/package.ps1` don't run here; they need PowerShell on Windows.

## Branches and releases

From 0.1 on there are two long-lived branches:

- **`main`** is the development version. Features and fixes for the next release go there through pull requests, as before.
- **`production`** is what players get. A release is `main` merged into `production`, and release tags (`v0.1.0`, `v0.1.1`, ...) exist only on `production`, each on the commit its release zip is built from.
- **Hotfixes** for players branch from `production` (`fix-<slug>`), go through a pull request into `production`, are tagged there, and `production` is then merged back into `main`.

CI builds every push to either branch and every pull request into either. Merge pull requests into `production` with a merge commit, never squash, so `main` and `production` keep a shared history and the merge back stays small.

Repository rulesets (Settings > Rules > Rulesets) hold both branches to this:

- **main and production:** changes go through a pull request (no approval needed), `build` and `protocol-tests-linux` must pass (the branch needn't be up to date with its base), and the branch can't be force-pushed or deleted. While arcade is paused (someone streaming or playing on it), merges wait for it.
- **production:** merge commits only; squash and rebase are refused.
- **Release tags (`v*`):** only admins create them, and nobody moves or deletes one.

Repository admins can bypass all three, for an emergency. A PR from a fork shows both checks as skipped (arcade never runs a fork's code, see "CI"), so build it before merging: push its branch to this repo and open the PR from there.

### Cutting a release

1. On `main`, through an ordinary pull request: set the version (`VERSION` in `skse/CMakeLists.txt` and `sa/CMakeLists.txt`, `version-semver` in `skse/vcpkg.json` and `protocol/vcpkg.json`), and in `CHANGELOG.md` rename `## [Unreleased]` to `## [X.Y.Z] - YYYY-MM-DD` with a new empty `## [Unreleased]` above it. Merge it.
2. Open the release pull request from `main` into `production`, wait for CI, and merge it with a merge commit:

   ```bash
   gh pr create --base production --head main --title "Release X.Y.Z" --body "Release notes: CHANGELOG.md, X.Y.Z"
   gh pr merge --merge <number>
   ```

3. Tag the merge on `production` and push the tag:

   ```bash
   git fetch origin
   git switch production
   git merge --ff-only origin/production
   git tag -a vX.Y.Z -m "AhShitRim X.Y.Z"
   git push origin vX.Y.Z
   ```

4. The tag starts the `release` workflow (`.github/workflows/release.yml`) on GitHub's windows-latest. It builds both plugins from the tag, runs `scripts/test.ps1` and `scripts/package.ps1`, and then:
   - attests the zip's build provenance, so `gh attestation verify AhShitRim-X.Y.Z.zip --repo rackmarten/AhShitRim` proves it came from this workflow at the tag's commit (GitHub offers attestations on public repositories only, so the step skips itself while the repository is private);
   - writes `SHA256SUMS.txt` with the zip and every file in it;
   - uploads the zip to VirusTotal and waits for the scan (`scripts/virustotal.ps1`; skipped with a warning without the `VT_API_KEY` secret);
   - creates a **draft** release with the zip, `SHA256SUMS.txt` and notes from `scripts/release-notes.ps1`: the version's `CHANGELOG.md` section, then "Check your download" with the SHA-256, the attestation, the VirusTotal result and the VirusTotal reports of the two files setup downloads.

   It takes about an hour (everything builds from scratch). Read the draft on the Releases page, check the VirusTotal line (a few heuristic hits on game-hooking DLLs happen; the notes say so), and publish it. Players get exactly the zip CI built, so don't replace it with a local build.

   Once, before the first release: add the repository secret `VT_API_KEY` (Settings > Secrets and variables > Actions) with the API key of a free VirusTotal account (virustotal.com, your profile > API key). The free key allows 4 requests a minute and 500 a day, which a release needs a dozen of. To try the workflow without releasing anything, run it by hand with **dry run** on any branch (Actions > release > Run workflow): it builds the zip, `SHA256SUMS.txt` and the notes as the run's artifact, without attestation, VirusTotal upload or release.

### A hotfix

1. Branch from `production`, fix it, and set the patch version and its `CHANGELOG.md` section (`## [X.Y.Z+1] - YYYY-MM-DD`) on the same branch:

   ```bash
   git fetch origin
   git switch -c fix-<slug> origin/production
   ```

2. Push it and open the pull request into `production`; once CI is green, merge it with a merge commit:

   ```bash
   git push -u origin fix-<slug>
   gh pr create --base production --title "Fix: <what>"
   gh pr merge --merge <number>
   ```

3. Tag it on `production` and publish it, as steps 3 and 4 of a release.
4. Merge `production` back into `main`, through a pull request so CI checks the result:

   ```bash
   git switch -c merge-production-vX.Y.Z origin/main
   git merge --no-ff origin/production -m "Merge production (vX.Y.Z) into main"
   git push -u origin merge-production-vX.Y.Z
   gh pr create --base main --title "Merge production (vX.Y.Z) into main"
   ```

   Keep `main`'s own version and `## [Unreleased]` section in the conflict, with the hotfix's changelog section below it. A hotfix should avoid changing the shared memory's layout; if it has to, it takes a `kProtocolVersion` above `main`'s, and `main` renumbers on the merge back.

Agents open feature pull requests against `main` and hotfix pull requests against `production`, and never create tags or releases: those are the maintainer's.

## How the builds work

### SKSE plugin (`skse/`)

- CMake + Ninja with the MSVC x64 toolset, C++23, dependencies from vcpkg in manifest mode (`skse/vcpkg.json`, pinned by the baseline in `skse/vcpkg-configuration.json`), triplet `x64-windows-static-md`. Same setup as PerkeleRim.
- **CommonLib:** [`alandtse/CommonLibSSE-NG`](https://github.com/alandtse/CommonLibSSE-NG) as a submodule at `skse/extern/CommonLibSSE-NG`, pinned to release tag `v10.1.0`. It's the maintained continuation of CommonLibSSE-NG, supports the current AE runtimes, builds one DLL for SE, AE and VR, and uses Address Library. Licence: GPL-3.0-or-later with a modding exception.
- **Skyrim SE and AE:** see [below](#skyrim-se-and-ae).
- To bump CommonLib: `git -C skse/extern/CommonLibSSE-NG fetch --tags && git -C skse/extern/CommonLibSSE-NG checkout <tag>`, copy its `vcpkg-configuration.json` baseline into `skse/vcpkg-configuration.json`, add any new dependencies from its `vcpkg.json` to `skse/vcpkg.json`, then rebuild.

### Skyrim SE and AE

One `AhShitRim.dll` runs on Special Edition 1.5.97 and on Anniversary Edition (1.6.317 and later; 1.7.104 is the one tested most). CommonLibSSE-NG is built with all its runtimes on (`ENABLE_SKYRIM_SE`, `ENABLE_SKYRIM_AE`, `ENABLE_SKYRIM_VR`, its defaults; the prebuilt bundle CI links is the same "all" configuration), and `add_commonlibsse_plugin` declares the plugin Address Library based and struct independent, so AE's SKSE loads it on every AE version, while SE's SKSE (2.0.x) loads it through the `SKSEPlugin_Query` export CommonLib adds. Every game address comes from Address Library at runtime: SE's `version-1-5-97-0.bin` or AE's `versionlib-*.bin`. VR isn't supported (vfunc indices below are SE/AE ones).

Rules for new code: give every address both ids, `RELOCATION_ID(se, ae)` (`REL::RelocationID`), and every offset into a function both offsets, `REL::Relocate(se, ae)`. Never a bare `REL::ID(n)`: it means a different function on the other edition. Use CommonLib's runtime data accessors (`GetActorRuntimeData()` and the like) instead of raw member offsets. The SE twin of an AE id is usually in CommonLibSSE-NG itself, or in an open source plugin that hooks the same function (search GitHub for the AE id).

The audit for 0.1 (every address, hook and offset in `skse/src`):

| Where | What | SE 1.5.97 | AE | Notes |
|---|---|---|---|---|
| `Police.cpp`, `Respawns.cpp` | `TESObjectREFR::MoveTo_Impl` | id 56227 | id 56626 | `RELOCATION_ID` |
| `Shots.cpp` | the melee hit's call to Skyrim's own hit processing | id 37673 + `0x3C0` | id 38627 + `0x4A8` | `RELOCATION_ID` + `REL::Relocate`; the call is checked for `E8`, else hits only take health (logged) |
| `People.cpp` | `Actor::SpeakSoundFunction` | id 36541 | id 37542 | AE only until 0.1 (SE showed subtitles only); SE id as po3-Tweaks and OStim use it |
| `PlayerSync.cpp` | `PlayerCharacter::Update` | vfunc `0xAD` | `0xAD` | vtable from CommonLib (`VTABLE_*`, both ids) |
| `PlayerSync.cpp` | input handlers' `CanProcess` (movement, look, sprint, activate... and the camera states' input) | vfunc `0x1` | `0x1` | |
| `Police.cpp` | `GoToPrison`, `PayFine`, `HandleHealthDamage` | `0xB9`, `0xBB`, `0x104` | the same | |
| `Conversation.cpp` | `HUDMenu::ProcessMessage`, `Character::SetDialogueWithPlayer` | `0x4`, `0x41` | the same | |
| `Vitals.cpp` | the value modifier effects' `ModifyActorValue` | `0x20` | `0x20` | seven effect vtables |
| `ModelView.cpp` | `NiSourceTexture`, `NiAlphaProperty` vtables (objects built by hand) | CommonLib ids | CommonLib ids | same layout on both |
| `StaticMeshes.cpp` | Havok shape fields (`+0x40`, `+0x50`) | same | same | Havok's own layout, unchanged between editions |
| `Overlay.cpp` | `IDXGISwapChain::Present` (slot 8) | same | same | DirectX's, not Skyrim's |

Every `RELOCATION_ID` and `VariantID` in `skse/src` and in CommonLibSSE-NG was also checked against the installed `version-1-5-97-0.bin`: every SE id is there. Struct layouts that differ between the editions are CommonLib's runtime accessors, which the multi-runtime build enforces at compile time. Nothing in the plugin needs Creation Club content (its forms are all `Skyrim.esm`'s), and the radar painter skips plugins that aren't there (`Skyrim.ccc` on SE).

### San Andreas plugin (`sa/`)

- CMake with the **Visual Studio 2022 generator, `-A Win32`** (preset `x86`): the game is 32-bit, and the VS generator picks the x86 compiler itself, so no second developer shell is needed. Output is `sa/build/<Configuration>/AhShitRim.asi`.
- **plugin-sdk:** [`DK22Pac/plugin-sdk`](https://github.com/DK22Pac/plugin-sdk) as a submodule at `sa/extern/plugin-sdk` (it has no release tags; the submodule pins a commit). `sa/cmake/plugin_sa.cmake` builds its `plugin_sa` static library from the sources with the same defines as the SDK's own premake project (`GTASA`, `PLUGIN_SGV_10US`, `RW`, ...), static CRT, `/std:c++latest`.
- To bump plugin-sdk: `git -C sa/extern/plugin-sdk pull origin master`, rebuild, and check the version detection still logs `1.0 US`.
- **CLEO's scripts** ([Experimental] `CleoScripts`, off by default; docs/DESIGN.md, "CLEO scripts"): `sa/src/cleo_run.cpp` runs them from the script engine's hook, with the rules in `protocol/cpp/cleo_scripts.h` (game-free, tested).
- The link code (`protocol/cpp/link.cpp`) compiles into the ASI as 32-bit code. The protocol header's `static_assert`s run there too, so a layout that differs between 32-bit and 64-bit fails the build.

## Troubleshooting

- **`... was unexpected at this time` when entering the developer shell:** a quote character in your `PATH` confuses `VsDevCmd.bat`. The scripts strip quotes for their own process, but it's worth fixing the entry in System Properties > Environment Variables.
- **No `AhShitRim.log` in San Andreas's `scripts` folder:** the ASI loader isn't installed or isn't loading from `scripts`. Reinstall it from the downgrader, and check `scripts\global.ini` has `LoadPlugins=1`.
- **San Andreas exits or crashes at start:** its log ends with a `crash:` line (the address and the exe addresses on the stack; match them against gta-reversed) or stops before `runner: CJ waits for Skyrim's ground`. Another ASI that patches the same functions is the usual suspect; only SilentPatch, ModLoader and the ASI loader are tested.
- **San Andreas's log says the game version isn't supported:** you started the Steam exe (`gta-sa.exe`) or a copy Steam updated. Start the downgraded `gta_sa.exe`, or run the downgrader again.
- **Skyrim crashes at start, or SKSE says the plugin is incompatible:** the game updated. Update SKSE and Address Library to match.
