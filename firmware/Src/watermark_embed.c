#include "watermark_embed.h"
#include <string.h>

static const uint8_t sync_pattern[WM_SYNC_BITS] = {
    1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 1
};

static uint16_t hamming_encode_74(const uint8_t *in, uint16_t in_bits, uint8_t *out, uint16_t out_cap) {
    uint16_t in_idx, out_idx = 0;
    for (in_idx = 0; in_idx < in_bits; in_idx += 4) {
        uint8_t d1 = (in_idx < in_bits) ? in[in_idx] : 0;
        uint8_t d2 = (in_idx + 1 < in_bits) ? in[in_idx + 1] : 0;
        uint8_t d3 = (in_idx + 2 < in_bits) ? in[in_idx + 2] : 0;
        uint8_t d4 = (in_idx + 3 < in_bits) ? in[in_idx + 3] : 0;
        
        uint8_t p1 = d1 ^ d2 ^ d4;
        uint8_t p2 = d1 ^ d3 ^ d4;
        uint8_t p3 = d2 ^ d3 ^ d4;

        if (out_idx + 7 > out_cap) return 0;
        
        out[out_idx++] = p1;
        out[out_idx++] = p2;
        out[out_idx++] = d1;
        out[out_idx++] = p3;
        out[out_idx++] = d2;
        out[out_idx++] = d3;
        out[out_idx++] = d4;
    }
    return out_idx;
}

static wm_status_t build_payload(const char *message, uint8_t *enc_bits, uint16_t *enc_count) {
    uint8_t raw_bits[WM_MAX_RAW_BITS];
    uint16_t raw_count = 0, i, bit;
    size_t msg_len = strlen(message);

    if (msg_len > WM_MAX_MESSAGE_BYTES) return WM_ERR_MSG_TOO_LONG;

    // Sync pattern
    for (i = 0; i < WM_SYNC_BITS; i++) {
        raw_bits[raw_count++] = sync_pattern[i];
    }

    // Length field (16 bits)
    for (i = 0; i < WM_LENGTH_BITS; i++) {
        uint16_t shift = (WM_LENGTH_BITS - 1) - i;
        raw_bits[raw_count++] = (msg_len >> shift) & 1;
    }

    // Message bits
    for (i = 0; i < msg_len; i++) {
        uint8_t byte = message[i];
        for (bit = 0; bit < 8; bit++) {
            raw_bits[raw_count++] = (byte >> (7 - bit)) & 1;
        }
    }

    // Terminator
    for (i = 0; i < WM_TERMINATOR_BITS; i++) {
        raw_bits[raw_count++] = 0;
    }

    // Hamming encode
    *enc_count = hamming_encode_74(raw_bits, raw_count, enc_bits, WM_MAX_ENCODED_BITS);
    return WM_OK;
}

static float wm_sqrtf(float x) {
    float guess;
    int i;

    if (x <= 0.0f) {
        return 0.0f;
    }

    guess = (x > 1.0f) ? x : 1.0f;
    for (i = 0; i < 8; i++) {
        guess = 0.5f * (guess + (x / guess));
    }

    return guess;
}

static void generate_pn(float *pn, uint16_t seed) {
    float raw[WM_CHUNK_SIZE];
    uint16_t lfsr = seed;
    float norm = 0.0f;
    int i, k;

    for (i = 0; i < WM_CHUNK_SIZE; i++) {
        uint16_t bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1;
        lfsr = (lfsr >> 1) | (bit << 15);
        raw[i] = (lfsr & 1) ? 1.0f : -1.0f;
    }

    for (i = 0; i < WM_CHUNK_SIZE; i++) {
        float sum = 0.0f;
        for (k = 0; k < (int)WM_PN_SMOOTHING_TAPS; k++) {
            int idx = i + k - 2;
            if (idx >= 0 && idx < WM_CHUNK_SIZE) {
                sum += raw[idx];
            }
        }
        pn[i] = sum / (float)WM_PN_SMOOTHING_TAPS;
        norm += pn[i] * pn[i];
    }

    norm = wm_sqrtf(norm);
    if (norm > 1e-8f) {
        for (i = 0; i < WM_CHUNK_SIZE; i++) pn[i] /= norm;
    }
}

wm_status_t wm_embedder_init(wm_embedder_t *ctx, const char *message, float alpha) {
    if (!ctx || !message) return WM_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->alpha = alpha;
    return build_payload(message, ctx->encoded_bits, &ctx->encoded_bit_count);
}

