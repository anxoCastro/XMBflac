# Changelog

All notable changes to XMBflac are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added

- UTF-8 tags: titles, artists, albums and genres in Chinese, Japanese and
  other languages now show correctly in the XMB instead of as `?`. The XMB
  could already decode UTF-8, but read the tags of WAV files, which is how
  it sees FLAC files, in the system's encoding (thanks @Zsdhak1).

### Changed

- With the screen off, the CPU is kept at 95 MHz instead of 133 MHz while a
  FLAC track plays (#7, suggested by @NBA2K1).
- A FLAC track's Information shows the bits per sample and channels of the
  file itself (for example "FLAC 24 bits 2 ch.") instead of always 16 bits.
  Playback is still 16-bit, as the PSP's audio output is.
- The caches are flushed with the standard kernel calls instead of ARK-4's
  sctrlFlushCache, which PRO-C does not export, so the flush after
  patching code now works on every custom firmware (thanks @NBA2K1).
- Tweaked the FLAC icon so it more closely resembles the file type icons on
  the XMB (thanks @JoseVarelaP).

### Fixed

- The XMB no longer stays very slow after stopping a FLAC track just as the
  screen turns on. The plugin now adjusts the XMB's own clock requests,
  instead of changing the clock and putting it back.
- FLAC files no longer risk disappearing from the music list when other
  plugins, such as game category plugins, keep several folders open: only
  the music folders (`MUSIC` and `PSP/MUSIC`) are tracked now, and other
  folders see FLAC files as they are (#5, reported by @NBA2K1).
- The PSP no longer freezes now and then when a screen opens, such as when
  starting to play a track, while the XMB loads a large progressive JPEG
  cover: the cover could leave the XMB without memory.

## [1.0.1] - 2026-12-02

### Fixed

- Playback no longer stutters with the screen off: while a FLAC track plays,
  the CPU is kept at 133 MHz instead of dropping to 36 MHz
  ([#1](https://github.com/anxoCastro/XMBflac/issues/1)).

## [1.0.0] - 2026-11-28

First release.

### Added

- FLAC files on the Memory Stick show up in *Music → Memory Stick* as
  virtual WAV files, without modifying anything on the Memory Stick.
- FLAC audio is decoded on the fly with dr_flac, with the real duration,
  progress bar, pause and seeking.
- Title, artist, album, year and genre from the FLAC's Vorbis comments are
  shown in the XMB.
- Embedded cover art (preferably the front cover) is shown in the track list
  and while playing, up to 1536×1536, including progressive JPEGs.
- FLAC tracks are labelled with the FLAC codec in the XMB.

[Unreleased]: https://github.com/anxoCastro/XMBflac/compare/v1.0.1...HEAD
[1.0.1]: https://github.com/anxoCastro/XMBflac/compare/v1.0.0...v1.0.1
[1.0.0]: https://github.com/anxoCastro/XMBflac/releases/tag/v1.0.0
