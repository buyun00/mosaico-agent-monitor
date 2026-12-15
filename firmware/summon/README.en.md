[简体中文](README.md) · [Lua reference](API.en.md) · [Companion](lua/main.lua)

# Summon Bot desktop companion

This project targets the connected ESP-Mosaico V1.2. The C firmware handles hardware, fonts, expressions, animated liquid and USB updates. Lua controls the pages and interactions. The default app reads a summary from the local Summon Bot desktop client. It has replaced the previous Presence firmware while preserving the animation partition and existing NAND files.

## Preparing a checkout

- This project lives at `firmware/summon`. Place the [ESP-Mosaico BSP](https://github.com/esp-mosaico/esp-mosaico-bsp) with camera, interaction, joystick and network components in `vendor/esp-mosaico-bsp` at the workspace root. The Windows scripts use ESP-IDF 6.2 preview, the S31 toolchain and Python 3.12 under `tools/idf` and `tools/espressif`. The toolchain and downloaded components are external. From a matching activated SDK terminal you can also use `idf.py --preview -C firmware/summon build`.
- For USB, put the device serial on one line in `firmware/summon/host/device.local`. It consists of `SM-` followed by the 12 hexadecimal digits of the board's Wi-Fi station MAC without colons. Alternatively set `SUMMON_MOSAICO_USB`. Keep the binding local. Offline simulation does not require it.
- The PC bridge reads `SUMMON_DATA_ROOT`. You can also set `SUMMON_REPO` to the Summon Bot checkout containing the local `.env`. Keep device settings, photos and captured frames out of source control.

## Everyday use

Connect a USB data cable and run the Summon desktop client. Start `.\bridge.ps1` once after each Windows login. Once the bridge is running, save edits to [lua/main.lua](lua/main.lua) and use `.\summon.ps1 push`. No BOOT press is required.

```powershell
Set-Location -LiteralPath '.\firmware\summon'
.\bridge.ps1
.\summon.ps1 info
.\summon.ps1 push
```

Swipe horizontally, tap AI, or use the two interaction module controls to change pages. Tap the header or briefly press BOOT to toggle feedback. Laying the screen face down for 1.6 seconds dims it and closes the camera. Picking it up restores the previous brightness.

- **Companion** follows touch, winks on tap and changes color on a long press. It shows the number of jobs and active room while running. Status changes trigger animations. Shake to cycle quotas and request a refresh.
- **Remaining quota** displays up to three entries at once. Tap to advance, tilt to move the liquid. Percentages represent remaining quota as reported by Summon. Balance entries show amounts. Gray values are stale and missing data appears as dashes.
- **Usage today** shows tokens, cache hit rate and available cost estimates. Start and pause a 25-minute timer or long press the lower half to reset it.
- **Hardware** shows both expansion slots. Drag the brightness slider or tap the interaction tile to toggle status lighting. The tile shows relative light and motion, with a minute of PIR warmup. Move a connected joystick to switch pages or tap its tile to recalibrate.
- **Photos** require a tap on the left camera tile. The preview is square and the JPEG keeps the full frame. Filenames start at `photo.jpg`, then `photo-002.jpg`. Tap the album button to browse, swipe to switch photos, or return to preview. AI or Back exits the camera. Photos remain on the board until exported with get.

## Seeing what the app renders

Run the commands in this directory. The simulator and device share [drawing code](main/render.inc), [Lua libraries and JSON decoding](main/runtime.inc), Lua 5.5, the application and the full font. All output is local PNG data. No window, website or server is started.

```powershell
.\summon.ps1 sim --page all --scene working --tilt 0.2
.\summon.ps1 sim --page quota --scene low --tap 240 210
.\summon.ps1 shot
.\summon.ps1 review
```

- **Inspect current output**. shot requests the next complete frame successfully sent to the panel over the display bus and saves it to [device.png](preview/device.png) via USB. An optional path selects a different PNG. Metadata includes firmware, boot ID, script sequence, frame number and app report.
- **Preview edits offline**. sim runs Lua from disk. By default it does not open the board or contact Summon. Inspect the images under [preview/sim](preview/sim/) for layout, text and states. Rerun after Lua edits. Changes to shared drawing code trigger an automatic MSVC build. For a manual build use `.\sim\build.ps1`. Requires Visual Studio 2022 x64 C++ tools and the managed components from this firmware project.
- **Inspect deployed pixels**. Use push for Lua, or build.ps1 and ota for C. Once the companion is online, review navigates via on-board gestures. It saves [home](preview/device/home.png), [quota](preview/device/quota.png), extra groups such as [group 2](preview/device/quota-2.png), [usage](preview/device/usage.png) and [hardware](preview/device/hardware.png). On success the initial page and quota group are restored. Read the filenames in the current response to avoid using unrelated old files. If needed, adjust the same Lua or drawing code, deploy and inspect the affected device frames again.
- **Follow a gesture**. For example, `.\summon.ps1 shot --swipe 396 230 84 230 --duration 180` or `.\summon.ps1 shot --tap 240 210` returns the release frame and leaves the resulting state on the board. Duration is 40–1600 ms. Only apps using `board.touch(true)` accept virtual input. Physical input takes precedence. The companion limits simulated input to navigation, quota groups and companion interaction. Capture is disabled while the camera or album is open.
- **Select a scene**. Use `--page home|quota|usage|hardware|all` with a sample `--scene idle|working|low|empty|offline|completed`. Use `--scene live` to read one local Summon summary. Set horizontal acceleration with `--tilt -0.3`, simulated milliseconds with `--at 2500`, and a single-file Lua app with `--app`. Supply an initial message via `--snapshot state.json` or timed events via `--events input.json`, for example `[{"at":100,"point":{"x":240,"y":180}},{"at":320,"release":true},{"at":700,"ax":0.5}]`. Simulated inputs last only for the current process.

**Limits**. The simulator runs the app and drawing functions. Sensors, buttons, storage and peripherals are mocked or unavailable. Simulator timing cannot measure board performance. USB returns the RGB565 frame after the display transfer completes, exported as 480×480 application pixels. Brightness and panel rotation are reported separately. This cannot measure reflections, physical color response, dead pixels, flicker or tactile feedback. Images may show room names, balances and usage. They are stored locally by default.

## PC commands

| Run in this directory | Purpose |
|---|---|
| `.\bridge.ps1` | Start the background bridge for this login. Only one instance holds the lock. |
| `.\bridge.ps1 -Stop` | Stop the bridge at its next poll. |
| `.\summon.ps1 info` | Read version, partition, boot ID, frames, Lua status, modules, font readiness and errors. |
| `.\summon.ps1 sync` | Send one local Summon snapshot. |
| `.\summon.ps1 push` | Hot-load lua/main.lua or pass the path of a single Lua file after push. |
| `.\summon.ps1 reload` | Reload the current script. |
| `.\summon.ps1 rollback` | Select the other saved Lua slot. This only changes the script. |
| `.\summon.ps1 safe` | Select the built-in rescue screen. Use push to restore the companion. |
| `.\summon.ps1 ls` | List public files in the application directory. |
| `.\summon.ps1 put .\host\font.bin` | Upload the complete font. Other assets accept an optional device filename after the local path. Existing assets with the same name are replaced. |
| `.\summon.ps1 get photo.jpg .\photo.jpg` | Download a named file. Existing local files are never overwritten. |
| `.\summon.ps1 send hello` | Send a string to the running Lua application. |
| `.\summon.ps1 event` | Read one outgoing Lua event. |
| `.\build.ps1` | Build with the workspace ESP-IDF 6.2 preview and adjacent ESP-Mosaico BSP. The wrapper maps an unused S drive to the workspace when necessary for paths with spaces. |
| `.\summon.ps1 ota` | Write build/summon-mosaico.bin to the inactive slot, restart and confirm over USB. An optional argument selects another application image for this project. |
| `.\summon.ps1 restart` | Restart the board, losing in-memory Lua state. |

## Bridge and privacy

The bridge calls the existing desktop client via loopback. It adds no server or login item. It reads the current Windows user's local Summon configuration and credentials. USB carries the time, activity count, a short room label, idea and bot counts, quotas and usage totals. The snapshot excludes access tokens, chat bodies, email addresses and photos. Activity is refreshed about every two seconds and quotas and usage about every 25 seconds. Shake to request an earlier refresh. The UI indicates disconnection after 10.5 seconds without updates. The bridge stops sending data when an app with a different name is loaded. Wireless, capture, recording and infrared transmission require explicit application calls.

## Updates and recovery

- The host matches this board by USB identity. Its COM number can change. Close other serial tools that hold the port. The USB management protocol has no separate password, so use a trusted host.
- Lua source is limited to 192 KiB and each VM to 3 MiB. The candidate must draw its first frame before the saved NAND selection changes. On runtime failure the firmware tries the other script, then rescue on repeated failure. Files live in `/nand/summon`. USB uploads are limited to 8 MiB per asset. A dedicated NOR recovery area covers NAND mount failures without formatting NAND.
- Both firmware slots hold 3 MiB each. Keep USB connected until ota returns. The PC checks boot identity, display, storage and Lua frames and must acknowledge the trial image within 20 seconds of startup. On timeout the firmware requests a bootloader rollback. Changing the bootloader, partition map or losing the USB control path can still require ROM download mode. Routine Lua and firmware updates do not use install.ps1.
- Built-in glyphs cover the UI while the full font loads in the background. Regenerate both with `py -3.12 host/font.py`, optionally passing a path to an existing `dashboard_font.h`. Changing built-in glyphs requires a firmware build. Replacing only the external font uses put.

See Espressif's [board and pin guide](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide.html), [camera guide](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide_camera.html), [interaction module guide](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide_interact.html) and [official BSP](https://github.com/esp-mosaico/esp-mosaico-bsp).
