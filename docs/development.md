# 构建与测试

在项目根目录运行构建脚本。脚本会先编译并运行测试，再按需打包。

需要 CMake 3.21+、Ninja、C++20 编译器和 zlib。Linux 支持 Qt 6.4+，macOS 和 Windows 需要 Qt 6.5+。Qt 模块包括 Widgets、Svg、Qml、Network、Concurrent、PrintSupport、Xml、LinguistTools，运行测试另需 Test。安装 Python 3 后还会检查 DOCX 文件结构和命令行导出，仅使用标准库。

## Linux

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

## macOS

准备 Xcode 命令行工具、CMake、Ninja 和 Qt 桌面套件，建议包含 Qt PDF 与 Qt Image Formats。以下示例使用 Qt 在线安装器的目录，按本机路径调整。

```sh
sh scripts/build-unix.sh --package -DCMAKE_PREFIX_PATH="$HOME/Qt/6.8.3/macos"
open build-macos/Inkk.app
```

`--package` 通过 `macdeployqt` 部署运行库和插件，为应用及其依赖做临时签名（ad hoc），校验通过后在 `dist` 生成 DMG。此流程不使用 Developer ID 证书，也不执行公证。macOS 使用钥匙串保存密钥。

要同时支持 Apple Silicon 和 Intel，使用通用版依赖并追加 `'-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64'`。运行 `cmake --install build-macos --prefix "$PWD/build-macos/stage"` 可单独检查 `stage/Inkk.app`。

Linux 和 macOS 共用 [构建脚本](../scripts/build-unix.sh)。可通过 `CMAKE_BUILD_PARALLEL_LEVEL` 调整并发，通过 `INKK_BUILD_DIR` 和 `INKK_DIST_DIR` 指定目录。找不到 Qt PDF 或传入 `-DINKK_WITH_QT_PDF=OFF` 时，PDF 可交给系统应用打开，导出 PDF 仍可用。

## Windows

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

## 直接使用 CMake

已配置编译器和 Qt 路径的终端可直接运行以下命令。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build --parallel 5
ctest --test-dir build --output-on-failure
```

公式与图表的离线脚本随源码提供。常规构建无需 Node.js。更新排版依赖时，进入 `scripts/render` 运行 `npm ci` 和 `npm run build`，复查 `resources/typeset` 中的脚本与第三方声明。

## 代码入口

程序从 [src/main.cpp](../src/main.cpp) 启动。各模块的源文件清单在 [src/CMakeLists.txt](../src/CMakeLists.txt)。同一个目录里的头文件直接按文件名引用，跨目录时从 `src` 开始写路径，例如 `#include "render/pagemetrics.h"`。

| 目录 | 职责 |
| --- | --- |
| [app](../src/app) | 主窗口、命令、标签、侧栏、文件操作和视图切换 |
| [ui](../src/ui) | 主题、图标、菜单、对话框和查找栏 |
| [editor](../src/editor) | 文本编辑、输入法、纸面布局、表格和块操作 |
| [markdown](../src/markdown) | Markdown 解析、格式命令和表格数据操作 |
| [render](../src/render) | 共用版心和行距、文稿排版、语法高亮、公式与图表 |
| [preview](../src/preview) | 阅读视图、图片、Office、PDF 和压缩包预览 |
| [documents](../src/documents) | 文本编解码、换行、会话恢复、差异比较和归档读写 |
| [workspace](../src/workspace) | 工作区索引、文件检索、笔记链接解析、反向链接与知识图谱 |
| [export](../src/export) | PDF、PNG、HTML、Word 和 Office 数学公式导出 |
| [assistant](../src/assistant) | 写作助手、模型通信、改稿审阅与撤销 |
| [integrations](../src/integrations) | 桌面与资源管理器集成、图床和系统凭据存储 |
| [tests](../tests) | 功能测试、界面样张和输入性能测量 |

