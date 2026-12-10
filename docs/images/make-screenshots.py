#!/usr/bin/env python3
"""Take the README screenshots (docs/images/<platform>/*.png) again, e.g. after a UI change.

    python3 docs/images/make-screenshots.py [--build build/PRESET] [--out DIR]

Opens the made-up database of test/e2e/fixtures/screenshot.tsv in ncpwsafe inside a
private tmux server (as the TUI tests do, see test/e2e/tmuxdriver.py), sized 100x30,
with the default theme in colour, and saves, in docs/images/linux on Linux and
docs/images/windows on Windows:

  accounts-list.png  The accounts list: groups, one collapsed, an account selected
  edit-account.png   The account details dialog over the list, the password masked
                     and notes of more than one line

Each screen is captured with its colours (tmux capture-pane -e), written as HTML
and rendered to PNG by headless Chrome or Chromium (or Edge on Windows), then cropped
and compressed with ImageMagick. The terminal is drawn as the platform's usual one:
the Tango colours and DejaVu Sans Mono on Linux, Windows Terminal's Campbell colours
and Cascadia Mono (or Consolas) on Windows.

Needs Python 3.10 or later, a build with the tests (e2e-mkdb and ncpwsafe), tmux (on Windows, MSYS2's tmux,
as for the TUI tests), Chrome or Chromium, ImageMagick, and the platform's font (another
monospace font is used without it). The Screenshots workflow
(.github/workflows/screenshots.yml) takes them on both platforms.
Never point it at a real database.
"""

import argparse
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
# No __pycache__ in the source tree, as for the tests (PYTHONDONTWRITEBYTECODE)
sys.dont_write_bytecode = True
sys.path.insert(0, str(REPO / "test" / "e2e"))
from tmuxdriver import TmuxApp  # noqa: E402

IS_WINDOWS = sys.platform == "win32"
PLATFORM = "windows" if IS_WINDOWS else "linux"
EXE = ".exe" if IS_WINDOWS else ""

FIXTURE = REPO / "test" / "e2e" / "fixtures" / "screenshot.tsv"
PASSWORD = (REPO / "test" / "e2e" / "fixtures" / "small.pw").read_text(encoding="utf-8").splitlines()[0]
COLS, ROWS = 100, 30

# The terminal's colours, on a dark background: the 8 basic colours, then their bright
# versions. ncurses' Windows console driver draws bold as the bright colours
if IS_WINDOWS:
    # Windows Terminal's default scheme, Campbell
    DEFAULT_FG, DEFAULT_BG = "#cccccc", "#0c0c0c"
    PALETTE = ["#0c0c0c", "#c50f1f", "#13a10e", "#c19c00", "#0037da", "#881798", "#3a96dd", "#cccccc",
               "#767676", "#e74856", "#16c60c", "#f9f1a5", "#3b78ff", "#b4009e", "#61d6d6", "#f2f2f2"]
    FONT = '"Cascadia Mono", Consolas, monospace'
else:
    # Tango, the GNOME Terminal scheme
    DEFAULT_FG, DEFAULT_BG = "#d3d7cf", "#1e1e1e"
    PALETTE = ["#2e3436", "#cc0000", "#4e9a06", "#c4a000", "#3465a4", "#75507b", "#06989a", "#d3d7cf",
               "#555753", "#ef2929", "#8ae234", "#fce94f", "#729fcf", "#ad7fa8", "#34e2e2", "#eeeeec"]
    FONT = '"DejaVu Sans Mono", "Liberation Mono", monospace'
# Around the terminal, cropped away afterwards; a colour the screen never uses
PAGE_BG = "#ff00ff"

SGR = re.compile(r"\x1b\[([0-9;:]*)m")
OTHER_ESC = re.compile(r"\x1b[^\[]|\x1b\[[0-9;?]*[A-Za-ln-z]|[\x0e\x0f]")


def mix(a, b, t):
    """The colour t of the way from a to b, as #rrggbb."""
    ca = [int(a[i:i + 2], 16) for i in (1, 3, 5)]
    cb = [int(b[i:i + 2], 16) for i in (1, 3, 5)]
    return "#" + "".join(f"{round(x + (y - x) * t):02x}" for x, y in zip(ca, cb))


