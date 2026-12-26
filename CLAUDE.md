# CLAUDE.md

A modern engine for Divinity II: Developer's Cut (2012, with *Ego Draconis* and *Flames of Vengeance*) that reads the user's own copy of the
game. Windows is the primary target. The program is called DragonStone (defined once, at the top of `CMakeLists.txt`); within the code, it
is just the engine. Its sister project is Epochwright (`C:\Projects\EmpireEarth`), whose rules and style apply here as well.

## Ground rules

- Nothing of the original game goes into git: no game files, no extracted assets, no decompiled code. The archive and `gamedata/` are
  ignored; keep it that way and check the staged files before every commit.
- What the original's files and executable teach us is written down in our own words, and the code is written from those notes, not translated
  from the disassembly.
- The original is a reference, not a specification: recreate it in spirit. What can't be used or can be done better is replaced.
- Co-op for 2 to 4 players comes last, but is prepared from the start: the host runs the game, the others send their input. So the simulation
  stays apart from what shows it, nothing assumes that there is only one player, and all state can be serialized.
- English is the target. Other languages are only supported where they need no effort.

## Committing

Claude commits here on its own: one self-contained, working change per commit. The user pushes.

## Structure

- `src/profile`: `--profile` tells at the end what took how long, on the GPU as well; `profile::Scope` measures a block. `src/parallel`: `for_each` on all cores, and a cache that threads share.
- `src/formats`: parsers for the game's files, without other engine dependencies. Bad data throws `FormatError`, nothing else. What a file format
  looks like is documented in `docs/formats/`. `GameFiles` is everything in the archives as one directory tree.
- `src/model`: what models, skeletons and animations are for the engine, and how they are built from the game's files (`load_model`). Without vkte.
  The third axis points up. Characters are in centimeters, everything else (by the scale of its root) is in meters, like the world.
  `ParticleCloud` moves flames, smoke and the like; the sources are parts of the models, `src/app/particle_scene` lets those near the camera burn. Spells, blood and other effects (`world/effects`) are models as well, which `src/app/effect_scene` plays; what happens tells their names (`Game::take_effects`). `src/app/own_effects` makes some of them better than the original's; F2 has a switch to compare them, and `--fly --effect <names>` shows effects again and again, with `--original-effects` as they were.
- `src/world`: the game's levels as they are at the beginning (`load_level`), with their items and doors (`items`), towers and the like (`buildings`: characters that can't move, whose looks are items), and their light (`load_lighting`). `maps` has their drawn maps and what is marked on them (docs/formats/maps.md). `tree_builder` grows trees. Without vkte.
- `src/rpg`: rules without a world: inventories, treasures, levels and values of heroes, damage, what weapons look like, what potions do, learning skills. What skills do in the world is in `src/game/skills.cpp` and `magic.cpp`, the dragon is in `dragon.cpp`, what it fights besides flyers in `buildings.cpp`, trainers, potions and enchantments in `workshops.cpp`, the necromancer's creature in `creature.cpp`, doors, ladders and platforms in `item_motion.cpp`, groups of enemies that appear near the players in `encounters.cpp` (docs/formats/encounters.md), the copies of usual enemies for several players in `copies.cpp`, where those who were killed also come back whenever the players enter a level (`Game::revive_enemies`; not those whom the story knows by name), what happens to items of guests in `visitors.cpp`;
  `is_supported` in `rpg/skills.cpp` lists those that work.
- `src/sim`: what happens in a level (`Simulation`), 60 ticks per second, only from the inputs of the players. The game's own Lua scripts tell the characters what to do
  (`ScriptHost` runs them, `Characters` has the functions that they call; docs/formats/scripts.md). Uses Jolt for collisions and
  Recast to find ways (`Navigation`), which only its `.cpp` files include. How characters fight is in `fights.cpp`; nobody is of a lower level than the strongest hero (`Game::fit_levels`), except for buildings, which have none, and small animals; blows happen when the animations say so. Without vkte.
- `src/story`: `StoryMachine` runs the rules of the original's compiled story (docs/formats/osiris.md). It knows nothing about the game but what `StoryHost` tells.
- `src/game`: `Game` is the whole campaign without a picture: the current level's simulation, the story (`story_calls.cpp` has what it can tell the game to do), dialogs, quests, and what
  is kept about characters and items while the players are elsewhere. There may be several players: what one of them does at the moment is in its `Session`, `acting` is the one whose deed is looked at
  (`own_hero()`, `own()`; set it with an `ActingGuard`), and `for_everyone` is for rewards. Whoever runs it loads the levels that it asks for. What a saved game has is `SaveData` (`records.hpp`); `save_file.cpp`
  describes it once for reading and writing. New state has to be added there, and `save_version` raised. `packets.cpp` does the same for what machines that play together send: inputs, ticks, heroes and `Snapshot`s, from which all of them go on. `verify-game` compares games after loading.
