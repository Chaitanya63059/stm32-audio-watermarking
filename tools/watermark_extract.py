import argparse
from pathlib import Path

import numpy as np
import pywt
from scipy.io import wavfile

CHUNK_SIZE = 128
OFFSET = 10
SEED_BASE = 0xACE1
SYNC_PATTERN = [1, 0, 1, 0, 1, 1, 0, 0, 1, 1, 1, 0, 0, 1, 0, 1]
LENGTH_FIELD_BITS = 16
PN_SMOOTHING_TAPS = 5
DEFAULT_INPUT_WAV = Path("output.wav")


def lfsr_sequence(length, seed):
    seq = []
    lfsr = seed & 0xFFFF
    for _ in range(length):
        bit = ((lfsr >> 0) ^ (lfsr >> 2) ^ (lfsr >> 3) ^ (lfsr >> 5)) & 1
        lfsr = (lfsr >> 1) | (bit << 15)
        seq.append(1.0 if (lfsr & 1) else -1.0)
    return np.array(seq, dtype=np.float32)


def build_pn_sequence(length, seed):
    pn = lfsr_sequence(length, seed)
    kernel = np.ones(PN_SMOOTHING_TAPS, dtype=np.float32) / PN_SMOOTHING_TAPS
    pn = np.convolve(pn, kernel, mode="same")
    norm = np.linalg.norm(pn)
    if norm > 1e-8:
        pn = pn / norm
    return pn.astype(np.float32)


def bits_to_text(bits):
    payload = bytearray()
    for i in range(0, len(bits), 8):
        byte = bits[i : i + 8]
        if len(byte) < 8:
            break
        payload.append(int("".join(map(str, byte)), 2))

    try:
        return payload.decode("utf-8")
    except UnicodeDecodeError:
        return payload.decode("latin-1", errors="replace")


def hamming_decode(bits):
    out = []
    for i in range(0, len(bits), 7):
        b = list(bits[i : i + 7])
        if len(b) < 7:
            break

        p1, p2, d1, p3, d2, d3, d4 = b
        s1 = p1 ^ d1 ^ d2 ^ d4
        s2 = p2 ^ d1 ^ d3 ^ d4
        s3 = p3 ^ d2 ^ d3 ^ d4

        err = s1 + (s2 << 1) + (s3 << 2)
        if 0 < err <= 7:
            b[err - 1] ^= 1

        out.extend([b[2], b[4], b[5], b[6]])
    return out


def detect_sync(bits, sync):
    if len(bits) < len(sync):
        return -1

    best_score = -1
    best_idx = -1
    for i in range(len(bits) - len(sync) + 1):
        score = sum(1 if bits[i + j] == sync[j] else -1 for j in range(len(sync)))
        if score > best_score:
            best_score = score
            best_idx = i

    return best_idx if best_score > len(sync) * 0.7 else -1


def normalize_audio(data):
    if np.issubdtype(data.dtype, np.integer):
        info = np.iinfo(data.dtype)
        scale = max(abs(info.min), abs(info.max))
        return data.astype(np.float32) / float(scale)

    if np.issubdtype(data.dtype, np.floating):
        return np.clip(data.astype(np.float32), -1.0, 1.0)

    raise TypeError(f"Unsupported WAV dtype: {data.dtype}")


def select_mono_channel(audio):
    if audio.ndim > 1:
        return audio[:, 0]
    return audio


def extract_watermark(wav_file):
    _, data = wavfile.read(wav_file)
    audio = normalize_audio(data)
    mono_audio = select_mono_channel(audio)
    _, _, cD1 = pywt.wavedec(mono_audio, "haar", level=2)

    correlations = []
    available_chunks = max(len(cD1) // CHUNK_SIZE - OFFSET, 0)

    for i in range(available_chunks):
        start = (i + OFFSET) * CHUNK_SIZE
        end = start + CHUNK_SIZE
        chunk = cD1[start:end]
        pn = build_pn_sequence(CHUNK_SIZE, SEED_BASE + i)
        corr = np.dot(chunk, pn) / (np.linalg.norm(chunk) + 1e-8)
        correlations.append(corr)

    hard_bits_encoded_stream = [1 if corr > 0 else 0 for corr in correlations]
    decoded_message_stream = hamming_decode(hard_bits_encoded_stream)

    idx = detect_sync(decoded_message_stream, SYNC_PATTERN)
    if idx == -1:
        return "Sync not found"

    aligned_bits = decoded_message_stream[idx + len(SYNC_PATTERN) :]
    if len(aligned_bits) < LENGTH_FIELD_BITS:
        return "Not enough bits after sync to extract message length"

    length_bits = aligned_bits[:LENGTH_FIELD_BITS]
    msg_len_bytes = int("".join(map(str, length_bits)), 2)
    msg_bits_needed = msg_len_bytes * 8
    message_bits = aligned_bits[LENGTH_FIELD_BITS : LENGTH_FIELD_BITS + msg_bits_needed]

    if len(message_bits) < msg_bits_needed:
        return "Not enough bits to extract the full message"

    return bits_to_text(message_bits)


def build_arg_parser():
    parser = argparse.ArgumentParser(description="Extract a watermark from output.wav")
    parser.add_argument("input_wav", nargs="?", type=Path, default=DEFAULT_INPUT_WAV)
    return parser


def main():
    args = build_arg_parser().parse_args()
    print("Decoded:", extract_watermark(str(args.input_wav)))


if __name__ == "__main__":
    main()