class Style:
    def __init__(self):
        self.reset()

    def reset(self):
        self.fg = self.bg = None
        self.bold = self.dim = self.reverse = self.underline = False

    def apply(self, params):
        codes = []
        for group in params.split(";"):
            if ":" in group:
                # 38:2:[colour space]:r:g:b or 38:5:n, as one parameter. Leave out the colour
                # space id of direct colour, so that r, g and b follow 38:2 as with semicolons
                sub = [int(c) if c else 0 for c in group.split(":")]
                if len(sub) >= 6 and sub[1] == 2:
                    sub = sub[:2] + sub[3:6]
                codes += sub
            elif group:
                codes.append(int(group))
        codes = codes or [0]
        i = 0
        while i < len(codes):
            c = codes[i]
            if c == 0:
                self.reset()
            elif c == 1:
                self.bold = True
            elif c == 2:
                self.dim = True
            elif c == 4:
                self.underline = True
            elif c == 7:
                self.reverse = True
            elif c == 22:
                self.bold = self.dim = False
            elif c == 24:
                self.underline = False
            elif c == 27:
                self.reverse = False
            elif 30 <= c <= 37:
                self.fg = PALETTE[c - 30]
            elif 90 <= c <= 97:
                self.fg = PALETTE[c - 90 + 8]
            elif c == 39:
                self.fg = None
            elif 40 <= c <= 47:
                self.bg = PALETTE[c - 40]
            elif 100 <= c <= 107:
                self.bg = PALETTE[c - 100 + 8]
            elif c == 49:
                self.bg = None
            elif c in (38, 48) and i + 2 < len(codes) and codes[i + 1] == 5:
                # 256 colours: only the basic 8 and their bright versions are used (see Theme),
                # map the rest to them
                n = codes[i + 2]
                self.set_colour(c, PALETTE[n] if n < 16 else PALETTE[n % 8])
                i += 2
            elif c in (38, 48) and i + 4 < len(codes) and codes[i + 1] == 2:
                # Direct colour, which the pseudo console on Windows may send
                self.set_colour(c, "#" + "".join(f"{v & 0xff:02x}" for v in codes[i + 2:i + 5]))
                i += 4
            i += 1

    def set_colour(self, code, colour):
        if code == 38:
            self.fg = colour
        else:
            self.bg = colour

    def css(self):
        fg, bg = self.fg or DEFAULT_FG, self.bg or DEFAULT_BG
        if self.reverse:
            fg, bg = bg, fg
        if self.dim:
            fg = mix(fg, bg, 0.45)
        css = []
        if fg != DEFAULT_FG:
            css.append(f"color:{fg}")
        if bg != DEFAULT_BG:
            css.append(f"background:{bg}")
        if self.bold:
            css.append("font-weight:bold")
        if self.underline:
            css.append("text-decoration:underline")
        return ";".join(css)


def screen_to_html(capture):
    """The output of tmux capture-pane -e as an HTML page showing the terminal."""
    style = Style()
    rows = []
    for line in (capture.split("\n") + [""] * ROWS)[:ROWS]:
        line = OTHER_ESC.sub("", line)
        cells = []  # (text, css) runs
        pos = 0
        for m in list(SGR.finditer(line)) + [None]:
            text = line[pos:m.start()] if m else line[pos:]
            if text:
                cells.append((text, style.css()))
            if m:
                style.apply(m.group(1))
                pos = m.end()
        # Pad to the terminal's width, in the style the line ended with
        width = sum(len(t) for t, _ in cells)
        if width < COLS:
            cells.append((" " * (COLS - width), Style().css()))
        rows.append("".join(f'<span style="{css}">{html.escape(t)}</span>' if css else html.escape(t)
                            for t, css in cells))
        style.reset()
    body = "\n".join(rows)
    return f"""<!DOCTYPE html>
<html><head><meta charset="utf-8"><style>
body {{ margin: 0; background: {PAGE_BG}; }}
pre {{ display: inline-block; margin: 0; padding: 10px 12px; background: {DEFAULT_BG}; color: {DEFAULT_FG};
       font-family: {FONT}; font-size: 15px; line-height: normal; }}
</style></head><body><pre>{body}</pre></body></html>
"""


def find_program(*names, paths=()):
    """The first of the programs on the PATH, or else the first of the paths that exists."""
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    for path in paths:
        if Path(path).is_file():
            return str(path)
    sys.exit(f"Needs one of: {', '.join(names)}")


def find_browser():
    paths = []
    if IS_WINDOWS:
        # Chrome and Edge aren't on the PATH on Windows. Edge, which every Windows has,
        # renders the page as Chrome does
        for root in (os.environ.get("ProgramFiles"), os.environ.get("ProgramFiles(x86)"),
                     os.environ.get("LOCALAPPDATA")):
            if root:
                paths.append(Path(root) / "Google" / "Chrome" / "Application" / "chrome.exe")
        for root in (os.environ.get("ProgramFiles(x86)"), os.environ.get("ProgramFiles")):
            if root:
                paths.append(Path(root) / "Microsoft" / "Edge" / "Application" / "msedge.exe")
    return find_program("google-chrome", "google-chrome-stable", "chromium", "chromium-browser", "chrome",
                        paths=paths)


def render(page, png, tmp):
    """Render an HTML page to a cropped, compressed PNG."""
    chrome = find_browser()
    # Not convert on Windows, where convert.exe is the system's FAT to NTFS converter
    magick = find_program("magick") if IS_WINDOWS else shutil.which("magick") or find_program("convert")
    page_file = tmp / (png.stem + ".html")
    page_file.write_text(page, encoding="utf-8")
    raw = tmp / (png.stem + "-raw.png")
    # A profile of its own, so the user's browser profile isn't touched
    subprocess.run([chrome, "--headless=new", "--disable-gpu", "--hide-scrollbars",
                    f"--user-data-dir={tmp / 'chrome-profile'}", "--force-device-scale-factor=1",
                    "--window-size=1400,1000", f"--screenshot={raw}", page_file.as_uri()],
                   check=True, capture_output=True)
    # Crop the page background around the terminal, drop metadata, compress
    subprocess.run([magick, str(raw), "-fuzz", "1%", "-trim", "+repage", "-strip",
                    "-define", "png:compression-level=9", "-define", "png:compression-filter=5",
                    str(png)], check=True)
    shown = png.relative_to(REPO) if png.is_relative_to(REPO) else png
    print(f"Wrote {shown} ({png.stat().st_size // 1024} KiB)")


