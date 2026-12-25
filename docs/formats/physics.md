# Collisions of levels

`Physics.nxb` in the directory of a level has everything that is solid there, for the physics library of the original (PhysX 2.8, `NXUSTREAM`). Numbers are little-endian, 32 bit and unsigned if nothing else is told; a name is its
length, its characters and a zero.

The file consists of parts within each other. Each begins with `0x00abcdef`, its kind, its size and `0x01234567`. These are used:

| Kind | Contents |
|---|---|
| 9 | a mesh: its name, numbers about its mass, then a cooked mesh |
| 42 | a body: its name, 8 bytes, the name of what it was made from, three rows of a matrix with four numbers (f32) |
| 39 | a shape of the last body: the name of its mesh |

A cooked mesh is `NXS\\1MESH`, a version (1), flags (8: indices with 8 bits, 16: with 16 bits, else 32), 12 bytes, the counts of vertices and triangles, the vertices (three f32 each), the indices.

Most bodies are at the place of a piece of scenery, or have the shape of a static model. The others can't be seen: walls at cliffs, and ceilings. Those with `Trigger` in their names only tell when somebody is in there; `Water_Trigger...` is water
in which one swims.

Some rivers and lakes have no such body, though they are deep; the engine takes what is drawn there. The river of Farglow has an invisible floor 0.8 m below its surface, so nobody swims in most of it.

The bodies of water are closed; their upper side is the surface, also of rivers that run downhill. What is drawn there is a mesh of the level, whose node is named like `WaterPlane_Ocean`, `ZBJ_Waterplane_02`, `DZ_water_pond_A` or `Water`.
