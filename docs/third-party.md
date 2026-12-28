# Inkk 的运行组件

Inkk 使用 C++20 和 Qt Widgets。Linux 版本使用发行版提供的 Qt 动态库和平台插件，macOS 应用包由 Qt 部署工具整理运行库。Windows x64 发行版动态链接 Qt 6.10.1，使用 MinGW 13.1 编译。请将程序、动态库、平台插件及许可文件一并保留。

## Qt 与工具链

- [Qt 6.10.1 源码](https://download.qt.io/archive/qt/6.10/6.10.1/submodules/)提供本版所用的 Qt Base、Qt Declarative、Qt SVG、Qt Translations 与 Qt Image Formats 等模块。程序通过 QJSEngine 在本机运行随应用打包的排版库。
- [Qt Image Formats](https://doc.qt.io/qt-6/qtimageformats-index.html) 提供 WebP、TIFF 的解码支持。插件的第三方组件包括 [libwebp](https://doc.qt.io/qt-6/qtimageformats-attribution-libwebp.html) 与 [LibTIFF](https://doc.qt.io/qt-6/qtimageformats-attribution-libtiff.html)。
- [Qt 许可与第三方声明](https://doc.qt.io/qt-6/licenses-used-in-qt.html)列出模块与第三方依赖。Windows 包的 `licenses` 文件夹附有本机 Qt 和编译工具链提供的许可文本。另可查阅 [GCC](https://gcc.gnu.org/) 和 [MinGW-w64](https://www.mingw-w64.org/)。
- Windows 安装版由 [NSIS](https://nsis.sourceforge.io/Download) 3.13 生成，构建时使用的编译器独立于运行时。免安装版可直接解压。

## 文档预览

Linux 和 macOS 可选用 [Qt PDF](https://doc.qt.io/qt-6/qtpdf-index.html) 逐页渲染文档，构建时可单独关闭。GB18030 文本转换在 Linux 上使用系统 iconv，在 macOS 上使用 [Core Foundation](https://developer.apple.com/documentation/corefoundation/cfstringencodings)。可选的密钥保存功能在 Linux 使用 [libsecret](https://gnome.pages.gitlab.gnome.org/libsecret/)，在 macOS 使用 [Keychain Services](https://developer.apple.com/documentation/security/keychain-services)。

Windows 版本使用系统的 [Windows.Data.Pdf](https://learn.microsoft.com/windows/uwp/api/windows.data.pdf.pdfdocument) 逐页预览 PDF。Office 和 ZIP 预览使用 [zlib](https://zlib.net/) 读取压缩数据。Windows 构建使用工具链附带的 zlib 1.2.13，以下为作者的许可声明。

```text
  Copyright (C) 1995-2022 Jean-loup Gailly and Mark Adler

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the authors be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Jean-loup Gailly        Mark Adler
  jloup@gzip.org          madler@alumni.caltech.edu
```

## 离线排版

公式排版使用 [MathJax 3.2.2](https://www.npmjs.com/package/mathjax-full/v/3.2.2)。部分图表使用 [beautiful-mermaid 1.1.3](https://www.npmjs.com/package/beautiful-mermaid/v/1.1.3) 和 [elkjs 0.11.1](https://www.npmjs.com/package/elkjs/v/0.11.1)，并包含 [entities 7.0.1](https://www.npmjs.com/package/entities/v/7.0.1)。用于 QJSEngine 的兼容调整与打包步骤见源码 `scripts/render/bundle.cjs`。

版本、仓库和许可原文见随包的 `THIRD_PARTY.txt`，在源码中位于 `resources/typeset/THIRD_PARTY.txt`。其他图表使用 Inkk 的 C++ 布局代码和 Qt 绘图。文稿里的 JavaScript、HTML 和代码块按文本处理。

## 设计参考

Inkk 的写作交互参考了 [MarkVerse](https://github.com/markverse-app/markverse) 的公开说明、设计文档、源代码及版本记录。Inkk 独立实现 Qt 编辑界面、文档模型、文件管理与排版流程。
