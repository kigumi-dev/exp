#!/usr/bin/env python3
import argparse
import os
from pathlib import Path
import re
import selectors
import shutil
import subprocess
import time


TA_UUID = "7b6f3a10-2f4c-4d8e-9a51-3c772b11640a"
IMAGES = (
    "bl1.bin", "bl2.bin", "bl31.bin", "bl32.bin", "bl32_extra1.bin",
    "bl32_extra2.bin", "bl33.bin", "Image", "uImage", "rootfs.cpio.gz",
    "rootfs.cpio.uboot",
)


class Console:
    def __init__(self, process, log):
        self.process = process
        self.log = log
        self.pending = b""
        self.selector = selectors.DefaultSelector()
        self.selector.register(process.stdout, selectors.EVENT_READ)

    def expect(self, pattern, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            match = re.search(pattern, self.pending)
            if match:
                found = self.pending[:match.end()]
                self.pending = self.pending[match.end():]
                return found
            for key, _ in self.selector.select(0.5):
                chunk = os.read(key.fd, 65536)
                if not chunk:
                    raise RuntimeError("QEMU exited before the expected console response")
                self.log.write(chunk)
                self.log.flush()
                self.pending = (self.pending + chunk)[-131072:]
        raise TimeoutError(f"QEMU console timed out waiting for {pattern!r}")

    def send(self, command):
        self.process.stdin.write(command.encode() + b"\n")
        self.process.stdin.flush()


def prepare(args):
    images = args.images.resolve()
    build = args.build_dir.resolve()
    inputs = [images / name for name in IMAGES]
    inputs += [build / "hello", build / "ta" / f"{TA_UUID}.ta"]
    for path in inputs:
        if not path.is_file():
            raise FileNotFoundError(path)
    work = args.work_dir.resolve()
    work.mkdir(parents=True, exist_ok=False)
    for name in ("images", "share", "tmp", "cache", "data"):
        (work / name).mkdir()
    for name in IMAGES:
        shutil.copyfile(images / name, work / "images" / name)
    shutil.copyfile(build / "ta" / f"{TA_UUID}.ta", work / "share" / f"{TA_UUID}.ta")
    shutil.copy2(build / "hello", work / "share" / "hello")
    return work


def qemu_command(qemu, work):
    return [
        qemu, "-nographic", "-monitor", "none",
        "-serial", "stdio", "-serial", f"file:{work / 'secure.log'}",
        "-smp", "2", "-cpu", "max,sme=off,pauth-impdef=on", "-m", "1057",
        "-machine", "virt,acpi=off,secure=on,mte=off,gic-version=3,virtualization=false",
        "-bios", "bl1.bin", "-kernel", "Image", "-initrd", "rootfs.cpio.gz",
        "-append", "console=ttyAMA0,115200 root=/dev/ram",
        "-semihosting-config", "enable=on,target=native", "-nic", "none",
        "-fsdev", f"local,id=share,path={work / 'share'},security_model=none,readonly=on",
        "-device", "virtio-9p-device,fsdev=share,mount_tag=host",
    ]


def run(args, work):
    env = dict(os.environ, TMPDIR=str(work / "tmp"),
               XDG_CACHE_HOME=str(work / "cache"), XDG_DATA_HOME=str(work / "data"))
    with (work / "console.log").open("wb") as log:
        process = subprocess.Popen(
            qemu_command(args.qemu, work), cwd=work / "images", env=env,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        )
        console = Console(process, log)
        try:
            console.expect(rb"login:", args.timeout)
            console.send("root")
            console.expect(rb"# ", 20)
            console.send("mkdir -p /mnt/host /lib/optee_armtz && "
                         "mount -t 9p -o trans=virtio host /mnt/host && "
                         f"cp /mnt/host/{TA_UUID}.ta /lib/optee_armtz/ && "
                         "/mnt/host/hello; printf 'KIGUMI_RESULT:%s\\n' \"$?\"")
            result = console.expect(rb"KIGUMI_RESULT:[0-9]+\r?\n", args.timeout)
            if not re.search(rb"\r?\n42\r?\nKIGUMI_RESULT:0\r?\n", result):
                raise RuntimeError("OP-TEE hello failed; see console.log and secure.log")
            console.send("poweroff")
            if process.wait(timeout=30) != 0:
                raise RuntimeError("QEMU did not shut down cleanly")
        finally:
            if process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            console.selector.close()
    print(f"OP-TEE hello: 42 (PASS); logs: {work}")


def main():
    parser = argparse.ArgumentParser(description="Run hello with an existing OP-TEE QEMU v8 image set.")
    parser.add_argument("--qemu", default="qemu-system-aarch64")
    parser.add_argument("--images", type=Path, required=True, help="OP-TEE out/bin directory")
    parser.add_argument("--build-dir", type=Path, required=True, help="build.sh BUILD_DIR")
    parser.add_argument("--work-dir", type=Path, required=True, help="new directory for copies and logs")
    parser.add_argument("--timeout", type=float, default=180)
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    args.qemu = shutil.which(args.qemu)
    if args.qemu is None:
        parser.error("QEMU executable was not found")
    run(args, prepare(args))


if __name__ == "__main__":
    main()
