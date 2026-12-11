# GTA6-SodaRadio

将 GTA 6（LarpCity + ViceHook）车载电台无缝替换为电脑上的 **汽水音乐**（或任意支持 Windows SMTC 的音乐播放器：网易云音乐、QQ 音乐、Spotify、Apple Music 等）在线歌单播放。

- **上车自动淡入播放**：进入载具瞬间平滑 350ms 淡入播放你的在线歌单
- **下车自动淡出暂停**：离开载具平滑 350ms 淡出并暂停（自动恢复原音量，不影响游戏外手动听歌）
- **零显存与音频管线侵入**：不修改 `audio.rpf`，不占用显存，不引发音频爆音或游戏崩溃
- **全快捷键控制**：游戏内直接切歌、开关联动，支持 `ViceHook` 热重载
- **适配 GTA 6（RAGE 9）128 位 Entity 句柄 ABI**

---

## 架构原理

```text
GTA 6 (game_scarlett_master.exe / LarpCity v1.3.1+)
  └── ViceHook.dll (0.3.2+)
        └── mods/SodaRadio.asi  (10Hz 轮询载具状态 + 快捷键监听)
              │  UDP 127.0.0.1:27654 (非阻塞 JSON 事件 + 2s 心跳)
              ▼
        soda-radio/soda_radio_controller.py (Windows 后台守护进程)
              ├── Windows SMTC (winrt): 播放 / 暂停 / 上一首 / 下一首 / 读取曲目名
              └── Windows WASAPI (pycaw): 仅针对音乐播放器进程平滑淡入淡出
```

---

## 环境要求

- Windows 10 / 11 (x64)
- **LarpCity v1.3.1+**（支持 `user.ps1` 自动加载）
- **ViceHook 0.3.2+**（放置于 `<Larp>\mods\ViceHook.dll`）
- **Python 3.10+**（安装时勾选 `Add Python to PATH`）
- **汽水音乐 PC 客户端**（或其他支持 Windows 全局媒体控制 SMTC 的播放器）

---

## 快速安装（推荐：一键安装脚本）

1. 下载本仓库 Release 压缩包并解压（或 `git clone` 本仓库）。
2. 双击运行 **`Install.cmd`**，在弹窗中选择你的 LarpCity 根目录（包含 `bin\launch.ps1` 和 `mods\` 的 `Larp` 文件夹）。
   - 脚本会自动完成：安装 Python 依赖 -> 部署 `mods\SodaRadio.asi` -> 部署 `soda-radio\` 控制器与配置 -> 在 `user.ps1` 中无损写入自启动段。
3. 使用前准备：
   - 打开 **汽水音乐**，点开你的 **「我喜欢的音乐」** 歌单播放一下再暂停（向 Windows SMTC 注册当前播放会话）。
   - 进入 GTA 6 **设置 -> 音频**，将 **`开启载具收音机`** 设为 **`关闭`**（保留主音量与引擎音效）。
4. 照常启动 LarpCity 进游戏，上车即自动响起你的歌单。

### 卸载

双击运行 **`Uninstall.cmd`** 并选择同一个 `Larp` 文件夹，即可清理 `mods\SodaRadio.asi`、`soda-radio\` 以及 `user.ps1` 中的自启动段（不影响存档与其它配置）。

---

## 手动安装（高级用户）

```powershell
# 1. 安装依赖
pip install -r requirements.txt

# 2. 复制插件与控制器（将 <LARP> 替换为你的 Larp 目录）
Copy-Item dist\SodaRadio.asi "<LARP>\mods\SodaRadio.asi"
New-Item -ItemType Directory -Force "<LARP>\soda-radio"
Copy-Item controller\soda_radio_controller.py, controller\test_sim.py, config.ini "<LARP>\soda-radio\"
```

然后在 `<LARP>\user.ps1` 末尾追加自启动代码（参考 `scripts/install.ps1`），或手动运行：

```powershell
pythonw "<LARP>\soda-radio\soda_radio_controller.py"
```

---

## 游戏内快捷键

| 按键 | 功能 |
| :--- | :--- |
| `]` 或 `PageDown` | 下一首 |
| `[` 或 `PageUp` | 上一首 |
| `F8` | 开关 SodaRadio 联动（左上角弹出 ON/OFF 提示） |
| `Insert` | ViceHook 热重载 `.asi` 插件 |

---

## 切换为其他音乐播放器（网易云 / QQ 音乐 / Spotify 等）

完整配置模板与任意小众播放器适配教程见 **[多音乐软件适配说明书 (PLAYERS.md)](PLAYERS.md)**。

简要示例——编辑 `<LARP>\soda-radio\config.ini` 中的 `[player]` 段即可：

```ini
# 网易云音乐示例
[player]
aumid_keywords = cloudmusic,网易云,netease
process_names = cloudmusic.exe
launcher_path =

# QQ 音乐示例
[player]
aumid_keywords = qqmusic,qq音乐,tencent
process_names = qqmusic.exe
launcher_path =

# Spotify 示例
[player]
aumid_keywords = spotify
process_names = spotify.exe
launcher_path =
```

修改后运行自检命令验证是否匹配到播放器会话：

```powershell
python "<LARP>\soda-radio\soda_radio_controller.py" --test
```

---

## 从源码编译 `SodaRadio.asi`

无需安装 Visual Studio，安装轻量 `ziglang` 即可一键编译 64 位原生 DLL：

```powershell
pip install ziglang
.\scripts\build.ps1
```

产物输出到 `dist\SodaRadio.asi`（亦兼容 MinGW-w64 `gcc` 或 `clang`）。

---

## 常见问题

- **上车没声音？**
  1. 运行 `python <LARP>\soda-radio\soda_radio_controller.py --test`，确认 `Matched AUMID` 不是 `None`（若为 `None`，请先在汽水音乐里手动点一次播放再暂停）。
  2. 检查 `<LARP>\mods\ViceHook.log` 是否包含 `plugin SodaRadio.asi loaded` 与 `natives: ped=1 in_veh=1`。
  3. 检查 `<LARP>\soda-radio\controller.log` 查看实时收包与播放状态。
- **离线测试（不开 GTA 6）**：
  启动控制器后，执行 `python controller\test_sim.py enter_vehicle` / `next_track` / `exit_vehicle` 即可模拟上下车与切歌。

---

## License

[MIT](LICENSE)
