# Encounters

Many enemies aren't among the characters of a level. They appear in groups at certain points when a player comes near. Two files belong together:

- A trigger of type 21 is such a point. Its `Trigger_PointEncounter` has the place and in `AreaName` the zone that it belongs to. A trigger of type 22 with the name of the zone is the area around its points.
- `rpgstats_encounters.xml` in the directory of an episode has an `Area` for each zone, with every `Encounter` that can appear at its points, and in each an `Archetype` for each kind of its members.

`Freq` of an `Encounter` is how often it is chosen compared with the others of the zone. An `Archetype` has:

| Attribute | Contents |
|---|---|
| `ArchType` | the prototype of the character, without `ARCH_` in front of it |
| `Amount` | how many of them there are |
| `Name` | what the player reads |
| `Level` | their level |
| `LuaScript` | what they do; it also knows their spells, so the list of `Skill` isn't needed |
| `AIPreset` | which kind of script it was made from |
| `XPMod` | a factor for the experience |
| `MeleeMod`, `RangedMod`, `MagicMod` | how much better or worse they are protected, in percent |
| `DamageMod`, `HPMod` | damage and health in percent of what is usual |
| `Respawns` | 1 if others come later when they are dead; only in Flames of Vengeance |
| `SpawnAnim` | 1 if they climb out of the ground or the like |

The strength in these prototypes doesn't fit the levels: goblins with a strength of 3 are meant for level 21. How the original makes up for that isn't known. We use what enemies of the same level that stand in the levels have: all attributes are equal to the
level, the damage is up to the level plus 4 and at least 60 % of that, and the experience is close to 1.8 x level² + 9.5 x level.

With several players, each member is there once for each of them (`src/game/copies.cpp`), like the usual enemies that stand in the levels.

Whenever the players enter a level, all of its points have new groups, although the original only lets some of them come back.

The story can forbid a point (`TriggerPreventSpawning`) or let others appear at once (`TriggerForceRespawn`).
