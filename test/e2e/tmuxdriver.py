"""Drive ncpwsafe's ncurses UI inside a detached tmux server.

Each `TmuxApp` owns a private tmux server (its own `-L` socket name and an
empty config), so tests can run in parallel and never touch the user's own
tmux sessions. The program runs in a shell that writes its exit code to a
file, so tests can check how the app exited.

    app = TmuxApp(env, cwd, exit_file, cols=100, rows=30)
    app.start(["/path/to/ncpwsafe", "db.dat"])
    app.wait_for("Unlock Database")
    app.type("secret")
    app.send("Enter")
    app.wait_for("Banking")
    assert app.highlighted() == ["Router"]
    app.send("C-x")
    assert app.wait_exit() == 1

Key names are tmux's (`send-keys`): Enter, Escape, Tab, BSpace, DC, Up,
Down, Left, Right, Home, End, PPage, NPage, C-a ... C-z.

On Windows, the tmux of MSYS2 hosts the native ncpwsafe.exe: the MSYS2
runtime gives it a pseudo console (ConPTY), which turns what ncurses'
Windows console driver draws into the escape sequences tmux reads. That
driver draws reverse video by swapping the colours, so the selection comes
through as a coloured background rather than SGR 7, see `highlighted()`.
"""

import itertools
import os
import re
import shlex
import subprocess
import sys
import time

DEFAULT_TIMEOUT = 10.0
POLL_INTERVAL = 0.05
# The terminal type inside tmux. "screen" is in every ncurses install
TERM = "screen"

IS_WINDOWS = sys.platform == "win32"
# On Windows, the backgrounds that stand for reverse video: the console
# driver swaps the colours of A_REVERSE text, so the selection (cyan text in
# reverse video) has a cyan background, and the command bar keys and the
# monochrome theme's reverse video (the default white text) a white one.
# Other roles keep the default background, or use blue (the title), yellow
# (the focused field) or grey, which aren't reverse video on Linux either
_WINDOWS_REVERSE_BACKGROUNDS = {6, 14, 7, 15}

_counter = itertools.count()
_SGR = re.compile(r"\x1b\[([0-9;:]*)m")
# Other escape sequences and the SO/SI shift characters ncurses uses for
# line drawing on the "screen" terminal
_OTHER_ESC = re.compile(r"\x1b[^\[]|\x1b\[[0-9;?]*[A-Za-ln-z]|[\x0e\x0f]")
# In a UTF-8 locale ncurses draws lines with Unicode box drawing characters on
# the "screen" terminal, show them as the ACS letters it uses otherwise
_BOX_TO_ACS = str.maketrans("┌┐└┘─│├┤┬┴┼", "lkmjqxtuwvn")
# A gap of two or more spaces separates the columns of a list row
_COLUMN_GAP = re.compile(r" {2,}")
# The markers of expanded and collapsed group headings in the accounts list
_HEADING_MARKERS = ("\u25be ", "\u25b8 ")  # ▾ ▸


def _row_name(run):
    """The name in a selected list row: its first column, without a heading marker."""
    name = _COLUMN_GAP.split(run.strip())[0]
    for marker in _HEADING_MARKERS:
        if name.startswith(marker):
            return name[len(marker):]
    return name


def _sh_path(path):
    """A path for the MSYS2 shell: on Windows, with forward slashes."""
    return str(path).replace("\\", "/") if IS_WINDOWS else str(path)


class _SgrState:
    """The reverse video flag and colours that SGR escape sequences set."""

    def __init__(self):
        self.reset()

    def reset(self):
        self.reverse, self.fg, self.bg = False, None, None

    def apply(self, params):
        codes = [int(c) if c.isdigit() else 0 for c in re.split("[;:]", params)] if params else [0]
        i = 0
        while i < len(codes):
            code = codes[i]
            if code == 0:
                self.reset()
            elif code == 7:
                self.reverse = True
            elif code == 27:
                self.reverse = False
            elif 30 <= code <= 37:
                self.fg = code - 30
            elif 90 <= code <= 97:
                self.fg = code - 90 + 8
            elif code == 39:
                self.fg = None
            elif 40 <= code <= 47:
                self.bg = code - 40
            elif 100 <= code <= 107:
                self.bg = code - 100 + 8
            elif code == 49:
                self.bg = None
            elif code in (38, 48):
                # 38;5;N (256 colours) or 38;2;R;G;B (direct colour)
                if i + 2 < len(codes) and codes[i + 1] == 5:
                    if code == 38:
                        self.fg = codes[i + 2]
                    else:
                        self.bg = codes[i + 2]
                    i += 2
                elif i + 1 < len(codes) and codes[i + 1] == 2:
                    if code == 38:
                        self.fg = None
                    else:
                        self.bg = None
                    i += 4
            i += 1

    def selected(self, colour_reverse):
        if self.reverse:
            return True
        return colour_reverse and self.bg in _WINDOWS_REVERSE_BACKGROUNDS


