# Explorer Status Bar Details

A zero-config [Windhawk](https://windhawk.net/) mod for Windows Explorer that displays file details in the status bar strictly from the Windows Property System — matching right-click **Properties → Details**, with Windows' native formatting, dividers, and progressive narrow-window hiding.

## What it shows

When a single local file is selected, key fields are appended right after the native file size:

- **Images**: File type → Date modified → Dimensions
- **Videos**: File type → Date modified → Duration (`HH:MM:SS`) → Dimensions → Video codec (`H.264`, `HEVC`, `AV1`, `VP9`, etc.) → Frame rate → Total bitrate (`kbps`)
- **Audio**: File type → Date modified → Duration (`HH:MM:SS`) → Bitrate (`kbps`)
- **Other files**: File type → Date modified

| Field | Example | Source |
|---|---|---|
| File type | `PNG Image` | `System.ItemTypeText` (Windows localized description, shown first after file size) |
| Date modified | `2026/12/18 13:08` | `PSFormatForDisplayAlloc(PKEY_DateModified)` (follows system regional format & timezone) |
| Duration | `00:03:45` | `PSFormatForDisplayAlloc(PKEY_Media_Duration)` |
| Dimensions | `1920 x 1080` | `System.Image.Dimensions` / `System.Video.FrameWidth` × `FrameHeight` |
| Video codec | `H.264` / `HEVC` | `System.Video.Compression` / `System.Video.FourCC` (omitted if unavailable) |
| Frame rate | `23.98 frames/second` | `PSFormatForDisplayAlloc(PKEY_Video_FrameRate)` (follows system locale) |
| Total bitrate | `5008kbps` | `PSFormatForDisplayAlloc(PKEY_Video_TotalBitrate)` / `PKEY_Audio_EncodingBitrate` (omitted if unavailable) |

## Design

- **Pure Windows Property System.** Never opens file contents directly and contains zero custom binary parsers or third-party dependencies — status bar output strictly reflects Explorer **Properties → Details** and automatically benefits from any installed Windows Property Handlers or Store media extensions.
- **Zero configuration.** Works out of the box on local & removable drives; safely skips network shares (UNC & mapped `DRIVE_REMOTE`) and cloud-only placeholder files (`OFFLINE` / `RECALL_ON_OPEN` / `RECALL_ON_DATA_ACCESS`), while supporting local symlinks.
- **Native visual dividers.** Renders separators directly via Windows' `ShellStatusBarSeparator` visual style (`DrawThemeBackground`, part 1, state 0, `13rp` height) to match Explorer's built-in status bar.
- **Progressive narrow-window hiding.** When the Explorer window is narrowed, rightmost detail fields drop off cleanly one by one instead of the entire status bar item disappearing at once.
- **True `O(1)` validated LRU cache** (1000 entries). Uses `std::list` + `std::unordered_map`, validating `ftLastWriteTime` and file size so in-place edits or overwrites automatically refresh stale details.
- **Cross-tab safety.** Inspects only the visible active `ShellTabWindowClass` and cross-checks exact byte size against `System.Size` (`propvar`) before appending details.

## Requirements

- Windows 10 or Windows 11
- [Windhawk](https://windhawk.net/) v1.4 or later

## License & Acknowledgments

MIT © 2026 [yzqb](https://github.com/yzqb)  
Portions based on [explorer-status-metadata](https://github.com/VitalSkib/explorer-status-metadata) by VitalS (MIT License).

---

# 资源管理器状态栏详细信息

一款零配置、纯 Windows 属性系统驱动的 [Windhawk](https://windhawk.net/) 文件资源管理器模组：选中单个本地文件时，在底部状态栏原生「文件大小」右侧自动追加文件详细信息，与右键「属性 → 详细信息」保持一致，并采用 Windows 系统原生格式与分隔线样式。

## 显示内容

- **图片文件**：文件类型 → 修改日期 → 分辨率
- **视频文件**：文件类型 → 修改日期 → 时长（`00:00:00`）→ 分辨率 → 视频编码（`H.264`、`HEVC`、`AV1`、`VP9` 等）→ 帧速率 → 总比特率
- **音频文件**：文件类型 → 修改日期 → 时长（`00:00:00`）→ 比特率
- **其他文件**：文件类型 → 修改日期

| 字段 | 示例 | 数据来源 |
|---|---|---|
| 文件类型 | `图像 (png) 文件` | `System.ItemTypeText`（跟随系统语言，紧跟文件大小显示在最前面） |
| 修改日期 | `2026/12/18 13:08` | `PSFormatForDisplayAlloc(PKEY_DateModified)`，跟随系统日期格式与时区 |
| 时长 | `00:03:45` | `PSFormatForDisplayAlloc(PKEY_Media_Duration)` |
| 分辨率 | `1920 x 1080` | `System.Image.Dimensions` / `System.Video.FrameWidth` × `FrameHeight` |
| 视频编码 | `H.264` / `HEVC` | `System.Video.Compression` / `System.Video.FourCC`，系统未提供则不显示 |
| 帧速率 | `23.98 帧/秒` | `PSFormatForDisplayAlloc(PKEY_Video_FrameRate)`，与右键属性页单位一致 |
| 总比特率 | `5008kbps` | `PSFormatForDisplayAlloc(PKEY_Video_TotalBitrate)` / `PKEY_Audio_EncodingBitrate`，读取不到则不显示 |

## 设计特点

- **纯 Windows 属性系统**：不直接打开文件内容、不含任何手写二进制解析器、零第三方依赖，状态栏与右键「属性 → 详细信息」严格保持一致；系统安装了标准 Property Handler 或微软商店编码扩展时自动受益。
- **零配置、开箱即用**：本地磁盘与可移动设备默认启用；自动跳过网络共享盘（UNC 路径与映射网络盘）及云端未下载占位文件（`OFFLINE` / `RECALL_ON_OPEN` / `RECALL_ON_DATA_ACCESS`），同时正常支持本地符号链接。
- **系统原生分隔线**：直接调用 Windows `ShellStatusBarSeparator` 视觉样式（`DrawThemeBackground` Part 1 / State 0、`13rp` 高度），与资源管理器自带分隔线完全一致。
- **窄窗口逐段隐藏**：窗口左右缩窄时，自动从最右侧一节一节隐藏放不下的字段，不再整段瞬间消失。
- **真 `O(1)` 防过期 LRU 缓存（1000 条）**：采用 `std::list + unordered_map` 实现，校验文件修改时间和大小，原地编辑或覆盖后自动刷新。
- **多标签页防串台校验**：仅读取可见活动标签页（`IsWindowVisible`），并将磁盘文件大小与 `System.Size` 传入的字节数精确比对。

## 运行要求

- Windows 10 或 Windows 11
- [Windhawk](https://windhawk.net/) v1.4 及以上版本

## 开源协议与致谢

MIT © 2026 [yzqb](https://github.com/yzqb)  
部分基础框架基于 VitalS 的 [explorer-status-metadata](https://github.com/VitalSkib/explorer-status-metadata)（MIT License）。
