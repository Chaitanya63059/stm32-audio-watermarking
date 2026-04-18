import argparse
import wave
from pathlib import Path


def build_arg_parser():
    parser = argparse.ArgumentParser(description="Convert exported little-endian int16 PCM memory to WAV.")
    parser.add_argument("input_raw", type=Path)
    parser.add_argument("output_wav", type=Path)
    parser.add_argument("--sample-rate", type=int, required=True)
    parser.add_argument("--channels", type=int, default=1)
    parser.add_argument("--skip-bytes", type=int, default=0)
    parser.add_argument("--sample-count", type=int, help="Number of int16 samples to keep after skipping bytes.")
    return parser


def main():
    args = build_arg_parser().parse_args()
    if args.channels <= 0:
        raise SystemExit("--channels must be positive")
    if args.skip_bytes < 0:
        raise SystemExit("--skip-bytes must be non-negative")

    raw = args.input_raw.read_bytes()
    raw = raw[args.skip_bytes :]

    if args.sample_count is not None:
        if args.sample_count <= 0:
            raise SystemExit("--sample-count must be positive")
        raw = raw[: args.sample_count * 2]

    if len(raw) % 2:
        raw = raw[:-1]

    with wave.open(str(args.output_wav), "wb") as wav:
        wav.setnchannels(args.channels)
        wav.setsampwidth(2)
        wav.setframerate(args.sample_rate)
        wav.writeframes(raw)

    print(f"Wrote {args.output_wav}: {len(raw) // 2} int16 samples at {args.sample_rate} Hz.")


if __name__ == "__main__":
    main()
