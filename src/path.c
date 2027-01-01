/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - file name mapping (see path.h).
 */
#include <string.h>

#include "path.h"

static int to_lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c;
}

/* Length of `s`, or -1 if there is no NUL within `max` bytes. */
static int bounded_len(const char *s, size_t max)
{
    for (size_t i = 0; i < max; i++)
        if (s[i] == '\0')
            return (int)i;
    return -1;
}

/* Whether the last chars of s[0..len) are `suffix` (lower case), in any case,
 * with at least one character before it. */
static bool ends_with_ci(const char *s, size_t len, const char *suffix)
{
    size_t n = strlen(suffix);
    if (len <= n)
        return false;
    for (size_t i = 0; i < n; i++)
        if (to_lower((unsigned char)s[len - n + i]) != suffix[i])
            return false;
    return true;
}

static bool starts_with_ci(const char *s, const char *prefix)
{
    for (; *prefix; s++, prefix++)
        if (to_lower((unsigned char)*s) != *prefix)
            return false;
    return true;
}

bool path_is_wav(const char *path)
{
    int len = bounded_len(path, PATH_MAX_LEN);
    return len >= 0 && ends_with_ci(path, len, ".wav") &&
           (starts_with_ci(path, "ms0:") || starts_with_ci(path, "ef0:"));
}

bool path_wav_to_flac(const char *path, char *out, size_t out_size)
{
    if (!path_is_wav(path))
        return false;
    size_t stem = strlen(path) - 4;
    if (stem + sizeof(".flac") > out_size)
        return false;
    memcpy(out, path, stem);
    memcpy(out + stem, ".flac", sizeof(".flac"));  /* FAT ignores case */
    return true;
}

/* Whether `path` is `dir` or below it: `dir` followed by the end or a '/'. */
static bool is_dir_or_below_ci(const char *path, const char *dir)
{
    if (!starts_with_ci(path, dir))
        return false;
    char next = path[strlen(dir)];
    return next == '\0' || next == '/';
}

bool path_is_music_dir(const char *path)
{
    if (bounded_len(path, PATH_MAX_LEN) < 0)
        return false;
    if (!starts_with_ci(path, "ms0:") && !starts_with_ci(path, "ef0:"))
        return false;
    const char *rest = path + 4;
    return is_dir_or_below_ci(rest, "/music") || is_dir_or_below_ci(rest, "/psp/music");
}

bool path_is_music_root(const char *path)
{
    if (!path_is_music_dir(path) || !starts_with_ci(path + 4, "/music"))
        return false;
    const char *rest = path + 4 + strlen("/music");
    return rest[0] == '\0' || (rest[0] == '/' && rest[1] == '\0');
}

bool path_join(const char *dir, const char *name, char *out, size_t out_size)
{
    size_t dl = strlen(dir);
    size_t nl = strlen(name);
    bool slash = dl > 0 && dir[dl - 1] != '/';
    if (dl + slash + nl + 1 > out_size)
        return false;
    memcpy(out, dir, dl);
    if (slash)
        out[dl++] = '/';
    memcpy(out + dl, name, nl + 1);
    return true;
}

bool name_is_flac(const char *name)
{
    return ends_with_ci(name, strlen(name), ".flac");
}

bool name_flac_to_wav(char *name)
{
    size_t len = strlen(name);
    if (!ends_with_ci(name, len, ".flac"))
        return false;
    bool upper = name[len - 4] == 'F';
    memcpy(name + len - 5, upper ? ".WAV" : ".wav", sizeof(".wav"));
    return true;
}

bool short_name_flac_to_wav(char *name, size_t size)
{
    int len = bounded_len(name, size);
    if (len < 0 || !ends_with_ci(name, len, ".fla"))
        return false;
    memcpy(name + len - 3, "WAV", 3);  /* 8.3 names are upper case */
    return true;
}
