"""The graphics cards Pod Programs > Display knows of, and NVIDIA DLSS for NVIDIA's only (desktop_display.py)."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import desktop_display  # noqa: E402


class Registry:
    """winreg's calls over a dict of adapter subkeys and their MatchingDeviceId."""
    HKEY_LOCAL_MACHINE = object()

    def __init__(self, adapters, readable=True):
        self.adapters, self.readable = adapters, readable

    class Key:
        def __init__(self, name):
            self.name = name

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            return False

    def OpenKey(self, parent, name):
        if parent is self.HKEY_LOCAL_MACHINE:
            if not self.readable:
                raise OSError("denied")
            return self.Key(None)
        return self.Key(name)

    def EnumKey(self, key, index):
        names = sorted(self.adapters) + ["Properties"]  # the class key also holds a subkey with no ID
        if index >= len(names):
            raise OSError("no more")
        return names[index]

    def QueryValueEx(self, key, value):
        if key.name not in self.adapters:
            raise OSError("no value")
        return self.adapters[key.name], 1


class OfferDlss(unittest.TestCase):
    def offered(self, adapters, readable=True):
        return desktop_display.offer_dlss(desktop_display.gpu_ids(Registry(adapters, readable)))

    def test_nvidia(self):
        self.assertTrue(self.offered({"0000": r"pci\ven_10de&dev_2684&subsys_16f310de"}))

    def test_amd_only(self):
        self.assertFalse(self.offered({"0000": r"pci\ven_1002&dev_73ff"}))

    def test_intel_only(self):
        self.assertFalse(self.offered({"0000": r"pci\ven_8086&dev_56a0"}))

    def test_laptop_with_both(self):
        self.assertTrue(self.offered({"0000": r"pci\ven_1002&dev_15bf", "0001": r"pci\ven_10de&dev_28e0"}))

    def test_unreadable_keeps_it(self):
        self.assertIsNone(desktop_display.gpu_ids(Registry({}, readable=False)))
        self.assertTrue(self.offered({}, readable=False))


class GameGpu(unittest.TestCase):
    """The GPU in the log of the game's latest start."""
    def read(self, renderer, vendor):
        with tempfile.TemporaryDirectory() as tmp:
            log = Path(tmp)/"player.log"
            log.write_text(f"Initialize engine version: 2019.4.29f1\nGfxDevice: creating device client; threaded=1\n"
                           f"Renderer: {renderer}\nVendor:   {vendor}\nVersion:  4.6\n")
            return desktop_display.game_gpu(log)

    def test_vendor_and_name(self):
        self.assertEqual(self.read("NVIDIA GeForce RTX 4090/PCIe/SSE2", "NVIDIA Corporation"),
                         ("NVIDIA Corporation", "NVIDIA GeForce RTX 4090"))
        self.assertEqual(self.read("AMD  Radeon RX 7800 XT", "ATI Technologies Inc."),
                         ("ATI Technologies Inc.", "AMD Radeon RX 7800 XT"))
        self.assertEqual(self.read("AMD Custom GPU 0405 (radeonsi, vangogh, ACO, DRM 3.65)", "AMD"),
                         ("AMD", "AMD Custom GPU 0405"))

    def test_software_rendering_says_nothing_about_the_gpu(self):
        self.assertIsNone(self.read("llvmpipe (LLVM 20.1.2, 256 bits)", "Mesa"))

    def test_before_the_first_start(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertIsNone(desktop_display.game_gpu(Path(tmp)/"player.log"))
            (Path(tmp)/"player.log").write_text("Initialize engine version: 2019.4.29f1\n")
            self.assertIsNone(desktop_display.game_gpu(Path(tmp)/"player.log"))


@unittest.skipIf(sys.platform == "win32", "Windows allows no colons in file names")
class LinuxCards(unittest.TestCase):
    IDS = """# PCI IDs
1002  Advanced Micro Devices, Inc. [AMD/ATI]
\t164e  Raphael
\t747e  Navi 32 [Radeon RX 7700 XT / 7800 XT]
\t\t1002 0e44  Radeon RX 7800 XT
10de  NVIDIA Corporation
\t164e  not this one
\t2684  AD102 [GeForce RTX 4090]
"""

    def cards(self, *devices, names=IDS):
        """DEVICES: (PCI address, vendor, device, driver), each with a render node as the kernel lays them out."""
        with tempfile.TemporaryDirectory() as tmp:
            system = Path(tmp).resolve()
            (system/"sys/class/drm").mkdir(parents=True)
            for index, (address, vendor, device, driver) in enumerate(devices):
                pci, module = system/"sys/devices/pci0000:00"/address, system/"sys/bus/pci/drivers"/driver
                pci.mkdir(parents=True)
                module.mkdir(parents=True, exist_ok=True)
                (pci/"vendor").write_text(f"0x{vendor}\n")
                (pci/"device").write_text(f"0x{device}\n")
                node = system/f"sys/class/drm/renderD{128 + index}"
                node.mkdir()
                (pci/"driver").symlink_to(module)
                (node/"device").symlink_to(pci)
                if driver == "nvidia":
                    about = system/"proc/driver/nvidia/gpus"/address
                    about.mkdir(parents=True)
                    (about/"information").write_text("Model: \t\t NVIDIA GeForce RTX 4090 D\nIRQ:   \t\t 184\n")
            if names:
                (system/"usr/share/misc").mkdir(parents=True)
                (system/"usr/share/misc/pci.ids").write_text(names)
            return desktop_display.linux_cards(system)

    def test_names_and_drivers(self):
        self.assertEqual(self.cards(("0000:01:00.0", "10de", "2684", "nvidia"), ("0000:0f:00.0", "1002", "164e", "amdgpu"),
                                    ("0000:03:00.0", "1002", "747e", "amdgpu")),
                         [("1002:747e", "AMD Radeon RX 7700 XT / 7800 XT", False), ("1002:164e", "AMD Raphael", False),
                          ("10de:2684", "NVIDIA GeForce RTX 4090 D", True)])

    def test_nouveau_has_no_dlss(self):
        self.assertEqual(self.cards(("0000:01:00.0", "10de", "2684", "nouveau")), [("10de:2684", "NVIDIA GeForce RTX 4090", False)])

    def test_without_a_list_of_names(self):
        self.assertEqual(self.cards(("0000:00:02.0", "8086", "46a6", "i915"), names=None), [("8086:46a6", "Intel (8086:46a6)", False)])

    def test_no_card(self):
        self.assertEqual(self.cards(), [])


@unittest.skipUnless(sys.platform == "win32", "asks Windows")
class WindowsCards(unittest.TestCase):
    def test_this_computer(self):
        for card in desktop_display.windows_cards():
            self.assertRegex(card.id, r"^[0-9a-f]{4}:[0-9a-f]{4}$")
            self.assertTrue(card.name)
            self.assertEqual(card.dlss, card.id.startswith("10de:"))


if __name__ == "__main__":
    unittest.main()
