[English](API.en.md) · [使用说明](README.md)

# Lua 5.5 接口

应用是一个 UTF-8 文本文件。返回带 name 和 frame 的表。每帧由底座传入开机毫秒数 t 和上一帧间隔 dt，回调返回目标间隔 16–500 毫秒。每帧绘制完成后自动提交。可用基础函数及 math、table、string、utf8，禁止动态载入代码、任意文件路径和系统命令。单帧指令上限约 40 万条，Lua 钩子还检查 2.5 秒预算。把耗时操作分帧处理。

硬件操作失败通常返回 nil 和错误名，参数越界或引脚冲突可能直接引发脚本错误。先检查设备状态和返回值。使用其他应用名时，后台桥接不会注入 Summon 消息。下例可另存为 orbit.lua，用 `.\summon.ps1 push .\orbit.lua` 部署，使用 `.\summon.ps1 push` 回到桌宠。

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

## 板载硬件

| 调用 | 用途 |
|---|---|
| `board.info()` | 返回硬件版本、运行时间、亮度、帧数、堆和 PSRAM 余量、传感器状态及左右模块类型。 |
| `board.buttons() / board.touch()` | 返回 ai、boot 布尔值或触点列表，每点有 x、y、strength。 |
| `board.touch(true)` | 接收面板触点，以及经 USB 请求的单次虚拟手势。仅虚拟点带有 virtual=true。普通 board.touch() 只读真实触摸。涉及硬件输出或隐私的操作应只接受真实输入。 |
| `board.battery()` | 电压、电流、温度、剩余和满充容量、电量、健康、循环、平均功耗、状态标志、充放电时间估算。电量计异步启动，每 15 秒在后台更新样本。 |
| `imu.read() / imu.mag(id)` | 六轴加速度 x/y/z 以 g 计，角速度 gx/gy/gz 以度每秒计。磁力计编号 0、1，分别返回三轴值。 |
| `haptic.buzz(ms,percent)` | 0–1200 毫秒，0–100% 强度，时间为零立即停止。 |
| `board.sleep(seconds) / board.poweroff(true)` | 定时深睡 1–86400 秒或请求硬件关机。固件待确认时禁用。 |
| `board.led(on)` | 仅旧版 V1.0 有可控单色指示灯，V1.2 用交互板灯。 |
| `audio.level(volume,gain)` | 扬声器音量 0–100、麦克风增益 0–42。 |
| `audio.read(frames) / audio.play(pcm)` | 48 kHz 双声道有符号 PCM16 小端，每帧 4 字节。录音每次 32–12000 帧，播放至多 24000 帧。 |
| `audio.tone(hz,ms) / audio.close()` | 播放 45–12000 Hz、最长 400 毫秒的提示音。关闭录音和播放。 |

## 显示与原生动画

| 调用 | 用途 |
|---|---|
| `screen.clear(color) / screen.rect(x,y,w,h,color,r,bottom)` | 原点在左上角，颜色为 0xRRGGBB。圆角和下端渐变色可省略。 |
| `screen.circle(x,y,r,color) / screen.line(x,y,x2,y2,color,width)` | 实心圆和线段，线宽 1–24。 |
| `screen.text(x,y,s,color,size,align) / screen.width(s,size)` | UTF-8，字号 8–98，left、center 或 right。宽度为像素。 |
| `screen.avatar(x,y,r,color,pose,t,gx,gy,jobs)` | 半径 14–184，姿态 idle、sleep、work、wink、wide、swirl、notify、burst。t 毫秒，视线偏移 gx/gy，最多 16 颗任务光点。 |
| `screen.tank(x,y,w,h,pct,tilt,t,color)` | 剩余额度 0–100，斜率限制在 ±0.78，t 为毫秒。 |
| `screen.brightness(pct) / screen.power(on) / screen.rotate(deg)` | 0–100% 亮度，面板开关，旋转 0、90、180、270 度。 |
| `screen.jpeg(name,side) / screen.rgb565(x,y,w,h,data)` | 硬件解码板上 JPEG，返回小端 RGB565 字符串、宽、高。最长边缩放到 16–480。文件上限 1.5 MiB，输入宽高各不超过 1600。解码一次后可反复绘制。 |

## 扩展模块

