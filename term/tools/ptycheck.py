#!/usr/bin/env python3
"""Drives examples/probe under a pty and checks what the VM cannot.

  ptycheck.py <probe-binary> [<termios_fake.so>]

Build the probe with `kigumi build ./cmd/probe` in examples/probe. The optional
second argument is the LD_PRELOAD library built from termios_fake.c with
`gcc -shared -fPIC -o termios_fake.so termios_fake.c -ldl`. Its tcsetattr
fails when KG_TCSETATTR is "eintr" and does nothing when it is "noop"; its
tcgetattr fails when KG_TCGETATTR is "fail".
"""
import fcntl
import os
import pty
import select
import signal
import struct
import sys
import tempfile
import time
import termios

BIN = sys.argv[1]
FAKE = sys.argv[2] if len(sys.argv) > 2 else None
COLS, ROWS = 120, 40
RAW_BITS = termios.ICANON | termios.ECHO | termios.ISIG


class Run:
    def __init__(self, mode, stdout="pty", stdin="pty", env=None, size=(ROWS, COLS)):
        self.mfd, self.sfd = pty.openpty()
        if size:
            fcntl.ioctl(self.sfd, termios.TIOCSWINSZ, struct.pack("HHHH", size[0], size[1], 0, 0))
        self.before = termios.tcgetattr(self.sfd)
        self.errfile = tempfile.NamedTemporaryFile(delete=False)
        self.outfile = tempfile.NamedTemporaryFile(delete=False)
        self.pid = os.fork()
        if self.pid == 0:
            os.setsid()
            fcntl.ioctl(self.sfd, termios.TIOCSCTTY, 0)
            os.dup2(self.sfd if stdin == "pty" else os.open("/dev/null", os.O_RDONLY), 0)
            os.dup2(self.sfd if stdout == "pty" else self.outfile.fileno(), 1)
            os.dup2(self.errfile.fileno(), 2)
            os.close(self.mfd)
            e = dict(os.environ)
            e.update(env or {})
            os.execve(BIN, [BIN, mode], e)
            os._exit(127)
        os.close(self.sfd)
        self.status = None
        self.echoed = b""

    def stderr(self):
        with open(self.errfile.name) as f:
            return f.read()

    def wait_for(self, text, timeout=4.0):
        end = time.time() + timeout
        while time.time() < end:
            self.pump(0.05)
            if text in self.stderr():
                return True
            if self.reap(False):
                return text in self.stderr()
        return False

    def pump(self, t):
        end = time.time() + t
        while time.time() < end:
            r, _, _ = select.select([self.mfd], [], [], 0.02)
            if r:
                try:
                    self.echoed += os.read(self.mfd, 65536)
                except OSError:
                    return

    def flags(self):
        return termios.tcgetattr(self.mfd)

    def is_raw(self):
        return not (self.flags()[3] & RAW_BITS)

    def reap(self, block=True, timeout=6.0):
        if self.status is not None:
            return True
        end = time.time() + timeout
        while True:
            p, st = os.waitpid(self.pid, 0 if False else os.WNOHANG)
            if p:
                self.status = st
                self.pump(0.2)
                return True
            if not block or time.time() > end:
                return False
            self.pump(0.05)

    def send(self, data):
        os.write(self.mfd, data)

    def kill(self, sig):
        os.kill(self.pid, sig)

    def finish(self):
        if not self.reap(True, 6.0):
            os.kill(self.pid, signal.SIGKILL)
            self.reap(True)
        after = self.flags()
        out = open(self.outfile.name, "rb").read()
        os.unlink(self.errfile.name)
        os.unlink(self.outfile.name)
        os.close(self.mfd)
        return after, out

    def exit_desc(self):
        if os.WIFSIGNALED(self.status):
            return "signal %d" % os.WTERMSIG(self.status)
        return "code %d" % os.WEXITSTATUS(self.status)


results = []


def check(name, ok, detail=""):
    results.append(ok)
    print(("ok   " if ok else "FAIL ") + name + ("  [" + detail + "]" if detail else ""))


def killed_by(run, sig):
    return run.status is not None and os.WIFSIGNALED(run.status) and os.WTERMSIG(run.status) == sig


