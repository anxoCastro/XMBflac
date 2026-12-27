# XMBflac

FLAC playback for the PSP XMB music player, as a plugin for the ARK-4 custom
firmware (PSP firmware 6.60/6.61).

FLAC files show up in *Music → Memory Stick* like any other track, with
their title, artist, album, cover art, real duration, FLAC codec label, and play with pause and seeking.

<p>
  <img src="docs/screenshots/track-list.png" alt="FLAC tracks in the XMB music list, with their covers and the FLAC icon" width="49%">
  <img src="docs/screenshots/now-playing.png" alt="A FLAC track playing, with its cover and the FLAC icon" width="49%">
</p>

## How it works

The XMB cannot decode FLAC, but it can play PCM WAV. XMBflac makes every
`X.flac` on the Memory Stick look like an `X.wav` to the XMB. Nothing on the
Memory Stick is modified: the WAV file only exists in memory.

To do this, the plugin hooks the iofilemgr functions the XMB uses to browse
and read music:

| Call | What XMBflac does |
|---|---|
| `sceIoDopen` / `sceIoDread` / `sceIoDclose` | Lists `X.flac` as `X.wav` (long and 8.3 names) with the size of the virtual WAV |
| `sceIoGetstat` | For a missing `X.wav` next to an `X.flac`: returns the FLAC's info with the virtual size |
| `sceIoOpen` | Same condition: opens `X.flac` and returns a virtual file |
| `sceIoRead` / `sceIoLseek` / `sceIoClose` | For virtual files: serves the WAV header, then the decoded audio |

The size and the WAV header are computed from the FLAC's STREAMINFO block,
so the XMB shows the right duration and its progress bar, seeking and pause
work as with any WAV.

The FLAC's tags (Vorbis comments) go into the WAV header as a `LIST/INFO`
chunk, the only kind of WAV tags the XMB shows: title, artist, album, year
and genre. The XMB reads them in the system's code page; a patch
(`src/xmb_utf8.c`) makes it read as UTF-8 the ones that are valid UTF-8, so
Chinese, Japanese and other languages show correctly, and other WAV files
look as they did. If the patch cannot be applied, the tags are written in Latin-1,
with other characters replaced by an ASCII look-alike or `?`. The header
always has the same size (2 KiB, padded with a `JUNK` chunk), so listing a
folder only reads each file's STREAMINFO and never its tags.

### Cover art

The XMB only looks for cover art in MP3, MP4 and WMA files, and limits
images to 720×720. XMBflac patches its `music_browser` and
`content_browser` modules as they load:

- the image limit goes up to 1536×1536, enough for store covers;
- the folder view and the WAV track class are taught to load a cover for
  WAV tracks, as they do for MP3.

Because the XMB does not say which file it wants the folder cover of, the
cover always sits at the same place in the virtual WAV, in a 2.5 MiB slot
inside a `JUNK` chunk: the embedded JPEG (preferably the front cover),
followed by zeros, which the XMB does not read past the image's end.

The XMB decodes covers in software, in a time that grows with the JPEG's
size: about 1.5 s for a 2.4 MB store cover, 0.15 s for a 90 KB one.
Embedding smaller covers in the FLAC files makes them load faster.

### Codec label

In *Information* (△) a FLAC track says "FLAC 16 bits 2 ch." instead of
"PCM linear …", and the track list shows a FLAC icon. The plugin keeps the
names of the FLAC files it lists in a table the patched XMB code looks up.

The icon is XMBflac's own ([`tools/flac_icon.py`](tools/flac_icon.py)):
while the XMB reads its `music_browser_plugin.rco`, the plugin serves it in
place of an image nothing uses. Nothing is written to flash0.

Each group of patches first checks that the XMB's original instructions
are the expected ones, and changes nothing otherwise. They are made for
firmware 6.60/6.61.

### Audio

The audio is decoded on the fly with [dr_flac](third_party/dr_flac) when the
XMB reads it: a byte offset in the WAV maps directly to a sample in the FLAC.
24-bit files are played as 16-bit. Decoding runs in the XMB's own thread, on
a larger kernel stack obtained with `sceKernelExtendKernelStack`.

