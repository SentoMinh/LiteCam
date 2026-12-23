# LiteCam verification

Measured on Windows 11 26H2 (build 26300), .NET SDK 10.0.404, Visual Studio 2022 C++ toolchain, on a desktop with NVIDIA RTX 3080 and AMD graphics plus virtual display adapters. All timings are short engineering runs, not a 30-minute soak.

## Automated checks

| Check | Command | Result |
|---|---|---|
| Core logic and real UDP | `dotnet run --project tests/LiteCam.Tests -c Release` | **31/31 PASS** |
| Native channel, bridge, source reader, file loop, stop-to-black | `build\LiteCamNativeTests.exe` (default hardware path and `LITECAM_DISABLE_D3D=1` CPU fallback) | **55/55 PASS** in both modes |
| Full synthetic suite (last full run, v1.0.5) | `.\scripts\smoke.ps1` | exit 0; native 41/41, core 31/31, UI, browser and VDO checks (native tests since expanded to 55) |
| Native release build | `.\scripts\build-native.ps1` | 0 warnings, 0 errors |
| Desktop build | `dotnet build src\LiteCam.App\LiteCam.App.csproj -c Release` | 0 warnings, 0 errors |
| UI smoke and screenshot | `dotnet run --project src\LiteCam.App -c Release -- --ui-smoke` | exit 0, compact **480×232 client**, `artifacts\ui.png` |
| Synthetic WebView2 receiver, 30 s | `--browser-smoke --seconds 30` | 928 frames in 32.6 s; app CPU 0.41%, browser CPU 1.45%; app 64.8 MB, browser peak 450.1 MB; **0 browser processes after Stop** |
| Synthetic VDO.Ninja publisher and receiver, 45 s | `--vdo-smoke` | 1,300 frames; publisher 640×480, not paused; 3.07 Mbps |
| Missing-camera baseline | `build\LiteCamProbe.exe` before registration | `0x80070490` (`ERROR_NOT_FOUND`), as expected |
| Installed camera probe, stopped | `dist\LiteCam\LiteCamProbe.exe 1` after UAC install | Enumerated **LiteCam (Windows Virtual Camera)**; read 30 RGB frames, 30 black while stopped |
| Installed camera + file playback | bridge `LC_Open`/`LC_Play` with H.264 sample, then `LiteCamProbe.exe 3` | Enumerated camera; **91 RGB frames, 0 black in 3 s** through Frame Server |
| Camera-device path | bridge `LC_PlayDevice` using the LiteCam virtual camera as the input device | Enumerated device, captured **59 frames in 2 s**; real UVC/capture-card input untested |
| Live source switch while output runs | 1280×720 60 output; started a 4500×3000 H.264 file, then changed the file path through the UI | Pipeline restarted without removing the virtual camera; status returned to 24–30 source FPS, format controls stayed disabled, and `LiteCamProbe` read **30 frames, 0 black** |
| Close to tray | Real title-bar **X** click while a 1280×720 H.264 file was running | Window hidden (`MainWindowHandle 0`), process stayed alive, tray icon shown; `LiteCamProbe` read **31 frames while hidden**, so capture continued |
| Tray Exit | Right-clicked the LiteCam tray icon and chose **Exit** | Process exited; the probe returned **0x80070490**, so the virtual camera was removed |
| Start Menu shortcut | Normal launch, then `Get-StartApps`; also ran `--ui-smoke` after deleting the link | Created `LiteCam.lnk` targeting the app; `Get-StartApps` lists **LiteCam**; the smoke run left the link absent |
| Single-file setup | Ran `LiteCam-Setup-1.1.2.exe` (61.9 MB) with LiteCam closed | Installed **288 files / 119.7 MB** to `%LOCALAPPDATA%\Programs\LiteCam`, started 1.1.2; the Start Menu target and `Get-StartApps` point to the installed copy; **Start camera** / **Camera: installed**, probe reads black frames while stopped |
| End-to-end hardware path | Installed 1.1.0, 1280×720 30 output from a 4500×3000 H.264 file, **Start camera**, then `LiteCamProbe.exe 1` | Status **29–31 FPS**; UI showed **0.4–0.6% app CPU** and 396–441 MB; probe read **60 RGB frames, 1 black** through Frame Server |
| Combined Install & start | Removed the camera CLSID registration, launched packaged 1.1.2 (video file 1280×720 30), read the main button, clicked **Install & start** | Button read **Install & start** with **Camera: not registered** and there is no separate Install/Repair menu item; one click ran the elevated install (`LiteCamSource-5f42010d.dll`, log `install: success`), status changed to **Camera installed. Starting output.** then **Camera running**; probe read **31 RGB frames, 0 black** |
| GitHub issue reporting (dry run) | Launched with `LITECAM_ISSUE_URL_FILE` to capture the URL; clicked Start on a non-media file, opened **More → Report a problem on GitHub**, and clicked Start on a nonexistent video path | Unsupported-video error auto-produced a pre-filled `https://github.com/SentoMinh/LiteCam/issues/new` URL titled `LiteCam error: Start output`; manual item produced `LiteCam problem report`; paths, URLs and SIDs were scrubbed (`<path>`, `[url hidden]`); expected validation error “Choose an existing video file.” did not open a report |
| Update download path | `LiteCam.exe --update-download` against a local GitHub-release mock | Checked v9.9.9, downloaded zip, verified SHA-256, extracted files |
| Live GitHub update check | 1.1.1 binary `--check-updates` against public `v1.1.2` | Found v1.1.2 and the release asset URLs (the first immediate check hit GitHub release-propagation cache; the retry found it) |
| Live GitHub update download | 1.1.1 binary `--update-download` | Downloaded the public v1.1.2 asset, verified SHA-256, extracted LiteCam **1.1.2.0** |
| Update apply helper | `scripts/apply-update.ps1` into a temporary target | Copied v1.0.1, restarted it, and the probe enumerated the camera |