def test_normal_exit():
    r = Run("hold")
    check("opened", r.wait_for("opened"))
    r.pump(0.2)
    check("raw mode entered (ICANON/ECHO/ISIG off)", r.is_raw())
    r.echoed = b""
    r.send(b"abc")
    r.pump(0.4)
    check("keystrokes are not echoed", b"abc" not in r.echoed, repr(r.echoed))
    r.send(b"q")
    after, _ = r.finish()
    check("normal exit restores the saved termios exactly", after == r.before)
    check("normal exit code 0", r.status is not None and os.WIFEXITED(r.status) and os.WEXITSTATUS(r.status) == 0, r.exit_desc())


def test_signal(name, sig):
    r = Run("hold")
    r.wait_for("opened")
    r.pump(0.2)
    was_raw = r.is_raw()
    r.kill(sig)
    after, _ = r.finish()
    check("%s: raw before the signal" % name, was_raw)
    check("%s: dies of the signal (re-raised)" % name, killed_by(r, sig), r.exit_desc())
    check("%s: saved termios restored" % name, after == r.before)


def test_mode(mode, expect_sig=None, expect_code=None):
    r = Run(mode)
    r.wait_for("opened")
    after, _ = r.finish()
    if expect_sig is not None:
        check("%s: exit by signal %d" % (mode, expect_sig), killed_by(r, expect_sig), r.exit_desc())
    else:
        check("%s: exit code %d" % (mode, expect_code), r.status is not None and os.WIFEXITED(r.status) and os.WEXITSTATUS(r.status) == expect_code, r.exit_desc())
    check("%s: saved termios restored" % mode, after == r.before)


def test_unprotected():
    r = Run("hold")
    r.wait_for("opened")
    r.kill(signal.SIGKILL)
    after, _ = r.finish()
    print("note SIGKILL: restored=%s (cannot be caught; expected False)" % (after == r.before))
    check("SIGKILL is documented as unprotected", after != r.before)
    r = Run("hardexit")
    r.wait_for("opened")
    after, _ = r.finish()
    print("note _exit: restored=%s (skips atexit; expected False)" % (after == r.before))
    check("_exit is documented as unprotected", after != r.before)


def test_cooperative():
    r = Run("watch")
    r.wait_for("opened")
    r.pump(0.2)
    r.kill(signal.SIGINT)
    r.kill(signal.SIGTERM)
    r.pump(0.3)
    check("watched SIGINT/SIGTERM do not kill the process", r.status is None and r.reap(False) is False)
    check("still raw while the app handles them itself", r.is_raw())
    r.send(b"q")
    r.reap(True)
    err = r.stderr()
    after, _ = r.finish()
    check("app saw both signals as flags", "survived interrupt=true terminate=true" in err, err.strip().replace("\n", " | "))
    check("cooperative exit restores", after == r.before)


def test_sigint_unwatched():
    r = Run("hold")
    r.wait_for("opened")
    r.pump(0.2)
    r.kill(signal.SIGINT)
    after, _ = r.finish()
    check("unwatched SIGINT: dies of SIGINT and restores", killed_by(r, signal.SIGINT) and after == r.before, r.exit_desc())


def test_redirected_stdout():
    r = Run("hold", stdout="file")
    r.pump(0.8)
    err = r.stderr()
    mid_raw = r.is_raw()
    after, out = r.finish()
    check("stdout redirected: open refuses", "stdout is not a terminal" in err, err.strip().replace("\n", " | "))
    check("stdout redirected: terminal never put in raw mode", not mid_raw and after == r.before)
    check("stdout redirected: nothing painted into the file", b"opened" not in out)
    check("stdout redirected: size() failure is visible", "sizeChecked failed" in err, err.strip().replace("\n", " | "))


def test_stdin_not_tty():
    r = Run("hold", stdin="null")
    r.pump(0.8)
    err = r.stderr()
    after, _ = r.finish()
    check("stdin not a tty: open refuses", "stdin is not a terminal" in err, err.strip().replace("\n", " | "))
    check("stdin not a tty: terminal untouched", after == r.before)


