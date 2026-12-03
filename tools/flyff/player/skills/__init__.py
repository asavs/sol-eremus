"""The skill library: reflexes checked every tick in order, and one driver per sub-goal kind.

A reflex is `fn(eng, s, g)` returning None (did not fire) or `(cmd, args)` to send, with cmd None for bookkeeping only.
A driver is `fn(eng, s, g)` returning None or `(name, cmd, args)`. Edit any module here while a run is going: the
engine reloads the library when a file changes, and keeps the previous version if the new one fails to import.
"""

from . import fight, survive, travel, ui


def reflexes():
    """In priority order: the first that fires acts this tick."""
    return [survive.death, survive.tactic_retreat, survive.eat, survive.flee, fight.tactic_switch,
            survive.halt_for_dialog, fight.keep_attacking]


def drivers():
    return {"travel": travel.drive, "hunt": fight.hunt, "ui": ui.drive}
