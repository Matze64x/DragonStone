# Sounds

The sounds are in banks (`.bnk`) made with Wwise 2009.1, in `Sound/Soundbanks/Win32/2009_1`; those of `English(US)` have the voices, one bank per dialog.
Numbers are little-endian. Everything has a number of 32 bits instead of a name: FNV-1 of the name in lower case.

## Banks

A bank consists of chunks: four letters, the size, the contents.

| Chunk | Contents |
|---|---|
| `BKHD` | version (48, a few 44), number of the bank |
| `DIDX` | for each sound: number, offset in `DATA`, size |
| `DATA` | the sounds |
| `HIRC` | count of objects; for each: kind, size of the rest, number, data |
| `STID` | the name of the bank |

`Init.bnk` has the groups of sounds and the values that change them.

## Objects

| Kind | Meaning | Data |
|---|---|---|
| 2 | sound | kind of source (`0x40001` packed sound, `0x650002` silence), 0, number of the sound, its bank, offset, size, a byte; for sources without a sound the size of their values and those; the common part; how often it is repeated (u16, 0 is endless), 4 bytes |
| 3 | action | kind, target, delay in ms, two more, size of the rest, duration of the fade in ms, 13 bytes, a value (f32), ... |
| 4 | event | count, the numbers of its actions |
| 5 | container | the common part; repetitions (u16), transition time and its range (f32), how many aren't chosen again (u16), two bytes, whether it is a sequence, 3 bytes, whether it goes on by itself, a byte; count and children; count (u16) and entries: number, weight (u8) |
| 7 | parent | the common part; count and children |
| 8 | group | its parent, volume, ... |
| 14 | attenuation | whether it has a direction (then 4 values); five bytes with the number of the curve for volume, two echoes, low pass and spread (255 for none); count (u8) of curves; the curves |

The lower byte of an action's kind tells what it is for (`0x11` only for the same object, `0x10` for all), the next one what it does: `0x10` stop, `0x20` pause, `0x30` go on, `0x40` play, `0xa0` and `0xb0` set the volume
and reset it.

The common part has the effects (a byte, a count, and if there are any: a byte, and for each its place, kind, a byte, the size of its values, those, and from version 48 on 4 bytes), group, parent, 4 bytes about the priority,
then volume, volume of the subwoofer, pitch (in cents) and low pass (0 to 100), each with the range of what is added at random, and 4 bytes. Next is whether it has a position of its own: if so 12 bytes, whether it is in the world
(then a kind, the attenuation, a byte; kind 2 has paths that it moves along) and a byte. It ends with 10 bytes of limits, the curves for values of the game (count u16) and a second group (0 for none).

In version 44, a sound has 8 more bytes about its format after the first two numbers.

## Packed sounds

They are RIFF files with the codec `0xffff`, which is Vorbis without everything that is always the same. The chunk `vorb` has the count of samples at 0, the offsets of the setup packet at 0x18 and of the first packet with sound at 0x1c,
and the sizes of the blocks as powers of two in its last bytes. Each packet begins with its size (u16) and its position (u32).

The setup packet names its codebooks by numbers of 10 bits. The books themselves are in the game's program, one after another in a shorter form (`src/audio/codebooks.cpp` finds them, as nothing else looks like them). In the banks of
version 44, the setup packet has complete books. The codec `0xfffe` is for plain samples with 16 bits.

## Names of events

| What | Name |
|---|---|
| an animation of a character | `<sound tag>_<animation>`, such as `Skeleton_Melee_01_01`, `Boar_Hit`; of people with their stance (`_DW`, `_2HSW`, `_BOW`, `_UA`), or `_1H_<weapon>`, `_1HSH_<weapon>_WeaponShield` |
| a step | `<sound tag>_Footstep_Walk`, `_Footstep_Run`, of people with the ground: `_GRASS`, ... (`rpgstats_soundmaterials.xml` has the ground of each texture) |
| an item | `<sound tag>_AddItemToInventory`, `_MoveItemFromInventoryToWorld`, `_ItemEquipSucces`, `_ConsumeItem`, `_Open`, `_ItemDestruct`; doors `_opening`, `_closing` |
| a level | `MusicRegion_<level>_<part>`; its banks are in `soundbanks_win32_regions.xml` |
| an area with music | `<trigger>_Enter`, `<trigger>_Exit`; the trigger has the banks |
| a point with a sound | in the trigger (`Sound_points.xml`) |
| a line of a dialog | in the line (`SoundEvent`) |
| the menu | `TitleScreen_Start`, `buttonRollOver`, `buttonPressed` |
