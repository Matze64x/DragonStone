# DragonStone

A modern engine for playing Divinity II: Developer's Cut on current systems.

It is an independent project with its own code. It contains nothing of the original game and needs an installed copy of it, from which it
reads the art, sounds, levels and data. It is not affiliated with the game's owners.

Status: just started. One can walk through the levels of the game and use its doors, but there is nobody there yet, and nothing to do.

## Building

Needs a C++23 compiler, CMake 3.25+, Ninja and a GPU with Vulkan 1.4.

```sh
git submodule update --init
cmake --preset release
cmake --build --preset release
./build/release/src/app/dragonstone --game <directory with the game's Data directory>
```

`--help` lists the options. Without `--game`, it looks for the game itself.