The native test uses `C:\Windows\SystemApps\Microsoft.Windows.CloudExperienceHost_cw5n1h2txyewy\media\oobe-intro.mp4` (H.264, 4500×3000, 30 FPS) or `LITECAM_TEST_VIDEO`. It directly loads the source DLL and its COM class (no administrator registration) and confirms the reader receives the published frame, the file loops, Stop clears to black, and a missing file is rejected.

## Native file pipeline measurements

Command: `.\scripts\benchmark.ps1 -Seconds 10 -Video <file> -Width <w> -Height <h> -Fps <fps>`. Numbers are the LiteCam app process only; Frame Server and any camera consumer are separate processes. The benchmark copies a preview frame once per second. Peak memory is the maximum working set sampled during playback. After Stop the bridge trims the working set, so the after-Stop column is low; private commit is higher.

Machine: AMD Ryzen 7 7800X3D (8 logical processors), NVIDIA RTX 3080, Windows 11 26H2. Test videos: Windows 11 `oobe-intro.mp4` (4500×3000 H.264 30 FPS), `2026-11-03 17-39-56.mp4` (1920×1080 H.264 60 FPS), and `2.mp4` (480×840 H.264 30 FPS).

### v1.1.0 hardware path (D3D11 decode + GPU video processor + staging readback)

| Source → output | Frames / run time | Rate | App CPU | Peak memory | After Stop |
|---|---|---|---|---|---|
| 480×840 30 FPS → 640×480 30 | 302 / 10.44 s | 28.9 FPS | **0.65%** | 165 MB | 2.4 MB (trimmed) |
| 1920×1080 60 FPS → 1280×720 60 | 603 / 10.41 s | 57.9 FPS | **0.90%** | 179 MB | 2.4 MB |
| 1920×1080 60 FPS → 1920×1080 60 | 602 / 10.42 s | 57.8 FPS | **1.31%** | 194 MB | 2.4 MB |
| 4500×3000 30 FPS → 640×480 30 | 303 / 10.44 s | 29.0 FPS | **0.97%** | 374 MB | 2.4 MB |
| 4500×3000 30 FPS → 3840×2160 30 | 303 / 10.46 s | 29.0 FPS | **1.92%** | 429 MB | 2.4 MB |

The run-time rate includes reader/D3D setup and close. Frame-counter slopes inside the 10-second window were 30.4 FPS for 30 FPS runs and 60.4 FPS for 60 FPS runs (sample timing is not sub-millisecond exact); QPC deadline pacing removed the earlier frame-drop/early-wake issue in the 60 FPS cases.