## 专项测试与界面样张

运行 `ctest --test-dir build -R "^(tabs|source)$" --output-on-failure` 可复测连续关页、批量保存与取消、临时标签、恢复顺序、源码换行和行号选区。`inkk_gallery --tabs` 在当前目录的 `gallery` 下生成深浅主题、窄窗口和[多选列表](tabs-selected.png)样张。

运行 `ctest --test-dir build -R "^(palette|find|interaction)$" --output-on-failure` 检查路径排序、行列定位、文稿统计、5 万条匹配、输入法组字、后台搜索取消、正则替换与窗口缩放。`inkk_gallery --search` 可生成[快速打开](quick.png)、命令、[正文搜索](workspace-search.png)和[文稿统计](statistics.png)样张。

运行 `ctest --test-dir build -R "^browser" --output-on-failure` 可复测概览、目录历史、筛选、置顶、重命名和未保存文稿的保护。测试覆盖五种界面语言下筛选栏的宽度、键盘操作和卡片之间的空白。`inkk_gallery --library` 生成卡片、列表、窄窗、日夜主题和图文笔记的窗口样张。目录扫描与本地封面解码在后台执行，索引范围以外的文件仍可按名称浏览。

Windows 下可用 `ctest --test-dir build -R window_resize --output-on-failure` 单独检查窗口。测试在独立桌面上验证四边和四角的系统缩放、标题栏双击及滚动条交互。如果系统限制了创建桌面，测试改用不可见窗口，跳过需要显示窗口的用例。`inkk_gallery --windows` 可以生成最小窗口、窄窗查找与替换、侧栏和深色模式的样张。

`ctest --test-dir build -R "^settings" --output-on-failure` 可单独检查五种界面语言下的窄窗口布局，以及设置页的输入、滚动、字体搜索与收起、快捷键录入与取消、托盘菜单的位置和操作。设置环境变量 `INKK_DUMP_SAMPLES=1` 后，在构建目录中直接运行 `settings_test`，可以在 `gallery` 下查看设置、托盘菜单与导出窗口的样张。

检查标题栏时，设置环境变量 `INKK_DUMP_SAMPLES=1` 并运行 `window_test.exe captionButtons`，可在当前目录的 `gallery` 下生成[浅色](window-controls.png)和[深色](window-controls-dark.png)窗口按钮截图。截图包含 Windows 顶边，可用于检查悬停背景与窗口边线的衔接。

同一环境变量下，运行 `layout_test.exe textCaret caretFollowsLayout` 可复查[浅色](caret.png)和[深色](caret-dark.png)中文光标。光标跟随文字大小并对齐到屏幕像素。运行 `notelinks_test.exe` 可验证笔记跳转、输入法事件、窄窗口补全和阅读视图预览，并生成对应界面样张。

可选的 `inkk_gallery` 和 `inkk_bench` 目标用于生成原生窗口样张与复测长文输入。`inkk_gallery --reading` 可生成嵌套列表在写作、阅读、分栏、沉浸和窄窗口下的对照图及导出文件。加上 `--large` 可切换到 18 像素字号。`inkk_gallery --details` 可查看菜单、正文和手柄，`inkk_gallery --dialogs` 可查看各类确认框和表单。`--screen-menus` 和 `--screen-dialogs` 会短暂显示测试窗口，截取程序自身的菜单或对话框区域，检查浅色和深色窗口的四角。两个测试工具均不进入发行包。

运行 `inkk_bench --open 325` 会使用临时配置，依次打开两份 Markdown、一份纯文本和另一份 Markdown，每份 3251 行，再来回切换八次标签页。输出分别记录打开或切换调用耗时，以及处理一轮窗口事件后的累计耗时。运行 `inkk_bench 5000 12` 则测量 50001 行文稿的首次排版和各类输入，每项重复 12 次。请在同一台机器、相同构建配置下对比，避免同时编译或跑测试。
