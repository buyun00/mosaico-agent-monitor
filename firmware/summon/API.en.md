[简体中文](API.md) · [Usage](README.en.md)

# Lua 5.5 reference

An app is a single UTF-8 text file returning a table with name and frame. Each frame receives uptime t and the elapsed time dt in milliseconds. Return the desired interval from 16 to 500 ms. The firmware presents the frame automatically. Base functions, math, table, string and utf8 are available. Dynamic code loading, arbitrary file paths and OS commands are disabled. The Lua hook checks a budget of about 400,000 instructions and 2.5 seconds per frame. Split expensive work across frames.

Hardware failures typically return nil and an error name. Invalid arguments or pin conflicts may raise script errors. Check capabilities and results. The background bridge does not inject Summon messages into apps with other names. Save this example as orbit.lua and deploy with `.\summon.ps1 push .\orbit.lua`. Run `.\summon.ps1 push` to return to the companion.

```lua
return {
  name = "Orbit",
  frame = function(t, dt)
    local a = imu.read() or {x=0, y=0}
    screen.clear(0x060B11)
    screen.avatar(240, 205, 98, 0x597C91, "idle", t, a.x*24, a.y*24, 3)
    screen.text(240, 350, "Orbit", 0x77E7C2, 28, "center")
    return 33
  end
}
```

## Onboard hardware

| Call | Purpose |
|---|---|
| `board.info()` | Board revision, uptime, brightness, frames, free heap and PSRAM, sensors and slot types. |
| `board.buttons() / board.touch()` | Read ai and boot booleans or touch points with x, y and strength. |
| `board.touch(true)` | Accept panel touches and one virtual gesture per USB request. Only virtual points have virtual=true. Plain board.touch() reads physical input only. Require physical input for private or hardware-changing controls. |
| `board.battery()` | Voltage, current, temperature, capacities, charge, health, cycles, average power, flags and time estimates. The gauge starts asynchronously and updates samples every 15 seconds. |
| `imu.read() / imu.mag(id)` | Acceleration x/y/z in g, angular velocity gx/gy/gz in degrees per second. Each magnetometer (0 or 1) returns three axes. |
| `haptic.buzz(ms,percent)` | Duration 0–1200 ms, strength 0–100%. Zero duration stops immediately. |
| `board.sleep(seconds) / board.poweroff(true)` | Timed deep sleep for 1–86400 seconds or request hardware shutdown. Disabled during firmware trials. |
| `board.led(on)` | Only V1.0 has a software-controlled status LED. Use module LEDs on V1.2. |
| `audio.level(volume,gain)` | Speaker volume 0–100, microphone gain 0–42. |
| `audio.read(frames) / audio.play(pcm)` | 48 kHz stereo signed PCM16 little-endian, 4 bytes per frame. Record 32–12000 frames or play up to 24000 per call. |
| `audio.tone(hz,ms) / audio.close()` | Play 45–12000 Hz for up to 400 ms. Close recording and playback. |

## Display and native animation

| Call | Purpose |
|---|---|
| `screen.clear(color) / screen.rect(x,y,w,h,color,r,bottom)` | Top-left origin. Use 0xRRGGBB. Corner radius and bottom gradient color are optional. |
| `screen.circle(x,y,r,color) / screen.line(x,y,x2,y2,color,width)` | Filled circle and line, width 1–24. |
| `screen.text(x,y,s,color,size,align) / screen.width(s,size)` | UTF-8, size 8–98. Align left, center or right. Width is in pixels. |
| `screen.avatar(x,y,r,color,pose,t,gx,gy,jobs)` | Radius 14–184. Use idle, sleep, work, wink, wide, swirl, notify or burst. Time in ms, gaze offset gx/gy and up to 16 orbiting dots. |
| `screen.tank(x,y,w,h,pct,tilt,t,color)` | Fill 0–100%, slope bounded to ±0.78, time in ms. |
| `screen.brightness(pct) / screen.power(on) / screen.rotate(deg)` | Brightness 0–100%, display power and rotation in 90° increments. |
| `screen.jpeg(name,side) / screen.rgb565(x,y,w,h,data)` | Hardware decode a stored JPEG into a little-endian RGB565 string, width and height. Fit longest side to 16–480. Limit 1.5 MiB and 1600 pixels per dimension. Reuse decoded pixels for redraws. |