def test_size():
    r = Run("size")
    r.wait_for("opened")
    r.send(b"x")
    r.pump(0.4)
    r.wait_for("size=%dx%d" % (COLS, ROWS))
    check("size() reports the pty's real size", "size=%dx%d" % (COLS, ROWS) in r.stderr(), r.stderr().strip().replace("\n", " | "))
    check("sizeChecked() reports it too", "sizeChecked=%dx%d" % (COLS, ROWS) in r.stderr())
    fcntl.ioctl(r.mfd, termios.TIOCSWINSZ, struct.pack("HHHH", 30, 100, 0, 0))
    r.send(b"y")
    r.wait_for("size=100x30")
    check("size() follows a TIOCSWINSZ change", "size=100x30" in r.stderr(), r.stderr().strip().replace("\n", " | "))
    r.send(b"q")
    r.finish()


def test_size_unset():
    r = Run("info", size=(0, 0))
    r.reap(True)
    err = r.stderr()
    r.finish()
    check("a pty with no size: sizeChecked fails", "sizeChecked failed" in err, err.strip().replace("\n", " | "))
    check("a pty with no size: size() still falls back to 80x24", "size=80x24" in err)


def test_twice_and_reopen():
    r = Run("twice")
    r.wait_for("second open")
    check("second open while open is refused", "second open failed: the terminal is already in raw mode" in r.stderr(), r.stderr().strip().replace("\n", " | "))
    r.send(b"q")
    after, _ = r.finish()
    check("twice: restored to the first save, not to raw", after == r.before)
    r = Run("reopen")
    check("open works again after the handle was dropped", r.wait_for("reopened"))
    r.pump(0.2)
    check("reopened is raw", r.is_raw())
    r.send(b"q")
    after, _ = r.finish()
    check("reopen: restored", after == r.before)


def test_handover():
    r = Run("handover")
    r.wait_for("cooked")
    r.pump(0.2)
    check("cooked() hands a normal terminal to a child", not r.is_raw())
    r.send(b"go\n")
    r.wait_for("raw again")
    r.pump(0.2)
    check("raw() takes the terminal back", r.is_raw())
    r.send(b"q")
    after, _ = r.finish()
    check("handover: restored on exit", after == r.before)


def test_attr_faults():
    if not FAKE:
        print("skip fault injection (no preload given)")
        return
    cases = (
        ("KG_TCGETATTR", "fail", "tcgetattr failed", "tcgetattr fails"),
        ("KG_TCSETATTR", "eintr", "tcsetattr failed", "tcsetattr fails"),
        ("KG_TCSETATTR", "noop", "did not accept raw mode", "tcsetattr applies nothing"),
    )
    for var, kind, want, label in cases:
        r = Run("hold", env={"LD_PRELOAD": FAKE, var: kind})
        r.reap(True)
        err = r.stderr()
        after, _ = r.finish()
        check("%s: open reports the failure" % label, want in err and "opened" not in err, err.strip().replace("\n", " | "))
        check("%s: process exits cleanly, no crash" % label, r.status is not None and os.WIFEXITED(r.status), r.exit_desc())
        check("%s: terminal not left raw" % label, after == r.before)


for name, fn in [
    ("normal", test_normal_exit),
    ("SIGTERM", lambda: test_signal("SIGTERM", signal.SIGTERM)),
    ("SIGHUP", lambda: test_signal("SIGHUP", signal.SIGHUP)),
    ("SIGQUIT", lambda: test_signal("SIGQUIT", signal.SIGQUIT)),
    ("SIGINT", test_sigint_unwatched),
    ("panic", lambda: test_mode("panic", expect_code=2)),
    ("abort", lambda: test_mode("abort", expect_sig=signal.SIGABRT)),
    ("segv", lambda: test_mode("segv", expect_sig=signal.SIGSEGV)),
    ("unprotected", test_unprotected),
    ("cooperative", test_cooperative),
    ("redirect", test_redirected_stdout),
    ("stdin", test_stdin_not_tty),
    ("size", test_size),
    ("size unset", test_size_unset),
    ("twice", test_twice_and_reopen),
    ("handover", test_handover),
    ("attr faults", test_attr_faults),
]:
    print("== " + name)
    try:
        fn()
    except Exception as e:
        check(name + " crashed the harness", False, repr(e))

print("%d/%d checks passed" % (sum(results), len(results)))
sys.exit(0 if all(results) else 1)
