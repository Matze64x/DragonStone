# DragonStone

A modern engine for playing Divinity II: Developer's Cut on current systems.

It is an independent project with its own code. It contains nothing of the original game and needs an installed copy of it, from which it
reads the art, sounds, levels and data. It is not affiliated with the game's owners.

Status: early. The main menu and the videos of the story are there. One can walk through the levels, talk to people, get quests, find, wear and trade things, and fight. Most skills work. Outside of the videos, there are no sounds yet.

## Installing

The [newest release](https://github.com/Matze64x/DragonStone/releases/latest) has an installer for Windows, which keeps the program up to date, and a zip that runs without being installed.

## Building

Needs a C++23 compiler, CMake 3.25+, Ninja and a GPU with Vulkan 1.4.

```sh
git submodule update --init
cmake --preset release
cmake --build --preset release
./build/release/src/app/dragonstone --game <directory with the game's Data directory>
```

`--help` lists the options. Without `--game`, it looks for the game itself and asks for its folder if it doesn't find it.

`cmake --workflow --preset package` builds everything, runs the tests and writes the packages to `build/release/package`: a zip and, if [Inno Setup](https://jrsoftware.org/isinfo.php) is installed,
an installer.
