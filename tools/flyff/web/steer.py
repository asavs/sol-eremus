"""Walk the player to ground waypoints with ordinary input, for the browser drivers.

The engine's once-per-second state line gives the player's position and the camera yaw. W runs
along the camera yaw (sin yaw, cos yaw), and a right drag turns the camera by 0.005 rad per pixel
in the opposite direction, so a driver can turn toward a waypoint and hold W the way a player
would. The waypoints themselves must avoid static collision; native collision stops the player
at a wall rather than routing around it.
"""

import math
import re

STATE_AT = re.compile(r"state at (-?\d+),(-?\d+) heading -?\d+ camera (-?\d+),(-?\d+),")


def where(page, logs):
    """(x, z, yaw, pitch) from the next state line, angles in radians, or None after 30 s."""
    mark = len(logs)
    for _ in range(30):
        page.wait_for_timeout(1000)
        found = [m for m in logs[mark:] if "state at" in m]
        if found:
            s = STATE_AT.search(found[-1])
            return (float(s.group(1)), float(s.group(2)), math.radians(float(s.group(3))),
                    math.radians(float(s.group(4))))
    return None


def face(page, logs, turn, tx, tz, offset=0.0):
    """Right-drag the camera until it looks at (tx, tz), give or take offset radians."""
    for _ in range(6):
        at = where(page, logs)
        if not at:
            continue
        err = (math.atan2(tx - at[0], tz - at[1]) + offset - at[2] + math.pi) % (2 * math.pi) - math.pi
        if abs(err) <= math.radians(8):
            return
        turn(max(-300, min(300, int(-err / 0.005))))


def walk(page, logs, turn, hold, route, arrive=2.0):
    """Turn toward each waypoint and hold W until the player is within arrive of it."""
    for wx, wz in route:
        for _ in range(80):
            at = where(page, logs)
            if not at:
                continue
            x, z, yaw, _ = at
            distance = math.hypot(wx - x, wz - z)
            if distance < arrive:
                break
            err = (math.atan2(wx - x, wz - z) - yaw + math.pi) % (2 * math.pi) - math.pi
            if abs(err) > math.radians(10):
                turn(max(-300, min(300, int(-err / 0.005))))
                continue
            hold("w", int(min(15000, max(3000, distance * 1500))))
