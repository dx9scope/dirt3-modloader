"""Auto-runner & hot-reloader for mods/scripts/*.py spawned by ScriptBridge."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys
import threading
import time

from .game import Game


def _stream_pipe(pipe, script_name: str, is_err: bool) -> None:
    try:
        for raw in iter(pipe.readline, ""):
            line = raw.rstrip("\r\n")
            if not line:
                continue
            msg = f"[{script_name}] {line}"
            if is_err:
                Game.warn(msg)
            else:
                Game.log(msg)
    except Exception:
        pass
    finally:
        try:
            pipe.close()
        except Exception:
            pass


class ManagedScript:
    def __init__(self, path: Path) -> None:
        self.path = path
        self.mtime: float = 0.0
        self.proc: subprocess.Popen[str] | None = None

    def start(self) -> None:
        self.stop()
        self.mtime = self.path.stat().st_mtime
        flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
        env = os.environ.copy()
        env["PYTHONUNBUFFERED"] = "1"
        self.proc = subprocess.Popen(
            [sys.executable, "-u", str(self.path)],
            cwd=str(self.path.parent),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            creationflags=flags,
            env=env,
        )
        threading.Thread(
            target=_stream_pipe, args=(self.proc.stdout, self.path.name, False), daemon=True
        ).start()
        threading.Thread(
            target=_stream_pipe, args=(self.proc.stderr, self.path.name, True), daemon=True
        ).start()
        Game.log(f"Started script: {self.path.name}")

    def stop(self) -> None:
        if self.proc is not None:
            if self.proc.poll() is None:
                self.proc.terminate()
                try:
                    self.proc.wait(timeout=1.5)
                except subprocess.TimeoutExpired:
                    self.proc.kill()
            self.proc = None


def main() -> int:
    scripts_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path.cwd()
    if not Game.wait_until_running(timeout=15.0):
        return 1

    managed: dict[Path, ManagedScript] = {}

    try:
        while Game.is_running():
            found = {
                p
                for p in scripts_dir.glob("*.py")
                if p.is_file() and not p.name.startswith("_") and not p.name.startswith("d3ml")
            }

            # Stop removed scripts
            for removed in list(managed.keys() - found):
                Game.log(f"Stopping removed script: {removed.name}")
                managed.pop(removed).stop()

            # Start new or hot-reload modified scripts
            for p in sorted(found):
                try:
                    mtime = p.stat().st_mtime
                except OSError:
                    continue
                if p not in managed:
                    ms = ManagedScript(p)
                    ms.start()
                    managed[p] = ms
                elif mtime != managed[p].mtime:
                    Game.log(f"Hot-reloading modified script: {p.name}")
                    managed[p].start()

            time.sleep(0.4)
    finally:
        for ms in managed.values():
            ms.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
