# Models, textures and animations

Files with the endings `.nif`, `.kf`, `.item`, `.cat` and `.dialog` are Gamebryo files (see gamebryo.md). NifTools' `nif.xml` describes the fields of
the block types, Larian's changes included; the parser is `src/formats/nif.cpp`. This is what else one has to know.

- The third axis points up. Characters are in centimeters. Objects are as well, but their root has a scale of 0.01, so that they and the world are in
  meters. Matrices are stored row by row and multiplied with a column. Quaternions start with w.
- `.item` files have a `CStreamableAssetData` as their root, which refers to the actual one.
- Some directions of vertices (normals and the like) aren't numbers.
- An object is hidden if the lowest bit of its flags is set.
- Meshes often have vertex colors that don't count, and some are black. They only count if a `NiVertexColorProperty` tells so in the bits 4 and 5 of its flags,
  or if the extra data `UseColoring` is set.

## Textures

`Win32/Textures/<name>.nif` are files with a single block of pixels, compressed as BC1, BC2 or BC3, with either one level or all of them. Models
name them with other directories and the ending `.tga` or `.dds`.

`..._DM` is the color, `..._NM` the normals, `..._SM` what is reflected, `..._GM` the glow. A normal's first number is in alpha and its second one in
green. The models within `.cat` files only refer to the color and the glow; the others have to be found by their names.

## Characters

`Win32/Characters/Templates/*.cat` are complete characters. The root's parts are:

- the meshes, each with nodes that only stand for the bones of the skeleton with the same names
- the name of a KFM file, which tells the skeleton and the animations (kfm.md)
- the skeleton and the animations themselves, but only of kinds that aren't used by many characters

Parts such as weapons have no bones. What carries them is in the catalog (character_catalog.md). Meshes exist in several levels of detail; a text of
the artists' tool tells which one a mesh is for: `NiBoneLOD#Skin#1#1#` is for the levels 1 to 1, and 0 is the finest.

Parts of characters in `Meshes` directories only have nodes with the names of the bones, all at the same place. The skeleton is `Skeleton.nif` in the
directory above.

## Animations

A `NiControllerSequence` has a track for each node, found by its name. Most tracks are B-splines of the third degree through packed control
points: a number of 16 bits, divided by 32767, times half the range, plus the offset. The knots are evenly spaced, and the curve begins at the first
point and ends at the last one. A curve that starts at the point 65535 doesn't exist, and neither do values of -3.4e38; then the node keeps its own.

## Particles

The effects in `Win32/Effects` are models with particles; `rpgstats_effectprototypes.xml` has their names. The blocks are those of Gamebryo:

- `NiParticleSystem` is placed like a mesh. It has a list of modifiers, which are applied in their order, and tells whether particles stay in the world when their source moves.
- An emitter (`NiPSysBoxEmitter`, `Cylinder`, `Sphere`, `Mesh`) tells how particles begin: speed, direction, color, radius and life, each as a value and how much it varies.
- Other modifiers change them: color over their life (`NiColorData` from 0 to 1), growing and fading in seconds, rotation, gravity in a direction or to a point, drag. The rest does what a simulation needs anyway.
- `NiPSysEmitterCtlr` has two animated values: how many particles there are per second, and whether there are any. If its interpolators are `NiBlend...`, the real ones are in the file's `NiControllerSequence`.
- A `NiTransformController` moves its node all the time without a sequence: fish, mills, wheels. Each has its own length.
- Other controllers move textures, go through several of them (`NiFlipController`) and change the color and opacity of materials.

## Effects

`rpgstats_effectprototypes.xml` has the names of all effects and their KFM files, relative to `Win32/Effects`. The `.item` next to it has the model with its sequence. `AutoDestroy="0"` means that an effect lasts until something ends it. Effects that fly point along the second axis; those for characters expect somebody who looks against it; blood squirts against the first axis.

The controllers of materials and textures only have placeholders in such files. The sequence has the real interpolators, with these names of controllers: `SELF_ILLUM` for the emission, and `0-<map>-TT_TRANSLATE_U` (`_V`, `TT_ROTATE`, `TT_SCALE_U`, `_V`) for the place of a texture, where 0 is the base map, 1 the dark map and 2 the detail map.

The modes in the flags of `NiAlphaProperty` are those of the old graphics cards: 0 one, 1 zero, 2 and 3 the source color and its inverse, 6 and 7 the same for its alpha. Zero with the inverse source color only takes light away: the pictures of blood are cyan and look red.
