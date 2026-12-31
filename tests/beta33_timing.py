"""Recompute the frozen Dec 31 counter build data. No network or desktop access."""
import collections
import csv
import hashlib
import io
import statistics
import zipfile

ARCHIVE = "a647b63e1911b42ee97c5ec5ce39dff4f51c8a8d1446460cd3ca04b06d49c0ee"
COUNTER = "a83bfadecc82bc0155bfca970c5e4e70432ff08aeaac53ed09f1065d89ea541d"
SECONDS = 6
SCENES = {"window", "scroll", "video"}
TRANSPORTS = ("tcp", "udp", "shared")
CLIENTS = {"32": "win10_lan_rdp", "75": "win11_private"}


def check(condition, field):
    if not condition:
        raise ValueError(field)


def changes(points):
    """Ignore duplicate positions. A first observation alone cannot show a change."""
    previous = first = None
    moves = []
    for t, marker in points:
        if not marker or t >= SECONDS:
            continue
        if t >= 0:
            if previous is None:
                first = t
            elif marker != previous:
                moves.append(t)
        previous = marker
    return moves, first


def max_gap(moves, first):
    times = [0] + ([] if first is None else [first]) + moves + [SECONDS]
    return max(b - a for a, b in zip(times, times[1:])) * 1000


def validity(draws, invalid, zero_proof):
    if not draws and zero_proof:
        return "no_updates"
    if draws - invalid < 2 or invalid * 2 >= draws:
        return "unreadable"
    return "measured"


def group_id(row):
    height = row.get("mac_height") or row["mac_pixels"].split("x")[1]
    return row["client"], row["session"], height


def verify_scene(row, points, group):
    kind = row["scene"]
    check(kind in SCENES and row["seconds"] == str(SECONDS), "scene")
    check(all(group[k] == row[k] for k in ("transport", "requested", "selected", "mac_pixels",
                                           "rx", "request_Hz", "mac_Hz", "scale")), "settings")
    check(all(a[0] <= b[0] for a, b in zip(points, points[1:])), "sample order")
    before = any(t < 0 and marker for t, marker in points)
    samples = [marker for t, marker in points if 0 <= t < SECONDS]
    invalid = samples.count("")
    check((len(samples), invalid, int(before)) ==
          tuple(int(row[k]) for k in ("draws", "invalid", "has_lead_in")), "draws")
    check(row["alive"] == "1", "scene stopped")
    zero = row["tcp_tx_delta"] == "0" and row["marker_pre"] and row["marker_post"]
    state = validity(len(samples), invalid, zero)
    check(state == row["validity"], "validity")
    check(group[kind] == row["fps"] and group[kind + "_gap"] == row["gap_ms"], "group")
    if state == "unreadable":
        check(not row["fps"] and not row["gap_ms"] and not row["each_second"], "unknown fps")
    else:
        moves, first = changes(points)
        counts = [sum(i <= t < i + 1 for t in moves) for i in range(SECONDS)]
        check(counts == list(map(int, row["each_second"].split())), "per second")
        check(len(moves) == int(row["changes"]), "changes")
        check(abs(len(moves) / SECONDS - float(row["fps"])) <= .0501, "fps")
        check(abs(max_gap(moves, first) - float(row["gap_ms"])) <= .0501, "gap")
    return state


def key_samples(row):
    keys = list(map(float, row["key_ms"].split()))
    check(len(keys) == int(row["key_n"]) and len(keys) in (0, 6), "key count")
    if keys:
        check(min(keys) > 0 and abs(max(keys) - float(row["key_max_ms"])) <= .0501, "key maximum")
        check(abs(statistics.median(keys) - float(row["key_median_ms"])) <= .0501, "key median")
    return keys