### Before acceleration (v1.0.5 CPU decode path, same machine and files)

| Source → output | Frames / run time | Rate | App CPU | Peak memory | After Stop |
|---|---|---|---|---|---|
| 4500×3000 30 FPS → 640×480 30 | 281 / 10.41 s | 27.0 FPS | 24.28% | 1,152 MB | 136 MB |
| 4500×3000 30 FPS → 3840×2160 30 | 283 / 10.40 s | 27.2 FPS | 38.53% | 1,457 MB | 132 MB |
| 1920×1080 60 FPS → 1280×720 60 | 603 / 10.18 s | 59.2 FPS | 6.71% | 293 MB | 49 MB |
| 1920×1080 60 FPS → 1920×1080 60 | 607 / 10.19 s | 59.6 FPS | 6.21% | 305 MB | 54 MB |

**v1.1.0 change:** 4K source → 480p CPU fell **96%** (24.28% → 0.97%) and peak memory fell **68%** (1,152 → 374 MB); 4K source → 4K CPU fell **95%** (38.53% → 1.92%) and peak memory fell **71%** (1,457 → 429 MB); 1080p60 → 720p60 CPU fell **87%** (6.71% → 0.90%) and peak memory fell **39%** (293 → 179 MB); 1080p60 → 1080p60 CPU fell **79%** (6.21% → 1.31%) and peak memory fell **36%** (305 → 194 MB).

### CPU fallback (`LITECAM_DISABLE_D3D=1`, final code)

| Source → output | Frames / run time | Rate | App CPU | Peak memory | After Stop |
|---|---|---|---|---|---|
| 4500×3000 30 FPS → 640×480 30 | 289 / 10.32 s | 28.0 FPS | 25.32% | 1,169 MB | 2.4 MB |
| 4500×3000 30 FPS → 3840×2160 30 | 286 / 10.37 s | 27.6 FPS | 35.21% | 1,390 MB | 2.3 MB |

Hardware and fallback paths produced matching colour on a 1280×720 `oobe-intro.mp4` frame (mean BGR 204.87,204.47,203.85 vs 204.88,204.46,203.85; same pillar bars and colours visually; the two snapshots were taken moments apart, so pixel values are not bit-identical). Hardware acceleration is automatic; the CPU reader remains the fallback when D3D11, a hardware adapter, or the hardware reader path is unavailable.

### Pipeline changes behind the numbers

- File playback uses Media Foundation with a D3D11 device manager, hardware transforms and a reusable staging texture. CPU decode is kept as the fallback.
- `fitFrame` now special-cases Media Foundation's already-scaled 1:1 frames as row copies plus bar fills instead of a scalar per-pixel loop; the producer writes directly into the inactive shared-frame slot instead of staging through a local buffer and a second memcpy.
- The camera media source consumes the shared slot directly (zero-copy read) and converts BGRA→NV12 with SSE2 (measured 3.97 ms → 1.41 ms per 1920×1080 frame in the standalone microbenchmark).
- Browser RGBA→BGRA frames use an SSE2 1:1 path. File/device pacing uses QPC deadlines and a high-resolution waitable timer.
- The UI refreshes camera health (registry + source DLL hash) every 5 seconds and on state changes instead of every second.

### Budgets and caveats

The provisional 480p30 CPU budget (<3%) is met with a wide margin on the hardware path (0.65–0.97%). Peak working set is still 165–179 MB for 480p/720p and 374–429 MB for a 4K source because the shared frame file (66,355,264 bytes), decoder surfaces, staging texture and .NET runtime are all live; the 150 MB provisional memory target is not met for those cases. The 4K output preset is no longer CPU-heavy on the hardware path (1.92% CPU, 429 MB peak), but 4K still uses more GPU and memory than 1080p and selecting it shows a higher-load status note. On the CPU fallback, 4K remains heavy (25-35% CPU, 1.17-1.39 GB). The provisional 400 MB browser working-set ceiling was exceeded in the v1.0.5 browser run (450.1 MB peak); browser code was unchanged in v1.1.0.

