<img src="docs/iphone-8-plus.png" width="245" align="right" alt="Omarec recording three simulated microphones on an iPhone 8 Plus layout">

# <img src="share/omarec.svg" width="36" alt=""> Omarec

Record several microphones at once on [Omarchy A](https://github.com/OrchardLinux/omarchy-a) and Linux desktops. Omarec saves each input to a separate WAV file. Listen to any track, compare it with a time-aligned mix, and export to WAV or FLAC.

## Install

On Omarchy A or Arch Linux, run this command as your desktop user.

```sh
curl -fsSL https://raw.githubusercontent.com/BLTs-Ice/omarec/v0.1.1/install.sh | bash
```

The [installer](install.sh) downloads one package for your CPU, checks its SHA-256 digest and installs Omarec in `~/.local/bin`. If system dependencies are missing, pacman asks for confirmation. Installation never opens a microphone. Find **Omarec** in your application launcher.

**Try it without a microphone.** Run `omarec demo` for three synthetic channels and a temporary library. To keep an export, use **Choose location** to save it outside the demo directory before closing the app.

<br clear="right">

## Record and listen

1. Select individual microphones or choose **All**. Omarec starts capturing only when you press **Record**.
2. Watch the peak level for each microphone in dBFS. You can pause and resume all selected channels together.
3. Press **Stop**. Choose a microphone or **Smart mix** and press **Play**. Tap or drag on the waveform to seek.
4. Toggle **Noise reduction** to hear the difference in the mix. Your original tracks stay unchanged.
5. Open **Export**. Choose **Selected** for the track or mix you are listening to, or **All tracks** for one multichannel file in recording order. Select WAV or FLAC. For more than eight channels, use WAV.

Use **+** to start another take or the folder button to open **Recordings**.

[Desktop layout](docs/desktop.png) · [Export dialogue](docs/export.png) · [Audio processing and verification](docs/verification.md)

## Theme and display

Omarec follows your Omarchy theme while the window is open. **Papercraft** and **Arcade** redraw the launcher icon in your palette. **Original** uses the blue of Tokyo Night (`#7AA2F7`), the initial theme on Omarchy A. The same palette is built in for desktops without a theme file.

![Papercraft and Arcade icons at three sizes in Tokyo Night, Catppuccin Latte, Gruvbox and Matte Black](docs/icons.png)

One responsive layout handles portrait, landscape and desktop windows. Omarec reads the device profile supplied by Orchard, then fits the available window. There is no separate download for each phone or tablet.

| System | [Release package](https://github.com/BLTs-Ice/omarec/releases/tag/v0.1.1) | Download |
| --- | --- | ---: |
| 64-bit Omarchy A, including iPhone 8 Plus | `aarch64` | 151 KiB |
| 32-bit ARMv7 userspace | `armv7h` | 166 KiB |
| 64-bit Intel and AMD desktops | `x86_64` | 173 KiB |

The application follows the language selected in Omarchy. English is the source language. The bundled translations live in [src/i18n](src/i18n). You can install an additional JSON catalogue under `$XDG_DATA_HOME/omarec/i18n` (normally `~/.local/share/omarec/i18n`). Use the language code as the filename, for example `fr.json`. Restart Omarec or select the language again to load a new catalogue. Missing entries fall back to English.

## Recordings and audio quality

- Each take has its own folder under `Omarec` in your Music directory. It contains `take.json` and one mono WAV per input. Quick exports go to `Omarec/Exports`.
- With the [Omarchy A microphone profile](https://github.com/OrchardLinux/omarchy-a/pull/617), Omarec can select four microphones on the iPhone 8 Plus GSM (D211). Bottom left keeps its original key, `bottom`. The other keys are `rear`, `front` and `bottom-right`. Left and right refer to the phone held upright with its screen facing you.
- Omarec prefers each raw port over its processed counterpart. If PipeWire exposes only a single mono input, you will see one input. See the [channel map](docs/verification.md#iphone-8-plus-d211).
- Omarec stores confirmed 24-bit and 16-bit PCM streams at their reported precision. When the input precision is unknown, it preserves the PipeWire samples in a 32-bit floating-point WAV. Exporting those samples to 24-bit FLAC cannot establish the source precision.
- At 48 kHz, four 24-bit channels use about 34.6 MB per minute. Mix previews and exports need additional space.
- If a selected input disconnects, Omarec stops capture and keeps the common recorded interval. It never switches to another microphone on its own.

**Hardware coverage.** Tests exercise 83 iPhone and iPad display profiles, virtual PipeWire devices and synthetic audio. Physical microphone availability depends on the device, driver and PipeWire configuration. On an iPhone 8 Plus GSM, we verified single-input and four-input discovery. See [verification](docs/verification.md#iphone-8-plus-d211) for the test conditions.

## Other installation options

The release packages are unsigned. The installer checks them against the digests in the versioned script. Only run code and install packages from a source you trust.

**Offline installation.** Save `install.sh` and the correct `.pkg.tar.zst` from the [release](https://github.com/BLTs-Ice/omarec/releases/tag/v0.1.1) in the same directory. With the dependencies already installed, run `bash install.sh --offline .` from that directory.

**Updates and removal.** Run the installer for a newer release to update a per-user installation. To remove it, run `bash install.sh --uninstall`. This preserves recordings, manually edited files and separately installed language packs.

**System-wide installation.** Remove any per-user installation first. Download the package, `SHA256SUMS` and `install.sh` to one directory. Check the archive before installing it. Run the icon step as your desktop user.

```sh
package="omarec-0.1.1-1-$(pacman-conf Architecture).pkg.tar.zst"
grep -F "  $package" SHA256SUMS | sha256sum --check - && sudo pacman -U "./$package" && bash install.sh --icons
```

## Build from source

Omarec uses C++20, Qt Quick, PipeWire and libsndfile. On Arch Linux and Arch Linux ARM, install the build and test dependencies.

```sh
sudo pacman -S --needed base-devel cmake qt6-base qt6-declarative qt6-svg qt6-wayland \
  libpipewire pipewire pipewire-audio libsndfile python librsvg libarchive desktop-file-utils
bin/test
./build/omarec demo
```

To install a local build, run `cmake --install build --strip --prefix "$HOME/.local"` followed by `bash install.sh --icons`. On a machine with limited memory, build with one job.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=MinSizeRel -DBUILD_TESTING=OFF
cmake --build build -j1
cmake --install build --strip --prefix "$HOME/.local"
bash install.sh --icons
```

Playback uses `pw-play`. **Choose location** uses the XDG desktop portal. The interface uses JetBrainsMono Nerd Font when available.

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| `Space` | Record, stop, play or pause playback |
| `P` | Pause or resume recording |
| `1` to `4` | Select a microphone or listening track |
| `Tab`, `↑`, `↓`, `Enter` | Navigate and select a microphone |
| `A` | Select or clear all microphones |
| `N` | Toggle noise reduction for the mix |
| `L` | Open recordings |
| `←` or `→` | Seek five seconds |
| `E` | Export |
| `Ctrl+N` | Start a new take |
| `Ctrl+Z` or `Ctrl+Shift+Z` | Undo or redo a selection before recording |
| `Esc` | Close the current dialogue |
| `?` | Show shortcuts |
| `Q` | Quit, with a confirmation prompt during recording |

## Command line

Create a synthetic take and export three versions without starting a live capture.

```sh
work=$(mktemp -d)
take=$(omarec sample --output "$work" --seconds 5 --json | python3 -c 'import json,sys; print(json.load(sys.stdin)["path"])')
omarec inspect "$take" --json
omarec export "$take" --track mix --denoise --output "$work/mix.flac" --json
omarec export "$take" --track all --output "$work/channels.wav" --json
omarec export "$take" --track front --output "$work/front.wav" --json
```

For live input, `omarec sources --json` lists selectable port keys. The command `omarec record --inputs bottom,bottom-right --seconds 10 --output DIRECTORY --json` starts a **real microphone recording** using those keys. Use `--inputs all` to select all eligible inputs. Press `Ctrl+C` to stop early and finalise the file headers. Exports never overwrite existing files.

Run `omarec --help` for the command list. The optional `omarec skill install` command installs a local guide for coding agents at `~/.agents/skills/omarec/SKILL.md`.

## Licence

[MIT](LICENSE). Omarec is based on the Omarchy app templates. The desktop portal file chooser is adapted from [Omacut](https://github.com/omacom/omacut).
