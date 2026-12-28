
# Inkk

一款用 Qt 6 Widgets 和 C++20 编写的本地 Markdown 编辑器。平时在排好版的纸面上输入，遇到需要精确调整的语法，按 `Ctrl+Shift+M` 查看同一份源码。

![Inkk 写作视图与文章大纲](docs/editor.png)

## 先写一篇

- **Linux**　安装与发行版匹配的 `.deb` 后，在应用菜单中打开 Inkk，或运行 `Inkk "我的笔记.md"`。支持 X11 和 Wayland。
- **macOS**　从本机构建的磁盘映像中将 `Inkk.app` 拖到「应用程序」。可在访达中用 Inkk 打开文稿和工作区文件夹。构建步骤见下文。
- **Windows x64**　运行 `dist\Inkk\Inkk.exe`，完整解压 `dist\Inkk-Windows-x64.zip`，或使用当前用户安装包 `dist\Inkk-Setup-x64.exe`。免安装版需要保留同目录的 Qt 动态库和插件。

文中的快捷键按 Windows 和 Linux 标注。macOS 通常将 `Ctrl` 换为 `Command`，将 `Alt` 换为 `Option`。替换用 `⌥⌘F`，后退和前进用 `⌘[` 和 `⌘]`，切换标签仍用 `Control+Tab` 和 `Control+Shift+Tab`。

1. 打开 Inkk 就能输入。在写作视图的空行键入 `/`，预览并插入内容块。按 `Ctrl+N` 另开一篇。
2. 选中文字使用浮动工具栏，或直接输入 Markdown。按 `Ctrl+S` 保存到自己的目录。
3. 打开文件夹后，用 `Ctrl+P` 找文件，`Ctrl+Shift+F` 搜索正文，`Ctrl+Shift+G` 查看笔记、链接和标签之间的关系。
4. 按 `Ctrl+Shift+E` 导出 PDF、Word、独立 HTML 或 PNG 长图。

[使用指南](docs/guide.md) · [MarkVerse 和 Obsidian 功能对照](docs/markverse.md) · [主题示例](docs/theme.toml) · [依赖与许可说明](docs/third-party.md)

## 工作区

在 Windows 上，拖动窗口的任一边、任一角或右下角的斜线手柄就能调整大小。双击标签栏空白处可以最大化或还原窗口，按住空白处可以移动窗口。

顶部的文档标签可以拖动排序，中键关闭。打开很多文稿时，滚轮能横移标签，右侧的下拉按钮可以列出全部文稿。左侧可切换「文件」「大纲」「链接」，拖动分隔线可调宽度。右下角从左到右是写作、源码、分栏、阅读和沉浸写作。

![文件树、标签和编辑区](docs/workspace.png)

单击文件夹所在行就能展开或收起，连续点也会逐次切换。向右的箭头和合拢的文件夹表示收起，向下的箭头和翻开的文件夹表示展开。选中文件夹后也可以用左右方向键操作。

文件树列出工作区中的普通文件。可直接阅读和编辑 Go、TypeScript、Vue、JSON、YAML、CSV、TXT 以及 `Makefile`、`LICENSE` 等无扩展名文件。普通文本保留原始符号和缩进，常见代码有语法高亮。点工作区名称旁的箭头，可开启「显示隐藏文件」。展开 `node_modules` 等大型目录时才加载其中的文件。

[文件夹开合](docs/folders.png) · [项目文件树与代码高亮](docs/text-files.png) · [纯文本编辑](docs/plain-text.png)

单击 DOCX、XLSX、PPTX、OpenDocument、常见图片、ZIP 或 PDF 可在标签页里只读预览。Office 文档按窗口宽度重新排版，ZIP 显示文件清单。Windows 使用系统 PDF 渲染器，Linux 和 macOS 使用可选的 Qt PDF。其他二进制文件显示文件信息，可直接打开所在文件夹。

[Word 表格与公式](docs/word-preview.png) · [PDF 翻页](docs/pdf-preview.png) · [图片预览](docs/picture-preview.png)

窗口最小可缩到 480 × 340。窄窗下侧栏浮在正文上方，点选文件或章节后自动收起，按 `Esc` 或点背景可返回原选区。标题栏收起查找和保存按钮后，仍可通过菜单或 `Ctrl+F`、`Ctrl+S` 操作。分栏按内容块双向同步滚动。阅读视图仅供浏览和查找，按 `Esc` 可回到这份文稿之前的编辑视图。

[阅读视图](docs/reading.png)与写作视图使用相同的正文宽度。鼠标在页边留白处也能滚动。按 `F11` 进入[沉浸写作](docs/zen.png)后，将指针移到右上角可显示退出按钮，也可以按 `Esc` 或 `F11` 返回。

![小窗口写作](docs/narrow.png)

