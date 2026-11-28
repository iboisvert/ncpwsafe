#!/usr/bin/env bash
# Spike: can tmux from MSYS2 or Cygwin host the native (MSVC) ncpwsafe.exe?
#
# Runs ncpwsafe.exe in a detached tmux server, the way test/e2e/tmuxdriver.py
# does on Linux, and records what tmux sees. It never fails: the findings are
# in $OUT (screen captures, exit codes) and in summary.md.
#
# Usage: tmux-windows-spike.sh BIN_DIR FIXTURES_DIR OUT_DIR
#   BIN_DIR holds ncpwsafe.exe and e2e-mkdb.exe

set -u

BIN=$1
FIXTURES=$2
OUT=$3
mkdir -p "$OUT"
SUMMARY="$OUT/summary.md"

# Native programs need Windows paths for their arguments under Cygwin
# (MSYS2 converts them itself, cygpath is harmless there)
winpath() { cygpath -w "$1"; }

NCPWSAFE="$BIN/ncpwsafe.exe"
MKDB="$BIN/e2e-mkdb.exe"
WORK=$(mktemp -d)
DB="$WORK/small.dat"
PW="$WORK/small.pw"
head -n 1 "$FIXTURES/small.pw" > "$PW"

{
    echo "## $(uname -s) $(uname -r), tmux $(tmux -V), MSYS='${MSYS:-}' CYGWIN='${CYGWIN:-}'"
    echo
} >> "$SUMMARY"

if ! "$MKDB" "$(winpath "$DB")" "$(winpath "$PW")" "$(winpath "$FIXTURES/small.tsv")"; then
    echo "- e2e-mkdb failed, nothing else ran" >> "$SUMMARY"
    exit 0
fi

# Wait up to $3 seconds for text $2 on the screen of tmux server $1
wait_for() {
    local sock=$1 text=$2 timeout=$3 start=$SECONDS
    while (( SECONDS - start < timeout )); do
        if tmux -L "$sock" capture-pane -p -t main 2>/dev/null | grep -qF -- "$text"; then
            return 0
        fi
        sleep 0.2
    done
    return 1
}

# Run one case: $1 is a name, $2 the TERM ncpwsafe gets ("" = tmux's own, screen)
run_case() {
    local name=$1 term=$2 sock="spike-$1-$$" dir="$OUT/$1" result
    mkdir -p "$dir"
    local exit_file="$WORK/$name.exit"
    local cmd
    printf -v cmd '%q --password-file %q %q' "$NCPWSAFE" "$(winpath "$PW")" "$(winpath "$DB")"
    [[ -n $term ]] && cmd="env TERM='$term' $cmd"
    cmd="$cmd; echo \$? > '$exit_file'; sleep 3"

    tmux -L "$sock" -f /dev/null start-server \; \
        set-option -g default-terminal screen \; set-option -g status off \; \
        new-session -d -s main -x 100 -y 30 sh -c "$cmd" 2> "$dir/tmux-start.err"

    if wait_for "$sock" "Banking" 20; then
        result="accounts list shown"
        tmux -L "$sock" capture-pane -p -t main > "$dir/1-open.txt"
        tmux -L "$sock" capture-pane -p -e -t main > "$dir/1-open.ansi"
        # Keys: does Down move the selection, does a resize reach the program?
        tmux -L "$sock" send-keys -t main Down
        sleep 1
        tmux -L "$sock" capture-pane -p -e -t main > "$dir/2-down.ansi"
        tmux -L "$sock" resize-window -t main -x 80 -y 24
        sleep 1
        tmux -L "$sock" capture-pane -p -t main > "$dir/3-resize.txt"
        tmux -L "$sock" send-keys -t main C-x
    else
        result="accounts list NOT shown within 20 s"
    fi
    # Whatever is on screen now, for a failure
    tmux -L "$sock" capture-pane -p -e -t main > "$dir/final.ansi" 2>&1

    local start=$SECONDS
    while [[ ! -f $exit_file ]] && (( SECONDS - start < 10 )); do sleep 0.2; done
    local code="none (still running or killed)"
    [[ -f $exit_file ]] && code=$(cat "$exit_file")
    tmux -L "$sock" kill-server 2>/dev/null

    echo "- **$name** (TERM=${term:-screen}): $result; exit code $code" >> "$SUMMARY"
}

# Type non-ASCII text into the search bar: the TUI tests that do this saw
# ncpwsafe exit on Windows. Records what is on screen and the exit code
run_non_ascii() {
    local name=non-ascii sock="spike-non-ascii-$$" dir="$OUT/non-ascii"
    mkdir -p "$dir"
    local exit_file="$WORK/$name.exit" cmd
    printf -v cmd '%q --password-file %q %q' "$NCPWSAFE" "$(winpath "$PW")" "$(winpath "$DB")"
    cmd="$cmd; echo \$? > '$exit_file'; sleep 5"
    tmux -L "$sock" -f /dev/null start-server \; \
        set-option -g default-terminal screen \; set-option -g status off \; \
        new-session -d -s main -x 100 -y 30 sh -c "$cmd"
    local result="accounts list NOT shown"
    if wait_for "$sock" "Banking" 20; then
        tmux -L "$sock" send-keys -t main /
        wait_for "$sock" "Search:" 5
        tmux -L "$sock" send-keys -t main -l -- "é"
        sleep 2
        tmux -L "$sock" capture-pane -p -t main > "$dir/1-after-e-acute.txt"
        local start=$SECONDS
        while [[ ! -f $exit_file ]] && (( SECONDS - start < 3 )); do sleep 0.2; done
        if [[ -f $exit_file ]]; then
            result="ncpwsafe EXITED after typing é, exit code $(cat "$exit_file")"
        else
            result="still running after typing é"
            tmux -L "$sock" send-keys -t main Escape C-x
        fi
    fi
    tmux -L "$sock" kill-server 2>/dev/null
    echo "- **$name**: $result" >> "$SUMMARY"
}

run_case term-screen ""
# Ask ncurses for its Windows console driver explicitly
run_case term-win32con "#win32con"
run_non_ascii

echo >> "$SUMMARY"
cat "$SUMMARY"

# The captures in the log too, escapes shown as text (^[[7m is reverse video)
for f in "$OUT"/*/*; do
    echo "----- ${f#"$OUT"/}"
    cat -v "$f"
done
exit 0
