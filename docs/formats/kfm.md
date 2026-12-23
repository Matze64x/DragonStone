# KFM files

Which skeleton and animations a kind of character has. Numbers are little-endian with 32 bits, a string is its length, then its characters.

| Part | Contents |
|---|---|
| Start | the text `;Gamebryo KFM File Version 2.2.0.0b`, a line feed, a byte 1 (little-endian) |
| Skeleton | its file and the name of its root as strings |
| Defaults | two kinds of transitions, the durations of both |
| Animations | count; for each: id, file (string), index among the sequences of the file, count of transitions, the transitions |
| Groups | their count, always 0 |

A transition is the id of the animation that follows and a kind. Kinds 4 and 5 are the default ones and have no further data. The others have a
duration, a count of pairs of strings (names of moments in both animations that fit together), and a count of pairs of an id and a duration
(animations in between).
