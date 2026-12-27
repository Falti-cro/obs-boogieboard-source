# Boogieboard Source (experimental 0.1.0)

Native OBS Studio input source compatible with Windows x64 / OBS 28.1.2 SDK. Add **Boogieboard** to a scene; it renders a 2000×1376 transparent ink canvas directly (no Window Capture).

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
- Save handwriting as transparent PNG
- Mouse simulation with nine pressure levels for experimentation
- Experimental Bluetooth connectivity; USB support is planned
The goal: make natural handwriting look great in OBS, in real time, without unnecessary distractions.

## Test with mouse
Right-click the source → Interact. Draw with left mouse; 1–9 set pressure even during a stroke. B/R/G/U/W change ink color; S saves transparent PNG, C clears. Global source-specific color, clear and save hotkeys are available in OBS Settings. Brush settings are shared for every input: arc-length resampling, smoothed positions/pressure, quadratic hand stabilization, elliptical directional nib, contour polish, taper, and antialiasing and supersampling. 2× recommended; 4× is used on pen-up and export, 2× while drawing.

## Bluetooth test
Pair Boogie Board Sync with Windows first, fully exit VDC (including tray), then open the source's properties and click Connect Bluetooth. The code targets the custom HID-over-SPP RFCOMM service, not an assumed COM-port channel. Leave address blank for a single already-paired device named Sync, or provide its MAC if needed. A worker thread decodes manufacturer-framed capture reports; OBS log reports connection status. The Capture command changes the device's runtime mode; on disconnect the adapter requests file mode and closes the socket. It does not erase, save hardware files, change firmware, or install drivers. Physical erase-completed reports optionally clear the software canvas; PC save hotkey is independent of hardware save. Calibrate hardware pressure and coordinates in real hardware tests.

## Shared input contract
`ink::Sample` = normalized x, y, pressure (0..1), monotonic milliseconds, pen down, origin. Every input adapter feeds `ink::Document::push()` using the same normalized event. `syncproto::usb_report()` is a fixture-level USB HID parser only: real Windows USB HID transport and its calibration are pending hardware validation. No USB driver or feature command is sent by this build. The Bluetooth implementation follows the manufacturer's public Android SDK and has parser/reference tests; runtime validation on a Windows board is outstanding.

## Build
GitHub Actions uses the existing 28.1.2 Windows SDK source and binary/dependency cache keys from this repository's former Light FX workflow. Light FX remains in Git history only. Builds produce manual DLL/data ZIP and separate setup ZIP; no automatic release or tag.