def summary(mode, groups, valid):
    """Count the best single run per preset. Auto and manual are separate choices."""
    presets = ("balanced", "bandwidth", "local") + (() if mode == "udp" else ("auto",))
    sizes = ("5120x2880",) if mode == "shared" else ("1280x720", "1920x1080", "2560x1440", "3840x2160")
    found = {(p, s): set() for p in presets for s in sizes}
    keys = []
    for row in groups:
        choice = (row["requested"], row["mac_pixels"])
        observed = valid[group_id(row)]
        if len(observed) > len(found[choice]):
            found[choice] = observed
        keys.extend(key_samples(row))
    gaps = {f"{p}_{s}": sorted(SCENES - v) for (p, s), v in found.items() if v != SCENES}
    missing = sum(not v for v in found.values())
    return dict(complete=len(found) - len(gaps), partial=len(gaps) - missing, missing=missing,
                keys=len(keys), median_ms=round(statistics.median(keys), 1) if keys else None,
                max_ms=max(keys, default=None), missing_scenes=gaps)


def replay(path):
    data = path.read_bytes()
    check(hashlib.sha256(data).hexdigest() == ARCHIVE, "archive")
    with zipfile.ZipFile(io.BytesIO(data)) as bundle:
        def read(name):
            content = bundle.read(name + ".csv").decode("utf-8-sig")
            return list(csv.DictReader(io.StringIO(content)))
        sessions, groups, scenes, points = map(read, ("sessions", "groups", "scenes", "positions"))

    clients = {r["client"]: CLIENTS[r["monitor_Hz"]] for r in sessions if r["monitor_Hz"]}
    check(set(clients.values()) == set(CLIENTS.values()), "platforms")
    runs = {(r["client"], r["session"]): r for r in sessions}
    check(len(runs) == len(sessions) and all(r["exe_sha256"] == COUNTER for r in sessions), "build")
    lookup = {group_id(r): r for r in groups}
    check(len(lookup) == len(groups), "duplicate group")
    for (device, sid, _), row in lookup.items():
        run = runs[device, sid]
        check(all(row[k] == run[k] for k in ("transport", "requested")), "session")
        check(row["request_Hz"] == run["requested_Hz"], "request")
        check(float(row["mac_Hz"]) == (160 if row["transport"] == "shared" else 60), "mac hz")

    series = collections.defaultdict(list)
    for row in points:
        series[group_id(row), row["scene"]].append((int(row["ticks"]) / int(row["frequency"]), row["marker"]))
    seen, valid = set(), collections.defaultdict(set)
    states = collections.Counter()
    rates = []
    for row in scenes:
        gid, kind = group_id(row), row["scene"]
        check((gid, kind) not in seen, "duplicate scene")
        seen.add((gid, kind))
        state = verify_scene(row, series.pop((gid, kind), []), lookup[gid])
        states[state] += 1
        if state != "unreadable":
            valid[gid].add(kind)
            rates.append(float(row["fps"]))
    check(not series, "orphan samples")

    matrix = {}
    for device, label in sorted(clients.items(), key=lambda pair: pair[1]):
        for mode in TRANSPORTS:
            subset = [r for r in groups if r["client"] == device and r["transport"] == mode]
            matrix[f"{label}_{mode}"] = summary(mode, subset, valid)
    totals = {k: sum(r[k] for r in matrix.values()) for k in ("complete", "partial", "missing", "keys")}
    return dict(status="PASS", scope="counter_archive_replay", archive_sha256=ARCHIVE,
                exe_sha256=COUNTER, sessions=len(sessions), groups=len(groups), scenes=len(scenes),
                positions=len(points), timed_positions=sum(int(r["draws"]) for r in scenes),
                invalid_positions=sum(int(r["invalid"]) for r in scenes), validity=dict(states),
                max_fps=max(rates), segments_at_least_60=sum(r >= 60 for r in rates),
                no_udp_attempts=sum(r["notice"] == "MEDIA_NO_UDP" for r in sessions),
                matrix=matrix, totals=totals, sustained_60_fps="SKIP")