[最小窗口](docs/minimum.png) · [窄窗中同时查找和替换](docs/compact-replace.png)

[窄窗口大纲](docs/overlay.png) · [选区工具栏](docs/selection.png) · [分栏对照](docs/split.png) · [深色模式](docs/dark.png) · [文件操作](docs/file-menu.png) · [更多操作](docs/menu.png) · [深色菜单](docs/menu-dark.png) · [正文排版](docs/typing.png) · [段落手柄](docs/grip.png)

## 在笔记之间跳转

按 `Ctrl+G` 或点底栏的章节名，直接搜索本文标题。文件树可以一直开着，按 `Esc` 回到原来的位置。

在 Markdown 正文中输入 `[[`，选择工作区里的笔记。按 `#` 继续选章节，按 `Enter` 或 `Tab` 插入。例如 `[[进程#状态转换|进程状态]]` 会在正文里显示为「进程状态」。输入 `[[#` 可以链接到本文标题。

按住 `Ctrl` 悬停在笔记链接上，先看目标章节的前几行。按 `Ctrl+Shift+3` 查看反向链接和出站链接。展开「未链接提及」可在其他笔记里查找当前文稿的名称，点选结果可回到原句。

![在正文旁查看引用和提及](docs/note-mentions.png)

[快速目录](docs/quick-outline.png) · [双链补全](docs/link-suggestions.png) · [窄窗补全](docs/suggestions-narrow.png) · [悬停预览](docs/note-preview.png) · [深色阅读](docs/note-links-dark.png)

## 表格里的公式

把行内公式写在一对 `$` 之间，例如 `$P\rightarrow F$` 和 `$F=A\dfrac{(1+i)^n-1}{i}$`。写作视图按内容分配列宽，分式会撑开行高。单击单元格即可编辑原始写法，按 `Esc` 取消。

![表格里的箭头、指数与分式](docs/conversions.png)

[百分号与中文混排](docs/rates.png) · [深色模式](docs/conversions-dark.png) · [窄窗口](docs/conversions-narrow.png)

## 保存与关闭

关闭有改动的文稿时，按 `Enter` 保存，按 `Esc` 回到编辑器。「不保存」在左侧，和保存按钮分开。一次关闭多篇时，只需在一张清单中勾选要保存的文稿。遇到磁盘冲突，可以直接另存一份。

[保存确认](docs/save.png) · [批量保存](docs/save-multiple.png) · [深色确认框](docs/save-dark.png) · [重命名](docs/rename.png) · [移到回收站](docs/trash.png)

## 调整字体和排版

按 `Ctrl+,` 打开设置，选择「编辑器」。点字体名称可搜索本机字体并查看字样。再次点原来的字体框或按 `Esc` 即可收起列表，保留原字体。界面和正文的字号就在字体右侧，可以直接输入，也可以点加减号微调。拖动滑块调整行距和栏宽，两行样文会随正文字体、字号和行距变化。

![编辑器设置中的字体、行距预览和写作选项](docs/editor-settings.png)

按 `Ctrl+/` 打开「快捷键」。点操作名或右侧按键就能原位录入。再点一次、点提示中的 × 或按 `Esc` 可取消录入。退格键和右侧的退格图标用于清除绑定。点「保存」后更改生效。

[深色排版设置](docs/editor-settings-dark.png) · [展开字体列表](docs/font-picker.png) · [字体搜索](docs/font-menu.png) · [代码字样](docs/code-font-menu.png) · [快捷键设置](docs/keyboard-settings.png) · [快捷键录入](docs/shortcut-active.png) · [托盘菜单](docs/tray-menu.png) · [PNG 长图宽度](docs/export-png.png) · [深色导出窗口](docs/export-png-dark.png)

## 常用操作

