# Levels

A level is a directory such as `World/BrokenValley_2/Main`; its cellars and caves are levels of their own in `World/BrokenValley_2/Subregions`. The
third axis points up. The scene is in centimeters, everything else in meters.

## The scene

`StaticMeshes.nif` has everything that is built into the level, within rooms (`NiRoom`) that the original uses to find out what can't be seen. Nodes
whose names end with `_NDLWL` are the walls of rooms and not visible.

What has several levels of detail is a `NiLODNode`. Its first child is the coarsest level and the only one with contents; the others are empty nodes
that tell the place of a file `<number of the child>.nif`:

- the ground: nodes `Terrain_Patch_<n>`, files in `Meshes/Terrain/<name of the node>/`
- buildings: nodes such as `LODGroup01` below a node `ASSET_...`. `StaticAssets.xml` has an `AssetDescriptor` for each, whose `XRef` is that name; the
  files are in `Win32/CompiledAssets/<filename>/<name of the node>/`. A name can have several descriptors with different nodes.

In other files, the finest level may be any child. The one with the smallest distance in the `NiRangeLODData` is right.

## The ground

`Terrain.xml` lists the textures of the layers, for all of the ground. Layer 0 is the *last* one of the list. For each patch it tells which layers there are
and where their masks are: `AlphaMapIndex` is the texture, `MaskIndex` the channel (red, green, blue, alpha). Layer 0 is everywhere, whatever its mask is;
each further one covers those below it as far as its mask tells.

The paths end with `.tga`, but the files are named `.dds`, and in fact they are Gamebryo files like all textures. The masks and `MegaTexture_NM` (the normals of
the patch) use the first texture coordinates, in which the patch is cut into pieces. The layers use the second ones, multiplied by `TextureTiling`. The
other mega textures are empty.

## Scenery

`scenery.xml` places objects: `PrototypeUUID` is a `sceneryitem` in `rpgstats_sceneryprototypes.xml`, whose `NIFFile` `Assets\Scenery\...` is the file
`Win32/Scenery/Scenery/....item`. The rows of a `NiMatrix3` are stored from the last to the first one. An object isn't visible from further away than the
`CullingDistance` of its own, or else the `CullDistance` of the prototype; 0 is none.

## Trees

`trees.xml` has a `CGameLogic_Tree` for each: the name of its kind, a random vector (for size and direction), and its place. The kinds are in `forest-settings.xml`: a
`ForestData` for each region with its directory, and a `CTreeModel` for each kind with its file (spt.md) and size.

## Grass

`Vegetation/VM_<x>_<y>.tga` is the map of a square of 32 x 32 meters, with its center at 32 times these numbers. It is a TGA file with 32 x 32 pixels of 4 bytes, one per meter,
the first row at the lowest y:

- blue and alpha are the upper and the lower byte of the ground's height, as a signed number of 1000 / 32768 meters
- green is how much grows there
- red is the layer: 20 minus the value divided by 12.75

`vegetationtemplates.xml` tells what the plants of a layer are: of 1024 plants on a full square, how many are of which kind; `Empty` is a gap. `vegetationtemplatedata.xml` tells
for each kind which node of `Vegetation.nif` it is. The materials there don't tell that the textures have holes. A few maps have 3 bytes per pixel and aren't read.

## Items, characters and points

What belongs to the story is not next to the levels but in `Episodes/Episode_1_Extended` and `Episodes/Episode_2` (*Flames of Vengeance*, whose regions begin with `Exp_`).

Both episodes use the levels of the Battle Tower, each with its own contents.

`Items/*.xml` (what belongs to the story) and `Regions/<region>/Items/*.xml` (the rest) place the items; `RegionName` is the region, `SubRegionName` the part of it, `Main` or the name of a subregion. `PrototypeUUID` is found in
`rpgstats_itemprototypes.xml`, which tells the `ItemType` (such as `Door`, `Container` or `Consumable`), the name and the `VisualUUID`. That is found in
`rpgstats_itemvisualprototypes.xml`: `Win32/Items/<Folder>/<NifFileName>.item`, or in a directory of its own below that.

The names of items for the player are in `rpgstats_itemprototypenames.xml`. `ModelManagerName` of a visual is the mesh for a character that wears the item, in `Win32/Characters/<kind>/Meshes` or
`Win32/Characters/Attachables`; it replaces the usual mesh in the slot of the same name as the item's `PreferredSlot`. Weapons are on the back in the slots `weaponSlotBack` (right hand),
`weaponSlotBack2` (left hand), `weaponSlotBack3` (shield) and `weaponSlotBack4` (bow).

