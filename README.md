# Explorer Status Bar File Info

A [Windhawk](https://windhawk.net/) mod for Windows File Explorer that displays key details about the selected file in the status bar, right alongside the native file size.

![Before and after comparison in File Explorer status bar](assets/preview.png)

![Adaptive narrow-window hiding demo](assets/demo.gif)

## What It Shows

When a single file is selected, the status bar displays details based on file type:

- **Images**: File type · Date modified · Dimensions
- **Videos**: File type · Date modified · Duration · Dimensions · Frame rate · Bitrate
- **Audio**: File type · Date modified · Duration · Bitrate
- **Other files**: File type · Date modified

Unavailable fields are automatically omitted.

## Features

- **Native appearance**: Draws Windows' own status bar dividers and formats all values through the Windows Property System so dates, units, language, and timezone match Explorer natively.
- **Adaptive narrow-window layout**: Automatically hides fields from right to left as the window gets narrower instead of hiding the entire selection block at once (x64).
- **Fast and up to date**: Caches results for instant browsing and automatically refreshes when a file's size or modification time changes.
- **Safe by default**: Works on local and removable drives (including local symlinks and downloaded cloud files), and skips network shares and cloud-only placeholders to avoid freezes or unwanted downloads.
- **Zero configuration**: Works out of the box with no settings required.

## Requirements

- Windows 10 or Windows 11 (x64 recommended for adaptive narrow-window hiding)
- [Windhawk](https://windhawk.net/) v1.4 or later

## License & Credits

MIT © 2026 [yzqb](https://github.com/yzqb)  
Based on [Explorer Status Bar Metadata](https://windhawk.net/mods/explorer-status-metadata) by VitalS (MIT License).

---

# 资源管理器状态栏显示文件信息

一款用于 Windows 文件资源管理器的 [Windhawk](https://windhawk.net/) 模组，在底部状态栏中紧跟系统原生文件大小之后显示选中文件的常用信息。

## 显示内容

选中单个文件时，按文件类型显示对应信息：

- **图片文件**：文件类型 · 修改日期 · 分辨率
- **视频文件**：文件类型 · 修改日期 · 时长 · 分辨率 · 帧速率 · 比特率
- **音频文件**：文件类型 · 修改日期 · 时长 · 比特率
- **其他文件**：文件类型 · 修改日期

无法获取的字段会自动跳过。

## 特性

- **原生风格**：绘制系统原生状态栏分隔线，全部字段通过 Windows 属性系统格式化，自动跟随系统语言、日期格式和时区。
- **适配窗口宽度**：窗口变窄时从右向左逐段隐藏放不下的信息，避免整条内容一次性消失（x64）。
- **流畅且实时更新**：缓存结果以保证切换流畅，文件大小或修改时间变化时自动刷新。
- **安全不卡顿**：支持本地磁盘、可移动设备、本地符号链接及已下载的云盘文件，自动跳过网络共享盘与云端未下载占位文件，避免卡顿或误触发下载。
- **开箱即用**：无需任何配置。

## 运行要求

- Windows 10 或 Windows 11（窄窗口逐段隐藏需 x64 系统）
- [Windhawk](https://windhawk.net/) v1.4 及以上版本

## 开源协议与致谢

MIT © 2026 [yzqb](https://github.com/yzqb)  
基于 VitalS 的 [Explorer Status Bar Metadata](https://windhawk.net/mods/explorer-status-metadata)（MIT License）。