| 目标 | 默认按键 |
| --- | --- |
| 写作、分栏、阅读 | `Ctrl+1`、`Ctrl+2`、`Ctrl+3` |
| 切换源码、切换左侧栏 | `Ctrl+Shift+M`、`Ctrl+\` |
| 文件、大纲、链接 | `Ctrl+Shift+1`、`Ctrl+Shift+2`、`Ctrl+Shift+3` |
| 搜索本文标题 | `Ctrl+G` |
| 按访问顺序后退或前进 | `Alt+←`、`Alt+→` |
| 退出当前列表、代码块或表格 | `Ctrl+Enter` |
| 文件夹、全文搜索、命令面板 | `Ctrl+Shift+O`、`Ctrl+Shift+F`、`Ctrl+Shift+P` |
| 查找、替换 | `Ctrl+F`、`Ctrl+H` |
| 粘贴纯文本 | `Ctrl+Shift+V` |
| 查找下一处、上一处 | `F3`、`Shift+F3` |
| 缩放正文、缩放界面 | `Ctrl+滚轮`、`Ctrl+Alt+滚轮` |
| 段落聚焦、打字机、沉浸写作 | `F8`、`F9`、`F11` |
| 写作助手、选区改写 | `Ctrl+J`、`Ctrl+Shift+K` |
| 设置、快捷键速查与录制 | `Ctrl+,`、`Ctrl+/` |

默认无需账号。文稿保留在本地，离线可编辑、排版、导出，也可以粘贴另一份改稿逐处比较。模型和图床需要自行配置，发送前可检查助手请求内容。

[快速打开](docs/quick.png) · [插入内容块](docs/insert.png) · [选区改写](docs/inline-rewrite.png) · [外观设置](docs/themes.png) · [导出选项](docs/export.png)

![逐处选择改稿](docs/review.png)

## 从源码构建

需要 CMake 3.21+、Ninja、C++20 编译器和 zlib。Linux 支持 Qt 6.4+，macOS 和 Windows 需要 Qt 6.5+。Qt 模块包括 Widgets、Svg、Qml、Network、Concurrent、PrintSupport、Xml、LinguistTools，运行测试另需 Test。安装 Python 3 后还会检查 DOCX 文件结构和命令行导出，仅使用标准库。

### Linux

以下命令适用于 Ubuntu 24.04 和 Debian 13。在目标发行版上构建，安装包会按本机的 Qt 和系统库生成依赖。

```sh
sudo apt update
sudo apt install build-essential cmake ninja-build zlib1g-dev pkg-config libsecret-1-dev \
  qt6-base-dev qt6-declarative-dev qt6-svg-dev qt6-tools-dev qt6-tools-dev-tools \
  qt6-l10n-tools qt6-pdf-dev qt6-wayland qt6-image-formats-plugins fonts-noto-cjk python3
sh scripts/build-unix.sh --package
sudo apt install ./dist/inkk_*.deb
Inkk --demo
```

只编译和运行测试时，省略 `--package`，直接运行 `./build-linux/Inkk`。也可以执行 `cmake --install build-linux --prefix "$HOME/.local"` 安装到个人目录。桌面入口使用 `Inkk %F`，请确保桌面会话的 `PATH` 包含 `$HOME/.local/bin`。其他发行版可用相同的 CMake 构建和安装命令。

Linux 的系统密钥存储需要 libsecret 和运行中的 Secret Service。缺少服务时，密钥只在本次运行中使用。构建时可用 `-DINKK_WITH_LIBSECRET=OFF` 明确关闭。无图形会话时可运行 `QT_QPA_PLATFORM=offscreen ./build-linux/Inkk --export input.md output.pdf`。

### macOS

准备 Xcode 命令行工具、CMake、Ninja 和 Qt 桌面套件，建议包含 Qt PDF 与 Qt Image Formats。以下示例使用 Qt 在线安装器的目录，按本机路径调整。

```sh
sh scripts/build-unix.sh --package -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macos"
open build-macos/Inkk.app
```

`--package` 调用 Qt 部署工具，将运行库与插件装入应用包，并在 `dist` 生成 DMG。要同时支持 Apple Silicon 和 Intel，可在使用通用版依赖时追加 `'-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64'`。也可运行 `cmake --install build-macos --prefix "$PWD/build-macos/stage"` 得到可单独检查的 `stage/Inkk.app`。脚本不执行 Developer ID 签名或公证。macOS 的系统密钥存储使用钥匙串。

Linux 和 macOS 共用 [构建脚本](scripts/build-unix.sh)。可通过 `CMAKE_BUILD_PARALLEL_LEVEL` 调整并发，通过 `INKK_BUILD_DIR` 和 `INKK_DIST_DIR` 指定目录。找不到 Qt PDF 或传入 `-DINKK_WITH_QT_PDF=OFF` 时，PDF 可交给系统应用打开，导出 PDF 仍可用。

### Windows

实测环境为 Windows 11 x64、Qt 6.10.1、MinGW 13.1 和 Ninja。此 MinGW 套件已附带 zlib，使用独立安装时可指定 `ZLIB_ROOT`。

在项目目录中使用 PowerShell，按本机 Qt 路径调整参数。

```powershell
.\scripts\build-windows.ps1 -QtDir D:\Qt\6.10.1\mingw_64 -Package
.\scripts\smoke-windows.ps1
```

`-Package` 会先运行测试，再将当前版本写入 `dist\Inkk`，同时更新免安装包、`dist\Inkk-source.zip`、使用指南 PDF 和 `SHA256SUMS.txt`。更新前先保存文稿并退出这个目录中的 Inkk。每次发布沿用同一组路径，只替换上次发布的程序文件，保留自己添加的文稿。若已修改发行文件，脚本会保留原文件并提示处理。

其他 MinGW 版本可另传 `-MinGWBin`。需要 WebP、TIFF 时，先在所用套件中安装 Qt Image Formats。对于上述特定版本，也可在构建前运行 `.\scripts\qt-formats.ps1`，它会校验并提取两个插件到 `build`。

如需同时生成安装包，在构建命令中加上 `-Installer`。脚本会用 NSIS 3 制作安装包，在临时目录验证解包结果，逐个比对 SHA-256。只指定 `-Package` 时会移除上次发布的安装包，避免混用版本。

```powershell
.\scripts\build-windows.ps1 -QtDir D:\Qt\6.10.1\mingw_64 -Package -Installer -MakeNSIS 'D:\Tools\nsis-3.13\Bin\makensis.exe'
```

### 直接使用 CMake

已配置编译器和 Qt 路径的终端可直接运行以下命令。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 5
ctest --test-dir build --output-on-failure
```

