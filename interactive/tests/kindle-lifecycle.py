import os
from pathlib import Path
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

SCRIPTS = Path("kindle")


def start_time(pid):
    return int(Path(f"/proc/{pid}/stat").read_text().rsplit(") ", 1)[1].split()[19])


class KindleRecoveryTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.state = self.root / "state"
        self.state.mkdir()
        (self.state / "restore-gui").touch()
        initctl = self.root / "initctl"
        initctl.write_text(
            '#!/bin/sh\n'
            'case "$1" in\n'
            '  status) if test -f "$GUI"; then echo "lab126_gui start/running"; '
            'else echo "lab126_gui stop/waiting"; fi;;\n'
            '  stop) rm -f "$GUI";;\n'
            '  start) test ! -e "$REQUIRES_EXIT" || { echo "touch still held" >&2; exit 1; }; '
            'touch "$RESTORED";;\n'
            'esac\n'
        )
        initctl.chmod(0o755)
        self.power = self.root / "screensaver"
        self.power.write_text("0\n")
        for command, body in (
            ("lipc-get-prop", 'cat "$POWER"'),
            ("lipc-set-prop", 'printf "%s\n" "$3" > "$POWER"'),
        ):
            script = self.root / command
            script.write_text("#!/bin/sh\n" + body + "\n")
            script.chmod(0o755)
        for file in ("start.sh", "stop.sh", "lifecycle.sh"):
            source = SCRIPTS / file
            if source.exists():
                (self.root / file).write_text(
                    source.read_text()
                    .replace("/var/run/kindle-calendar-interactive", str(self.state))
                    .replace("/mnt/us/extensions/interactive-calendar", str(self.root))
                    .replace("/sbin/initctl", str(initctl))
                    .replace("/usr/bin/lipc-get-prop", str(self.root / "lipc-get-prop"))
                    .replace("/usr/bin/lipc-set-prop", str(self.root / "lipc-set-prop"))
                    .replace("sleep 1", "sleep 0.03")
                )
        self.binary = self.root / "calendar"
        shutil.copy2(shutil.which("sleep"), self.binary)
        self.restored = self.root / "restored"

    def start_child(self, ignore_term=False):
        def ignore():
            if ignore_term:
                signal.signal(signal.SIGTERM, signal.SIG_IGN)

        child = subprocess.Popen([self.binary, "30"], preexec_fn=ignore)
        self.addCleanup(self.kill_child, child)
        return child

    @staticmethod
    def kill_child(child):
        if child.poll() is None:
            child.kill()
        child.wait()

    def recover(self, child, initial_start, must_exit=False):
        (self.state / "child").write_text(f"{child.pid}\n")
        (self.state / "child-start").write_text(f"{initial_start}\n")
        released = self.root / "no-active-child"
        if must_exit:
            # The stock GUI must wait for actual ownership to be released.
            released = Path(f"/proc/{child.pid}/exe")
        return subprocess.run(
            ["sh", self.root / "stop.sh"], capture_output=True, text=True, timeout=15,
            env=dict(os.environ, POWER=str(self.power), GUI=str(self.root / "gui"), RESTORED=str(self.restored),
                     REQUIRES_EXIT=str(released)),
        )

    def test_supervisor_restores_stock_gui_after_normal_exit(self):
        (self.state / "restore-gui").unlink()
        self.state.rmdir()
        gui = self.root / "gui"
        gui.touch()
        self.binary.write_text(
            '#!/bin/sh\n'
            'if [ "$1" = --probe ]; then exit 0; fi\n'
            'test "$(cat "$POWER")" = 1 && test ! -f "$GUI" && test -s "$CHILD_RECORD"\n'
        )
        result = subprocess.run(
            ["sh", self.root / "start.sh"], capture_output=True, text=True, timeout=15,
            env=dict(os.environ, POWER=str(self.power), GUI=str(gui), RESTORED=str(self.restored),
                     REQUIRES_EXIT=str(self.root / "unused"),
                     CHILD_RECORD=str(self.state / "child-start"),
                     CALENDAR_CACHE=str(self.root / "cache.json")),
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertTrue(self.restored.exists())
        self.assertFalse(self.state.exists())
        self.assertEqual(self.power.read_text().strip(), "0")

    def test_orphan_after_binary_replacement(self):
        child = self.start_child()
        replacement = self.root / "replacement"
        shutil.copy2(self.binary, replacement)
        replacement.replace(self.binary)
        self.assertTrue(os.readlink(f"/proc/{child.pid}/exe").endswith(" (deleted)"))
        self.power.write_text("1\n")
        (self.state / "restore-screensaver").write_text("0\n")
        result = self.recover(child, start_time(child.pid), must_exit=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(child.wait(timeout=2), -signal.SIGTERM)
        self.assertEqual(self.power.read_text().strip(), "0")
        self.assertTrue(self.restored.exists())
        self.assertFalse(self.state.exists())

    def test_reused_pid_is_not_signalled(self):
        child = self.start_child()
        result = self.recover(child, start_time(child.pid) - 1)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIsNone(child.poll())
        self.assertTrue(self.restored.exists())

    def test_unresponsive_child_keeps_recovery_state(self):
        child = self.start_child(ignore_term=True)
        result = self.recover(child, start_time(child.pid))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("still shutting down", result.stderr)
        self.assertFalse(self.restored.exists())
        self.assertTrue((self.state / "restore-gui").exists())


if __name__ == "__main__":
    unittest.main()
