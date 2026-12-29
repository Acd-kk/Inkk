# Inkk

Inkk 是一款基于 Qt 6 和 C++20 的 Markdown 编辑器。你可以直接在排版后的文稿中写作，随时切换到源码或分栏视图。文件保存在本地，无需账号，离线也能编辑和导出。

[下载最新版](https://github.com/Acd-kk/Inkk/releases/latest) · [使用指南](docs/guide.md) · [构建与测试](docs/development.md) · [主题示例](docs/theme.toml) · [第三方依赖与许可](docs/third-party.md)

![Inkk 写作视图](docs/editor.png)

## 安装

- **Windows x64**　运行 `Inkk-Setup-x64.exe`，或完整解压 `Inkk-Windows-x64.zip` 后打开 `Inkk.exe`。
- **macOS**　解压 ZIP 或打开 DMG，将 `Inkk.app` 拖到「应用程序」。
- **Linux**　安装与发行版匹配的 `.deb` 包，从应用菜单启动 Inkk。

## 快速上手

- 在空行输入 `/` 插入表格、代码块或任务清单。按 `Ctrl+Shift+M` 切换源码视图。
- 用 `Ctrl+Shift+B` 切换[文件夹概览](docs/library.png)。按 `Ctrl+P` 找文件或输入 `:42` 跳到第 42 行，按 `Ctrl+Shift+F` [搜正文](docs/workspace-search.png)。
- 输入 `[[` 链接其他笔记，用 `#` 指定章节，例如 `[[旅行手记#行程]]`。
- 按 `Ctrl+Shift+E` 导出 PDF、Word、独立 HTML 或 PNG 长图。

macOS 上将上述快捷键中的 `Ctrl` 换成 `⌘`。
