[English](README.en.md) · [Lua 接口](API.md) · [桌宠脚本](lua/main.lua)

# Summon Bot 桌面伴侣

这份工程用于当前的 ESP-Mosaico V1.2。C 底座负责硬件、中文绘制、表情、液体动画和 USB 更新，Lua 负责页面与交互。默认脚本只读本机 Summon Bot 的运行摘要。现有动画素材分区和原 NAND 文件留在原处，原先运行的 Presence 应用已被替换。

## 从远程仓库准备工程

- 工程位于 `firmware/summon`。在同一工作区的 `vendor/esp-mosaico-bsp` 放置 [ESP-Mosaico BSP](https://github.com/esp-mosaico/esp-mosaico-bsp)，需包含摄像头、交互板、摇杆和网络组件。Windows 脚本从工作区 `tools/idf` 和 `tools/espressif` 使用 ESP-IDF 6.2 preview、S31 工具链和 Python 3.12 环境。工具链及下载的组件不进仓库。在已激活的对应 SDK 终端也可以直接执行 `idf.py --preview -C firmware/summon build`。
- 绑定 USB 时，在 `firmware/summon/host/device.local` 里单独写一行设备序列号，格式为 `SM-` 加板子 Wi-Fi STA MAC 的 12 位十六进制数，去掉冒号。也可用环境变量 `SUMMON_MOSAICO_USB` 指定。序列号文件仅留在本机，离线模拟无需绑定。
- 电脑桥接使用 `SUMMON_DATA_ROOT`，也可设置 `SUMMON_REPO` 指向含有本机 `.env` 的 Summon Bot 源码目录。请勿提交设备配置、照片或真实界面抓图。

## 日常使用

接上有数据传输能力的 USB 线，保持 Summon 桌面客户端运行。电脑重启后只需再执行一次 `.\bridge.ps1`。已经运行时，改完 [lua/main.lua](lua/main.lua) 保存并执行 `.\summon.ps1 push` 即可，不用按 BOOT。

```powershell
Set-Location -LiteralPath '.\firmware\summon'
.\bridge.ps1
.\summon.ps1 info
.\summon.ps1 push
```

左右滑动、短按 AI 键或轻点交互板两侧可以翻页。短按 BOOT 或点击顶部切换反馈。扣放约 1.6 秒会变暗并关闭相机，拿起后恢复原亮度。

- **桌宠**会跟随触摸，轻点眨眼、长按换色。工作时显示当前任务数和群名，状态变化有动画反馈。摇动切换额度并请求刷新。
- **剩余额度**每页显示最多三个账户，轻点翻组。百分比取 Summon 提供的剩余额度，倾斜可改变液面。余额型账户直接显示金额，灰色代表过期，未知数据用横线表示。
- **今日用量**包含 Token、缓存命中率和可用的估算费用。点开始可计时 25 分钟，可暂停，长按下半区重置。
- **硬件**显示两个槽位，拖动调亮度。点交互板切换状态灯，显示相对光照和人体感应，PIR 前一分钟显示预热。插入官方摇杆后可拨动翻页，点卡片校准。
- **拍照**需主动点左侧摄像头卡片。预览按方屏裁切，保存完整画幅的 JPEG。文件从 `photo.jpg`、`photo-002.jpg` 依次编号。点相册浏览，左右滑动切换，点预览返回相机，AI 键或返回退出。照片只保存在板上，导出用下表的 get 命令。

## 让 AI 看见界面

在本目录运行下列命令。模拟器和真机共用 [绘图代码](main/render.inc)、[Lua 库和 JSON 解码](main/runtime.inc)、Lua 5.5、应用脚本和同一份完整字库。输出是本机 PNG，不打开窗口，不启动网页或服务。

```powershell
.\summon.ps1 sim --page all --scene working --tilt 0.2
.\summon.ps1 sim --page quota --scene low --tap 240 210
.\summon.ps1 shot
.\summon.ps1 review
```

- **改之前先看现状**。shot 通过 USB 取回板子下一次成功提交给面板的完整帧，保存为 [device.png](preview/device.png)。可在命令末尾给出其他 PNG 路径。返回信息包含固件版本、启动号、脚本序号、帧号和应用报告。
- **修改后先用模拟器看**。sim 直接运行磁盘里的 Lua，默认不连接板子，也不读取 Summon。用 [preview/sim](preview/sim/) 下的图片观察各页排布、文字和状态。修改 Lua 后直接重跑，修改共用渲染代码会在下次调用时自动用 MSVC 重建模拟器。手动构建用 `.\sim\build.ps1`，需 Visual Studio 2022 C++ x64 构建工具及本工程已下载的 ESP-IDF 组件。
- **部署后看真实像素**。改 Lua 用 push，改 C 用 build.ps1 和 ota。桌宠在线后执行 review，程序按当前页面顺序发送板内滑动和翻组手势，保存 [首页](preview/device/home.png)、[额度](preview/device/quota.png)、额外额度组（如 [第二组](preview/device/quota-2.png)）、[用量](preview/device/usage.png)、[硬件](preview/device/hardware.png)，成功后回到原页面与额度组。按命令返回的路径读取本轮画面，不要把输出目录里旧的其他图片当成当前画面。若看到问题，改同一份脚本或绘图代码，重新部署后看对应真机画面。
- **只看一个动作**。例如 `.\summon.ps1 shot --swipe 396 230 84 230 --duration 180` 或 `.\summon.ps1 shot --tap 240 210` 返回松手后的一帧，保留操作后的板上状态。单次手势时长 40–1600 毫秒。仅在应用用 `board.touch(true)` 接收时有效。真实手指优先，遇到干扰应中断。桌宠只接受模拟翻页、翻组和首页互动。相机或相册开启时禁用取帧。
- **模拟特定场景**。用 `--page home|quota|usage|hardware|all` 选页面，`--scene idle|working|low|empty|offline|completed` 提供样例，`--scene live` 只读一次本机 Summon 摘要。用 `--tilt -0.3` 改水平加速度，`--at 2500` 选模拟毫秒数，`--app` 指向任意单文件 Lua 应用。可传 `--snapshot state.json` 作为桌宠消息，`--events input.json` 提供输入时间线，例如 `[{"at":100,"point":{"x":240,"y":180}},{"at":320,"release":true},{"at":700,"ax":0.5}]`。模拟数据只在这次进程内生效。

**边界**。模拟器运行真实脚本和绘图函数，传感器、按键、文件和外设只用模拟值或返回不可用，无法测量真机性能。USB 取帧读取本次显示传输完成后的 RGB565 缓冲区，按程序坐标导出 480×480 像素。面板旋转和亮度单独返回。玻璃反光、面板色差、坏点、闪烁和实物手感无法通过缓冲区判断。图片可能显示群名、余额与用量，默认只存本机。

## 电脑端命令

| 在本目录执行 | 用途 |
|---|---|
| `.\bridge.ps1` | 在本次 Windows 登录期间后台同步。重复启动不会创建第二个桥接实例。 |
| `.\bridge.ps1 -Stop` | 让后台桥接在下次轮询时退出。 |
| `.\summon.ps1 info` | 查看固件版、分区、启动号、帧数、Lua 状态、模块、字库和错误。 |
| `.\summon.ps1 sync` | 立即同步一次本机 Summon 快照。 |
| `.\summon.ps1 push` | 推送 lua/main.lua 并热切换。也可以在 push 后指定单个 .lua 文件路径。 |
| `.\summon.ps1 reload` | 重新载入当前脚本。 |
| `.\summon.ps1 rollback` | 切到另一份已保存的 Lua 脚本。此命令只切换脚本。 |
| `.\summon.ps1 safe` | 启动内置救援界面。用 push 恢复桌宠。 |
| `.\summon.ps1 ls` | 列出当前应用目录中的可见文件。 |
| `.\summon.ps1 put .\host\font.bin` | 上传完整中文字库。也可以上传其他素材，在本机路径后加板上文件名。相同名称会替换旧素材。 |
| `.\summon.ps1 get photo.jpg .\photo.jpg` | 导出指定文件。目标文件已存在时拒绝覆盖。 |
| `.\summon.ps1 send hello` | 向当前 Lua 应用发送文本。 |
| `.\summon.ps1 event` | 读取一条 Lua 发回的消息。 |
| `.\build.ps1` | 用工作区 ESP-IDF 6.2 preview 和相邻的 ESP-Mosaico BSP 构建。脚本在需要时把空闲的 S 盘符映射到工作区以避开空格。 |
| `.\summon.ps1 ota` | 将 build/summon-mosaico.bin 写入备用固件槽，重启并握手确认。可追加其他同项目应用镜像路径。 |
| `.\summon.ps1 restart` | 重启板子，当前 Lua 应用内存会清空。 |

## 桥接与隐私

桥接只使用已有的本地客户端接口，直接连接回环地址，不另起服务或添加开机项。按当前 Windows 用户读取 Summon 的配置和鉴权信息，USB 下发时间、活动数、简短群名、提案和 Bot 数量、额度、用量摘要。令牌、聊天正文、邮箱和照片不随状态同步。约每两秒更新活动，约每 25 秒刷新额度及用量，摇动可提前请求刷新。连续 10.5 秒没有状态更新时显示等待连接。自定义脚本换用其他应用名后，桥接停止向它推送消息。无线、拍摄、录音和红外发射均需应用显式调用。

## 更新和恢复

- 上位机按 USB 设备标识匹配这块板，串口号可以变化。不要让其他串口工具独占它。板上 USB 命令没有另设密码，只将数据线接到可信主机。
- 脚本最长 192 KiB，运行时每个虚拟机上限 3 MiB。先运行候选首帧，成功后再切换 NAND 中的启动脚本。运行错误会尝试另一份脚本，连续失败退到内置界面。资源放在 `/nand/summon`，单文件 USB 上传上限 8 MiB。无法挂载时只尝试专用 NOR 救援区，保留原 NAND。
- 固件的两个应用槽各 3 MiB。保持 USB 连接到 ota 命令结束。新镜像启动后，电脑需要在 20 秒内确认启动号、显示、存储和 Lua 帧，超时由固件请求引导程序回退。更改引导程序、分区表或 USB 链路本身损坏时仍可能需要 ROM 下载模式。普通脚本和应用固件更新不用运行 install.ps1。
- 板上字库分为内置常用字和后台载入的完整字库。需要重新生成时执行 `py -3.12 host/font.py`，可在命令末尾指定已有的 `dashboard_font.h` 文件。修改内置字需要重新构建底座。仅替换完整字库用 put。

硬件资料见乐鑫的[主板与引脚表](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide.html)、[摄像头指南](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide_camera.html)、[多功能交互模块指南](https://docs.espressif.com/projects/esp-dev-kits/zh_CN/latest/esp32s31/esp-mosaico/user_guide_interact.html)和[官方 BSP](https://github.com/esp-mosaico/esp-mosaico-bsp)。
