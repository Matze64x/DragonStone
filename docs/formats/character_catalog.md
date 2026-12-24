# The catalog of characters

`Win32/Characters/MdlManBinary.nif` is a Gamebryo file with block types of Larian's own. All fields are numbers of 32 bits, unless told otherwise.
"String" is an index among the file's strings, or -1.

- `CModelPrototype`, a kind of character: name (string), skeleton (string), 0, a block with properties; count of levels of detail, for each its number
  and two distances; count of slots and their hashes; count of slots, for each its hash and its name (string); count of animation files and their
  blocks; count of slots, for each its hash and its `CSlot`.
- `CSlot`, a place for a mesh: name (string), the bone that carries the mesh (string, -1 if the mesh has its own bones), hash of the name, count of kinds
  of meshes and their hashes, count of meshes and their `CMesh`.
- `CMesh`: the original's own file of it (string), the name of its shape (string), a byte, hash of the slot, count of entries, for each its hash and its `CMeshEntry`.
- `CMeshEntry`: name (string), what the names of its textures begin with (string), a block with properties, a byte, hash, a block with properties. Many entries have the shape
  of another mesh: `M_Torso_Archer_T3` is that of `M_Torso_MineGuard_T3` with the textures `M_Torso_Archer_T3_DM` and so on. Only shapes have files.
- `CModelTemplate`, a certain character: name (string), 0, its `CModelPrototype`, a block with properties; count of parts, for each the name of the slot
  and of the mesh; then properties by name. These names are stored in place: a length that includes a zero at the end, then the characters.

- `CKFMDescriptor`, a file with animations: its name without the directory (string), its block with properties.
- `CPropertyGroup`: count of properties, for each the hash of its name and 64 bits. The bits are a set of values. Known names are `Class`, `SubClass` (hash `b148a560`), `AnimationType`,
  `WeaponType` and `StateType`.

A character can use the animation files of its kind whose `SubClass` has a bit in common with its own, and those with the lowest bit. So a skeleton with a bow gets `Skeleton_Base.kfm` and
`Skeleton_BOW.kfm`. People have the files for all weapons; their animations end with the weapon: `_1H`, `_1HSH` (with a shield), `_DW` (two weapons), `_2HSW`, `_BOW`, `_UA` (none).

The names of shapes are those of their files without directory and ending. The other types aren't read yet. The hashes are of another kind than those of xml.md;
they aren't needed.
