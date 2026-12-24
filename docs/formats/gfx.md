# The interface

`GUI/Win32/*.gfx` are made with Scaleform GFx, a kind of Flash: `CFX` or `GFX`, a version, the size of the unpacked file (too small in some), and for `CFX` everything after these 8 bytes is packed with
zlib. Then come the size of the stage, the speed and the count of frames, and tags like those of Flash: 16 bits with the kind (upper 10) and the size (lower 6; 63 means that 32 bits with the size
follow). Only the fonts are read.

Tag 75 is a font (`DefineFont3`): number, flags, language, name, count of glyphs, the offsets of their shapes and of the codes, the shapes, the codes, the height above and below the line, and the widths.
A shape is a sequence of bits with lines and quadratic curves, like in TrueType, but with the second axis downwards and 20480 units for the size of the font. `fonts_en.gfx` has *High Tower Text* for texts and
*Goudy Bookletter 1911* for titles.

Pictures are next to them as DDS files: `<file>_I<number>.dds`. The tags tell where they go. In the main menu, the stage is 1600 x 1200; its buttons are 70 units apart, come out of a pillar at
the right side one after the other, and end at a curve (`src/app/menu_screen.cpp` has the numbers).

Videos are in `Data/Video` as WMV, outside of the archives. The story names them relative to that directory; `Skills` has one for each skill.
