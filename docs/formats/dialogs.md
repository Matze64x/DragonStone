# Dialogs, quests and triggers

## Dialogs

`Episodes/<episode>/Dialogs/<name>.xml`. `automated` is 1 if characters only talk among themselves while the game goes on. If it has cameras, it
is a scene that the player watches. `skippauzes` is 1 if one can go on while nothing is said; the story relies on the length of the others.

A `Shot` is a line. Its `id` is its place in the tree, such as `3.0.0`; those without an `id` are the beginnings. `npc` is 1 if a character says it; the others are what the player can choose
(but beginnings are always said by characters). `end` is 1 for the last line.

- `Links` are the lines that can follow, and `LinksBack` more of them, which belong to other branches. All lists are stored from the last to the first one. If characters go on, the first line that is possible is said, so the last one is
  usually possible in any case. If the player goes on, all possible ones can be chosen. The same applies to the beginnings with their `sortkey`.
- `FlagChecks` has the flags that have to be set (`true`) or not set (`false`), `FlagSets` those that the line changes. `0;<number>` is a flag of this dialog, which is kept;
  anything else is an event of the story, which knows it as `EVENT_<name>`.
- `PlayLength` is how many seconds the line takes at least. Scenes without a word only have this.
- `Speaker`, `Cue` (the English text; two others are Spanish and Italian), `SoundEvent`
- `AnimationData` and `CameraData` have tracks with animations by `start` and `length` in seconds. The animations `FACE_...` move the lips. A camera's place (`x`, `y`, `z`) is relative to
  the feet of `baseactor`; `actorx` and so on tell where this one stood, and `actoryaw` in which direction it looked (0 is along the
  second axis, and it grows to the right). `yaw` is relative to that direction, but the place isn't turned. A positive `pitch` looks down. The camera moves from
  each place to the next one; two at almost the same time are a cut.
- `FadeEffect` among the cameras makes the picture black (`fadetype` is `Fade_Out`) or lets it come back from black (no `fadetype`).
- `CustomEffect` among the animations shows the effect `action` at a part of the body (`arg0id`: `Root`, `Head`, `Dummy_Cast_Primary`), `z` or `zoffset` meters above it.
- `Script` among the animations does something with the speaker. What `action` means is only concluded from where it is used: 169869320 looks at the character `arg0id`, 171966472 looks at a point,
  174063624 turns in the direction of a point, 4194312 goes to a point at once, 46137352 (rare) probably does both, 33554440 shows (`True`) or hides (`False`) the speaker.

`Cast` tells which character a speaker is; `Flags` has names for the flags.

The animations of a dialog are in `Win32/Characters/<episode>/Dialogs/<name>.dialog`, those of the lips in `<name>English(US).dialog`. The name is that of the bank with the voices (`BV_Rose`),
sometimes that of the dialog. Each animation is followed by the file that it comes from; the first directory tells for whom it is (`HumanMale`).

## Quests

`rpgstats_questprototypes.xml` has a `Quest` for each with an `Item` for each `Status`, such as `Accepted`, `Completed` and `Completed2`: its `StatusType` (one of `Accepted`, `Completed`,
`Closed`, `Failed`), texts, and the names of the rewards, which are in the same file. Usually, a quest is completed when its task is done and closed when somebody has given the reward.

## Triggers

`Triggers/*.xml`. The type tells what it is. Points have a position, some with a matrix: 5 (characters and doors use them), 2 (items), 12 (where the player begins in a level), 21 (groups of enemies),
13 (sounds), 14 (dragons can't fly nearby), 18 (effects). Areas have a polygon as seen from above, `Bottom` and `Top`: 4 (the story), 10 and 20 (damage), 11 (characters stay out), 19 (saves the
game), 22 (groups of enemies), 8 (sounds), 9 (traps), 16 and 17 (effects).
