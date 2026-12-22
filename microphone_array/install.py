"""Check, test, install or restore the firmware-specific YC-SM41P AEC adapter."""
import argparse
import hashlib
from pathlib import Path
import shlex
import subprocess
import time
import uuid

BUILD = "Portworld-P6601_ZZW395WHS-1254B.480x480-20240717-Z-V0.02"
LIB = "/vendor/lib/libRK_MicAarray_Api.so"
STOCK = "/vendor/lib/libRK_MicAarray_Api.stock.so"
PROFILE = "/data/vendor/audio/wallpanel-sm41-aec.conf"
MARKER = "/vendor/etc/wallpanel-sm41-aec.version"
STOCK_HASH = "a69341da1dcc2a7cf4e47e8729c84153e8dd3523dbf5d55e02c2a0c01529fffc"
HASHES = {
    "/vendor/lib/libRK_audio_micarray.so": "2778447e81deb4a748dbf242debbf5f51f97f4259b1e6fec8e954ae197dafeb5",
    "/vendor/lib/hw/audio.primary.rk30board.so": "85966db0c76e7fb6ea207d187a509f9397ec30d5c8e0485c05f3509e894fe475",
}
ARTIFACTS = ("libwallpanel_sm41_aec.so", "check-adapter.so", "check")


def require(condition, message):
    # Deployment guards must remain active even under python -O.
    if not condition:
        raise RuntimeError(message)


class Package:
    def __init__(self, path):
        self.path = Path(path)
        checksums = {}
        for line in (self.path / "SHA256SUMS").read_text(encoding="utf-8-sig").splitlines():
            digest, name = line.split()
            checksums[name] = digest.lower()
        require(set(checksums) == set(ARTIFACTS), "Artifact checksum manifest does not match the package")
        for name in ARTIFACTS:
            actual = hashlib.sha256((self.path / name).read_bytes()).hexdigest()
            require(actual == checksums[name], "Artifact checksum mismatch: " + name)
        self.wrapper_hash = checksums[ARTIFACTS[0]]


class Device:
    def __init__(self, serial, adb="adb"):
        require(bool(serial and serial.strip()), "An explicit ADB serial or IP:port is required")
        self.adb = [adb, "-s", serial]

    def run(self, *args, timeout=45):
        result = subprocess.run(self.adb + list(args), text=True, capture_output=True, timeout=timeout)
        require(result.returncode == 0, (result.stderr or result.stdout).strip() or "ADB command failed")
        return result.stdout.strip()

    def shell(self, command):
        return self.run("shell", command)

    def root(self, script):
        return self.shell("/system/xbin/su 0 /system/bin/sh -c " + shlex.quote("set -e; " + script))

    def digest(self, path):
        return self.root("sha256sum " + shlex.quote(path)).split()[0]


def overlay_options(mounts):
    for line in mounts.splitlines():
        fields = line.split()
        if len(fields) >= 4 and fields[:3] == ["overlay", "/vendor", "overlay"]:
            return fields[3].split(",")
    raise RuntimeError("An existing /vendor overlay is required; see README prerequisites")


