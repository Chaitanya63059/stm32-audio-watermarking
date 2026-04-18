#ifndef WATERMARK_EMBED_H
#define WATERMARK_EMBED_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Configuration */
#define WM_CHUNK_SIZE          128
#define WM_FRAME_SAMPLES       (WM_CHUNK_SIZE * 2) 
#define WM_OFFSET_FRAMES       10
#define WM_SEED_BASE           0xACE1
#define WM_SYNC_BITS           16
#define WM_LENGTH_BITS         16
#define WM_TERMINATOR_BITS     8
#define WM_MAX_MESSAGE_BYTES   64
#define WM_MAX_RAW_BITS        (WM_SYNC_BITS + WM_LENGTH_BITS + (WM_MAX_MESSAGE_BYTES * 8) + WM_TERMINATOR_BITS)
#define WM_MAX_ENCODED_BITS    ((((WM_MAX_RAW_BITS) + 3) / 4) * 7)
#define WM_PN_SMOOTHING_TAPS   5
#define WM_DEFAULT_ALPHA       0.02f
#define WM_INV_SQRT2           0.7071067811865475f

typedef enum {
    WM_OK = 0,
    WM_ERR_INVALID_ARG,
    WM_ERR_MSG_TOO_LONG,
    WM_ERR_AUDIO_TOO_SHORT
} wm_status_t;

typedef struct {
    float alpha;
    uint32_t frame_index;
    uint16_t encoded_bit_count;
    uint8_t encoded_bits[WM_MAX_ENCODED_BITS];
} wm_embedder_t;

/**
 * Initialize the embedder context with the message and embedding strength (alpha).
 */
wm_status_t wm_embedder_init(wm_embedder_t *ctx, const char *message, float alpha);

/**
 * Process a single 256-sample frame. 
 * input_pcm: 256 mono samples.
 * output_pcm: 256 mono watermarked samples.
 */
void wm_embedder_process_frame(wm_embedder_t *ctx, const int16_t *input_pcm, int16_t *output_pcm);

/**
 * Return how many encoded watermark bits can fit in sample_count mono samples.
 */
uint16_t wm_embedder_capacity_bits(uint32_t sample_count);

/**
 * Return the minimum mono sample count needed for the initialized message.
 */
uint32_t wm_embedder_required_samples(const wm_embedder_t *ctx);

/**
 * Process a whole mono PCM buffer. The input and output buffers may be the same.
 */
wm_status_t wm_embedder_process_buffer(
    wm_embedder_t *ctx,
    const int16_t *input_pcm,
    int16_t *output_pcm,
    uint32_t sample_count
);

#ifdef __cplusplus
}
#endif

#endif // WATERMARK_EMBED_H