- `src/net`: the connection between machines that play together, over TCP. Each of them runs the whole `Game` with the inputs of everybody, which the `Host` orders tick by tick; the `Client`s compare
  checksums with it (`Game::get_checksum`). A `World` is a snapshot that all load: that is how somebody joins, and how games that have become different are repaired. It knows nothing about the game.
- `src/coop`: `SharedGame` joins a `Game` with the network: who sits where, what everybody does in a tick, and from which snapshot all go on when somebody comes, leaves or differs. Without a window; its tests use real connections.
  The window's part of it is in `src/app/shared_view.cpp` and `join_view`. To try it out, start one program with `--host` and another one with `--join 127.0.0.1` and its own `--user-data`; the log tells if the games differ.
  Whatever changes the game while others play along has to be a `PlayerInput`, and nothing in `Game` may depend on which hero belongs to this machine.
  In the intro (`Game::is_intro`), every hero chooses an own way (`paths.cpp`), although the story knows only one; nobody leaves before all have. What the story does to the hero is done to everybody, as a change instead of a value where the others may have more.
  What leads players to another level goes through `Game::ask_to_leave`, which asks the others first; only the story sets `level_request` itself.
- `src/tools`: `asset_tool` lists, unpacks and verifies the game's files; `asset_tool xml` prints a binary XML file as text, `asset_tool animations` the
  animations of a KFM file or a character with their events.
- `tests`: Catch2 tests. They build their own data; none of the game's files go in here. Every parser has a test with damaged data.
- `src/update`: how an installed program updates itself (Windows only): reads the newest release's signed manifest, loads the installer and starts it when the program ends. `src/app/updates`
  decides when. `cmake/installer.iss.in` is the installer's part of it. The same as in Epochwright.
- `src/video`: reads videos with the decoders of Windows (Media Foundation, loaded only when needed). `src/app/video_player` shows them.
- `src/audio`: unpacks the game's sounds and mixes them (`Mixer` plays events of the banks; docs/formats/sounds.md). The tables for unpacking are found in the original's program at runtime. `src/app/sound_player` has its threads and
  the loudspeakers. `asset_tool play` writes an event into a WAV file; `SDL_AUDIO_DRIVER=disk` with `SDL_AUDIO_DISK_OUTPUT_FILE` writes everything that would be heard (raw, 48 kHz, two floats).
  `src/app/dialog_gestures` has the gestures and lips of dialogs, `src/world/hero_looks` what can be chosen for a new hero.
  `src/app/game_sounds` decides what is heard in a game; the simulation and the story only tell what happens (`Game::take_sounds`).
- `src/render`: draws into an image without a limit for the brightness, then into the window (`screen_renderer`). Structures for shaders are declared twice, in the `.slang`
  modules and in the `.cpp` files, whose `static_assert`s have to be kept in step. The depth is drawn first, then what can be seen; meshes have coarser levels for far away (`mesh_data`), and the
  shadows of what stands still are kept until the camera has moved away (`ShadowMap`, `ModelInstance::is_still`). Then come the ambient occlusion, everything solid, a copy of the picture for the water to look through, water, and what is transparent. In shaders, never index an array within a copied structure with a number that isn't constant: on the AMD GPU, that made the picture three times slower. It owns the window and draws the frames. Only this and `src/app` may use vkte.
- `src/app`: the executable. It begins with the main menu (`main_menu`, `menu_screen`, with the pictures and fonts of the original from `game_ui`), then comes the game (`game_view`), before a new one the choice of the hero (`creation_window`). With
  `--level`, it goes there without the menu. The windows of the game are in `windows.cpp`, `skill_window.cpp` and `map_window.cpp`, which also has the tabs above them: they use the pictures of the original's Flash files (`GameUi`) at their places on its stage of 1600 x 1200 (`Stage`). Everything that a key does is a `KeyAction`, never a fixed key. What is ours, such as the version and updates (`version_note`), stays apart from the menus of the original. So does `cheat_window` (F2, also in the main menu), which goes to any level and changes the hero; `src/game/cheats.cpp` does it. It flies through the levels with `--fly` (`level_viewer`), both with `--level <part of a name>`,
  `--at <x>,<y>,<z>`, `--look <yaw>,<pitch>` and `--light night`, or shows models (`model_viewer`: `--model <part of a name>`, `--animation <part of a name>`, `--time <seconds>`).
- `dependencies/vkTurboEngine`: vkte, the Vulkan layer.

Add a library (own directory, own CMake target) when its first code exists, not before. Code from Epochwright is copied, not shared.

## vkte