class TimeoutError(AssertionError):
    pass


class TmuxApp:

    def __init__(self, tmux_bin, env, cwd, exit_file, cols=100, rows=30, colour_reverse=IS_WINDOWS):
        self.tmux_bin = str(tmux_bin)
        self.env = dict(env)
        # Shorten ncurses' wait after Escape so Esc is handled promptly
        self.env.setdefault("ESCDELAY", "25")
        self.env.pop("TMUX", None)  # Running inside tmux must not matter
        if IS_WINDOWS:
            # The pane runs MSYS2's sh, mv and sleep, found next to tmux
            tmux_dir = os.path.dirname(self.tmux_bin)
            self.env["PATH"] = tmux_dir + os.pathsep + self.env.get("PATH", "")
            # Pass ncpwsafe's arguments as they are, MSYS2 would otherwise
            # rewrite those that look like POSIX paths
            self.env["MSYS2_ARG_CONV_EXCL"] = "*"
            # and don't expand wildcards and braces in tmux's arguments: a format such as
            # "#{cursor_flag}" would reach tmux as "#cursor_flag"
            self.env["MSYS"] = (self.env.get("MSYS", "") + " noglob").strip()
        # Treat the backgrounds that stand for reverse video as reverse video, see highlighted()
        self.colour_reverse = colour_reverse
        self.cwd = str(cwd)
        self.exit_file = exit_file
        self.cols, self.rows = cols, rows
        self.socket = f"ncpwsafe-e2e-{os.getpid()}-{next(_counter)}"
        self.started = False

    # tmux ---------------------------------------------------------------

    def tmux(self, *args, check=True):
        # /dev/null rather than os.devnull, which is "nul" on Windows: MSYS2's tmux reads it
        proc = subprocess.run([self.tmux_bin, "-L", self.socket, "-f", "/dev/null", *args],
                              env=self.env, cwd=self.cwd, capture_output=True, text=True,
                              timeout=DEFAULT_TIMEOUT, check=False)
        if check and proc.returncode != 0:
            raise RuntimeError(f"tmux {' '.join(args)} failed: {proc.stderr.strip()}")
        return proc

    def start(self, argv):
        """Start `argv` in a new tmux session sized cols x rows."""
        cmd = " ".join(shlex.quote(str(a)) for a in [_sh_path(argv[0]), *argv[1:]])
        exit_file = shlex.quote(_sh_path(self.exit_file))
        # Write the exit code, then linger briefly so the final screen can be read
        shell = f"{cmd}; echo $? > {exit_file}.tmp && mv {exit_file}.tmp {exit_file}; sleep 2"
        self.tmux("start-server", ";",
                  "set-option", "-g", "default-terminal", TERM, ";",
                  "set-option", "-g", "status", "off", ";",
                  "new-session", "-d", "-s", "main", "-x", str(self.cols), "-y", str(self.rows),
                  "sh", "-c", shell)
        self.started = True

    def close(self):
        if self.started:
            self.tmux("kill-server", check=False)
            self.started = False

    # Input --------------------------------------------------------------

    def send(self, *keys):
        """Send tmux key names, e.g. send("C-a"), send("Down", "Enter")."""
        self.tmux("send-keys", "-t", "main", *keys)

    def type(self, text):
        """Type literal text."""
        self.tmux("send-keys", "-t", "main", "-l", "--", text)

    def resize(self, cols, rows):
        self.cols, self.rows = cols, rows
        self.tmux("resize-window", "-t", "main", "-x", str(cols), "-y", str(rows))

    # Output -------------------------------------------------------------

    def _capture(self, escapes):
        args = ["capture-pane", "-p", "-t", "main"]
        if escapes:
            args.append("-e")
        return self.tmux(*args).stdout

    def capture(self):
        """The screen as tmux shows it, with its SGR escape sequences (colours, bold, reverse video)."""
        return self._capture(True)

    def screen(self):
        """The screen as a list of lines (line drawing appears as ACS letters: lqk x mqj)."""
        lines = [_OTHER_ESC.sub("", line).translate(_BOX_TO_ACS) for line in self._capture(False).split("\n")]
        return (lines + [""] * self.rows)[:self.rows]

    def text(self):
        return "\n".join(self.screen())

    def highlighted(self, include_command_bar=False):
        """The names of the rows drawn in reverse video, i.e. the selection, one entry per run.

        A name is the first column of the run, the text before a gap of two or
        more spaces: for an account, its title without the user name; for a group
        heading, the group without the ▾/▸ marker, rule and count.

        The command bar keys on the bottom row are also reverse video, they are
        left out unless `include_command_bar`.

        With `colour_reverse` (on Windows), text on a background that stands
        for reverse video counts as reverse video too, see
        _WINDOWS_REVERSE_BACKGROUNDS.
        """
        runs = []
        lines = self._capture(True).split("\n")[:self.rows]
        if not include_command_bar:
            lines = lines[:self.rows - 1]
        for line in lines:
            line = _OTHER_ESC.sub("", line).translate(_BOX_TO_ACS)
            state, current, pos = _SgrState(), [], 0
            selected = False
            for m in _SGR.finditer(line + "\x1b[0m"):
                if selected:
                    current.append(line[pos:m.start()])
                pos = m.end()
                # The state after the whole sequence counts: "0;7" stays in reverse video
                state.apply(m.group(1))
                now_selected = state.selected(self.colour_reverse)
                if selected and not now_selected:
                    if "".join(current).strip():
                        runs.append(_row_name("".join(current)))
                    current = []
                selected = now_selected
        return runs

    def _settled(self, text, deadline):
        """On Windows, the screen once it has stopped changing, starting from `text`.

        The pseudo console passes what ncurses draws on to tmux in pieces, so
        a screen can be caught half drawn: a dialog's title before its fields.
        Tests check the rest of the screen that wait_for() returns, so on
        Windows it returns only once two captures in a row are the same."""
        if not IS_WINDOWS:
            return text
        while time.monotonic() < deadline:
            time.sleep(POLL_INTERVAL)
            now = self.text()
            if now == text:
                break
            text = now
        return text

    def wait_for(self, pattern, timeout=DEFAULT_TIMEOUT, regex=False):
        """Wait until `pattern` (text, or a regex if `regex`) is on screen. Returns the screen text."""
        deadline = time.monotonic() + timeout
        while True:
            text = self.text()
            if (re.search(pattern, text, re.M) if regex else pattern in text):
                return self._settled(text, deadline)
            if time.monotonic() > deadline:
                raise TimeoutError(f"Timed out waiting for {pattern!r}, screen is:\n{text}")
            time.sleep(POLL_INTERVAL)

    def wait_gone(self, pattern, timeout=DEFAULT_TIMEOUT):
        """Wait until `pattern` is no longer on screen."""
        deadline = time.monotonic() + timeout
        while True:
            text = self.text()
            if pattern not in text:
                return text
            if time.monotonic() > deadline:
                raise TimeoutError(f"Timed out waiting for {pattern!r} to go away, screen is:\n{text}")
            time.sleep(POLL_INTERVAL)

    def wait_until(self, predicate, what, timeout=DEFAULT_TIMEOUT):
        """Wait until predicate() is true."""
        deadline = time.monotonic() + timeout
        while not predicate():
            if time.monotonic() > deadline:
                raise TimeoutError(f"Timed out waiting for {what}, screen is:\n{self.text()}")
            time.sleep(POLL_INTERVAL)

    def wait_highlighted(self, text, timeout=DEFAULT_TIMEOUT):
        self.wait_until(lambda: text in self.highlighted(), f"{text!r} to be highlighted", timeout)

    def cursor_visible(self):
        """Whether the program shows the cursor (tmux's cursor flag, set by curs_set())."""
        return self.tmux("display-message", "-p", "-t", "main", "#{cursor_flag}").stdout.strip() == "1"

    def wait_cursor_visible(self, timeout=DEFAULT_TIMEOUT):
        self.wait_until(self.cursor_visible, "the cursor to be shown", timeout)

    def pid(self):
        """The process id of the program, or None if it isn't running.

        The program is a child of the shell started in the tmux pane.
        Linux only: it reads /proc."""
        shell_pid = self.tmux("display-message", "-p", "-t", "main", "#{pane_pid}").stdout.strip()
        try:
            with open(f"/proc/{shell_pid}/task/{shell_pid}/children") as f:
                children = f.read().split()
        except OSError:
            return None
        return int(children[0]) if children else None

    def exit_code(self):
        """The program's exit code, or None while it is running."""
        try:
            return int(self.exit_file.read_text())
        except (FileNotFoundError, ValueError):
            return None

    def wait_exit(self, timeout=DEFAULT_TIMEOUT):
        self.wait_until(lambda: self.exit_code() is not None, "the program to exit", timeout)
        return self.exit_code()
