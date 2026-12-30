# Audio processing and verification

## Input selection

Omarec monitors the PipeWire registry for source nodes and output ports. Opening the window reads device metadata. Capture begins only after a recording request. Omarec excludes monitor ports and generic virtual sources from the normal microphone list. It supports up to 32 selected channels, depending on what the hardware and driver expose.

### iPhone 8 Plus D211

The [Omarchy A microphone profile](https://github.com/OrchardLinux/omarchy-a/pull/617) exposes a raw array and individual processed inputs. On an iPhone 8 Plus GSM, a separate sound at each opening identified the four slots below. Left and right refer to the display facing you with the charging port at the bottom.

| Microphone | Key | Raw port on `omarchy.cs42l75.array` | Processed alternative | Maximum mix gain for raw input |
| --- | --- | --- | --- | ---: |
| Bottom left | `bottom` | `AUX0` | `alsa_input.platform-sound.HiFi__Mic__source` | +37 dB |
| Rear | `rear` | `AUX1` | `omarchy.cs42l75.rear` | +41 dB |
| Front | `front` | `AUX2` | `omarchy.cs42l75.front` | +33 dB |
| Bottom right | `bottom-right` | `AUX3` | `omarchy.cs42l75.bottom-right` | +38 dB |

When both versions of a microphone are present, Omarec selects its raw port. An older profile may expose `AUX3` only on the raw array. Omarec can use that port directly. If both the port and the processed source are absent, it omits that microphone. A source marked `omarchy.microphone.gain-applied=true` receives no additional microphone gain. A recording of a processed source preserves the samples delivered by that source. Omarec cannot undo upstream processing.

On 30 December 2026, the same D211 showed one mono input with the stock policy. With four inputs enabled in WirePlumber, Omarec 0.1.1 listed three and this version listed all four. In a separate hardware test, each opening produced the strongest level on its own slot. A 180-second reference put bottom right 1.19 dB and 1.07 dB below bottom left on two normal speech passes. The extra decibel in the listening mix compensates for that difference. Raw tracks keep their original levels.

Other physical inputs appear with their device and channel labels. A generic `mic-…` key uses the PipeWire port serial and can change after reconnection.

## Timing and sample precision

A single `pw_filter` links only to the selected ports. Recording starts on a graph cycle with data from every selected input. All channels share a starting frame and sample count. The real-time callback copies samples into preallocated ring buffers. Disk writes and display updates run outside the callback.

Omarec requests 48 kHz and records the actual graph rate. Timing interruptions are counted in `xruns`. The application reports disconnections, sample rate changes and slow storage. It refreshes WAV headers about once a second. When reopening an interrupted recording, it uses the readable interval common to all channels. The final part of an interrupted take can be lost.

| Verified active format | Original file |
| --- | --- |
| Raw CS42L75 array with 24 significant bits in S32_LE | 24-bit PCM WAV |
| S24, S24_3LE or S24_32 | 24-bit PCM WAV |
| S16_LE | 16-bit PCM WAV |
| Float-only port, processed source or unknown precision | 32-bit floating-point WAV |

A device's list of supported formats cannot establish the active bit depth. Once the selected ports deliver audio, Omarec checks the active ALSA `hw_params` or the negotiated PipeWire node format. It never opens an ALSA device directly. This check does not measure the analogue noise floor or effective hardware resolution. PipeWire may already have applied resampling or volume changes.

## Smart mix

1. Short windows across the recording estimate level, silence and clipping. Omarec selects a reference channel for the mix.
2. In half-second blocks, normalised cross-correlation finds a coarse delay and refines it to a single sample. The search covers ±2 ms for a shared microphone array and ±50 ms for separate devices.
3. When the channels share enough signal, Omarec compensates for the delay and corrects reversed polarity. It adjusts the channel weights according to activity, signal quality and agreement, smoothing changes between blocks.
4. Optional noise reduction estimates stationary noise and attenuates it in overlapping spectral windows. A peak limiter softens excessive levels.

In `export --track mix --json`, `reference` names the reference channel and `delays` lists the last sample offsets in the order used by `take.json`. A positive value advances the read position in that channel. Single-track and `all` exports bypass the mix processing.

Alignment depends on a shared signal within the search range. Wireless latency and independent hardware clocks may vary. The noise filter targets stationary noise. Wind, other voices and changing background sounds may remain. The original tracks are available for later mixing.

## Display coverage

Omarec compares `/sys/firmware/devicetree/base/compatible` with Orchard's `/usr/lib/orchard/screens.json`. It uses the available Wayland geometry without applying the scale twice. If the table is missing, window size and `OMARCHY_TOUCH_MODE` guide the layout.

The [fixture](../tests/panels.tsv) covers 33 iPhone and 50 iPad variants classified as supported in the [pinned Orchard compatibility list](https://github.com/OrchardLinux/orchard/blob/027d54be7d62cffae705272a202b7acb7e55073d/docs/compatibility.md). That classification covers the Omarchy A desktop build. Microphone support depends on the individual device and driver.

- Tests cover 13 resolution and scale combinations, both orientations and full-screen notch cases. Panels with identical geometry and insets share layouts.
- The table lists only the scale for 23 older profiles. Tests simulate the missing dimensions. The application uses the actual window area.
- The D211 panel has 1080 × 1920 pixels at a scale of 2.5, giving 432 × 768 logical pixels. The screenshot reserves 44 logical pixels for the system bar.
- The package omits the device test matrix, screenshots, sample audio and test binaries.

To regenerate the fixture using the pinned Orchard checkout, run `python3 tests/panels.py /path/to/orchard > tests/panels.tsv` with Python 3.11 or later.

## Reproducing the tests

Run `bin/test -V` as a regular user. The audio tests require permission to create local sockets.

| Suite | Coverage |
| --- | --- |
| `audio_tests` | Exact 16-bit and 24-bit sample preservation, floating-point WAV, invalid recordings, known delays, inverted polarity, noise and recovery |
| `omarec_tests` | The real QML window, theme and language changes, local language packs, touch, keyboard, library, export and display profiles |
| `pipewire_tests` | Isolated virtual sources and sink, simultaneous capture, deselected inputs, pause and resume, device loss and playback |
| `cli_tests` | Headless commands, JSON output, invalid options, interrupted recordings, exports and local guide installation |
| `install_tests` | Architecture selection, checksum rejection, offline installation, upgrades, preservation of custom files, removal and icon rendering when Omarchy is available |

[The isolation harness](../tests/isolated.py) gives each PipeWire and CLI test group a separate runtime directory and socket. [The test configuration](../tests/isolated.conf) provides a synthetic clock. It loads no sound card discovery modules or session manager. The precision tests use synthetic audio and temporary `hw_params` fixtures.

The installer tests use a temporary home directory and local package fixtures. The release checks also run the built package on AArch64 and exercise synthetic recording, WAV and FLAC export and the demo window under QEMU for ARMv7 and x86-64. The Omarchy A icon scripts were tested with Papercraft, Arcade and Original across 24 palettes.

For the stationary noise test, separate sections of a four-second synthetic signal contain noise alone and the target signal. On the development machine, noise energy fell by about 11 dB while the target level changed by approximately −0.02 dB. These measurements apply only to that test signal.

The automated tests use virtual inputs. The iPhone 8 Plus checks above cover source discovery in Omarec and direct hardware measurements outside the app. They do not establish end-to-end recording quality in Omarec.
