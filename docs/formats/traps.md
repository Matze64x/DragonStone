# Traps

`Episodes/<episode>/traps.txt` is a text with what floor plates, buttons and levers set off. `//` begins a comment.

```
trap <name>
begin
   frame <stage>: <what> <parameters>
end
```

All lines of a stage begin together, each after its own delay in seconds. Stage 1 is the first one. The case of names doesn't matter.

- `unlockdoor`, `lockdoor`, `opendoor`, `closedoor` `<item> <delay>`
- `shootprojectile <damage> <meters per second> <point> <delay>`: something burning flies away from a point of the trigger files, along its first axis (see below)
- `applystatuseffect <kind> <seconds> <damage in all of them> <delay>`: `poisoned`, `burning`, `bleeding`, `polymorphed`
- `executeframe <trap> <stage> <delay>`: how traps go on forever
- `breaktrap <trap> <delay>`: it doesn't work anymore, not even if somebody sets it off again. Many break themselves at the end, so that they only work once. The story can repair one with
  `EngineTrapSetToFrame`.

An item with a `TrapUUID` sets off that trap when it is used, an area of type 9 (`Trigger_TrapArea` with `TrapUUID`) when a player enters it. Several traps in the file aren't used by anything.

The points of type 5 are for traps and the cameras of the story. The rows of their matrices are in the opposite order, as everywhere in these files. Then they look along the first axis, with the third one
upwards, while characters who are put on a point look against the second one.
