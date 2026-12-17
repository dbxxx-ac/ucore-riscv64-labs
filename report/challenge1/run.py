import argparse
import itertools
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parents[1]
POLICIES = ["RR", "FIFO", "SJF"]
QEMU = ["timeout", "-k", "2s", "15s", "qemu-system-riscv64", "-machine", "virt",
        "-smp", "1", "-m", "128M", "-nographic", "-bios", "default",
        "-device", "loader,file=bin/ucore.img,addr=0x80200000"]


def execute(command, cwd, log, data=None):
    print(cwd, command, flush=True)
    with log.open("wb") as stream:
        result = subprocess.run(command, cwd=cwd, input=data, stdout=stream,
                                stderr=subprocess.STDOUT)
    with (log.parent / "commands.jsonl").open("a") as stream:
        print(json.dumps(dict(cwd=str(cwd), command=command, log=log.name,
                              status=result.returncode)), file=stream)
    return result.returncode


def build(root, logs, policy, order):
    target = root / (policy + "-" + order)
    target.mkdir()
    for folder in ["kern", "libs", "tools", "user"]:
        shutil.copytree(SOURCE / folder, target / folder)
    shutil.copyfile(SOURCE / "Makefile", target / "Makefile")
    shutil.copyfile(HERE / "abc.c", target / "user/abc.c")
    patch = (HERE / "trace.patch").read_bytes()
    if execute(["apply_patch"], target, logs / (target.name + ".patch.log"), patch):
        raise RuntimeError("instrumentation failed: " + str(target))
    flags = ["-DDEBUG_GRADE"]
    if policy != "RR":
        flags.append("-DLAB6_SCHED_" + policy)
    if order == "CBA":
        flags.append("-DABC_REVERSE")
    if execute(["make", "build-abc", "DEFS+=" + " ".join(flags)], target,
               logs / (target.name + ".build.log")):
        raise RuntimeError("build failed: " + str(target))
    return target


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    logs = args.output.resolve()
    logs.mkdir(parents=True, exist_ok=False)
    root = Path(tempfile.mkdtemp(prefix="lab6-abc-"))
    targets = {(policy, order): build(root, logs, policy, order)
               for policy, order in itertools.product(POLICIES, ["ABC", "CBA"])}
    for trial in range(3):
        for order in ["ABC", "CBA"]:
            for policy in POLICIES[trial:] + POLICIES[:trial]:
                target = targets[policy, order]
                execute(QEMU, target, logs / (target.name + "-" + str(trial + 1) + ".serial"))