公式与图表的离线脚本随源码提供。常规构建无需 Node.js。更新排版依赖时，进入 `scripts/render` 运行 `npm ci` 和 `npm run build`，复查 `resources/typeset` 中的脚本与第三方声明。

## 代码入口

程序从 [src/main.cpp](src/main.cpp) 启动。各模块的源文件清单在 [src/CMakeLists.txt](src/CMakeLists.txt)。同一个目录里的头文件直接按文件名引用，跨目录时从 `src` 开始写路径，例如 `#include "render/pagemetrics.h"`。

| 目录 | 职责 |
| --- | --- |
| [app](src/app) | 主窗口、命令、标签、侧栏、文件操作和视图切换 |
| [ui](src/ui) | 主题、图标、菜单、对话框和查找栏 |
| [editor](src/editor) | 文本编辑、输入法、纸面布局、表格和块操作 |
| [markdown](src/markdown) | Markdown 解析、格式命令和表格数据操作 |
| [render](src/render) | 共用版心和行距、文稿排版、语法高亮、公式与图表 |
| [preview](src/preview) | 阅读视图、图片、Office、PDF 和压缩包预览 |
| [documents](src/documents) | 文本编解码、换行、会话恢复、差异比较和归档读写 |
| [workspace](src/workspace) | 工作区索引、文件检索、笔记链接解析、反向链接与知识图谱 |
| [export](src/export) | PDF、PNG、HTML、Word 和 Office 数学公式导出 |
| [assistant](src/assistant) | 写作助手、模型通信、改稿审阅与撤销 |
| [integrations](src/integrations) | 桌面与资源管理器集成、图床和系统凭据存储 |
| [tests](tests) | 功能测试、界面样张和输入性能测量 |

Windows 下可用 `ctest --test-dir build -R window_resize --output-on-failure` 单独检查窗口。测试在独立桌面上验证四边和四角的系统缩放、标题栏双击及滚动条交互。如果系统限制了创建桌面，测试改用不可见窗口，跳过需要显示窗口的用例。`inkk_gallery --windows` 可以生成最小窗口、窄窗查找与替换、侧栏和深色模式的样张。

`ctest --test-dir build -R "^settings$" --output-on-failure` 可单独检查设置页的输入、滚动、字体搜索与收起、快捷键录入与取消、托盘菜单的位置和操作。设置环境变量 `INKK_DUMP_SAMPLES=1` 后，在构建目录中直接运行 `settings_test`，可以在 `gallery` 下查看设置、托盘菜单与导出窗口的样张。

检查标题栏时，设置环境变量 `INKK_DUMP_SAMPLES=1` 并运行 `window_test.exe captionButtons`，可在当前目录的 `gallery` 下生成[浅色](docs/window-controls.png)和[深色](docs/window-controls-dark.png)窗口按钮截图。截图包含 Windows 顶边，可用于检查悬停背景与窗口边线的衔接。

同一环境变量下，运行 `layout_test.exe textCaret caretFollowsLayout` 可复查[浅色](docs/caret.png)和[深色](docs/caret-dark.png)中文光标。光标跟随文字大小并对齐到屏幕像素。运行 `notelinks_test.exe` 可验证笔记跳转、输入法事件、窄窗口补全和阅读视图预览，并生成对应界面样张。

可选的 `inkk_gallery` 和 `inkk_bench` 目标用于生成原生窗口样张与复测长文输入。`inkk_gallery --reading` 可生成嵌套列表在写作、阅读、分栏、沉浸和窄窗口下的对照图及导出文件。加上 `--large` 可切换到 18 像素字号。`inkk_gallery --details` 可查看菜单、正文和手柄，`inkk_gallery --dialogs` 可查看各类确认框和表单。`--screen-menus` 和 `--screen-dialogs` 会短暂显示测试窗口，截取程序自身的菜单或对话框区域，检查浅色和深色窗口的四角。两个测试工具均不进入发行包。
