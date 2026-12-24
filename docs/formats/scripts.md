# Scripts

What characters do is told by the files in `Scripts/`: Lua 5.1 as plain text. Each character has one (world.md). `CoreLibrary.lua` runs before all others and has functions and constants
for them.

A script has local functions that get the number of the character:

| Function | When |
|---|---|
| `Initialize` | once at the beginning |
| `BehaveNormal` | as long as nothing special happens |
| `BehaveCombatPrimary`, `BehaveCombatSecondary` | in a fight: if it is its turn to attack, or if others do |
| `BehaveRepel` | until it calls `RepelHandled`, after a fight |
| `Event<name>_True`, `Event<name>_False` | after the event for which `Initialize` called `RegisterEventHandler(name, 1 or 0)`, until `EventHandled` |
| `PostDialog`, `PostCombat` | after what `RegisterPostHandler` was called for, until `PostHandled` |

As they are local, the program that runs the script has to add something to its text to reach them.

They call functions of the table `Script`. Those that do something take as long as it takes: usually, a script is an endless loop that walks, plays an animation and waits.

- Characters and players are numbers; -1 is nobody. Points and paths have names, whose case doesn't matter. A few scripts name points that don't exist.
- `WalkToPosition(x, y, z, seconds)`, `WalkToTrigger(point, distance, seconds)`: it ends at the latest after that time. `RunTo...` is the same, but faster.
- `StartPath(path, first, last, seconds)`, `ContinuePath(count, seconds)`: the nodes begin with 0; after the last one comes the first one again. `GivePathNode` finds one by its name.
- `Follow(character, near, far, too far, seconds)`, `Flee(distance, seconds)`, `Wander(distance)`
- `LookAtAngle(degrees)`: 0 is against the second axis, and it grows clockwise as seen from above.
- `CreateVar(0, character, type, name)` makes a variable that is saved with the game. The types are 0 integer, 1 number, 2 text, 3 position (three values). `GetVarHandle` gives -1 if there is none.
- `GiveNPCList(range, ...)` puts the friends nearby into the global table `NPCList`.
- `GiveEnemy()`: whom it fights, or -1. `MeleeAttack(character, seconds, fast)` and `RangedAttack(character, seconds)` go there and strike once; `fast` allows a strike while running.
  `GetLineOfSight(character, seconds)` goes to where it sees it, `UseSkill(name, level, character)` uses a skill. `IsMeleeAttackPossible()`: if it isn't, most of them flee.
- `UpdateWhenCulled()`: usually, characters do nothing while the player is further away than they can be seen.

Two scripts that nothing uses aren't valid: `allskills.lua` and `CombatAndHeal.lua`. The five `FF3_Gold_commander...` have lines outside of all functions.