void wm_embedder_process_frame(wm_embedder_t *ctx, const int16_t *input_pcm, int16_t *output_pcm) {
    uint32_t bit_idx = (ctx->frame_index >= WM_OFFSET_FRAMES) ? (ctx->frame_index - WM_OFFSET_FRAMES) : 0;
    
    if (ctx->frame_index < WM_OFFSET_FRAMES || bit_idx >= ctx->encoded_bit_count) {
        // No embedding for this frame
        memmove(output_pcm, input_pcm, WM_FRAME_SAMPLES * sizeof(int16_t));
        ctx->frame_index++;
        return;
    }

    float pn[WM_CHUNK_SIZE];
    generate_pn(pn, WM_SEED_BASE + bit_idx);
    
    float sign = ctx->encoded_bits[bit_idx] ? 1.0f : -1.0f;
    int i;
    for (i = 0; i < WM_CHUNK_SIZE; i++) {
        // Normalizing to float range [-1.0, 1.0]
        float s0 = (float)input_pcm[2 * i] / 32768.0f;
        float s1 = (float)input_pcm[2 * i + 1] / 32768.0f;
        
        // 1-Level Haar DWT on the fly
        // cA1 = (s0 + s1) / sqrt(2)
        // cD1 = (s0 - s1) / sqrt(2)
        // Add delta to cD1
        float delta = sign * ctx->alpha * pn[i];
        
        // To reconstruct without calculating cA1 explicitly:
        // s0_new = s0 + delta / sqrt(2)
        // s1_new = s1 - delta / sqrt(2)
        float s0_new = s0 + delta * WM_INV_SQRT2;
        float s1_new = s1 - delta * WM_INV_SQRT2;
        
        // Clip to [-1.0, 1.0] and convert back to int16
        if (s0_new > 1.0f) s0_new = 1.0f;
        if (s0_new < -1.0f) s0_new = -1.0f;
        if (s1_new > 1.0f) s1_new = 1.0f;
        if (s1_new < -1.0f) s1_new = -1.0f;
        
        output_pcm[2 * i]     = (int16_t)(s0_new * 32767.0f);
        output_pcm[2 * i + 1] = (int16_t)(s1_new * 32767.0f);
    }
    
    ctx->frame_index++;
}

uint16_t wm_embedder_capacity_bits(uint32_t sample_count) {
    uint32_t frames = (sample_count + WM_FRAME_SAMPLES - 1u) / WM_FRAME_SAMPLES;
    uint32_t capacity;

    if (frames <= WM_OFFSET_FRAMES) {
        return 0;
    }

    capacity = frames - WM_OFFSET_FRAMES;
    return (capacity > UINT16_MAX) ? UINT16_MAX : (uint16_t)capacity;
}

uint32_t wm_embedder_required_samples(const wm_embedder_t *ctx) {
    if (!ctx) {
        return 0;
    }

    return (WM_OFFSET_FRAMES + (uint32_t)ctx->encoded_bit_count) * WM_FRAME_SAMPLES;
}

wm_status_t wm_embedder_process_buffer(
    wm_embedder_t *ctx,
    const int16_t *input_pcm,
    int16_t *output_pcm,
    uint32_t sample_count
) {
    uint32_t pos = 0;

    if (!ctx || !input_pcm || !output_pcm) {
        return WM_ERR_INVALID_ARG;
    }

    if (wm_embedder_capacity_bits(sample_count) < ctx->encoded_bit_count) {
        return WM_ERR_AUDIO_TOO_SHORT;
    }

    while (pos < sample_count) {
        uint32_t remaining = sample_count - pos;
        uint32_t count = (remaining < WM_FRAME_SAMPLES) ? remaining : WM_FRAME_SAMPLES;

        if (count == WM_FRAME_SAMPLES) {
            wm_embedder_process_frame(ctx, &input_pcm[pos], &output_pcm[pos]);
        } else {
            int16_t in_frame[WM_FRAME_SAMPLES];
            int16_t out_frame[WM_FRAME_SAMPLES];

            memcpy(in_frame, &input_pcm[pos], count * sizeof(int16_t));
            memset(&in_frame[count], 0, (WM_FRAME_SAMPLES - count) * sizeof(int16_t));

            wm_embedder_process_frame(ctx, in_frame, out_frame);
            memcpy(&output_pcm[pos], out_frame, count * sizeof(int16_t));
        }

        pos += count;
    }

    return WM_OK;
}
