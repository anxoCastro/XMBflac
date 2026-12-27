/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * XMBflac - FLAC decoder producing the PCM of the virtual WAV: 16-bit,
 * interleaved, with the file's 1 or 2 channels. Wraps dr_flac.
 *
 * Pure code: I/O goes through a FlacReadFn and memory through mem.h, so it
 * runs unchanged in the host tests. Not thread-safe; needs a deep stack
 * (see kstack.h) for flac_decoder_open.
 */
#ifndef XMBFLAC_FLAC_DECODER_H
#define XMBFLAC_FLAC_DECODER_H

#include <stdint.h>

#include "flac_meta.h"

typedef struct FlacDecoder FlacDecoder;

typedef struct {
    uint32_t seeks;         /* reads that did not continue the previous one */
    uint32_t io_reads;      /* calls to the FlacReadFn */
} FlacDecoderStats;

/* `read` and `ctx` must stay valid until flac_decoder_close. NULL if the
 * file is not a FLAC stream with 1 or 2 channels, or out of memory. */
FlacDecoder *flac_decoder_open(FlacReadFn read, void *ctx, uint32_t file_size);

void flac_decoder_close(FlacDecoder *d);

/*
 * Fills `dst` with bytes [offset, offset + len) of the PCM stream. Any
 * offset and alignment work. Past the end of the stream, or where the file
 * cannot be decoded, the bytes are silence.
 */
void flac_decoder_read_pcm(FlacDecoder *d, uint32_t offset, void *dst, uint32_t len);

void flac_decoder_stats(const FlacDecoder *d, FlacDecoderStats *stats);

#endif /* XMBFLAC_FLAC_DECODER_H */
