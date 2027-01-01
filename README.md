# Boogieboard Source v0.1.19

Native OBS Studio input source compatible with Windows x64 / OBS 28.1.2 SDK. Add **Boogieboard** to a scene (source ID `boogieboard_source`); it renders a 2000×1376 transparent ink canvas directly (no Window Capture).

## Calligraphy controls

Five built-in brush presets:
- Fountain Pen
- Broad Nib / Calligraphy
- Fineliner
- Marker
- Chalk-like Ink
Nine fully adjustable parameters:
- Maximum Width – maximum stroke thickness
- Nib Angle – orientation of the pen nib
- Nib Shape – from round to flat calligraphy nib
- Stroke Smoothing – smooths irregular pen movements
- Hand Stabilization – corrects larger-scale hand wobble
- Pressure Response – controls the influence of pen pressure
- Speed Influence – varies stroke width with writing speed
- Contour Polish – smooths the stroke outline
- Tip Taper – elegantly tapers stroke beginnings and endings
Additional features
- True transparent background
- 1×, 2× and 4× supersampling for smooth edges
- Custom ink colours and configurable hotkeys
- Adjustable minimum pen pressure for starting hardware strokes (default 3.5% of calibrated pressure maximum; 0 disables filtering); accepted strokes preserve very light endings
- Save handwriting as transparent PNG; a small diskette in the OBS status bar confirms successful saves for one second (never included in PNGs)
- Mouse simulation with fixed pressure for testing
- Native Bluetooth HID pen input; Windows USB HID input (physical data path verified)
- Automatic connection on source initialization and automatic retry every 3 seconds after loss (manual Disconnect disables retries until Connect)
- Compact OBS status bar: Bluetooth or USB status, current ink color, and a one-second diskette on successful save; hidden when no Boogieboard source exists and never included in the canvas or PNGs
- Optional live pen pointer follows contact and hover, disappearing out of range; the pointer never appears in saved PNGs
- Separately selectable primary and secondary ink colors (press the pen button to toggle between them)
- Automatic transparent PNG save before a physical Erase clears the digital canvas
- Physical SAVE button saves a polished transparent PNG without clearing (one file per press)
The goal: make natural handwriting look great in OBS, in real time, without unnecessary distractions.

## Test with mouse
Right-click the source → Interact. Draw with the left mouse button at a fixed test pressure. Use OBS Settings → Hotkeys for source-specific ink colors, Save PNG and Clear. Mouse and hardware input share the same calligraphy engine. Use the Raw view switch to compare straight, pressure-sensitive raw strokes against polished calligraphy; saved PNGs always use the selected polished brush. Adaptive smoothing and swept elliptical nib footprints preserve tiny marks and loops; the default 4× quality resolves at pen-up and export, with 2× while drawing.

## Bluetooth and USB
For Bluetooth, pair Boogie Board Sync with Windows first. For USB, plug in the cable. Fully exit VDC (including the tray) for either transport. The source attempts a hardware connection automatically on initialization and retries every three seconds after a failed or lost connection. Manual Disconnect stops retries until Connect is clicked. Select Bluetooth HID or USB HID and use Connect hardware after changing transport or calibration. Enable live HID capture for automatic mode initialization. USB capture uses the descriptor-sized feature report before optional diagnostics; Bluetooth initialization is unchanged. Normal OBS logs report connection, readiness, loss, reconnection, and saved filenames without full paths. Failed retry attempts stay quiet; enable verbose logging and reconnect for technical HID/RFCOMM details, including a one-time read-only GET_REPORT dump of descriptor-advertised feature IDs (USB ID 8 is skipped because it failed on the tested board). No undocumented feature values are interpreted as battery percentages. On the first successful Bluetooth connection per explicit Connect with verbose enabled, a separate bounded read-only OBEX capability probe requests x-obex/capability on a default OBEX session, falling back to an FTP-targeted session with an empty Name header; raw replies are logged, and no files, directory listings, or write commands are requested. The optional RFCOMM transport remains experimental. Press the hardware pen's side button once while in digitizer range to select Color 2; press again to return to Color 1. Physical ERASE automatically saves a nonempty digital canvas to the configured PNG folder before clearing; when saving fails, the digital ink is retained. The mirror checkbox controls clearing, not whether ERASE saves. The physical SAVE button writes a PNG to the same folder and leaves the digital canvas intact. Manual Save PNG and Clear remain distinct actions.

## Shared input contract
`ink::Sample` = normalized x, y, pressure (0..1), monotonic milliseconds, pen down, origin. All input adapters feed the same document. Windows vendor HID report 3 (mode 4) was observed over Bluetooth and USB on real Sync hardware. The USB 7-byte mode command and readback were verified directly, followed by 1,275 real USB packets and a successful erase-triggered PNG in OBS 28.1.2. The integrated automatic USB initialization in v0.1.19 was verified on real Boogie Board Sync hardware after a power cycle (mode 1 → 4, 251 USB packets, reconnect). Bluetooth HID capture was verified in earlier builds; the Bluetooth path was unchanged in v0.1.19. Calibrate hardware pressure for each device and transport. No driver installation or firmware modification is required by the plugin.

## Build
GitHub Actions uses the existing 28.1.2 Windows SDK source and binary/dependency cache keys from this repository's former Light FX workflow. Light FX remains in Git history only. Builds produce manual DLL/data ZIP and separate setup ZIP. Releases reuse the corresponding tested Windows CI artifacts.

## Installation (Windows x64)

Download the packages from [Releases](https://github.com/Falti-cro/obs-boogieboard-source/releases).

- `Boogieboard-v0.1.19.zip`: extract and run the included installer with OBS closed.
- `OBS-Boogieboard-v0.1.19.zip`: manual installation; extract into the OBS Studio directory, keeping the `obs-plugins` and `data` folder structure intact.

Restart OBS, add **Boogieboard** as a source, choose USB HID or Bluetooth HID and configure the brush and ink color. Fully close the original VDC application before connecting. Tested on OBS 28.1.2 with real Boogie Board Sync hardware; compatibility with other OBS versions or Boogie Board models is not guaranteed. Verify the SHA-256 checksums in the release before installation.
