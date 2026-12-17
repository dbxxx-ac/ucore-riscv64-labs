import csv
import json
import re
import sys
from pathlib import Path
from statistics import mean

BASE = Path(sys.argv[1]).resolve()
OUT = BASE.parent
EXPECTED = {"A": (200000000, 2901053953), "B": (30000000, 2630463361),
            "C": (10000000, 818035329)}
PER_MS = 10000


def check(condition, message):
    if not condition:
        raise ValueError(message)


def parse(path, status):
    policy, order, trial = path.stem.split("-")
    run = dict(run=path.stem, policy=policy, order=order, trial=trial)
    serial = path.read_text(errors="replace")
    check(status == 0, "QEMU status " + str(status))
    check("sched class: " + policy + "_scheduler\n" in serial, "scheduler")
    check('name = "abc".' in serial and "panic" not in serial, "boot or panic")
    check("init check memory pass." in serial, "memory")
    results = re.findall(r"^RESULT ([ABC]) (\d+) (\d+) (\d+)$", serial, re.M)
    check(len(results) == 3, "result count")
    labels = {int(pid): name for name, pid, _, _ in results}
    check(len(labels) == 3 and set(labels.values()) == set(EXPECTED), "PID map")
    for name, pid, work, checksum in results:
        check((int(work), int(checksum)) == EXPECTED[name], "checksum/work " + name)
    raw = re.findall(r"^EVENT (\d+) ([QDX]) (\d+) (\d+) (\d+)$", serial, re.M)
    check("EVENTS %d\n" % len(raw) in serial, "incomplete trace")
    events, waits, tasks = [], [], []
    last = -1
    for seq, kind, pid, counter, tick in raw:
        check(int(seq) == len(events) and int(counter) >= last, "trace order")
        last = int(counter)
        events.append(dict(run=path.stem, seq=int(seq), kind=kind, pid=int(pid),
                           name=labels.get(int(pid), "-"), counter=last, tick=int(tick)))
    children = [event for event in events if event["pid"] in labels]
    check([(ev["kind"], ev["name"]) for ev in children[:3]] ==
          [("Q", name) for name in order], "not all ready in requested order before dispatch")
    origin = children[0]["counter"]
    for event in events:
        event["relative_ms"] = (event["counter"] - origin) / PER_MS
    for pid, name in labels.items():
        trace = [ev for ev in children if ev["pid"] == pid]
        check(re.fullmatch(r"(QD)+X", "".join(ev["kind"] for ev in trace)), "unpaired " + name)
        total = 0
        for index in range(0, len(trace)-1, 2):
            queued, chosen = trace[index:index+2]
            length = chosen["counter"] - queued["counter"]
            total += length
            waits.append(dict(**run, name=name, pid=pid, interval=index//2+1,
                              q_seq=queued["seq"], d_seq=chosen["seq"],
                              q_ms=queued["relative_ms"], d_ms=chosen["relative_ms"],
                              wait_ms=length / PER_MS))
        ready, start, finish = trace[0], trace[1], trace[-1]
        tasks.append(dict(**run, name=name, pid=pid, rounds=EXPECTED[name][0],
                          checksum=EXPECTED[name][1], ready_ms=ready["relative_ms"],
                          first_ms=start["relative_ms"], exit_ms=finish["relative_ms"],
                          response_ms=(start["counter"]-ready["counter"])/PER_MS,
                          wait_ms=total/PER_MS, turnaround_ms=(finish["counter"]-ready["counter"])/PER_MS,
                          selections=len(trace)//2))
    picks = "".join(ev["name"] for ev in children if ev["kind"] == "D")
    exits = "".join(ev["name"] for ev in children if ev["kind"] == "X")
    duration = max(task["exit_ms"] for task in tasks)
    summary = dict(**run, dispatch=picks, first="".join(dict.fromkeys(picks)), exits=exits,
                   batch_ms=duration, per_second=3000/duration)
    for metric in ["response_ms", "wait_ms", "turnaround_ms"]:
        summary[metric] = mean(task[metric] for task in tasks)
        summary["A_"+metric] = next(task[metric] for task in tasks if task["name"] == "A")
    return summary, tasks, waits, events


def write(name, records):
    if not records:
        return
    with (OUT / (name + ".csv")).open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(records[0]), lineterminator="\n")
        writer.writeheader()
        for record in records:
            writer.writerow({key: "%.6f" % value if isinstance(value, float) else value
                             for key, value in record.items()})


runs, tasks, waits, events, rejected, groups = [], [], [], [], [], []
for line in (BASE / "commands.jsonl").read_text().splitlines():
    command = json.loads(line)
    path = BASE / command["log"]
    if path.suffix != ".serial":
        continue
    try:
        summary, job_rows, intervals, trace = parse(path, command["status"])
    except ValueError as error:
        rejected.append(dict(run=path.stem, reason=str(error)))
        continue
    runs.append(summary)
    tasks.extend(job_rows)
    waits.extend(intervals)
    events.extend(trace)
for order in ["ABC", "CBA"]:
    for policy in ["RR", "FIFO", "SJF"]:
        rows = [run for run in runs if run["order"] == order and run["policy"] == policy]
        if rows:
            result = dict(order=order, policy=policy, valid=len(rows))
            for key, value in rows[0].items():
                if isinstance(value, float):
                    result[key] = mean(row[key] for row in rows)
            groups.append(result)
for name, records in [("runs", runs), ("tasks", tasks), ("waits", waits),
                      ("events", events), ("summary", groups), ("rejected", rejected)]:
    write(name, records)
print("valid", len(runs), "tasks", len(tasks), "intervals", len(waits), "rejected", rejected)
check(len(groups) == 6 and all(group["valid"] == 3 for group in groups), "need three per group")