`rpgstats_skillprototypes.xml` has the skills with their levels: `EnduranceCost` in mana, `CooldownTime` in seconds, `RequiredLevel` of the hero, and `Param1`... (a few are only a space), whose meaning is told by
the `Description` with places like `[1]`. `rpgstats_skilltree.xml` tells where they are in the window: `Y` is the school and `X` the place in it; from `Y` = 10 on, they are those of the dragon.
`DefaultSkills.xml` has the levels at the beginning. The picture is `Win32/Textures/skillbutton_<name without spaces>_normal.nif`.

What a potion or food does is in its `EnchantmentList`; `rpgstats_itemenchantments.xml` has the `EnchantmentType` (`Healing`, `Revitalising` for mana, `Rejuvenation` for both, `Strength`..., `MMR` for
all armor), `Value`, `Duration` in seconds and a `Description` with places for both numbers: `[1]` and `[2]`.

A container has an `InventoryPrototype` (`rpgstats_inventoryprototypes.xml`: `A` is the amount, `E` whether it is worn) and a `TreasureID` (`rpgstats_treasures.xml`). A treasure gives `MinAmount` to
`MaxAmount` times one of its groups, by their frequencies; `DUMMY` is nothing, and a negative frequency is an amount that is always there. The groups are in `rpgstats_itemtypegroups.xml`;
`Gold` there is the item `IT_Gold`. Item names are only unique for those of the story.

`Characters/*.xml` and `Regions/<region>/Characters/*.xml` place the characters in the same way. `rpgstats_characterprototypes.xml` tells what a `PrototypeUUID` is: values
(`BaseStats`), the faction, the default script, and the name of its size in `rpgstats_characterphysicsprototypes.xml`, whose height is that of the capsule without its round ends.
`rpgstats_characterprototypes_visual.xml` gives a visual its `TemplateName`: `Win32/Characters/Templates/<TemplateName>.cat`. The visual is the first one that exists of
`VisualPrototypeUUIDOverride`, `VisualPrototypeUUID` and the `VisualUUID` of the prototype.

`rpgstats_alignments.xml` tells what the factions think of each other: 0 is hostile, 50 neutral, 100 friendly. Without a rule for a group, those for its parents count. The health of characters is
`4 + 4 * level + 4 * vitality + HPFlatMods`, that of players `60 + 4 * level + 7 * vitality` (`rpgstats_formulas.xml`). Animations tell when a blow hits (events `Hit`, `Hit=Right`, `HitL=Top`), when
a spell leaves the hands (`Cast`) and how fast the character moves forwards (`v=2.5`, some with a comma) or upwards (`vh=8`), in meters per second.

`Paths/paths_v2.xml` has the paths that characters walk along, with names for their waypoints.

A door with a `TriggerUUID` leads to the point with this name, which may be in another level. The points are in `Triggers/*.xml`, as triggers of type 5. Whoever arrives
there looks against the second axis of the point's matrix, like all characters look against the second axis of their models.

Rivers and waterfalls are scenery with `SceneryType="1"`. Their `WaterFallTypeInfo` has the look of the water: `UseRefraction`, `FoamIntensity`, `SpecularIntensity`, `SpecularFalloff`, `FresnelStrength` and the `WaterColor`.
Their pictures (`FX_Waterfall_D`, `E`, `F`) only have the foam.

`NXBFiles` of a scenery prototype are for collisions. Prototypes without them aren't solid. There is one for each of some scales (`NXBScale` in percent), and
`P_FX_Emptyness` means that one can walk through scenery of this scale, such as ivy.

## Light

`Lights/<name>/`, where the name is that of a time of the day, or of the level for most interiors:

- `lights.xml`: `point_light` with position, color and the distances where its light begins to get weaker and ends; `Sun` with two angles in radians, of which the
  negative first one is the height
- `atmosphere.xml`: the settings for the whole level are directly below `atmosphere`, the others are for parts of it. `SkyColor` and `GroundColor` are the light from above and
  below, `CFColor` and `CFDepth` the fog. The texture of the `skybox` is a panorama of the upper half of the sky.

`Cubemaps/<level>_<light>_<side>.dds` are pictures of the level that the original drew itself. They show how bright it was there.

The original calculates with colors for the display, not with linear ones, so its numbers have to be adapted.

## Not read yet

The other settings in `Lights`, `customanimations`, and the portals between rooms.
