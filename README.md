# LiteCam for Windows

LiteCam is a small Windows 11 app with one output switch:

- **Virtual camera** — serves a local video file, a Windows camera/capture device, a VDO.Ninja receiver, or phone video to Discord and other Windows camera consumers.
- **VRChat OSC** — receives iFacialMocap expressions from an iPhone and sends VRChat's native `/tracking/face/v1` OSC blob.

Exactly one pipeline runs at a time. Switching stops the old pipeline and releases its browser/decoder/camera resources before the next starts. The app remembers separate camera and OSC settings.

## Requirements

- Windows 11 x64 (build 22000 or later for the virtual-camera API).
- .NET 10 SDK and Visual Studio 2022 C++ Build Tools only when building from source.
- WebView2 Runtime for VDO.Ninja mode. It is present with Microsoft Edge on Windows 11; the packaged app is self-contained for .NET.
- A Direct3D 11-capable GPU with hardware video decode for the accelerated file path; Media Foundation CPU decode is the automatic fallback.
- An iPhone with TrueDepth and iFacialMocap for OSC mode.
- Administrator approval once for the combined **Install & start** action. The camera source must be registered under `HKLM` because Windows Frame Server runs in another session.

## Package

```
dotnet build src/LiteCam.App/LiteCam.App.csproj -c Release
./scripts/build-native.ps1
./scripts/package.ps1
```

The result is `dist\LiteCam\LiteCam.exe` and `dist\LiteCam-win-x64.zip`. The package contains the self-contained .NET app, the native bridge/source DLLs, install/remove scripts, and this documentation.

Run `scripts\package.ps1 -SkipNative -SkipUi` to repackage an existing native build. The packaged UI smoke starts the app off-screen and writes `artifacts\ui.png`.

## First run

1. Start `LiteCam.exe`.
2. Choose **Virtual Camera**, select a source and format. Until the camera is installed, the single main action button reads **Install & start**. Press it and approve the UAC prompt once: LiteCam copies a versioned `LiteCamSource-<hash>.dll` and the fixed frame file to `C:\ProgramData\LiteCam`, restricts frame-data access, registers the COM media source, and then starts output. It does not touch OBS or any other camera. **Setup log** in the **Camera** menu opens `C:\ProgramData\LiteCam-setup.log`; the same menu shows whether the camera is installed, not registered, or needs repair, and holds **Remove camera**.
3. Once installed, the button reads **Start camera**. If the camera is missing, unregistered, or outdated (for example after an update that changed `LiteCamSource.dll`), it reads **Install & start** again: one press runs the elevated install/repair and then starts output. There is no separate Install camera menu item.
4. LiteCam creates the camera device when the app starts. It is visible in Windows and Discord while LiteCam is running; **Start camera** supplies video frames, and **Stop** leaves the device visible but black. Exiting LiteCam from the tray or **Remove camera** removes it. Restart Discord if LiteCam does not appear. Camera enumeration and probe reads are verified; Discord call preview was not tested here (see `docs/verification.md`).
5. To remove the camera later, open the **Camera** menu and press **Remove camera**. This unregisters only LiteCam's CLSID and leaves other cameras alone.

The camera writes a bounded two-slot shared frame file. Frame Server maps it read-only; the app never sends screenshots, base64, or an unbounded queue. A missing/stale source produces black after 1.5 seconds.

## Tray behavior

Closing the window with **X** hides LiteCam in the notification area and keeps the active source and virtual camera running. **More** > **Minimize to tray** does the same. Double-click the tray icon or choose **Open LiteCam** to restore the window. To fully exit, right-click the tray icon and choose **Exit**; that stops output, saves settings, and removes the virtual camera device. A first-time balloon points to the tray menu.

## Start Menu shortcut

A normal launch creates or refreshes a per-user shortcut named **LiteCam** at `%APPDATA%\Microsoft\Windows\Start Menu\Programs\LiteCam.lnk`, so typing "LiteCam" in the Start menu search finds it. The shortcut points at the running copy and is updated if the app folder moves. UI-smoke and CLI modes do not create it.

## Sharing

The release zip can be extracted and run anywhere. To share one file, use `LiteCam-Setup-<version>.exe` from the GitHub release. It is a self-contained setup that installs the full app for the current user to `%LOCALAPPDATA%\Programs\LiteCam`, starts it, and does not require a separate .NET install. Close LiteCam from the tray before running the setup again. Settings live in `%LOCALAPPDATA%\LiteCam`, so reinstalling keeps them. To remove the app later, exit LiteCam, choose **Camera** > **Remove camera**, then delete the install folder and the `LiteCam.lnk` shortcut.

## Camera sources

- **Video file** — decoded through Media Foundation, scaled before RGB32 readback, looped, aspect-preserved with letterboxing, and supports 0/90/180/270 rotation and mirror. When a hardware GPU is available, the bridge uses D3D11 hardware decode with GPU scaling and reuses a staging texture for readback; otherwise it falls back to CPU decode. Unsupported codecs report an error; supported codecs are whatever Media Foundation can decode on the machine (the tested sample is H.264). In the 1.1.0 benchmark, a 4500×3000 H.264 file ran at 30 FPS using 0.97% CPU (374 MB peak) at 640×480 and 1.92% CPU (429 MB peak) at 3840×2160, versus 24.3–38.5% CPU and 1.15–1.46 GB on the CPU path.
- **Camera device** — enumerates Windows-visible cameras and capture cards through Media Foundation and opens the selected device only while started. This removes OBS for typical UVC/DirectShow devices. Cameras that Windows cannot enumerate still cannot be captured; OBS Virtual Camera is itself selectable, but then OBS must still be running.
- **VDO.Ninja / Phone video** — loads the receiver page in an isolated, muted, no-host-object WebView2. Only HTTPS `vdo.ninja`/`www.vdo.ninja` **view** links (not publishing links) are accepted. Remote content cannot call native functions. Raw RGBA frames travel through one bounded shared buffer with one in-flight frame.
- VDO.Ninja/Phone mode never opens a physical camera and requests no microphone. Camera-device mode opens only the selected device and mutes its audio.
- While running, changing source, device, profile, FPS, rotation, mirror, or loop restarts the active source and keeps the virtual camera device available; output is briefly black during the switch.

