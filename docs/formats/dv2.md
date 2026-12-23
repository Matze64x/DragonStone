# DV2 archives

`Data/Win32/Packed/**/*.dv2`. All numbers are little-endian, 32 bit and unsigned if nothing else is told.

| Part | Contents |
|---|---|
| Header | version (5), 1, 4, a byte that is 0 if the entries are aligned to 32 KiB and 1 if not, a byte 1 |
| | offset of the data in the file, byte size of the names |
| Names | the entries' names with backslashes, each ends with a zero byte |
| Table | count of the entries, then for each: offset from the start of the data, stored byte size, unpacked byte size |
| Data | the entries' contents |

An entry whose unpacked size is 0 is stored as it is, the others are packed with zlib.

Many entries are in several archives, for example what the parts of a region share. They are all the same except for those in `Patch.dv2`, which
replace the others. So all archives together can be seen as one directory tree. Names are unique in it regardless of case.
