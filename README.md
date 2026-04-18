# STM32F4 Audio Watermark Embedder

This project demonstrates audio watermark embedding on an STM32F407 Discovery
board. The PC converts a short mono 16-bit WAV segment into a C header, the
STM32 embeds the watermark into PCM samples, and the watermarked PCM is exported
from RAM through ST-LINK and converted back to WAV for verification.

The verified watermark message is:

```text
I47101234
```

## What Is Included

```text
firmware/
  Inc/
    audio_input.h          Generated 60000-sample PCM input header
    watermark_embed.h      Watermark embedder API
  Src/
    main.c                 STM32 entry point and RAM output buffer
    watermark_embed.c      STM32 C watermark embedding implementation
    system_stm32f4xx.c     Minimal FPU/SystemInit support
    syscalls.c             STM32CubeIDE runtime support
    sysmem.c               STM32CubeIDE runtime support
  Startup/
    startup_stm32f407vgtx.s
  STM32F407VGTX_FLASH.ld

tools/
  wav_to_h.py              Converts a 16-bit WAV segment to audio_input.h
  raw_pcm_to_wav.py        Converts exported RAM bytes to WAV
  watermark_extract.py     Extracts and verifies the watermark
```

Audio files, RAM dumps, HEX/ELF outputs, and CubeIDE build folders are excluded.

## Workflow Graph

```mermaid
flowchart LR
    A["16-bit mono WAV"] --> B["wav_to_h.py"]
    B --> C["audio_input.h<br/>PCM in Flash"]
    C --> D["STM32F407<br/>watermark_embed.c"]
    D --> E["audio_watermarked_pcm[]<br/>SRAM output"]
    E --> F["ST-LINK CLI<br/>RAM dump"]
    F --> G["raw_pcm_to_wav.py"]
    G --> H["output.wav"]
    H --> I["watermark_extract.py"]
    I --> J["Decoded: I47101234"]
```

## Build Memory Graph

Debug build memory summary from STM32CubeIDE:

```text
text   data   bss      dec      hex
123672 0      121576   245248   3be00
```

```mermaid
pie title Debug build memory use in bytes
    "Flash text" : 123672
    "SRAM bss" : 121576
```

The output buffer is:

```text
60000 samples * 2 bytes/sample = 120000 bytes
```

That is why the demo output is about:

```text
60000 / 48000 = 1.25 seconds
```

The full original WAV was not committed because it is much larger than the
on-chip SRAM workflow can hold.

## STM32 RAM Map

```mermaid
flowchart TB
    A["audio_watermarked_pcm[]"] --> B["Start address<br/>0x2000001C"]
    A --> C["Dump size<br/>0x1D4C0 bytes"]
    C --> D["120000 bytes"]
    D --> E["60000 int16 samples"]
    F["watermark_embed_done"] --> G["0x2001D4DC"]
    H["watermark_embed_status"] --> I["0x2001D4DD"]
```

Expected status after the firmware runs:

```text
watermark_embed_done   = 1
watermark_embed_status = 0
```

`watermark_embed_status = 0` means `WM_OK`.

## Reproduce The Firmware Input Header

Use a mono or stereo 16-bit PCM WAV file. The demo exports only 60000 mono
samples to keep the STM32 RAM use practical.

```text
python tools/wav_to_h.py audio.wav firmware/Inc/audio_input.h --max-samples 60000
```

## Flash And Export RAM

After building and programming the STM32F407 Discovery board, export the output
PCM buffer from SRAM:

```text
ST-LINK_CLI.exe -c SWD HOTPLUG -Dump 0x2000001C 0x1D4C0 audio_watermarked.bin
```

ST-LINK CLI log from the verified run:

```text
STM32 ST-LINK CLI v3.6.0.0
STM32 ST-LINK Command Line Interface

ST-LINK SN: 0671FF313236484D43162851
ST-LINK Firmware version: V2J25M14
Connected via SWD.
SWD Frequency = 4000K.
Target voltage = 2.9 V
Connection mode: HotPlug
Reset mode: Software reset
Device ID: 0x413
Device flash Size: 1024 Kbytes
Device family: STM32F405xx/F407xx/F415xx/F417xx

Dumping memory ...
Address = 0x2000001C
Memory Size = 0x0001D4C0

██████████████████████████████████████████████████ 100%
```

## Convert And Verify

Convert the dumped PCM bytes to WAV:

```text
python tools/raw_pcm_to_wav.py audio_watermarked.bin output.wav --sample-rate 48000 --sample-count 60000
```

Extract the watermark:

```text
python tools/watermark_extract.py output.wav
```

Expected result:

```text
Decoded: I47101234
```

## Algorithm Notes

- Input format: signed 16-bit PCM, mono processing.
- Frame size: 256 samples.
- Transform: 1-level Haar detail-coefficient embedding.
- Payload protection: Hamming(7,4).
- Synchronization: 16-bit sync pattern.
- Default embedding strength: `WM_DEFAULT_ALPHA = 0.02f`.

Lower alpha gives quieter audio but weaker extraction. Higher alpha improves
robustness but can become more audible.

## Why The Output Is Not 10 Seconds

The STM32F407 Discovery has 1 MB Flash and about 192 KB SRAM. A full
10.63-second, 48 kHz, 16-bit mono clip needs about 1 MB just for one PCM buffer.
The array-based demo therefore uses 60000 samples. Full-length processing should
stream frames from SD card, USB storage, or another external storage medium.

