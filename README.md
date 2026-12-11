# ncpwsafe
An ncurses terminal program that manages encrypted account password database files
that are compatible with the V1 and V2 [Password Safe](https://www.pwsafe.org/)
database formats.

Click a platform to show or hide its screenshots.

<details open>
<summary><b>Linux</b></summary>

![The accounts list of ncpwsafe in a Linux terminal: accounts under collapsible group headings (Banking, Email, Shopping collapsed, Travel, Work), each with its user name, the selected account highlighted, the database name and the selection's position in the title bar, and the keys in a command bar at the bottom](docs/images/linux/accounts-list.png)

![The account details dialog of ncpwsafe over the accounts list, in a Linux terminal: the group, title, user, URL and email fields, the password masked with bullets, and notes on three lines](docs/images/linux/edit-account.png)

</details>

<details>
<summary><b>Windows</b></summary>

![The accounts list of ncpwsafe in a Windows terminal: accounts under collapsible group headings (Banking, Email, Shopping collapsed, Travel, Work), each with its user name, the selected account highlighted, the database name and the selection's position in the title bar, and the keys in a command bar at the bottom](docs/images/windows/accounts-list.png)

![The account details dialog of ncpwsafe over the accounts list, in a Windows terminal: the group, title, user, URL and email fields, the password masked with bullets, and notes on three lines](docs/images/windows/edit-account.png)

</details>

Be sure to make a backup of your account password database 
before using this application.

On Linux, `xclip` is required to copy data to the clipboard from the CLI.
On Windows, the Windows clipboard is used directly.

## Download

Ready-to-run executables for Linux (x86-64) and Windows (64-bit) are on the
[releases page](https://github.com/iboisvert/ncpwsafe/releases), with a
`SHA256SUMS` file to check them against. The Linux executable needs only
glibc (2.35 or newer, as in Ubuntu 22.04, Debian 12 or Fedora 36), the other
libraries are linked in; the Windows executable needs Windows 10 or later and
nothing else. Each package includes the man page and `THIRD-PARTY-LICENSES`.

## Get Started

When `clang-tidy` is installed, the build runs it on ncpwsafe's own source
files with the checks in `.clang-tidy`, and prints its findings as warnings.
The existing code has findings that haven't been fixed. clang-tidy makes a
full build several times slower; configure with `-DNCPWSAFE_CLANG_TIDY=OFF`
to build without it.

### Linux

ncpwsafe builds with GCC or Clang. Its dependencies are found with
`pkg-config`, except libpwsafe and libconfini, which CMake downloads from
GitHub when it configures, so the first configure needs network access.

Requirements:
- CMake, make, pkg-config, git and GCC or Clang
- The development packages of ncurses (the wide-character libraries
  ncursesw, formw, menuw and panelw), ICU and OpenSSL
- GoogleTest, to build the tests (configure with `-DBUILD_TESTING=OFF` to
  build without them)

Then:
```
$ cmake --preset x64-linux-gcc-debug
$ cmake --build --preset x64-linux-gcc-debug
$ ./build/x64-linux-gcc-debug/bin/ncpwsafe
```
The `x64-linux-clang-*` presets build with Clang, and the `*-release` presets
make a release build. Each preset builds in its own directory under `build/`,
named after the preset, e.g. `build/x64-linux-gcc-debug`. The
`x64-linux-gcc-static-release` preset links ncurses, ICU, OpenSSL and the C++
runtime statically, so the executable needs only glibc; it is the build that
the release packages use.

### Windows

ncpwsafe builds natively on Windows with MSVC and the Windows SDK.
Dependencies are installed by [vcpkg](https://vcpkg.io) from `vcpkg.json`.
ncurses is built from the overlay port in `vcpkg/ports/ncurses`, which adds
MSVC support to the upstream vcpkg port using the ncurses Windows console
driver.

Requirements:
- Visual Studio 2022 or later, or the Build Tools for Visual Studio, with the
  "Desktop development with C++" workload (MSVC, the Windows SDK, CMake, and Ninja)
- vcpkg; the copy bundled with Visual Studio works, or set `VCPKG_ROOT`
  to a clone of https://github.com/microsoft/vcpkg

From a Developer PowerShell or Developer Command Prompt for Visual Studio (x64):
```
> cmake --preset x64-windows-msvc-debug
> cmake --build --preset x64-windows-msvc-debug
> ctest --preset x64-windows-msvc-debug
> .\build\x64-windows-msvc-debug\bin\ncpwsafe.exe
```
Use the `x64-windows-msvc-release` presets for a release build. It builds
only the release libraries of the dependencies (the overlay triplet in
`vcpkg/triplets/`). The first configure builds all dependencies from source
and takes a while. glog is only installed when configuring with `-DUSE_GLOG=ON`.

The executable is statically linked against its dependencies (and, in the
release build, the C runtime), so `ncpwsafe.exe` can be copied and run on its
own.

## Testing

Unit tests (GoogleTest) and end-to-end tests of the CLI commands and the
ncurses UI run through CTest:
```
$ cmake --preset=x64-linux-gcc-debug
$ cmake --build --preset=x64-linux-gcc-debug
$ ctest --preset=x64-linux-gcc-debug
```
The end-to-end tests need Python 3, and the UI tests also need `tmux`
(they are skipped without it). See [test/README.md](test/README.md) for
requirements, running a subset of the tests, and how the tests work.

All the tests run on Windows too. There the UI tests need MSYS2's `tmux`,
which runs ncpwsafe in a pseudo console, as Windows Terminal does. A few of
them are skipped or expected to fail on Windows (see
[test/README.md](test/README.md)), and none of them shows how the classic
console window (conhost) or a real terminal draws the screen, so check UI
changes on Windows by hand too.

# Attribution
This project contains code from StackOverflow users @Ammo Goettsch and @eerpini,
see https://stackoverflow.com/questions/9405985/linux-executing-child-process-with-piped-stdin-stdout

This project uses the ncurses libraries maintained by Thomas E. Dickey
at https://invisible-island.net/

# Copyright
Copyright (C) 2023 Ian Boisvert

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
