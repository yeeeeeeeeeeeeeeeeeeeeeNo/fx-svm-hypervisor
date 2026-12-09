"""Headless QEMU TCG/OVMF integration tests. Never attaches a host disk.
Requires QEMU for Windows from https://www.qemu.org/download/ and Python 3.10+.
The normal interactive EFI binary is tested by sending T/Q through QMP.
"""
import argparse
import json
import pathlib
import shutil
import socket
import subprocess
import sys
import time

ROOT = pathlib.Path(__file__).resolve().parents[1]

def run_case(qemu, name, cpu, expected_pass, repeats, smp=1):
    target = ROOT / "build" / name
    target.mkdir(parents=True, exist_ok=True)
    log = target / "console.log"
    log.write_text("")
    vars_file = target / "vars.fd"
    shutil.copyfile(qemu.parent / "share/edk2-i386-vars.fd", vars_file)
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    cmd = [str(qemu), "-machine", "q35", "-accel", "tcg", "-cpu", cpu,
           "-smp", str(smp), "-m", "256", "-display", "none", "-nic", "none",
           "-no-reboot", "-qmp", f"tcp:127.0.0.1:{port},server=on,wait=off",
           "-drive", f"if=pflash,format=raw,readonly=on,file={qemu.parent / 'share/edk2-x86_64-code.fd'}",
           "-drive", f"if=pflash,format=raw,file={vars_file}",
           "-device", "qemu-xhci,id=xhci",
           "-drive", f"if=none,id=stick,format=raw,snapshot=on,file={ROOT / 'build/esp.img'}",
           "-device", "usb-storage,drive=stick,removable=on,bootindex=1",
           "-serial", f"file:{log}"]
    (target / "command.json").write_text(json.dumps(cmd, indent=2))
    with (target / "qemu.stderr.log").open("w") as err:
        proc = subprocess.Popen(cmd, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                stderr=err, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        conn = None
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                if proc.poll() is not None:
                    raise RuntimeError("QEMU exited: " + (target / "qemu.stderr.log").read_text())
                try:
                    conn = socket.create_connection(("127.0.0.1", port), timeout=2)
                    break
                except OSError:
                    time.sleep(.2)
            if conn is None:
                raise TimeoutError("QMP did not start")
            f = conn.makefile("rwb", buffering=0)
            f.readline()

            def qmp(command, args=None):
                f.write((json.dumps({"execute": command, "arguments": args or {}}) + "\n").encode())
                while True:
                    reply = json.loads(f.readline())
                    if "error" in reply:
                        raise RuntimeError(reply)
                    if "return" in reply:
                        return reply["return"]

            def wait_text(text, count=1):
                deadline = time.monotonic() + 45
                while time.monotonic() < deadline:
                    data = log.read_text(errors="replace")
                    if data.count(text) >= count:
                        if text == "READY FOR KEY":
                            time.sleep(0.5)
                        return data
                    if proc.poll() is not None:
                        raise RuntimeError("QEMU stopped unexpectedly")
                    time.sleep(.2)
                qmp("screendump", {"filename": str(target / "failure.ppm")})
                raise TimeoutError(f"Missing {text!r} x{count}. See {log}")

            def key(k):
                qmp("send-key", {"keys": [{"type": "qcode", "data": k}]})

            qmp("qmp_capabilities")
            wait_text("READY FOR KEY")
            qmp("screendump", {"filename": str(target / "boot.ppm")})
            if "[ENTER]" in log.read_text(errors="replace"):
                raise AssertionError("Guest started without keyboard command")
            for i in range(repeats):
                key("t")
                wait_text("READY FOR KEY", i + 2)
                data = log.read_text(errors="replace")
                if expected_pass:
                    for marker in ("[PASS 1/3]", "[PASS 2/3]", "[PASS 3/3]", "[SVM PASS]", "[RESTORED]"):
                        if data.count(marker) != i + 1:
                            raise AssertionError(f"Missing {marker} on run {i+1}. See {log}")
                    if "[SVM FAIL]" in data:
                        raise AssertionError("Guest test failure")
                else:
                    if "[BLOCKED]" not in data or "[ENTER]" in data or "[SVM PASS]" in data:
                        raise AssertionError("Unsupported CPU guard failed")
            if expected_pass:
                key("r")
                wait_text("READY FOR KEY", repeats + 2)
                data = log.read_text(errors="replace")
                for marker in ("[IDT PASS]", "[RESIDENT PASS]", "0x4658485632303030", "[SPOOF PASS]", "AMD Ryzen Threadripper PRO 9995WX 128-Core", f"VMRUN CPUs={smp}/{smp}"):
                    if marker not in data:
                        raise AssertionError(f"Missing resident spoof marker {marker!r}. See {log}")
                # Verify pressing T while already resident prints [SKIP] and does NOT print a false [SVM PASS] or [RESTORED]
                key("t")
                wait_text("READY FOR KEY", repeats + 3)
                data = log.read_text(errors="replace")
                if "[SKIP]" not in data or data.count("[SVM PASS]") != repeats or data.count("[RESTORED]") != repeats:
                    raise AssertionError(f"Post-resident T check failed: expected [SKIP] without extra PASS/RESTORED. See {log}")
                # Verify v2.1 Ring -1 upgrades (NPT pool reuse, VIRT_SCAN/READ/WRITE, DR0 BP, CR3 watch, stealth cloak)
                key("v")
                wait_text("READY FOR KEY", repeats + 4)
                data = log.read_text(errors="replace")
                for marker in ("[UPGRADE 1/5]", "[UPGRADE 2/5]", "[UPGRADE 3/5]", "[UPGRADE 4/5]", "[UPGRADE 5/5]", "[UPGRADE PASS]"):
                    if marker not in data:
                        raise AssertionError(f"Missing upgrade marker {marker!r}. See {log}")
                if smp > 1:
                    key("m")
                    wait_text("READY FOR KEY", repeats + 5)
                    data = log.read_text(errors="replace")
                    if "[SMP SIPI PASS]" not in data:
                        raise AssertionError(f"SMP INIT-SIPI-SIPI check failed. See {log}")
            qmp("screendump", {"filename": str(target / "result.ppm")})
            key("q")
            wait_text("[EXIT] Returning to firmware")
            qmp("quit")
            proc.wait(timeout=10)
            print(f"PASS: {name} ({repeats} test requests, keyboard return works)", flush=True)
        finally:
            if conn:
                conn.close()
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=10)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--qemu", default=r"C:\Program Files\qemu\qemu-system-x86_64.exe")
    args = parser.parse_args()
    qemu = pathlib.Path(args.qemu)
    if not qemu.is_file():
        raise FileNotFoundError(qemu)
    subprocess.run([sys.executable, str(ROOT / "tools/make_esp.py"),
                    str(ROOT / "usb/EFI/BOOT/BOOTX64.EFI"), str(ROOT / "build/esp.img")], check=True)
    run_case(qemu, "test-svm", "max", True, 3, smp=1)
    run_case(qemu, "test-svm-smp4", "max", True, 1, smp=4)
    run_case(qemu, "test-no-svm", "qemu64,-svm", False, 1, smp=1)
    print("All emulation checks passed. Physical laptop is NOT validated.")

if __name__ == "__main__":
    main()
