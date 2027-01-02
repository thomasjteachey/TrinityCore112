# Scenes that only happen in one zone

Ten for each of the 40 open zones, in `custom_tales_zone_scenes_*.cpp`. They are read on startup by `custom_tales_zones.inl`; one
with a mistake in it is left out and the log says why. Check them first: `zones.py zonefacts.json.gz items.txt [zone]`.

    @scarecrow 1 a at=107,109     name, how many bots, [a|h: one side only], [only in these areas]
    as 0 589 1.1                  bot 0 looks like creature 589, a little bigger
    beast a 114 0 14 left         creature 114, called a (a to f), 0 yards towards the person and 14 to the right, facing left
    prop barrel 1 0
    0 you point: That way.        a line; gestures before the colon, "you" looks at the person, "!" shouts (0! roar: RUN!)
    a: Moo.                       creatures talk too

Forward is towards the person, who stands about 20 yards off. Whoever is not sent anywhere first takes a place of their own.

- `go|run who forward right [left|right|away|front]`, `fling who forward right [height]` (through the air)
- `look who whom|left|right|away|front`, `pose who stand|sit|kneel|sleep|dead`, `do who gesture`, `keep who doing` (`none` ends it)
- `brawl who whom seconds`, `hit who whom`, `kill who` (a creature dies, a bot lies down), `draw|sheathe who`
- `off who` (costume off), `size who scale`, `hide|show who`, `ghost who`, `fx who smoke|change|arrive|flash|lightning|boom|shot`
- `sky dim|doom|dusk|strange seconds`, `wait ms`, `clear` (props), `gone who` (a creature)
- `ask seconds [gesture]`, then `yes`, `no` (also when nobody answers) and `then` (both again). `give item name`, `coins copper-per-level`
- `who` may be `*`, all the bots.

Somebody who walks in halfway has to understand it from the chat alone. A question says what to do and what it is for, and is worth
it. Nobody in them is protected: a blow ends the scene, as with every other.

Testing: `.tales aside westfall.scarecrow <person> [near]` plays one anywhere, `.tales zone <person>` lists those of the zone they
are in, `zone_scenes.py` plays them all to stand-ins on the private realm.
