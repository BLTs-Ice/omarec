---
name: omarec
description: Inspect, mix and export Omarec microphone takes without a display.
---

Use `omarec inspect TAKE --json` for a recording directory the user has identified. Each channel has a key. Use `omarec export TAKE --track mix --denoise --output NEW.wav --json` for an aligned listening mix, remove `--denoise` for the plain mix, or use `--track all` for the original channels in manifest order. A microphone key selects that channel alone. Never replace the original take.

For experiments, use `omarec sample --output TEMP_DIRECTORY --json`. This creates synthetic data. Never start a live capture without the user's explicit request. `omarec sources --json` lists the selectable ports. A live capture requires a selection and a duration, e.g. `omarec record --inputs bottom,rear --seconds 10 --output DIRECTORY --json`.
