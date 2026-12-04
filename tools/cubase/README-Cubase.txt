TOiRE-FADE — Cubase 12/13/14 MIDI Remote Driver
===============================================
Author: KianaMirayi
Repo  : https://github.com/KianaMirayi/TOiRE-FADE

[中文安装步骤]
1. Windows：双击 install-windows.bat 自动安装；
   macOS  ：双击 install-macos.command 自动安装
   （或手动将 livtra_toire_fade.js 放到 Documents/Steinberg/Cubase/MIDI Remote/Driver Scripts/Local/livtra/toire_fade/）。
2. 在 Cubase 中打开「工作室 -> 工作室设置」：
   - 如有旧版 Mackie Control 绑定了 Resona Box，请将其设为未连接或删除；
   - 在「MIDI 端口设置」中取消勾选 Resona Box 的“在 'All MIDI Inputs' 中”。
3. 打开「工作室 -> MIDI Remote 管理器 -> 脚本」，点击「重新加载脚本」（或重启 Cubase）。
   设备将自动识别为 LIVTRA / TOiRE_FADE，鼠标点选任意轨道即可实时跟随。

[English Setup]
1. Windows: double-click install-windows.bat
   macOS  : double-click install-macos.command
   (or copy livtra_toire_fade.js into Documents/Steinberg/Cubase/MIDI Remote/Driver Scripts/Local/livtra/toire_fade/).
2. In Cubase (Studio -> Studio Setup):
   - Unassign/remove Resona Box from legacy Mackie Control (if present);
   - Under MIDI Port Setup, uncheck "In 'All MIDI Inputs'" for Resona Box.
3. Open Studio -> MIDI Remote Manager -> Scripts -> Reload Scripts (or restart Cubase).
   LIVTRA / TOiRE_FADE auto-detects Resona Box and follows every mouse-selected track.