## Expansion modules

| Call | Purpose |
|---|---|
| `slot.info(side) / slot.rescan(side) / slot.close(side)` | Use left or right as side. Read type, owner, EEPROM address, versions, vendor and parameters. Rescan is asynchronous. |
| `camera.open(w,h) / camera.info()` | Left slot OV3640 or SC101IOT. Omit dimensions for the configured UYVY stream. Returns dimensions, stride, frame rate and pipeline state. |
| `camera.preview(size,x,y,mirror) / camera.read(mirror)` | PPA rotation, crop and color conversion. Preview size 40–480. Read returns 480×480 little-endian RGB565 without saving. |
| `camera.capture(name,quality,flash,overwrite)` | Returns bytes written. Quality 1–98 saves full-frame JPEG, 0 stores sensor UYVY. Default 85, flash and overwrite both off. |
| `camera.exposure(value) / camera.flash(ms)` | Omit exposure to read it. Flash pulses last 1–100 ms. Support depends on sensor. |
| `camera.stream(on) / camera.discard(n) / camera.sleep(on)` | Start or stop capture, discard 1–4 frames, toggle sensor power-down. |
| `camera.restart() / camera.close()` | Restart streaming or release left-slot DVP and control pins. |
| `interact.open(side,mode,brightness)` | Use auto, touch or key. LED brightness 0–255. Returns selected mode. |
| `interact.read(side)` | Left and right inputs, relative light 0–100, raw ADC, motion and warmup flag. |
| `interact.led(side,color,index)` | Omit index for all or select 1–6. Alternatively pass six RGB values. Zero turns LEDs off. |
| `interact.ir(side,address,command) / interact.close(side)` | Transmit NEC infrared, address and command 0–255 each. Closing clears LEDs. |
| `joystick.open(side,deadzone) / joystick.read(side)` | Dead zone 0–45%. Returns x, y, raw_x, raw_y, center, ready and keys ordered B, 1, 2, 3, 4. |
| `joystick.calibrate(side) / joystick.close(side)` | Recalibrate or release the joystick. |

## Storage and messaging

| Call | Purpose |
|---|---|
| `fs.list() / fs.info()` | List up to 2048 visible files. Query filesystem type, total and used bytes. |
| `fs.read(name,offset,limit)` | Binary read from byte offset 0 by default. Default length 256 KiB, up to 1 MiB. |
| `fs.write(name,bytes) / fs.remove(name)` | Stage and rename a file or remove it. Names are 1–44 ASCII letters, digits, underscores, dots or hyphens. No leading dots, double dots or paths. |
| `usb.recv() / usb.send(bytes) / usb.status(text)` | Receive up to 6 queued messages, send up to 8, max 4096 bytes each. Status is up to 159 bytes and appears in info. |
| `json.decode(text)` | Up to 4096 bytes and 10 JSON levels. The Summon Bot app sends refresh to request a quota refresh on the next sync. |

## Radios

| Call | Purpose |
|---|---|
| `wifi.scan() / wifi.connect(ssid,password) / wifi.status()` | Scan up to 14 APs. Connect asynchronously and read IP, RSSI and channel. Credentials stay in RAM. |
| `wifi.udp(port) / wifi.send(ip,port,data) / wifi.recv()` | Bind a UDP port. IPv4 datagrams up to 1400 bytes. Nonblocking receive returns bytes, source IP and port. |
| `espnow.open(channel) / espnow.send(data,mac)` | Channels 1–13. Match any connected Wi-Fi channel. Omit MAC to broadcast. Up to 250 bytes. |
| `mesh.open(channel,networkId) / mesh.info()` | Mosaico networking with device ID, root, topology and node positions. |
| `mesh.contact(edge,on) / mesh.send(service,data,dest)` | Report contact for edges 1–4. Send up to 64 bytes, omitting the destination for broadcast. |
| `bluetooth.advertise(name) / bluetooth.scan(seconds)` | Nonconnectable BLE advertising name up to 26 bytes. Passive scan 1–60 seconds. |
| `bluetooth.spp() / bluetooth.send(data)` | Start an authenticated classic Bluetooth serial service, send up to 512 bytes. |
| `wpan.open(channel,pan,addr) / wpan.send(frame) / wpan.read()` | Raw IEEE 802.15.4 frames on channels 11–26, length 3–125 bytes excluding FCS. |
| `radio.read() / radio.close()` | Read BLE, SPP, ESP-NOW or network events with kind, id, rssi, service and data. Close before switching incompatible modes. |