class Installer:
    def __init__(self, device, package):
        self.device, self.package = device, package

    def preflight(self, restore=False):
        d = self.device
        require(d.root("getprop ro.build.display.id") == BUILD, "Unsupported firmware; no files changed")
        require(d.root("id -u") == "0", "Root access is required")
        options = overlay_options(d.root("cat /proc/mounts"))
        for path, expected in HASHES.items():
            require(d.digest(path) == expected, "Unexpected audio binary: " + path)
        current = d.digest(LIB)
        has_stock = d.root(f"if [ -f {STOCK} ]; then echo yes; fi") == "yes"
        if has_stock:
            require(d.digest(STOCK) == STOCK_HASH, "Original wrapper backup mismatch; refusing to overwrite it")
        if restore:
            require(has_stock, "No verified original wrapper is available for restoration")
        else:
            require(current in (STOCK_HASH, self.package.wrapper_hash), "Unknown wrapper; no files changed")
            if current != STOCK_HASH:
                require(has_stock and d.root(f"cat {MARKER}") == "1", "Installed adapter backup/marker is missing")
        return {"current": current, "has_stock": has_stock, "readonly": "ro" in options}

    def finish_overlay(self):
        d = self.device
        # The old HAL can pin a replaced overlay inode and make remount-ro fail.
        d.root("setprop ctl.restart vendor.audio-hal")
        for attempt in range(10):
            try:
                d.root("sync; mount -o remount,ro /vendor")
                break
            except RuntimeError:
                if attempt == 9:
                    raise
                time.sleep(0.2)
        require("ro" in overlay_options(d.root("cat /proc/mounts")), "Vendor overlay did not return to read-only")
        for attempt in range(20):
            if d.root("getprop init.svc.vendor.audio-hal") == "running":
                return
            time.sleep(0.2)
        raise RuntimeError("Audio HAL did not restart; use the restore command in README")

    def install(self, state, profile="strong"):
        require(profile in ("stock", "agc18", "strong"), "Unknown profile")
        d = self.device
        if state["current"] == self.package.wrapper_hash:
            require(state["readonly"], "Adapter already installed but vendor is writable; restore read-only before proceeding")
            return "Already installed; original backup verified; existing profile preserved"
        require(state["readonly"], "Vendor overlay must initially be read-only")
        backup = "/data/local/tmp/wallpanel-sm41-backup-" + time.strftime("%Y%m%d-%H%M%S") + "-" + uuid.uuid4().hex[:8]
        stage = "/data/local/tmp/wallpanel-sm41-install-" + uuid.uuid4().hex
        d.root(f"mkdir -m 700 {backup}; cp -p {LIB} {backup}/original.so; "
               f"if [ -d /data/data/xyz.wallpanel.app/shared_prefs ]; then cp -a /data/data/xyz.wallpanel.app/shared_prefs {backup}/shared_prefs; fi; "
               f"if [ -f {PROFILE} ]; then cp -p {PROFILE} {backup}/profile; fi; "
               f"if [ -f {MARKER} ]; then cp -p {MARKER} {backup}/marker; fi")
        d.shell("mkdir -m 700 " + stage)
        original_saved = False
        mounted = False
        try:
            d.run("push", str(self.package.path / ARTIFACTS[0]), stage + "/adapter.so")
            require(d.digest(stage + "/adapter.so") == self.package.wrapper_hash, "Transfer checksum mismatch")
            d.root("am force-stop xyz.wallpanel.app")
            d.root("mount -o remount,rw /vendor")
            mounted = True
            if not state["has_stock"]:
                d.root(f"cp -p {LIB} {STOCK}; restorecon {STOCK}")
            require(d.digest(STOCK) == STOCK_HASH, "Original wrapper backup verification failed")
            original_saved = True
            d.root(f"printf '{profile}\\n' > {PROFILE}; chmod 644 {PROFILE}; chown 1041:1041 {PROFILE}; restorecon {PROFILE}")
            d.root(f"cp {stage}/adapter.so {LIB}.new; chown 0:0 {LIB}.new; chmod 644 {LIB}.new; restorecon {LIB}.new; mv {LIB}.new {LIB}; restorecon {LIB}")
            d.root(f"printf '1\\n' > {MARKER}; chmod 644 {MARKER}; restorecon {MARKER}")
            require(d.digest(LIB) == self.package.wrapper_hash, "Installed adapter checksum mismatch")
        except Exception:
            if original_saved:
                d.root(f"cp -p {STOCK} {LIB}.rollback; mv {LIB}.rollback {LIB}; restorecon {LIB}; "
                       f"if [ -f {backup}/profile ]; then cp -p {backup}/profile {PROFILE}; else rm -f {PROFILE}; fi; "
                       f"if [ -f {backup}/marker ]; then cp -p {backup}/marker {MARKER}; else rm -f {MARKER}; fi")
            raise
        finally:
            try:
                if mounted:
                    self.finish_overlay()
            finally:
                d.root(f"rm -f {stage}/adapter.so; rmdir {stage}")
        for path, expected in HASHES.items():
            require(d.digest(path) == expected, "Audio binary changed unexpectedly: " + path)
        require(d.root(f"cat {PROFILE}") == profile, "Profile verification failed")
        return f"Installed profile={profile}; vendor read-only; backup={backup}. Launch WallPanel to resume."

    def restore(self):
        d = self.device
        d.root("am force-stop xyz.wallpanel.app")
        d.root("mount -o remount,rw /vendor")
        try:
            d.root(f"cp -p {STOCK} {LIB}.rollback; restorecon {LIB}.rollback; mv {LIB}.rollback {LIB}; restorecon {LIB}; rm -f {MARKER} {PROFILE}")
            require(d.digest(LIB) == STOCK_HASH, "Restored wrapper checksum mismatch")
        finally:
            self.finish_overlay()
        return "Original wrapper restored; vendor read-only; app data and original backup preserved. Launch WallPanel to resume."

    def self_test(self, state):
        d = self.device
        # Refuse a pre-existing directory rather than deleting unknown files.
        stage = "/data/local/tmp/wallpanel-sm41-check"
        d.shell("mkdir -m 700 " + stage)
        try:
            for name, destination in (("check", "check"), ("check-adapter.so", "adapter.so")):
                d.run("push", str(self.package.path / name), stage + "/" + destination)
            source = STOCK if state["has_stock"] else LIB
            d.root(f"cp {source} {stage}/stock.so; chown 2000:2000 {stage}/stock.so; chmod 600 {stage}/stock.so")
            d.shell("chmod 700 " + stage + "/check")
            for profile in ("stock", "agc18", "strong", "invalid"):
                result = d.shell(f"{stage}/check {stage}/adapter.so {profile}")
                require("ADAPTER_PASS" in result and "guards=pass" in result, "Standalone test failed: " + profile)
                print(result)
        finally:
            d.shell(f"rm -f {stage}/check {stage}/adapter.so {stage}/stock.so {stage}/profile; rmdir {stage}")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", required=True, help="One explicitly selected ADB serial or IP:port")
    parser.add_argument("--adb", default="adb", help="ADB executable, if not on PATH")
    parser.add_argument("--artifacts", type=Path, default=Path(__file__).parent / "bin")
    parser.add_argument("--profile", choices=("stock", "agc18", "strong"), default="strong", help="Initial installation profile; existing installations keep their profile")
    action = parser.add_mutually_exclusive_group()
    action.add_argument("--check", action="store_true", help="Read-only firmware, hash and overlay preflight")
    action.add_argument("--self-test", action="store_true", help="Synthetic standalone check; no microphone, speaker or live HAL changes")
    action.add_argument("--restore", action="store_true", help="Restore the verified original wrapper")
    args = parser.parse_args(argv)
    # Recovery needs only the on-device original, even if local binaries were lost.
    package = None if args.restore else Package(args.artifacts)
    installer = Installer(Device(args.device, args.adb), package)
    state = installer.preflight(restore=args.restore)
    if args.check:
        kind = "original" if state["current"] == STOCK_HASH else "adapter"
        print(f"CHECK_OK device={args.device} firmware=verified wrapper={kind} vendor_readonly={state['readonly']}")
    elif args.self_test:
        installer.self_test(state)
    elif args.restore:
        print(installer.restore())
    else:
        print(installer.install(state, args.profile))


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError, OSError, ValueError, subprocess.TimeoutExpired) as error:
        raise SystemExit("ERROR: " + str(error))
