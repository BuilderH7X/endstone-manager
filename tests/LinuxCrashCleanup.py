"""Verify the Linux supervisor ends its own server group on manager death."""
import os
from pathlib import Path
import subprocess
import sys
import time


def parent(executable):
    child = subprocess.Popen(
        [executable, "--supervise-linux", str(os.getpid()), "/bin/sh", "-c",
         'sleep 30 & printf "%s %s\n" "$$" "$!"; wait'],
        start_new_session=True,
    )
    return child.wait()


def live(pid):
    try:
        state = Path(f"/proc/{pid}/stat").read_text().rsplit(")", 1)[-1].split()[0]
    except FileNotFoundError:
        return False
    return state != "Z"


if __name__ == "__main__":
    if sys.argv[1] == "--parent":
        raise SystemExit(parent(sys.argv[2]))
    with subprocess.Popen(
        [sys.executable, __file__, "--parent", sys.argv[1]], stdout=subprocess.PIPE, text=True
    ) as manager:
        server, child = map(int, manager.stdout.readline().split())
        assert live(server) and live(child)
        manager.kill()
        manager.wait(timeout=3)
        deadline = time.monotonic() + 5
        while (live(server) or live(child)) and time.monotonic() < deadline:
            time.sleep(0.02)
        assert not live(server) and not live(child), "Server or descendant survived manager termination"