Output profiles are 640×480, 1280×720, 1920×1080, or 3840×2160, at 15, 30, or 60 FPS. The 4K preset uses a larger shared frame buffer and more GPU/memory; with hardware decode it measured 1.92% CPU and 429 MB peak at 30 FPS, while the CPU fallback measured 35.2% CPU and 1.39 GB. Format changes apply after Stop/Start. Preview is off by default and reads the same published frame; it does not start a second decoder. Larger sources are scaled to the selected output profile; selecting a profile does not make the source decode cheaper.

## VRChat OSC

1. Install iFacialMocap on the iPhone and put the phone on the same reachable Wi-Fi network.
2. Select **VRChat OSC** in LiteCam, enter the iPhone's IPv4 address, a local receive port (default 49983), and VRChat's OSC destination (default `127.0.0.1:9000`).
3. In iFacialMocap, set the destination to this PC's address and the receive port above. Allow local-network access.
4. Enable OSC in VRChat and use an avatar with Face Tracking / Use All Tracking Keys.
5. Press **Start OSC**. The receiver accepts only the configured phone address and drops malformed/non-finite packets. It sends at most 30 updates per second, clamps values, sends neutral after one second of phone silence, and sends neutral again on Stop before closing the socket. No OSC sends continue in camera mode.

**Calibrate neutral** records the current expression as a baseline; **Reset calibration** restores the natural value. The app does not run a face-estimation model: it maps the phone's ARKit expressions to VRChat Unified Expressions and leaves unsupported keys at zero. Legacy avatar parameter mappings are not automatically compatible; VRCFaceTracking is a separate workflow.

A headset that hides your upper face prevents reliable iPhone ARKit tracking. Publishing VDO.Ninja video and ARKit tracking simultaneously on one iPhone is not promised; you may need to switch the phone's foreground app.

## Updates

Use **More** > **Check for updates** or the tray menu. It reads the latest GitHub Release for `SentoMinh/LiteCam`, compares the tag version with the running assembly, downloads `LiteCam-win-x64.zip`, verifies the release's SHA-256 asset, extracts it, then launches `scripts/apply-update.ps1` after LiteCam exits. The helper waits for the process, copies the new files, and restarts LiteCam.

- Public repository: unauthenticated GitHub access works.
- Private repository: set a read-only `LITECAM_GITHUB_TOKEN` environment variable before starting LiteCam.
- After an update that changes `LiteCamSource.dll`, the main button reads **Install & start** and the **Camera** button shows **repair**; press **Install & start** once and approve UAC so Frame Server uses the new source, then output starts.
- Tag releases as `v1.2.3` and push the tag. `.github/workflows/release.yml` builds the native DLLs, packages the app, writes `LiteCam-win-x64.zip.sha256`, and publishes the release.
- The update code is unsigned. Only use releases from the repository you trust.

## Reporting problems

When LiteCam hits an unexpected error, it opens a pre-filled new-issue page on GitHub (`SentoMinh/LiteCam`) in the default browser; review the details and press **Submit new issue**. GitHub requires a signed-in user to create an issue, so LiteCam cannot submit silently without embedding a credential. **More** > **Report a problem on GitHub** opens the same form manually.

Reports include the app version, Windows version/architecture, output mode, source kind, output format/options, error message and stack trace. VDO.Ninja/receiver URLs, source file paths, phone/IP settings, user-profile names and account SIDs are not included; error text is scrubbed for URLs and user paths before the page opens. Repeated identical errors are only auto-opened once per five minutes.

## Security and privacy

- Full VDO.Ninja URLs may include access tokens and are not written to logs.
- The browser page has WebView2 host objects disabled, permissions denied, downloads and popups blocked, and navigation restricted to the allow-listed receiver host.
- The camera source is a normal user-level COM media source, not a kernel driver. Installer ACLs allow users to write only the frame data, not the DLL or installation directory.
- The phone receiver binds only in OSC mode and filters by the configured sender address.

## Verification

See `docs/verification.md` for the commands, measured numbers, and the explicitly untested physical-device / installed-consumer items.

## Build and test

```
dotnet run --project tests/LiteCam.Tests -c Release
./scripts/build-native.ps1
./build/LiteCamNativeTests.exe
dotnet run --project src/LiteCam.App -c Release -- --ui-smoke
./scripts/benchmark.ps1 -Seconds 30
./scripts/smoke.ps1
```

`scripts/smoke.ps1` runs native, core, UI, synthetic WebView2, and synthetic VDO.Ninja checks. It does not install the camera or require elevation. Camera consumer tests (`build\LiteCamProbe.exe`) require the camera to be installed and will report `ERROR_NOT_FOUND` before installation.

`scripts\package.ps1 -Version <version>` produces the self-contained folder and zip; `scripts\build-setup.ps1 -Version <version>` then wraps that zip into the single-file setup executable and SHA-256 file.

## Limitations

No public code signing, recording, scene composition, cloud relay, iOS app, or built-in face-estimation model. This first release does not run both outputs simultaneously.
