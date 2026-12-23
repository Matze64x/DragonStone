# XML files

All of the game's XML files, except for those in `AI` directories (which only the original's navigation reads), are in a binary form: a Gamebryo
file with a single block of the type `xml::dom::CStreamableNode`.

| Part | Contents |
|---|---|
| Counts | elements, attributes |
| Strings | their byte size together, then the strings in UTF-8, each ends with a zero byte |
| Elements | the root, with all others within it |

An element is:

- a byte of flags: 1 it has children, 2 it has attributes, 4 it has text, 8 its counts take a single byte instead of four
- the hash of its name (32 bit)
- with attributes: their count, then the hash of each one's name
- with children: their count, then the children, one complete element after the other

The strings don't have to be referred to, as they are in the order in which the elements need them: first an element's text, then its attributes'
values, then those of its children.

The hash of a name starts with 0; for each character it is multiplied by 33 and the character is added. Most names are among the strings of the
game's program; `asset_tool xml` finds them there. Text is in one piece, even if there were children in the middle of it.
