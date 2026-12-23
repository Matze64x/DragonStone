# Gamebryo files

Nearly everything (`.nif`, `.kf`, `.item`, `.cat`, `.dialog` and the XML files) is in the container of Gamebryo 20.3.0.9. The NifTools project
documents it and most of the block types. Numbers are little-endian, 32 bit and unsigned if nothing else is told; a string is its length, then its
characters.

| Part | Contents |
|---|---|
| Start | the text `Gamebryo File Format, Version 20.3.0.9` and a line feed |
| Header | version 0x14030009, a byte 1 (little-endian), user version (0 to 0x30000; from 0x20000 on, some blocks have more fields), count of the blocks |
| Types | 16 bit count, then the names of the block types that occur as strings |
| | for each block the 16 bit index of its type (the highest bit is a mark), then for each block its byte size |
| Strings | count, length of the longest one, the strings; blocks refer to them by index |
| Groups | count, then a number for each; not used |
| Blocks | their contents |
| Roots | count, then the index of each block that nothing else refers to |
