"""CLI: the Windows file properties of ncpwsafe.exe (src/ncpwsafe.rc.in), as Explorer shows them."""
import ctypes
import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import e2elib  # noqa: E402

VS_FIXEDFILEINFO_SIGNATURE = 0xFEEF04BD
VFT_APP = 1


class VersionInfo:
    """The version resource of an executable, read with the Windows version API."""

    def __init__(self, path):
        from ctypes import wintypes
        self._api = ctypes.WinDLL("version", use_last_error=True)
        self._api.GetFileVersionInfoSizeW.argtypes = [wintypes.LPCWSTR, ctypes.POINTER(wintypes.DWORD)]
        self._api.GetFileVersionInfoSizeW.restype = wintypes.DWORD
        self._api.GetFileVersionInfoW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                                  ctypes.c_void_p]
        self._api.GetFileVersionInfoW.restype = wintypes.BOOL
        self._api.VerQueryValueW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR,
                                             ctypes.POINTER(ctypes.c_void_p),
                                             ctypes.POINTER(wintypes.UINT)]
        self._api.VerQueryValueW.restype = wintypes.BOOL
        size = self._api.GetFileVersionInfoSizeW(str(path), None)
        if not size:
            raise AssertionError(f"{path} has no version resource (error {ctypes.get_last_error()})")
        self._buf = ctypes.create_string_buffer(size)
        if not self._api.GetFileVersionInfoW(str(path), 0, size, self._buf):
            raise AssertionError(f"Can't read the version resource of {path}")

    def _query(self, block):
        from ctypes import wintypes
        ptr = ctypes.c_void_p()
        length = wintypes.UINT()
        if not self._api.VerQueryValueW(self._buf, block, ctypes.byref(ptr), ctypes.byref(length)):
            return None, 0
        return ptr, length.value

    def fixed(self):
        """VS_FIXEDFILEINFO as a list of its 13 DWORDs."""
        ptr, length = self._query("\\")
        assert ptr and length >= 13 * 4, "no VS_FIXEDFILEINFO"
        return list(ctypes.cast(ptr, ctypes.POINTER(ctypes.c_uint32 * 13)).contents)

    def string(self, name, lang="040904B0"):
        ptr, length = self._query(f"\\StringFileInfo\\{lang}\\{name}")
        if not ptr:
            return None
        # The length counts the terminating null
        return ctypes.wstring_at(ptr.value, max(length - 1, 0))


@unittest.skipUnless(e2elib.IS_WINDOWS, "Windows executables only")
class WindowsFilePropertiesTest(e2elib.E2ETestCase):

    def setUp(self):
        super().setUp()
        self.info = VersionInfo(e2elib.NCPWSAFE)

    def test_version_numbers(self):
        fixed = self.info.fixed()
        self.assertEqual(fixed[0], VS_FIXEDFILEINFO_SIGNATURE)
        major, minor, patch = (int(n) for n in e2elib.VERSION.split("."))
        # dwFileVersionMS/LS, dwProductVersionMS/LS: major.minor.patch.0
        for ms, ls in ((fixed[2], fixed[3]), (fixed[4], fixed[5])):
            self.assertEqual((ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF), (major, minor, patch, 0))
        self.assertEqual(fixed[9], VFT_APP)  # dwFileType

    def test_strings(self):
        self.assertEqual(self.info.string("ProductName"), "ncpwsafe")
        self.assertEqual(self.info.string("ProductVersion"), e2elib.VERSION)
        self.assertEqual(self.info.string("FileVersion"), e2elib.VERSION)
        self.assertEqual(self.info.string("OriginalFilename"), "ncpwsafe.exe")
        self.assertEqual(self.info.string("InternalName"), "ncpwsafe")
        self.assertTrue(self.info.string("FileDescription"))
        self.assertEqual(self.info.string("Comments"), "https://github.com/iboisvert/ncpwsafe")

    def test_copyright(self):
        # NCPWSAFE_AUTHOR and NCPWSAFE_COPYRIGHT in CMakeLists.txt, passed on by CTest
        author = os.environ.get("NCPWSAFE_AUTHOR")
        copyright_ = os.environ.get("NCPWSAFE_COPYRIGHT")
        self.assertTrue(author and copyright_, "run the tests with ctest")
        self.assertEqual(self.info.string("LegalCopyright"), copyright_)
        self.assertEqual(self.info.string("CompanyName"), author)


if __name__ == "__main__":
    e2elib.main()
