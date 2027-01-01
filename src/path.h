/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - file name mapping between real FLAC files and the virtual WAV
 * files the XMB sees. Pure code, no system calls.
 */
#ifndef XMBFLAC_PATH_H
#define XMBFLAC_PATH_H

#include <stdbool.h>
#include <stddef.h>

#define PATH_MAX_LEN 256    /* bytes, NUL included */

/*
 * "ms0:/MUSIC/a.wav" -> "ms0:/MUSIC/a.flac". Only paths on the Memory Stick
 * (ms0:) or PSP Go internal storage (ef0:) that end in ".wav", in any case.
 * Returns false, leaving `out` unspecified, for any other path or if the
 * result does not fit.
 */
bool path_wav_to_flac(const char *path, char *out, size_t out_size);

/* Whether path_wav_to_flac() would do, but for the size of its buffer. */
bool path_is_wav(const char *path);

/*
 * Whether `path` is a folder the XMB plays music from, or one inside it:
 * MUSIC or PSP/MUSIC at the root of ms0: or ef0:, in any case, with or
 * without a trailing slash.
 */
bool path_is_music_dir(const char *path);

/* Whether `path` is the MUSIC folder at the root of ms0: or ef0:. */
bool path_is_music_root(const char *path);

/* "dir" + "name" -> "dir/name". Returns false if it does not fit. */
bool path_join(const char *dir, const char *name, char *out, size_t out_size);

/* Whether a file name ends in ".flac", in any case. */
bool name_is_flac(const char *name);

/*
 * In place: "a.flac" -> "a.wav", keeping the case of the extension
 * ("A.FLAC" -> "A.WAV"). Returns false if the name does not end in ".flac".
 */
bool name_flac_to_wav(char *name);

/*
 * In place, for the FAT 8.3 short name of a directory entry:
 * "SONG~1.FLA" -> "SONG~1.WAV". `size` bounds the buffer. Returns false if
 * the name does not end in ".FLA".
 */
bool short_name_flac_to_wav(char *name, size_t size);

#endif /* XMBFLAC_PATH_H */