| 调用 | 用途 |
|---|---|
| `slot.info(side) / slot.rescan(side) / slot.close(side)` | side 为 left 或 right。返回类型、占用、EEPROM 地址、硬件与软件版本、厂商和参数。重新扫描为异步请求。 |
| `camera.open(w,h) / camera.info()` | 左槽 OV3640 或 SC101IOT。省略尺寸使用传感器默认值并开启 UYVY 流。返回宽、高、步幅、帧率和管线状态。 |
| `camera.preview(size,x,y,mirror) / camera.read(mirror)` | PPA 旋转、裁切和颜色转换。预览尺寸 40–480。read 返回 480×480 小端 RGB565，不写存储。 |
| `camera.capture(name,quality,flash,overwrite)` | 拍照返回字节数。质量 1–98 输出完整画幅 JPEG，0 保存原始 UYVY。默认 85，闪光与覆盖均默认关闭。 |
| `camera.exposure(value) / camera.flash(ms)` | 不传曝光值时读取。闪光脉冲 1–100 毫秒。功能取决于具体传感器。 |
| `camera.stream(on) / camera.discard(n) / camera.sleep(on)` | 启停采集、丢弃 1–4 帧、切换传感器低功耗。 |
| `camera.restart() / camera.close()` | 重建采集流或释放左侧 DVP 和控制引脚。 |
| `interact.open(side,mode,brightness)` | auto、touch 或 key，灯亮度 0–255，返回实际模式。 |
| `interact.read(side)` | left、right、light 相对亮度 0–100、raw、motion 和 warm 预热标志。 |
| `interact.led(side,color,index)` | 省略序号控制全部，序号 1–6 控单颗。颜色也可为 6 项 RGB 数组，0 灭灯。 |
| `interact.ir(side,address,command) / interact.close(side)` | 发射 NEC 红外，地址与命令各 0–255。关闭会清灯。 |
| `joystick.open(side,deadzone) / joystick.read(side)` | 死区 0–45%。返回 x、y、raw_x、raw_y、中心、ready 和 keys，按键顺序 B、1、2、3、4。 |
| `joystick.calibrate(side) / joystick.close(side)` | 重新校准或释放摇杆模块。 |

## 存储和消息

| 调用 | 用途 |
|---|---|
| `fs.list() / fs.info()` | 列出最多 2048 个公开文件，查询文件系统类型、总量与占用字节。 |
| `fs.read(name,offset,limit)` | 二进制分段读取，偏移从 0 开始。默认 256 KiB，单次最多 1 MiB。 |
| `fs.write(name,bytes) / fs.remove(name)` | 暂存后改名，或删除。文件名 1–44 位，仅字母、数字、下划线、点和连字符，不允许开头为点、连续点或路径。 |
| `usb.recv() / usb.send(bytes) / usb.status(text)` | 接收队列 6 条，发送队列 8 条，每条最多 4096 字节。状态文本最长 159 字节，由 info 读取。 |
| `json.decode(text)` | 最多 4096 字节、10 层 JSON。Summon Bot 应用发送 refresh 可请求下一次同步刷新额度。 |

## 无线通信

| 调用 | 用途 |
|---|---|
| `wifi.scan() / wifi.connect(ssid,password) / wifi.status()` | 扫描至多 14 个热点，连接为异步，状态返回 IP、RSSI 与频道。配置只保存在 RAM。 |
| `wifi.udp(port) / wifi.send(ip,port,data) / wifi.recv()` | 绑定 UDP 端口，IPv4 数据报至多 1400 字节。非阻塞接收返回数据、来源 IP 和端口。 |
| `espnow.open(channel) / espnow.send(data,mac)` | 频道 1–13，连接 Wi-Fi 时需同频。目的地址省略即广播，最多 250 字节。 |
| `mesh.open(channel,networkId) / mesh.info()` | Mosaico 组网，返回自身、根节点、拓扑和节点位置。 |
| `mesh.contact(edge,on) / mesh.send(service,data,dest)` | 上报 1–4 号边接触，发送最多 64 字节，省略目标为广播。 |
| `bluetooth.advertise(name) / bluetooth.scan(seconds)` | 非连接 BLE 广播名最长 26 字节，被动扫描 1–60 秒。 |
| `bluetooth.spp() / bluetooth.send(data)` | 启动需认证的经典蓝牙串口服务，单次发送最多 512 字节。 |
| `wpan.open(channel,pan,addr) / wpan.send(frame) / wpan.read()` | IEEE 802.15.4 原始帧，频道 11–26，帧长 3–125 字节，不含 FCS。 |
| `radio.read() / radio.close()` | 读取 BLE、SPP、ESP-NOW 或组网消息，含 kind、id、rssi、service、data。切换不兼容无线模式前先关闭。 |