Rules:

- A real `X.wav` always wins over `X.flac`.
- FLAC files are only listed as WAV in the folders the XMB plays music
  from, `MUSIC` and `PSP/MUSIC`, and their subfolders: other folders, and
  other plugins browsing them, see the files as they are.
- Only FLAC files the XMB can play as WAV are shown: 11.025, 22.05, 32,
  44.1 or 48 kHz, mono or stereo. Others (for example 96 kHz) stay hidden
  until resampling and downmixing are implemented.
- Calls that do not concern a FLAC file go straight to the original
  functions.

The hooks are inline (the first instructions of each function are patched),
because ARK-4's vshctrl already takes over iofilemgr's syscall table in the
VSH.

## Building

You need the [pspdev](https://github.com/pspdev/pspdev) toolchain with
`psp-config` on your `PATH`. The few ARK-4 functions the plugin needs are
declared in the repository, so no ARK-4 SDK is required.

```bash
make                    # debug build   -> build/debug/xmbflac.prx
make VARIANT=release    # release build -> build/release/xmbflac.prx
make dist               # installable zip in build/dist/
make test               # host unit tests (no PSP toolchain needed)
```

| Variant | Logging |
|---|---|
| `debug` | Writes `xmbflac_log.txt` to the root of the device the plugin was loaded from (`ms0:`, or `ef0:` on PSP Go) |
| `release` | None: the logging code is not even compiled in |

## Installing

1. Extract the zip at the root of the Memory Stick, which puts the plugin in
   `SEPLUGINS/xmbflac.prx`.
2. Add this line to `SEPLUGINS/PLUGINS.TXT` (use `ef0:` instead of `ms0:` for
   the internal storage of a PSP Go):

   ```
   vsh, ms0:/SEPLUGINS/xmbflac.prx, on
   ```

3. Restart the PSP.

## Source layout

| File | Purpose |
|---|---|
| `src/main.c` | Module entry points |
| `src/io_hooks.c` | The iofilemgr hooks |
| `src/vfile.c` | Virtual WAV files (open files, read, seek) |
| `src/flac_decoder.c` | Decodes FLAC to the WAV's 16-bit PCM (wraps dr_flac) |
| `src/drflac_config.h`, `src/drflac_impl.c` | dr_flac configuration and build |
| `src/cpu_clock.c` | Keeps the CPU fast enough while a FLAC track plays with the screen off |
| `src/kstack.c` | Runs deep code on an extended kernel stack |
| `src/mem.c` | Memory allocation for the decoder |
| `src/flac_meta.c` | Reads the FLAC STREAMINFO block and tags |
| `src/wav.c` | Virtual WAV layout and header, with the tags |
| `src/path.c` | `.flac` ↔ `.wav` name mapping |
| `src/hook.c` | Inline function hooks |
| `src/xmb_patch.c`, `src/xmb_cover.c`, `src/xmb_codec.c`, `src/xmb_utf8.c` | Checked XMB patches (covers, codec label, UTF-8 tags), applied as its modules load |
| `src/flac_names.c` | The set of FLAC names the codec label patches look up |
| `src/rco_icon.c`, `src/flac_icon_data.c` | The FLAC icon, served inside the XMB's resource file |
| `tools/flac_icon.py`, `tools/rlz.py` | Draw and compress the FLAC icon (Python 3 and Pillow) |
| `src/xmb_tramp.c`, `src/mips.h` | Trampoline code for the patches, and a small MIPS encoder |
| `src/cover.c`, `src/jpeg.c` | The cover slot: JPEG checks and layout |
| `src/log.c` | Debug logger |
| `src/sysctrl.h`, `src/sysctrl_imports.S` | The ARK-4 functions used |
| `tests/` | Host tests for the code that does not call the PSP firmware, with a small MIPS interpreter for the trampolines; the decoder tests need `ffmpeg` |
| `third_party/dr_flac/` | dr_flac 0.13.5, public domain or MIT-0 |

## License

XMBflac is free software, released under the GNU General Public License,
version 3 or (at your option) any later version. See [LICENSE](LICENSE).
