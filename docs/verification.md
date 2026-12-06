# LiteCam verification

Measured on Windows 11 26H2 (build 26300), .NET SDK 10.0.404, Visual Studio 2022 C++ toolchain, on a desktop with NVIDIA RTX 3080 and AMD graphics plus virtual display adapters. All timings are short engineering runs, not a 30-minute soak.

## Automated checks

| Check | Command | Result |
|---|---|---|
| Core logic and real UDP | `dotnet run --project tests/LiteCam.Tests -c Release` | **31/31 PASS** |
| Native channel, bridge, source reader, file loop, stop-to-black | `build\LiteCamNativeTests.exe` | **41/41 PASS** |
| Full synthetic suite | `.\scripts\smoke.ps1` | exit 0; native 41/41, core 31/31, UI, browser and VDO checks |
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
| Single-file setup | Ran `LiteCam-Setup-1.0.5.exe` (61.9 MB) with LiteCam closed | Installed **288 files / 119.7 MB** to `%LOCALAPPDATA%\Programs\LiteCam`, started 1.0.5; the Start Menu target and `Get-StartApps` point to the installed copy; probe reads frames |
| Update download path | `LiteCam.exe --update-download` against a local GitHub-release mock | Checked v9.9.9, downloaded zip, verified SHA-256, extracted files |
| Live GitHub update check | 1.0.4 binary `--check-updates` against public `v1.0.5` | Found v1.0.5 and the release asset URLs |
| Live GitHub update download | 1.0.4 binary `--update-download` | Downloaded the public v1.0.5 asset, verified SHA-256, extracted LiteCam **1.0.5.0** |
| Update apply helper | `scripts/apply-update.ps1` into a temporary target | Copied v1.0.1, restarted it, and the probe enumerated the camera |

The native test uses `C:\Windows\SystemApps\Microsoft.Windows.CloudExperienceHost_cw5n1h2txyewy\media\oobe-intro.mp4` (H.264, 4500×3000, 30 FPS) or `LITECAM_TEST_VIDEO`. It directly loads the source DLL and its COM class (no administrator registration) and confirms the reader receives the published frame, the file loops, Stop clears to black, and a missing file is rejected.

## Native file pipeline measurements

Command: `.\scripts\benchmark.ps1 -Seconds 15 -Video <file>`. Numbers are the app process only; the virtual-camera host/consumer is a separate process. Preview reads one frame per second.

| Source | Frames / 15 s | Rate | App CPU | App memory during | App memory after Stop |
|---|---|---|---|---|---|
| 480×840 H.264 30 FPS | 451 | 29.4 FPS | 1.07% | 99 MB | 46 MB |
| 1920×1080 H.264 60 FPS | 448 | 29.4 FPS (capped to 30) | 2.65% | 192 MB | 46 MB |
| 4500×3000 H.264 30 FPS | 412 | 26.9 FPS | 24.4% | 1,119 MB | 47 MB |
| 1920×1080 60 FPS → 1280×720 60 FPS | 612 / 10.3 s | 59.4 FPS | 8.72% | 292 MB | 81 MB |

### Output-profile measurements

Command: `.\scripts\benchmark.ps1 -Seconds 10 -Video <file> -Width <w> -Height <h>`.

| Source → output | Frames / time | Rate | App CPU | App memory during | After Stop |
|---|---|---|---|---|---|
| 1920×1080 60 FPS → 1920×1080 | 298 / 10.2 s | 29.1 FPS | 3.01% | 304 MB | 53 MB |
| 4500×3000 30 FPS → 3840×2160 | 272 / 10.6 s | 25.7 FPS | 37.1% | 1,460 MB | 78 MB |

The 4K preset is functional but explicitly heavy: it requires the 66,355,264-byte shared frame file and a much larger consumer allocator pool. It is not recommended as a daily setting.

The provisional budget for 480p30 native file mode (<3% CPU, <150 MB) is met. The 1080p60 case is above 150 MB but below the CPU budget. The 4K source case and 4K output profile are **not** within the supplied budget; they are reported honestly as heavy-source/experimental limits. The provisional 400 MB browser working-set ceiling was **exceeded** (450.1 MB peak in the final run); app+browser CPU remained about 1.9%. Browser memory is reported as measured, not as meeting the provisional budget.

Ruling: the D3D11 device-manager readback path measured ~18–20 FPS at 480p and 1080p because each frame copied through a staging surface. It was removed from the default path in favor of Media Foundation CPU decode, which held 29–30 FPS with the CPU/memory numbers above. The trade-off is higher CPU on very large frames.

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
3. **In-place self-overwrite of the running installation.** Update check/download/checksum/extract against public `v1.0.5` and the apply helper into a temporary target were verified. Replacing the currently running install itself was not repeated; the helper restarts a new copy after copying.
4. **A real iPhone running iFacialMocap.** OSC packet flow was verified with independent UDP fixtures and the documented blob layout, not a physical phone. VRChat avatar tracking was not tested.
5. **A real phone/browser VDO.Ninja publisher.** The VDO test used a synthetic canvas publisher inside WebView2. Real phone network, reconnect, and disconnect behavior remain untested.
6. **Tray restore and minimized operation with a real consumer.** Hiding with **X** and full **Tray Exit** were exercised with the installed camera; restoring with a tray double-click/Open LiteCam and running minimized for an extended time with Discord were not.
7. **Five-minute per-mode and 30-minute stability runs.** Current runs are 15–45 seconds.
8. **VR headset eye/lower-face tracking.** Explicitly outside this iPhone ARKit route.

## Commands after installing the camera (user)

```
dist\LiteCam\LiteCamProbe.exe 5   # enumerate LiteCam and read 5 seconds of RGB frames
dist\LiteCam\LiteCam.exe          # Repair/Install if needed, then Start camera
```

If Discord or another consumer shows no video, restart Discord, verify the camera exists in Windows Settings > Bluetooth & devices > Cameras, confirm LiteCam is running, and check that only one output mode is active.