## Custom expansion

| Call | Purpose |
|---|---|
| `bus.pins(side) / bus.close()` | Return the GPIO sequence below or release raw pins and buses. |
| `bus.gpio(side,i,value,pullup) / bus.adc(side,i)` | Write a boolean or pass nil to read with optional pull-up. ADC reads raw values. |
| `bus.pwm(side,i,hz,duty)` | One PWM output at 50–30000 Hz and duty 0–1023. Call with no arguments to stop. |
| `bus.dac(side,code)` | Low-speed DC DAC output on index 5 of either slot, 0–4095. Omit code to stop. |
| `bus.touch(side,i) / bus.compare(side,i,level)` | Sample raw capacitive values when the controller is free. Comparator level 0–7 maps to 0–70% VDD. |
| `bus.i2c(addr,writeBytes,n)` | External I²C1 on V1.2, 100 kHz. 7-bit addresses, 512 bytes each way. 0x50 and 0x51 reserved. Avoid accessing devices controlled by a live camera. |
| `bus.spi(side,clk,mosi,miso,cs,bytes)` | Software SPI mode 0, up to 512 bytes, returns received data. Hardware SPI controllers drive display and NAND. |
| `bus.uart_open(side,tx,rx,baud) / bus.uart(bytes,ms)` | UART1, 8N1, 9600–2000000 baud, 1024 bytes per call, 0–160 ms timeout. Call uart_open without arguments to close. |

### Empty slot pin mapping

Use the logical index i below. The table includes reserved pins. Never supply a GPIO number as an index.

| i | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Header pin | 2 | 4 | 6 | 8 | 12 | 11 | 1 | 3 | 5 | 7 | 9 | 13 | 15 |
| H2 left GPIO | 53 | 48 | 13 | 12 | 4 | 15 | 55 | 19 | 18 | 17 | 16 | 33 | 34 |
| H1 right GPIO | 46 | 47 | 11 | 10 | 5 | 38 | 49 | 52 | 54 | 37 | 40 | 59 | 58 |

Direct pin access requires a physically empty slot marked free by the module manager. Right indices 7–11 share I²S and stay reserved after audio initialization until reset. Right indices 12–13 are the UART0 console. Header pin 10 selects EEPROM addresses and pins 14 and 16 carry external I²C. Left indices 12–13 share USB Serial/JTAG. This firmware uses the separate USB OTG controller for the PC. Use the module API for installed hardware. Refer to the [official pin table](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide.html) for functions and supply pins.

### USB frames

TinyUSB CDC is a trusted local management channel. Each little-endian header uses `<4sBBHI` with SM01, command, result, sequence and payload size in bytes. Requests set result to zero. Responses echo command and sequence. Nonzero results carry error text. Maximum payload is 4096 bytes. See [transport.py](host/transport.py) and [link.c](main/link.c) for opcodes and file chunks. The firmware acknowledgment includes the current boot ID.

Frame opcode 15 takes no payload or five little-endian uint16 values for start x, y, end x, y and duration in milliseconds. The response uses `<6I3H2B` for snapshot ID, boot ID, script sequence, frame number, presentation time, payload size, width, height, rotation, brightness and encoding, followed by the UTF-8 app report. Opcode 16 takes the snapshot ID and byte offset. Opcode 17 releases the snapshot by ID. Idle snapshots expire after 12 seconds. Encoding 0 is high-byte-first RGB565. Encoding 1 uses runs of a little-endian uint16 count and one pair of wire-order pixel bytes. See [frames.py](host/frames.py).
