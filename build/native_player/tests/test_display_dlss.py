"""Pod Programs > Display offers NVIDIA DLSS only where an NVIDIA GPU is installed (desktop_display.py)."""
from pathlib import Path
import sys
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


if __name__ == "__main__":
    unittest.main()
