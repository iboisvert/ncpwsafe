# Release process

A release is made by pushing a version tag. The `Release` workflow
([`.github/workflows/release.yml`](../.github/workflows/release.yml)) builds, tests and packages
ncpwsafe for Linux and Windows, and creates a **draft** GitHub release. The draft is then edited and
published. Planned changes to the process are in [`dev-plan.md`](dev-plan.md) §5.

## Steps

1. **[Prepare](#1-prepare).** On a branch from an up-to-date `main`, set the version in `project()`
   in `CMakeLists.txt`, update the man page (and the README screenshots if the UI changed), and
   merge the pull request.
2. **[Try it](#2-try-it-optional)** (optional). Run the `Release` workflow by hand with `dry-run`: it
   builds, tests and packages, but creates no release.
3. **[Tag](#3-tag).** Check CI on the merged commit, then push `vX.Y.Z`, the version from step 1.
   *The maintainer approves this.*
4. **[Wait](#4-wait-for-the-workflow)** for the workflow to finish and create the draft release, with
   both packages and `SHA256SUMS`.
5. **[Check the packages](#5-check-the-packages).** Download them, verify the checksums, and run
   them. *The maintainer opens a database, copies a password and reads the man page.*
6. **[Write the release notes](#6-release-notes)** in the draft: fill in the changes since the last
   release.
7. **[Publish](#7-publish)** the draft. *The maintainer approves this.*

If something goes wrong before publishing, delete the draft and the tag, fix the problem, and start
again from step 3. See [If something goes wrong](#if-something-goes-wrong).

## Details

Each step below has a command and a check that it worked, so a person or an agent can follow it.

- Steps marked **STOP** need the maintainer's approval: an agent must not go past them without it.
- Replace `X.Y.Z` with the version.
- Run the commands from the repository root, with `gh` signed in.
- Each command block stands on its own, so it can run in a fresh shell.

### 1. Prepare

- [ ] Start a branch from an up-to-date `main`.
  ```sh
  git switch main && git pull --ff-only && git status --porcelain && git switch -c release-X.Y.Z
  ```
  Check: `git status` prints nothing before the branch is created. If it prints files, commit or
  stash them first.
- [ ] Set the version: change `VERSION` in `project()` in `CMakeLists.txt` to `X.Y.Z`. `--version`,
  the man page, the package names and the Windows file properties and manifest all take it from
  there. If the year has changed since the last release, update it in `NCPWSAFE_COPYRIGHT` in
  `CMakeLists.txt` too.
  ```sh
  cmake -DPRINT_VERSION=ON -P cmake/CheckReleaseVersion.cmake
  ```
  Check: prints `X.Y.Z`.
- [ ] Update the man page (`man/ncpwsafe.1.in`) for every option, key, preference, environment
  variable and exit status that changed since the last release.
- [ ] Retake the README screenshots if the UI changed: run the `Screenshots` workflow on the branch,
  `gh workflow run screenshots.yml --ref <branch> -f commit=true`, which takes the Linux and Windows
  screenshots and commits them; or `python3 docs/images/make-screenshots.py` on each platform
  (needs tmux, Chrome or Chromium and ImageMagick).
- [ ] Commit, push the branch, open a pull request, and merge it once CI passes.

### 2. Try it (optional)

Recommended for the first release and after changing the workflow.

- [ ] Run the workflow on `main` without releasing. `dry-run` is on by default: it builds, tests and
  packages, and creates no release.
  ```sh
  git switch main && git pull --ff-only
  gh workflow run release.yml --ref main -f dry-run=true
  # Wait for the run to be listed, then watch it
  sha=$(git rev-parse HEAD)
  until id=$(gh run list --workflow=release.yml --event=workflow_dispatch --commit="$sha" \
      --limit=1 --json databaseId --jq '.[].databaseId') && [ -n "$id" ]; do sleep 5; done
  gh run watch "$id" --exit-status
  ```
  Check: the last command exits 0.

### 3. Tag

- [ ] Update local `main` to the merged commit, and check its version.
  ```sh
  git switch main && git pull --ff-only && cmake -DPRINT_VERSION=ON -P cmake/CheckReleaseVersion.cmake
  ```
  Check: prints `X.Y.Z`.
- [ ] Check that CI passed on that commit.
  ```sh
  gh run list --workflow=build.yml --commit="$(git rev-parse HEAD)" --json conclusion --jq '.[].conclusion'
  ```
  Check: prints `success`. If it prints nothing, CI hasn't finished: wait and run it again.
- [ ] **STOP: the maintainer approves the release.** A pushed tag starts the release and is public.
- [ ] Tag the commit and push the tag. The tag must be `v` followed by the version.
  ```sh
  git tag vX.Y.Z && git push origin vX.Y.Z
  ```

### 4. Wait for the workflow

- [ ] Watch the run for the tag.
  ```sh
  sha=$(git rev-parse vX.Y.Z)
  until id=$(gh run list --workflow=release.yml --event=push --commit="$sha" \
      --limit=1 --json databaseId --jq '.[].databaseId') && [ -n "$id" ]; do sleep 5; done
  gh run watch "$id" --exit-status
  ```
  Check: the last command exits 0. If it fails, read the logs with `gh run view "$id" --log-failed`,
  then follow [If something goes wrong](#if-something-goes-wrong).
- [ ] Check that the draft exists and has three files.
  ```sh
  gh release view vX.Y.Z --json isDraft,assets --jq '.isDraft, (.assets[].name)'
  ```
  Check: prints `true`, then `ncpwsafe-X.Y.Z-linux-x86_64.tar.gz`, `ncpwsafe-X.Y.Z-windows-x64.zip`
  and `SHA256SUMS`.

### 5. Check the packages

- [ ] Download the packages into an empty directory, and verify the checksums.
  ```sh
  dir=/tmp/ncpwsafe-vX.Y.Z && rm -rf "$dir" && mkdir "$dir"
  gh release download vX.Y.Z --dir "$dir" && (cd "$dir" && sha256sum -c SHA256SUMS)
  ```
  Check: every file says `OK`.
- [ ] Run the Linux executable.
  ```sh
  cd /tmp/ncpwsafe-vX.Y.Z && tar xzf ncpwsafe-X.Y.Z-linux-x86_64.tar.gz \
    && ncpwsafe/bin/ncpwsafe --version && ncpwsafe/bin/ncpwsafe --generate-password --password-count=3
  ```
  Check: the version output includes `X.Y.Z`, and three passwords are printed.
- [ ] **STOP: the maintainer checks the packages by hand** on Linux and Windows: open a database, copy
  a password to the clipboard, and read the man page (`man -l ncpwsafe/share/man/man1/ncpwsafe.1`
  on Linux, `ncpwsafe.1.html` on Windows). These need a real terminal, display and clipboard.

### 6. Release notes

- [ ] Save the draft's notes to a file. They came from
  [`.github/release-notes.md`](../.github/release-notes.md), with the version and the minimum glibc
  version filled in.
  ```sh
  gh release view vX.Y.Z --json body --jq .body > notes.md
  ```
- [ ] Edit `notes.md`:
  - Replace the `- ...` under *Changes* with the changes since the last release:
    `git log --oneline vPREVIOUS..vX.Y.Z` (for the first release, `git log --oneline vX.Y.Z`).
  - Before 1.0, a minor version may change behaviour or the database format: say so if this one
    does.
  - Delete the template comments and anything that doesn't apply.
- [ ] Update the draft with the edited notes.
  ```sh
  gh release edit vX.Y.Z --notes-file notes.md && gh release view vX.Y.Z --json body --jq .body
  ```
  Check: the notes printed have no `...`, `VERSION` or `<!--` left.

### 7. Publish

- [ ] **STOP: the maintainer reads the draft and approves it.** Publishing is public and notifies
  watchers.
- [ ] Publish the draft.
  ```sh
  gh release edit vX.Y.Z --draft=false && gh release view vX.Y.Z --json isDraft --jq .isDraft
  ```
  Check: prints `false`.

## If something goes wrong

**STOP: the maintainer approves each undo.** It deletes the draft and the tag on GitHub.

Before the release is published:

1. Delete the draft and the tag.
   ```sh
   gh release delete vX.Y.Z --yes          # the draft, if one was created
   git push origin :refs/tags/vX.Y.Z       # the tag on GitHub
   git tag -d vX.Y.Z                       # the local tag
   ```
2. Fix the problem on `main`, through a pull request as in step 1.
3. Start again from [step 3](#3-tag).

Never move or delete the tag of a *published* release: make a new version instead.

## What the workflow does

| Job | What it does |
|---|---|
| `check` | Fails unless the tag is `v` plus the version in `CMakeLists.txt` (`cmake/CheckReleaseVersion.cmake`). Outputs the version, and renders the man page to HTML for the Windows package. |
| `linux` | On Ubuntu 22.04, the oldest supported glibc. Builds the `x64-linux-gcc-static-release` preset and runs all the tests. Fails if the executable links any shared library other than glibc, and records the minimum glibc version it needs. Packages a `.tar.gz` (`cmake/MakePackage.cmake`), then smoke-tests it on Debian 12, Fedora, Arch and Ubuntu 24.04. |
| `windows` | Builds the `x64-windows-msvc-release` preset with vcpkg (binary cache) and runs all the tests. Fails if the executable needs the Visual C++ runtime DLLs. Packages a `.zip` with the man page as HTML, and smoke-tests it. On failure it uploads the vcpkg logs. |
| `publish` | The only job with write access to the repository. Writes `SHA256SUMS` and the release notes, and creates the draft release with `gh release create --draft --verify-tag`. |

A failure in any build job stops the release: `publish` needs all of them. The workflow runs on a
push of a `v*` tag, and by hand; a release is only ever created from a tag.

## What a release contains

| File | For |
|---|---|
| `ncpwsafe-X.Y.Z-linux-x86_64.tar.gz` | Linux on x86-64, glibc 2.35 or newer. Every other library is linked in. `bin/ncpwsafe` and the man page under `share/man/man1`. |
| `ncpwsafe-X.Y.Z-windows-x64.zip` | Windows 10 or later, 64-bit, with the C runtime linked in. `ncpwsafe.exe` and `ncpwsafe.1.html`. |
| `SHA256SUMS` | The SHA-256 checksum of each file. |

Each package has a `THIRD-PARTY-LICENSES` file. The Windows executable isn't signed, so SmartScreen
may warn the first time it runs.

## Notes

- A release can be rebuilt from its tag: `libpwsafe` and `libconfini` are pinned by commit hash in
  `cmake/ResolveDependencies.cmake`. Updating either is a deliberate change to that hash.
- `release.yml` and `build.yml` share the vcpkg cache steps and the preset names: keep them in step,
  and try a change to either with a dry run (step 2) before tagging.
- The notes template's placeholders `VERSION` and `GLIBC_VERSION` are replaced by the `publish` job.
