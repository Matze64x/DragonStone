# SpeedTree files

`Vegetation/Trees/**/*.spt` describe trees with the parameters of SpeedTree 4, whose library grew the actual ones from them. Nothing else has their shape, so
`src/world/tree_builder.cpp` grows its own trees from the parameters that are understood.

A file is a list of values: a number that tells the meaning, then the value. All numbers have 32 bits, flags 8; a text is its length, then its characters. What kind
a value is depends on its number; `find_kind` in `src/formats/spt.cpp` has them all up to the end of the first part.

| Number | Meaning |
|---|---|
| 1000 | text `__IdvSpt_02_`, the start |
| 1001 | end of the first part |
| 1007 to 1008 | a kind of leaf: 4003 texture, 4004 where the branch is in the picture, 4005 size |
| 1016 to 1017 | a level of branches, from the trunk to the smallest ones; the last level only stands for the leaves |
| 2000 | texture of the bark |
| 6000 to 6007, 6017 | curves of a level: 6000 disturbance, 6001 gravity, 6004 length, 6005 radius, 6006 how the radius changes along the branch, 6007 angle to the parent in degrees |
| 6008, 6009 | sides and segments of a branch |
| 6010, 6011, 6012 | where on the branch the first and the last child are, and how many children it has |

Lengths, radii and the sizes of leaves are relative to the size of the tree, which is in `forest-settings.xml`. Some files begin with levels that aren't used; the trunk is
the last level whose angle is around -90 degrees.

A curve is the text `BezierSpline <min> <max> <variance> { <count of points> ... }` with five numbers per point: x and y from 0 to 1, the direction of the curve
there, and how far it follows it.

After the first part, only the place of the leaves in the texture of all trees of a region is used (`..._CompositeMap_Diffuse`): the numbers 10000 and 10002, a
count, then for each kind of leaf the four corners of its rectangle, whose second number counts from below. Before the last part, textures named in 4003 often don't exist.
