/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - tests for path.c.
 */
#include "path.h"
#include "test.h"

static void wav_to_flac(void)
{
    char out[PATH_MAX_LEN];

    CHECK(path_wav_to_flac("ms0:/MUSIC/a.wav", out, sizeof(out)));
    CHECK_STR(out, "ms0:/MUSIC/a.flac");
    CHECK(path_wav_to_flac("MS0:/MUSIC/Song.WAV", out, sizeof(out)));
    CHECK_STR(out, "MS0:/MUSIC/Song.flac");
    CHECK(path_wav_to_flac("ef0:/MUSIC/a.Wav", out, sizeof(out)));
    CHECK_STR(out, "ef0:/MUSIC/a.flac");

    CHECK(!path_wav_to_flac("flash0:/vsh/a.wav", out, sizeof(out)));
    CHECK(path_is_wav("ms0:/MUSIC/Song.WAV"));
    CHECK(!path_is_wav("ms0:/MUSIC/Song.flac"));
    CHECK(!path_is_wav("flash0:/vsh/a.wav"));
    CHECK(!path_wav_to_flac("ms0:/MUSIC/a.mp3", out, sizeof(out)));
    CHECK(!path_wav_to_flac("ms0:/MUSIC/a.wav.bak", out, sizeof(out)));
    CHECK(!path_wav_to_flac(".wav", out, sizeof(out)));

    /* Output too small: "ms0:/a.flac" needs 12 bytes. */
    CHECK(!path_wav_to_flac("ms0:/a.wav", out, 11));
    CHECK(path_wav_to_flac("ms0:/a.wav", out, 12));

    /* No NUL within PATH_MAX_LEN. */
    char longp[PATH_MAX_LEN + 8];
    memset(longp, 'a', sizeof(longp));
    memcpy(longp, "ms0:/", 5);
    longp[sizeof(longp) - 1] = '\0';
    CHECK(!path_wav_to_flac(longp, out, sizeof(out)));
}

static void music_dirs(void)
{
    CHECK(path_is_music_dir("ms0:/MUSIC"));
    CHECK(path_is_music_dir("ms0:/MUSIC/"));
    CHECK(path_is_music_dir("ms0:/MUSIC/AM"));
    CHECK(path_is_music_dir("ms0:/music/Les Infelices/"));
    CHECK(path_is_music_dir("MS0:/Music"));
    CHECK(path_is_music_dir("ms0:/PSP/MUSIC"));
    CHECK(path_is_music_dir("ms0:/psp/music/Album"));
    CHECK(path_is_music_dir("ef0:/MUSIC"));
    CHECK(path_is_music_dir("ef0:/PSP/MUSIC/"));

    CHECK(!path_is_music_dir("ms0:/"));
    CHECK(!path_is_music_dir("ms0:/PSP"));
    CHECK(!path_is_music_dir("ms0:/PSP/GAME"));
    CHECK(!path_is_music_dir("ms0:/ISO/CAT_04Grand Theft Auto"));
    CHECK(!path_is_music_dir("ms0:/MUSICA"));
    CHECK(!path_is_music_dir("ms0:/MUSIC2/a"));
    CHECK(!path_is_music_dir("ms0:/PSP/MUSICX"));
    CHECK(!path_is_music_dir("ms0:/OTHER/MUSIC"));
    CHECK(!path_is_music_dir("flash0:/MUSIC"));
    CHECK(!path_is_music_dir("ms0:MUSIC"));
    CHECK(!path_is_music_dir(""));

    /* No NUL within PATH_MAX_LEN. */
    char longp[PATH_MAX_LEN + 8];
    memset(longp, 'a', sizeof(longp));
    memcpy(longp, "ms0:/MUSIC/", 11);
    longp[sizeof(longp) - 1] = '\0';
    CHECK(!path_is_music_dir(longp));
}

static void music_root(void)
{
    CHECK(path_is_music_root("ms0:/MUSIC"));
    CHECK(path_is_music_root("ef0:/Music/"));
    CHECK(!path_is_music_root("ms0:/MUSIC/AM"));
    CHECK(!path_is_music_root("ms0:/MUSIC//"));
    CHECK(!path_is_music_root("ms0:/PSP/MUSIC"));
    CHECK(!path_is_music_root("ms0:/MUSICA"));
    CHECK(!path_is_music_root("ms0:/"));
}

static void join(void)
{
    char out[PATH_MAX_LEN];

    CHECK(path_join("ms0:/MUSIC", "a.flac", out, sizeof(out)));
    CHECK_STR(out, "ms0:/MUSIC/a.flac");
    CHECK(path_join("ms0:/MUSIC/", "a.flac", out, sizeof(out)));
    CHECK_STR(out, "ms0:/MUSIC/a.flac");

    CHECK(path_join("ab", "cd", out, 6));       /* "ab/cd" + NUL */
    CHECK(!path_join("ab", "cd", out, 5));
}

static void names(void)
{
    CHECK(name_is_flac("a.flac"));
    CHECK(name_is_flac("A.FLAC"));
    CHECK(!name_is_flac(".flac"));
    CHECK(!name_is_flac("a.fla"));
    CHECK(!name_is_flac("a.flac.txt"));

    char a[] = "Song.flac";
    CHECK(name_flac_to_wav(a));
    CHECK_STR(a, "Song.wav");
    char b[] = "SONG.FLAC";
    CHECK(name_flac_to_wav(b));
    CHECK_STR(b, "SONG.WAV");
    char c[] = "song.mp3";
    CHECK(!name_flac_to_wav(c));
    CHECK_STR(c, "song.mp3");

    char s[16] = "01MAFA~1.FLA";
    CHECK(short_name_flac_to_wav(s, sizeof(s)));
    CHECK_STR(s, "01MAFA~1.WAV");
    char t[16] = "README.TXT";
    CHECK(!short_name_flac_to_wav(t, sizeof(t)));
    char u[4] = { 'A', '.', 'F', 'L' };         /* not terminated */
    CHECK(!short_name_flac_to_wav(u, sizeof(u)));
}

void test_path(void)
{
    wav_to_flac();
    music_dirs();
    music_root();
    join();
    names();
}