## 自定义扩展

| 调用 | 用途 |
|---|---|
| `bus.pins(side) / bus.close()` | 返回下表的 GPIO 序列，或释放裸引脚和总线。 |
| `bus.gpio(side,i,value,pullup) / bus.adc(side,i)` | 传布尔值输出，传 nil 读取输入，可开上拉。ADC 返回原始值。 |
| `bus.pwm(side,i,hz,duty)` | 单路 PWM，50–30000 Hz，占空比 0–1023。无参数调用停止。 |
| `bus.dac(side,code)` | 每槽索引 5 的 DAC 低速直流输出，0–4095，省略 code 则停止。 |
| `bus.touch(side,i) / bus.compare(side,i,level)` | 独占触摸控制器时读取触摸原始采样。比较器阈值 level 为 0–7，对应 VDD 的 0–70%。 |
| `bus.i2c(addr,writeBytes,n)` | V1.2 外部 I²C1，100 kHz。7 位地址，收发各至多 512 字节。0x50 和 0x51 保留。不与相机同时操作同一设备。 |
| `bus.spi(side,clk,mosi,miso,cs,bytes)` | 软件 SPI 模式 0，最多 512 字节，返回读回的字节。两个硬件 SPI 主机供屏幕和 NAND 使用。 |
| `bus.uart_open(side,tx,rx,baud) / bus.uart(bytes,ms)` | UART1，8N1，9600–2000000 波特，每次最多 1024 字节，读取等待 0–160 毫秒。无参数 uart_open 关闭。 |

### 空槽引脚索引

i 是下面的逻辑索引。引脚表也列出了保留脚，不能把 GPIO 号直接当作索引传入。

| i | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 排针位置 | 2 | 4 | 6 | 8 | 12 | 11 | 1 | 3 | 5 | 7 | 9 | 13 | 15 |
| H2 left GPIO | 53 | 48 | 13 | 12 | 4 | 15 | 55 | 19 | 18 | 17 | 16 | 33 | 34 |
| H1 right GPIO | 46 | 47 | 11 | 10 | 5 | 38 | 49 | 52 | 54 | 37 | 40 | 59 | 58 |

只能在模块管理器判定为空闲且未插模块的槽上直接操作引脚。右侧索引 7–11 与 I²S 复用，音频首次初始化后保留至下次重启。右侧 12–13 为 UART0 控制台。左右排针物理 10 号脚负责 EEPROM 选择，14、16 号为外部 I²C。左侧 12–13 与 USB Serial/JTAG 复用，本底座的 USB 通信用独立的 USB OTG。插上官方模块后使用对应模块 API。引脚功能及供电详见[官方引脚表](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide.html)。

### USB 帧

数据线为本机受信任管理通道，使用 TinyUSB CDC。小端帧头为 `<4sBBHI`，依次为 SM01、命令、结果码、序号、载荷字节数。请求的结果码为 0，响应复用命令和序号，非零结果码附错误文本。载荷最大 4096 字节。操作码和文件分块见 [transport.py](host/transport.py) 与 [link.c](main/link.c)。固件确认必须携带本次启动号。

取帧操作码 15 的载荷为空或五个小端 uint16，分别是起点 x、y、终点 x、y 和手势毫秒数。响应固定头为 `<6I3H2B`，含快照号、启动号、脚本序号、帧号、显示时间、数据长度、宽、高、旋转角、亮度和编码，末尾附 UTF-8 应用报告。16 按快照号与字节偏移分块读取，17 按快照号释放。12 秒无访问自动释放。编码 0 为高字节在前的 RGB565，编码 1 每段为小端 uint16 重复次数与一对原始像素字节。参考 [frames.py](host/frames.py)。