def select_heading(app, group):
    """Move the selection down to a group heading."""
    for _ in range(ROWS * 2):
        if app.highlighted() == [group]:
            return
        app.send("Down")
        app.wait_until(lambda: app.highlighted(), "a selection")
    sys.exit(f"Group heading {group} not found")


def select_account(app, title):
    app.send("/")
    app.wait_for("Search:")
    app.type(title)
    app.send("Enter")
    app.wait_gone("Search:")
    app.wait_highlighted(title)


def build_programs(build):
    """The paths of ncpwsafe and e2e-mkdb in the build directory `build`."""
    return build / "bin" / f"ncpwsafe{EXE}", build / "test" / "e2e" / f"e2e-mkdb{EXE}"


def find_build():
    """The preset's build directory, under build/, that was built last with ncpwsafe and e2e-mkdb."""
    builds = [d for d in (REPO / "build").glob("*") if all(p.exists() for p in build_programs(d))]
    if not builds:
        sys.exit(f"No build with ncpwsafe and e2e-mkdb under {REPO / 'build'}: build a preset first, "
                 "with the tests (BUILD_TESTING), or give its directory with --build")
    return max(builds, key=lambda d: build_programs(d)[0].stat().st_mtime)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--build", type=Path,
                        help="the build directory (default: the one under build/ built last)")
    parser.add_argument("--out", type=Path, default=REPO / "docs" / "images" / PLATFORM,
                        help=f"where to write the PNGs (default docs/images/{PLATFORM})")
    args = parser.parse_args()
    args.build = args.build.resolve() if args.build else find_build()
    args.out = args.out.resolve()
    print(f"Using the build in {args.build}")
    ncpwsafe, mkdb = build_programs(args.build)
    for path in (ncpwsafe, mkdb):
        if not path.exists():
            sys.exit(f"{path} not found: build first, with the tests (BUILD_TESTING)")
    # On Windows, MSYS2's tmux, which hosts the native ncpwsafe.exe (see tmuxdriver)
    tmux = find_program("tmux", paths=[r"C:\msys64\usr\bin\tmux.exe"] if IS_WINDOWS else [])
    args.out.mkdir(parents=True, exist_ok=True)

    # Under a short directory on Windows, as for the TUI tests (see e2elib), so that
    # MSYS2's tools get short paths without spaces
    tmp_root = Path(Path(tempfile.gettempdir()).anchor) / "ncpwsafe-screenshots" if IS_WINDOWS else None
    if tmp_root:
        tmp_root.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="ncpwsafe-screenshots-", dir=tmp_root,
                                     ignore_cleanup_errors=True) as tmp_name:
        tmp = Path(tmp_name).resolve()
        # A home of its own: no preferences, default theme; colour on
        env = {k: v for k, v in os.environ.items() if k not in ("NO_COLOR", "TMUX")}
        env.update(HOME=str(tmp), LANG="C.UTF-8", LC_ALL="C.UTF-8")
        if IS_WINDOWS:
            # ncpwsafe keeps its preferences under %APPDATA% on Windows
            appdata = tmp / "AppData" / "Roaming"
            appdata.mkdir(parents=True)
            env.update(USERPROFILE=str(tmp), APPDATA=str(appdata), LOCALAPPDATA=str(tmp / "AppData" / "Local"))
        db, pw = tmp / "accounts.dat", tmp / "accounts.pw"
        pw.write_text(PASSWORD + "\n", encoding="utf-8")
        subprocess.run([str(mkdb), str(db), str(pw), str(FIXTURE)], check=True, env=env)

        app = TmuxApp(tmux, env, tmp, tmp / "exit-code", cols=COLS, rows=ROWS)
        try:
            app.start([ncpwsafe, "--password-file", pw, db])
            app.wait_for("Enter View")

            # 1. Shopping collapsed, an account in Work selected
            select_heading(app, "Shopping")
            app.send("Left")
            app.wait_for("▸ Shopping")
            select_account(app, "Team wiki")
            render(screen_to_html(app.capture()), args.out / "accounts-list.png", tmp)

            # 2. The details of an account with notes of several lines
            select_account(app, "Chequing")
            app.send("Enter")
            app.wait_for("View Account")
            app.wait_for("Overdraft limit")
            render(screen_to_html(app.capture()), args.out / "edit-account.png", tmp)
        finally:
            app.close()


if __name__ == "__main__":
    if IS_WINDOWS and not sys.flags.utf8_mode:
        # Read tmux's output as UTF-8, not in the ANSI code page, as the TUI tests do (-X utf8)
        sys.exit(subprocess.run([sys.executable, "-X", "utf8", *sys.argv]).returncode)
    main()