Keep changes to vkte to a minimum: first look for a way to do it in `src/render`. What only vkte can do is fixed in the submodule, on its branch
`ee_engine`, one commit per change, with the existing behavior as the default. Epochwright uses the same branch, so tell its session before
and after. The user ports the changes to vkte's `master`; never push there.

## Building and checking

On Windows, run the CMake commands from a Visual Studio developer shell (x64), which provides `cl` and `ninja`.

```sh
cmake --preset debug && cmake --build --preset debug
cmake --preset release && cmake --build --preset release
ctest --preset debug
./build/release/src/tools/asset_tool verify gamedata/Divinity2      # after every change to the parsers; there must be no failures
./build/release/src/tools/asset_tool verify-sounds gamedata/Divinity2    # for src/audio and the sound banks
./build/release/src/tools/asset_tool verify-models gamedata/Divinity2    # the same for src/model
./build/release/src/tools/asset_tool verify-scripts gamedata/Divinity2   # the two that nothing uses fail
./build/release/src/tools/asset_tool verify-story gamedata/Divinity2     # for src/story
./build/release/src/tools/asset_tool verify-game gamedata/Divinity2      # plays in all levels; run it for parts of the names at once, such as BrokenValley_, DZ1, Exp_
./build/release/src/tools/asset_tool verify-coop gamedata/Divinity2      # the same with two players; the second one does anything at all, and must not disturb the first one
./build/release/src/tools/asset_tool review gamedata/Divinity2           # doors that don't lead back, enemies who want to talk, people who can't be reached; read what it says, some of it is meant to be so
./build/release/src/tools/asset_tool ways gamedata/Divinity2 World/DZ1/Main   # what players can't get to; up to two minutes for landscapes. Ledges that only a dragon reaches are listed as well
./build/release/src/tools/asset_tool scene gamedata/Divinity2 World/Exp_DamianFortress/Main zep1,kill 900   # plays a scene without a picture and tells what happens; commands as in "Story" of the cheat window (F2), and more in review.hpp
./build/release/src/tools/asset_tool verify-levels gamedata/Divinity2    # and for src/world and src/sim; takes a minute, or with a part of a name only some levels
```

To check rendering without watching:

```sh
./build/debug/src/app/dragonstone --validation --frames 60 --screenshot .claude/scratchpad/frame.ppm
```

The game is found in `gamedata/Divinity2`; `--game <directory>` names another one. Validation messages appear on the console as `Vulkan: ...`;
there must be none. They don't tell everything: on the AMD GPU, uploading buffers on the transfer queue while a frame was drawn lost the device (`ErrorDeviceLost`) without any message. `render::Uploads` uses the graphics queue instead; what loads models in play still has to be tried there several times. That something loads doesn't mean that it is right: look at a screenshot of what a change affects. Without the Vulkan SDK, `VK_ADD_LAYER_PATH` must point to a directory with the validation layer. Test on both GPUs of the
Windows PC: `--gpu NVIDIA` and `--gpu AMD`. Always run the app with a timeout. `--input <file>` plays mouse and keyboard events and takes
screenshots at given frames (see `input_script.hpp`); add `--user-data <directory>` to stay out of the user's data.

A crash leaves a directory in `crashes` of the user's data (`src/app/crash_report`): a text with what was played and the functions, the log, a minidump and the game as `game.save`. `./scripts/read_crash.ps1 [<directory>]`
shows it (the newest one by default) with the functions and lines of the released version, whose symbols it gets from the artifact `symbols-<version>` of the workflow's run; they are kept for 90 days. `--crash error|thread|graphics|memory|abort` tries it out.
When the graphics driver gives up, the report also has what the driver tells and how far the GPU got with the frame (`FrameMarkers`). Epochwright has the same, so tell its session about improvements.

## Releases

`cmake --workflow --preset package` tests and makes the installer (if Inno Setup is found, else see `ENGINE_INNO_SETUP_COMPILER`) and the zip in `build/release/package` (`cmake/packaging.cmake`).
What the program needs at runtime has to be installed there, licenses of new libraries included. Never change `AppId`, by which updates are recognized.

Every push to `master` that changes more than documentation becomes a release: `.github/workflows/release.yml` tests, packages, signs and publishes it on GitHub, from where installed programs
update themselves (`ENGINE_UPDATE_URL`). The repository is public. The first two parts of the version are in `CMakeLists.txt`, the last one is the number of the workflow's run. The private key for
signing is a secret of the repository and in `~/.dragonstone`; it never goes into git. `game::save_version` has to be raised whenever older saved games can't be continued: an update that loses
them asks first. To try an update out, serve `latest.txt` (`scripts/make_release.ps1`) and the installer with a local web server and start an installed, older version with
`--update-url http://127.0.0.1:<port>/latest.txt`.
