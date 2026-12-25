# Maps

## Pictures

A level's map has a small picture, `Win32/Textures/<name>_512.nif`, and if it is larger than 512 pixels, parts of 512 x 512 pixels: `<name>_<row>_<column>.nif`, with a letter for the row (from above) and a number for the column. The pictures of the markers are
`Map_Icon_<kind>.nif`.

`coordinates.xml` in the directory of an episode has a `Map` for each map:

| Element | Contents |
|---|---|
| `RegionName`, `SubRegionName` | the level; the second one is empty for `Main` |
| `MapName` | the name of the pictures |
| `Size` | of the whole map, in pixels |
| `RegionMapMultiplier` | how many parts it has in each direction |
| `DetailMapCoordinates` | two places on the map, in pixels from the upper left corner |
| `GameCoordinates` | the same two places in the level; some numbers have a comma instead of a point |
| `WorldMapCoordinates` | where the level is on the map of the whole world |

The maps are drawn from above, turned and scaled by the same factor in all directions: north isn't always above. So the two places are enough to find all others.

## Markers

The markers are only in the saved game that every new one begins with (`Win32/Episodes/<episode>/Story/init_savegame.dsg`). After a header with names and numbers comes the size of the rest of the file (u32), which is packed with zlib. In there, the parts have titles in front
of them; that of the markers is `SaveLoadPreMisc - CGameLogic_MapMarker_Manager`. It is followed by a zero, the count of the markers (u32 each) and the markers:

| Type | Contents |
|---|---|
| u32 | its index |
| u32 | 0 |
| string | name, which the story uses (`ShowMarker`, `HideMarker`) |
| string, string | region and part of it |
| f32, f32 | place |
| u8 | 1 if only the story shows it, 0 if it is found by going there; also 1 for the exits that are known from the beginning |
| u8, u8 | 1 |
| u8 | 1 if it is known from the beginning |
| u8 | 0 |
| string | kind: `Quest_A`, `Objective`, `ImportantNPC`, `Entrance`, `AntiDragon`, `WaypointShrine` |
| string | title |
| u32 | 0xffffffff |

A string is its length (u32) and its characters. The original adds the markers of the waypoint shrines when the player finds them; `waypoints.xml` has their titles and the names of the points in front of them. Each has the item that players use there (`ItemUUID`) and the trigger where they arrive (`DestinationTrigger`).
It also makes markers for doors that lead to another level, with the kind `Entrance` and the title of the door (`AutoMarker_RegionSwapDoor_<door>`); the story shows them with `ItemActivateDoorMarker`. We do so for doors that somebody has used as well.
