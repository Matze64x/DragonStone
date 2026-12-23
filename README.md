# DragonStone

A modern engine for playing Divinity II: Developer's Cut on current systems.

It is an independent project with its own code. It contains nothing of the original game and needs an installed copy of it, from which it
reads the art, sounds, levels and data. It is not affiliated with the game's owners.

Status: just started. One can play the story as far as it only needs talking: walk through the levels, talk to people and get quests. One can also find and wear things. There are no fights or sounds yet.

## Building

Needs a C++23 compiler, CMake 3.25+, Ninja and a GPU with Vulkan 1.4.

```sh
git submodule update --init
cmake --preset release
cmake --build --preset release
./build/release/src/app/dragonstone --game <directory with the game's Data directory>
```

`--help` lists the options. Without `--game`, it looks for the game itself.