Ruling: the earlier D3D11 manager experiment was re-evaluated in 1.1.0. With an explicit staging-texture readback and `ID3D10Multithread` protection, the hardware path sustained 30/60 FPS at 0.65–1.92% app CPU on this machine, so it is now the default file path with automatic CPU fallback.

Ruling: a Rust rewrite was evaluated and not pursued. The measured hot path is Media Foundation decode plus D3D11/GPU readback (and, for VDO, WebView2); the managed UI sits at roughly 0.2% CPU while idle. Rewriting the C++ COM media source/bridge or WinForms shell in Rust would not change hardware decode cost and would add COM/WinRT interop risk; targeted native changes delivered the large gain instead.

## Security and behavior checks

- Core tests reject `file:`, look-alike hosts, non-443 ports, userinfo, and publishing links; they accept only HTTPS VDO.Ninja receiver links.
- Receiver datagrams over 16 KB are dropped; non-finite and malformed values are rejected; valid values clamp to 0–1.
- The OSC test sends a real UDP datagram, receives the exact `/tracking/face/v1` blob, observes neutral after phone silence, and observes silence after Stop.
- The browser is created with host objects disabled, permissions denied, downloads/popups blocked, and navigation restricted to the receiver host. Frames are one bounded shared buffer with one in-flight frame and an acknowledgement before reuse.
- The source/staging DLL exports `DllRegisterServer`/`DllUnregisterServer`; the installer script creates the fixed-size `frames.bin` (66,355,264 bytes), grants the LiteCam user read/write access to frame data only (no delete), and grants Frame Server read access.

## Not verified in this session

These remain untested or require a physical device. They are not claimed as passing:

1. **Discord call preview / multiple simultaneous consumers.** The virtual camera is installed and `LiteCamProbe.exe` enumerates it and reads frames, but interactive Discord camera selection, call preview, and multiple consumers were not tested.
2. **A real physical camera/capture-device source.** Media Foundation enumeration, invalid-device rejection, and the capture loop were exercised using the LiteCam virtual camera as the input device (59 frames/2 s); this environment exposed no physical UVC/capture card, so a real device was not tested. Select the device in LiteCam to verify.
3. **In-place self-overwrite of the running installation.** Update check/download/checksum/extract against public `v1.1.2` and the apply helper into a temporary target were verified. Replacing the currently running install itself was not repeated; the helper restarts a new copy after copying.
4. **A real iPhone running iFacialMocap.** OSC packet flow was verified with independent UDP fixtures and the documented blob layout, not a physical phone. VRChat avatar tracking was not tested.
5. **A real phone/browser VDO.Ninja publisher.** The VDO test used a synthetic canvas publisher inside WebView2. Real phone network, reconnect, and disconnect behavior remain untested.
6. **Tray restore and minimized operation with a real consumer.** Hiding with **X** and full **Tray Exit** were exercised with the installed camera; restoring with a tray double-click/Open LiteCam and running minimized for an extended time with Discord were not.
7. **Five-minute per-mode and 30-minute stability runs.** Current benchmark and smoke runs are 10–45 seconds.
8. **VR headset eye/lower-face tracking.** Explicitly outside this iPhone ARKit route.
9. **Hardware acceleration across other GPU vendors/drivers or on a system with no D3D11 device.** Only the NVIDIA RTX 3080 desktop was benchmarked; the CPU fallback path was exercised with `LITECAM_DISABLE_D3D=1`.
10. **Submitting a real GitHub issue.** The pre-filled issue URL, title, body, scrubbing, automatic trigger and dedup logic were verified through `LITECAM_ISSUE_URL_FILE` (the browser was not opened during the test). GitHub requires an authenticated user to press **Submit new issue**; no test issue was actually posted.

## Commands after installing the camera (user)

```
dist\LiteCam\LiteCamProbe.exe 5   # enumerate LiteCam and read 5 seconds of RGB frames
dist\LiteCam\LiteCam.exe          # Repair/Install if needed, then Start camera
```

If Discord or another consumer shows no video, restart Discord, verify the camera exists in Windows Settings > Bluetooth & devices > Cameras, confirm LiteCam is running, and check that only one output mode is active.
