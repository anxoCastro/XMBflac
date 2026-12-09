# Contributing to XMBflac

Thanks for your interest in XMBflac! Bug reports, tests on hardware the
maintainer doesn't have, and pull requests are all welcome.

## Reporting a bug

Open an issue and include:

- **PSP model**: 1000, 2000, 3000, Go or Street (E1000).
- **Firmware and CFW**: for example "6.61, ARK-4 4.20.69 r206" or
  "6.61, PRO-C".
- **XMBflac version**: the release you installed, or the commit you built.
- **What happens**, and what you expected instead.
- **The file**, if the problem is with a particular track: its sample rate,
  bits per sample, channels and block size (`metaflac --list --block-type=STREAMINFO`
  or `ffprobe` show them), and whether it has embedded cover art. If you can
  share the file, or a short cut of it that still shows the problem, even better.
- **The log**, if you can reproduce it with the debug build: install the
  `debug` zip from the release, reproduce the problem, and attach
  `xmbflac_log.txt` from the root of the Memory Stick (or `ef0:` on a PSP Go).

If the XMB hangs on boot, hold **R** while turning the PSP on to enter the ARK
recovery menu and disable the plugin.

## Suggesting a feature

Open an issue describing what you'd like and why. For larger changes, please
discuss them in an issue before writing the code, so we can agree on the
approach first.

## Pull requests

1. Fork the repository and create a branch from `main`, named after the
   change (`fix/...`, `feat/...`, `docs/...`).
2. Keep each pull request to one change. Small, focused PRs are much easier
   to review and test.
3. Make sure both variants build and the host tests pass:

   ```bash
   make VARIANT=debug
   make VARIANT=release
   make test
   ```

   The CI runs the same on every pull request.
4. **Test it on a real PSP** if your change touches anything that runs on the
   console, and say in the PR which model, firmware and CFW you used. If you
   couldn't test something, say so: that's fine, it just tells the reviewer
   what still needs checking.
5. Add an entry to [`CHANGELOG.md`](CHANGELOG.md) under `[Unreleased]`, in
   the right section (`Added`, `Changed`, `Fixed`, ...), and credit yourself
   with "(thanks @your-username)".
6. Open the pull request against `main`, explaining what the change does and
   why.

### Building

See [Building](README.md#building) in the README. You need the
[pspdev](https://github.com/pspdev/pspdev) toolchain; the host tests only
need a C compiler (and `ffmpeg` for the decoder tests).

### Code style

- C11 (`-std=gnu11`) with 4-space indentation, following the style of the
  surrounding code. The build uses `-Wall -Wextra -Werror`, so there must be
  no warnings.
- Comments, identifiers and commit messages in English.
- Every source file starts with the `SPDX-License-Identifier: GPL-3.0-or-later`
  line.
- Code that doesn't call the PSP firmware should have host tests in `tests/`.

### Rules specific to the plugin

- **Never write to the Memory Stick.** Caches and temporary data go in RAM.
  The only file the plugin writes is the debug build's log.
- **Never write to flash0.**
- **Check before patching.** Every patch to the XMB's code first checks that
  the original instructions are the expected ones, and changes nothing
  otherwise. The patches target firmware 6.60/6.61.
- Calls that don't concern a FLAC file must go straight to the original
  functions.

### Commit messages

A short summary line in the imperative mood ("Add ...", "Fix ...", not
"Added ..."), with no trailing period, around 50 characters. If more is
needed, leave a blank line and explain why the change was made, wrapped at
about 72 columns.

## License

XMBflac is released under the GNU General Public License, version 3 or
later. By contributing, you agree that your contributions are released under
the same license.
