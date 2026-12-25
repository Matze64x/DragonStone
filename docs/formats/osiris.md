# The story

`Episodes/<episode>/story/story.div.osi` is the compiled story: rules that react to what happens in the game, for the language Osiris, which Larian's later games use as well.
LSLib documents their versions; this is version 1.4. Numbers are little-endian, texts end with a zero, and all of their bytes are xor'ed with 0xAD. The file has these parts one after
the other, each with a count of 32 bits first:

| Part | Contents |
|---|---|
| Header (once) | a byte 0; a plain text; version 1, 4; two bytes 0; 128 bytes with a number as text; 32 bits for debugging |
| Objects | name, type (8 bits), four numbers: everything in the game that the story knows |
| Functions | line, two counts of uses, node; kind (8 bits); four numbers for the game; name; which parameters are answers (a count of bytes, one bit each from the highest one); count (8 bits) and types (32 bits) of the parameters |
| Nodes | see below |
| Adapters | number; constants (count of 8 bits; column, value); for each column (count of 8 bits) the variable or -1; the same the other way around as pairs of bytes |
| Databases | number, types, facts; empty at the beginning, except for `StringTable` |
| Goals | number, name, combination (8 bits), numbers of the goals before and after it, flags (8 bits), calls at the beginning, calls at the end |
| Calls | always none |

The types are 1 whole number, 2 number, 3 text, and above that the names of things: 4 engine, 5 trigger, 6 event, 7 item, 8 character, 9 kind of item, 10 kind of character, 11 function,
12 building, 13 kind of building, 14 checksum. These names begin with the type in capitals, such as `CHARACTER_BrokenValley_Rose`; the rest is the name in the game's data.

A value is the character `0`, the type with 32 bits, and the number or text; texts of type 3 have a byte before them that is 0 if there is none. In calls, a byte tells whether it is a
variable. After the value come three flags, and for a variable its number (8 bits, -1 for a constant) and two more flags.

## Rules

A rule in the source looks like this:

```
IF CharacterInTrigger(CHARACTER_Player, TRIGGER_BrokenValley_Scene_Quincy)
AND NOT TriggeredQuincyAttackers(CHARACTER_Player)
THEN TriggeredQuincyAttackers(CHARACTER_Player); StartDialog(...);
```

It is stored as a chain of nodes: 1 database, 2 event or procedure, 3 query, 4 and, 5 and not, 6 comparison, 7 rule. Each has its kind, number, database and name (with the count of
parameters if it isn't empty). The first three kinds are used by many rules. The others refer to what comes before them, with an adapter for each: it tells which constant or which of the
rule's variables belongs to each column. The numbers of the variables are the same in the whole rule. What finds facts faster (a node, an edge and a byte for each side) isn't needed.

- The conditions are checked from the first to the last one; the rule is done once for each way in which they are true.
- An event or the call of a procedure begins the rules that have it as their first condition. A new fact begins all rules with this database, at any place, unless it is negated.
- A database in a call adds a fact; with `NOT`, it removes it. A fact that is already there changes nothing.
- A call without a name completes the goal of the rule. Then the calls at its end are done, and the goals after it begin. Goals without others before them begin with the game, all at once: the calls at the beginning of the first ones already need procedures that belong to one of the last ones.
- The case of texts doesn't matter. `SysCompleteGoal` and `SysActivateGoal` sometimes name goals that don't exist.
- `Random(FUNCTION_Math, n, x)` gives at least 0 and less than n.
- `EngineDialogEnds(ENGINE_Divinity, name, x)`: x is 1 if the dialog was broken off; the story often begins it again then.
- `EngineMessageBoxClosed(ENGINE_Divinity, name, button)`: 0 is the first button ("Yes"), 1 the second one.
