import contextlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("sm41_install", Path(__file__).parents[1] / "install.py")
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)


class Package:
    path = Path("unused-artifacts")
    wrapper_hash = "b" * 64


class Device:
    def __init__(self, build=tool.BUILD, bad_hash=False, fail_publish=False):
        self.commands = []
        self.build, self.bad_hash, self.fail_publish = build, bad_hash, fail_publish

    def root(self, command):
        self.commands.append(command)
        if command == "getprop ro.build.display.id":
            return self.build
        if command == "id -u":
            return "0"
        if command == "cat /proc/mounts":
            return "overlay /vendor overlay ro,seclabel 0 0"
        if self.fail_publish and command.startswith("cp ") and "adapter.so" in command:
            raise RuntimeError("injected publish failure")
        if command.startswith("if [ -f"):
            return ""
        return ""

    def digest(self, path):
        self.commands.append("hash " + path)
        if self.bad_hash:
            return "unexpected"
        if path.endswith("/adapter.so"):
            return Package.wrapper_hash
        return tool.HASHES.get(path, tool.STOCK_HASH)

    def shell(self, command):
        self.commands.append(command)
        return ""

    def run(self, *args):
        self.commands.append(" ".join(args))
        return ""


class DeploymentGuards(unittest.TestCase):
    def test_device_selection_required(self):
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as error:
            tool.main(["--check"])
        self.assertEqual(2, error.exception.code)

    def test_firmware_mismatch_stops_before_mutation(self):
        device = Device(build="other firmware")
        with self.assertRaisesRegex(RuntimeError, "Unsupported firmware"):
            tool.Installer(device, Package()).preflight()
        self.assertEqual(["getprop ro.build.display.id"], device.commands)

    def test_wrong_vendor_hash_stops_before_mutation(self):
        device = Device(bad_hash=True)
        with self.assertRaisesRegex(RuntimeError, "Unexpected audio binary"):
            tool.Installer(device, Package()).preflight()
        self.assertFalse(any("remount" in command or "force-stop" in command for command in device.commands))

    def test_readonly_preflight_does_not_change_device(self):
        device = Device()
        state = tool.Installer(device, Package()).preflight()
        self.assertTrue(state["readonly"])
        self.assertEqual(tool.STOCK_HASH, state["current"])
        self.assertFalse(any("remount" in command or "force-stop" in command or "restart" in command for command in device.commands))

    def test_repeat_install_preserves_profile_and_running_audio(self):
        device = Device()
        state = {"current": Package.wrapper_hash, "readonly": True, "has_stock": True}
        result = tool.Installer(device, Package()).install(state)
        self.assertIn("existing profile preserved", result)
        self.assertEqual([], device.commands)

    def test_publish_failure_rolls_back_and_finishes_overlay(self):
        device = Device(fail_publish=True)
        installer = tool.Installer(device, Package())
        with patch.object(installer, "finish_overlay") as finish:
            with self.assertRaisesRegex(RuntimeError, "injected publish failure"):
                installer.install({"current": tool.STOCK_HASH, "readonly": True, "has_stock": False})
            finish.assert_called_once()
        self.assertTrue(any(".rollback" in command for command in device.commands))
        self.assertTrue(any("rmdir /data/local/tmp/wallpanel-sm41-install-" in command for command in device.commands))

    def test_tampered_local_artifact_is_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            for name in tool.ARTIFACTS:
                (base / name).write_bytes(b"changed binary")
            (base / "SHA256SUMS").write_text("".join("a" * 64 + "  " + name + "\n" for name in tool.ARTIFACTS))
            with self.assertRaisesRegex(RuntimeError, "Artifact checksum mismatch"):
                tool.Package(base)

    def test_restore_does_not_need_local_binary_package(self):
        with patch.object(tool, "Package", side_effect=AssertionError("No local artifact access")):
            with patch.object(tool, "Device") as device, patch.object(tool, "Installer") as installer:
                installer.return_value.restore.return_value = "Restored"
                with contextlib.redirect_stdout(io.StringIO()):
                    tool.main(["--device", "explicit-device", "--restore"])
                device.assert_called_once_with("explicit-device", "adb")
                installer.return_value.preflight.assert_called_once_with(restore=True)
                installer.return_value.restore.assert_called_once()


if __name__ == "__main__":
    unittest.main()
