# 多音乐软件适配说明书（网易云音乐 / QQ 音乐 / Spotify 等）

`GTA6-SodaRadio` 通过 Windows 原生 **SMTC（系统媒体传输控制）** 控制播放/暂停/切歌，并通过 **WASAPI** 精准控制指定播放器进程的音量淡入淡出。

因此无需修改代码，只要修改 `<Larp>\soda-radio\config.ini` 中的 `[player]` 段，即可适配绝大多数主流音乐软件。

---

## 一、常见音乐软件配置模板

打开 `<Larp>\soda-radio\config.ini`，将 `[player]` 段替换为以下对应模板并保存，重启控制器（或重开游戏）即生效。

### 1. 汽水音乐（默认）

```ini
[player]
aumid_keywords = 汽水,soda,qishui,luna,bytedance
process_names = sodamusic.exe,sodamusiclauncher.exe
launcher_path = %LOCALAPPDATA%\Programs\Soda Music\SodaMusicLauncher.exe
```

### 2. 网易云音乐（PC 客户端）

```ini
[player]
aumid_keywords = cloudmusic,网易云,netease
process_names = cloudmusic.exe
launcher_path =
```

> 提示：若 `--test` 未检测到会话，请在网易云音乐「设置 -> 常规 / 快捷键」中确认已启用系统媒体键/系统媒体控制，并手动播放一首歌后再暂停。

### 3. QQ 音乐（PC 客户端）

```ini
[player]
aumid_keywords = qqmusic,qq音乐,tencent
process_names = qqmusic.exe
launcher_path =
```

> 提示：QQ 音乐需在「设置 -> 常规设置」中开启系统媒体控制支持（较新版本默认开启），启动后先手动点播一次「我喜欢」歌单再暂停。

### 4. 酷狗音乐

```ini
[player]
aumid_keywords = kugou,酷狗
process_names = kugou.exe
launcher_path =
```

### 5. Spotify

```ini
[player]
aumid_keywords = spotify
process_names = spotify.exe
launcher_path = %APPDATA%\Spotify\Spotify.exe
```

### 6. Apple Music（Windows 商店版）

```ini
[player]
aumid_keywords = applemusic,apple
process_names = applemusic.exe
launcher_path =
```

### 7. 浏览器网页版听歌（Edge / Chrome 网页版音乐或 B 站 / YouTube Music）

```ini
# Edge 浏览器示例
[player]
aumid_keywords = msedge,edge
process_names = msedge.exe
launcher_path =

# Chrome 浏览器示例
[player]
aumid_keywords = chrome
process_names = chrome.exe
launcher_path =
```

> 提示：使用浏览器时建议只保留一个播放音乐的标签页，避免切到视频标签页时被 SMTC 接管。

---

## 二、如何适配任意其他播放器（通用 3 步法）

如果你用的是小众本地播放器（如 Foobar2000、MusicBee、LX Music 洛雪音乐、YesPlayMusic 等），按以下 3 步即可完成配置：

### 第 1 步：查出播放器的 SMTC 标识（`aumid_keywords`）

1. 打开你的音乐软件，**播放一首歌**（暂停也可以，但必须先播过一次）。
2. 在终端运行自检命令：

```powershell
python "<你的Larp目录>\soda-radio\soda_radio_controller.py" --test
```

3. 观察输出中的 `SMTC sessions:` 这一行，例如：

```text
SMTC sessions:  ['YesPlayMusic.exe', 'Microsoft.XboxGamingOverlay_8wekyb3d8bbwe!App']
```

把括号里属于你播放器的关键字（例如 `yesplaymusic`）填进 `config.ini` 的 `aumid_keywords`。

### 第 2 步：查出播放器的进程名（`process_names`）

打开任务管理器 ->「详细信息」，找到该音乐软件的 `.exe` 名称（例如 `YesPlayMusic.exe`），用小写填进 `process_names`。多个进程名用英文逗号隔开。

> 作用：`process_names` 用于 WASAPI 独立音量淡入淡出。如果填错，播放/暂停仍能工作，但不会有 350ms 平滑淡入淡出效果。

### 第 3 步：验证配置生效

保存 `config.ini` 后再次运行：

```powershell
python "<你的Larp目录>\soda-radio\soda_radio_controller.py" --test
```

看到如下两项均正常，即说明适配成功：
- `Matched AUMID:` 显示你的播放器名称（不是 `None`）
- `WASAPI sessions:` 大于或等于 `1`

---

## 三、常用参数说明（`[general]` 段）

```ini
[general]
udp_host = 127.0.0.1
udp_port = 27654
fade_duration_ms = 350      ; 上下车淡入淡出时长（毫秒），设为 0 可关闭淡入淡出
fade_steps = 14             ; 淡入淡出平滑步数
heartbeat_timeout_s = 8.0   ; 游戏退出/崩溃后多少秒自动暂停音乐
enter_skip_guard_s = 2.5    ; 上车后多少秒内忽略系统自动切台信号
station_change_skip = true  ; 设为 false 则仅用 ] / [ 快捷键切歌，忽略游戏内切台
auto_launch = true          ; 设为 false 则上车时不自动启动播放器
```

---

## 四、常见问题排查

1. **修改 `config.ini` 后没有生效？**
   控制器只在启动时读取一次 `config.ini`。请重启游戏，或在任务管理器结束后台 `pythonw.exe` 后重新启动控制器。
2. **`--test` 显示 `SMTC sessions: []`？**
   - 确认音乐软件已经**点过一次播放**（刚打开软件不点播放时，Windows 不会创建 SMTC 会话）；
   - 确认该软件设置里没有关闭「Windows 系统媒体控制 / 全局媒体键」。
3. **同时开着浏览器和音乐软件，上车却把浏览器视频播起来了？**
   把 `aumid_keywords` 改成只匹配你的音乐软件（不要包含 `edge`/`chrome`），并确认 `--test` 输出的 `Matched AUMID` 指向音乐软件而非浏览器。
4. **不想让游戏内切台键触发切歌？**
   在 `config.ini` 里把 `station_change_skip` 改成 `false`，之后只通过 `]` / `PageDown`（下一首）和 `[` / `PageUp`（上一首）手动切歌。
