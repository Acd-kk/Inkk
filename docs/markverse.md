# Inkk 0.4 与 MarkVerse、Obsidian 的功能对照

本轮以桌面写作为主。对照了 MarkVerse 的[中文说明](https://github.com/markverse-app/markverse/blob/main/README.zh-CN.md)、[设计文档](https://github.com/markverse-app/markverse/blob/main/DESIGN.md)与[版本记录](https://github.com/markverse-app/markverse/releases)，并查看了它的工作区、编辑与模型配置实现。Inkk 保留 Qt 6、C++20 和本地 Markdown 文件作为基础。

## 长文和笔记之间的导航

- **阅读时保留文件树。** 参考 [MarkVerse 对目录和窄窗口的设计](https://github.com/markverse-app/markverse/blob/main/DESIGN.md)，在状态栏显示当前章节。点章节名或按 `Ctrl+G` 打开可搜索的[快速目录](quick-outline.png)。窗口变窄时保留图标。
- **在正文里选到章节。** 参考 [Obsidian 的内部链接](https://obsidian.md/help/links)，用 `[[` 搜索笔记、`#` 继续选标题、`[[#` 搜索本文标题。支持别名、相对路径、同名文件和重复章节。代码块、公式和输入法组字期间会收起[候选列表](link-suggestions.png)。
- **先读几行再决定是否跳转。** 参考 [Obsidian 的页面预览](https://obsidian.md/help/plugins/page-preview)，按住 `Ctrl` 悬停即可[查看本地摘录](note-preview.png)。写作、分栏和阅读视图都能用。预览只读取索引和已打开的文稿。
- **回到引用的原句。** 参考 [Obsidian 的反向链接](https://obsidian.md/help/plugins/backlinks)和[出站链接](https://obsidian.md/help/plugins/outgoing-links)，用 `Ctrl+Shift+3` 打开[链接侧栏](note-mentions.png)。展开「未链接提及」再查找其他笔记里的普通文字。点选提及可以定位原词，原文件保持不变。

## 直接写作

| 体验 | Inkk 的实现 | 适用范围 |
| --- | --- | --- |
| 纸面编辑和源码切换 | 默认在排好版的正文里输入，`Ctrl+Shift+M` 唤出源码，另有分栏和只读视图 | 使用 `QTextDocument` 和自定义排版器，源码是编辑内容 |
| 输入光标 | 高度随正文和标题字号变化，颜色跟随主题，按设备像素对齐 | [浅色](caret.png)和[深色](caret-dark.png)样张使用 18 像素正文字号与 150% 缩放 |
| 源码保真 | 保留列表标记、围栏信息、空白、BOM 和换行，混合换行按行差异匹配 | 支持 UTF-8、带 BOM 的 UTF-16 和可识别的 GBK 与 GB18030 中文文本。大规模移动重复段落时，换行匹配可能存在歧义 |
| 行内操作 | 选区浮条、链接粘贴、符号配对、加粗、斜体、删除线、高亮、上下标、脚注、双链 | 支持常用 Markdown 扩展，原始 HTML 大多按文本显示 |
| 内容块 | 标题、列表、任务、引用、五类提示、元数据、分隔线、表格、代码、图像、数学、图表 | 空行输入 `/` 检索并预览，可拖动段落或用键盘重排 |
| 可视表格 | 行内公式、按内容分配列宽与行高、就地改文字、跨格导航、增删、对齐、拖动重排、矩形复制粘贴 | 尺寸不写入 Markdown。交互范围参考 [v0.2.2](https://github.com/markverse-app/markverse/releases/tag/v0.2.2) |
| 代码卡片 | 语言标识、复制、行号和跨行高亮 | 内置轻量词法规则。复杂语言结构可能与专用代码编辑器不同 |
| 长文输入 | 复用未改段落的布局，公式与图表后台排版，按需缓存 | `F8` 聚焦段落、`F9` 打字机、`F11` 沉浸，提供中文输入法合成事件测试 |

![深色写作窗口](dark.png)

## 查找、组织与外观

| 功能 | Inkk 的实现 |
| --- | --- |
| 文稿管理 | 文件树列出普通文件，大型依赖目录按需加载。支持无扩展名文件、源码高亮、全文搜索、单行可滚动标签、访问历史、多窗口、重命名、回收站确认 |
| 附件预览 | DOCX、XLSX、PPTX 和 OpenDocument 提供简化内容预览，支持常见图片、ZIP 清单和 PDF 翻页。Linux 和 macOS 的 PDF 预览需要 Qt PDF。其他二进制格式显示文件信息 |
| 搜索 | `Ctrl+P` 快速切换，`Ctrl+Shift+F` 工作区搜索，`Ctrl+F` 和 `Ctrl+H` 支持选区、正则和捕获组替换 |
| 大纲与图谱 | 当前章节跟随、双链、相对链接与标签关联、局部过滤、平移缩放和展开 |
| 外观 | 默认「松墨」，9 组日夜主题共 18 套配色、跟随系统、自定义 TOML、三类字体检索、行距和栏宽 |
| 语言与按键 | 简体中文、繁體中文、English、日本語、한국어，支持快捷键速查、录制及冲突提示 |

![工作区知识图谱](graph.png)

![日夜主题选择器](themes.png)

## 公式、图表与出版

- **离线排版**　行内和独立公式用 MathJax 排版，图表由本地脚本与 C++ 排版器处理。正常写作不需要浏览器内核或在线渲染服务。
- **Mermaid**　提供 14 类图表示例。流程、时序、类、状态、实体关系和 XY 图由本地脚本处理。饼图、甘特图、时间线、旅程图、思维导图、象限图、桑基图及 Git 分支图支持常用语法子集。复杂布局、交互和样式指令未完全覆盖。对照 [v0.2.0 说明](https://github.com/markverse-app/markverse/releases/tag/v0.2.0)。
- **PDF 和 HTML**　PDF 生成层级书签，公式与图表走矢量绘制。独立 HTML 内嵌本地资源，目录随正文滚动。目录脚本使用固定内容和 SHA-256 内容安全策略，无目录时省略脚本。
- **Word 与长图**　参照 [v0.2.3 的 Word 工作流](https://github.com/markverse-app/markverse/releases/tag/v0.2.3)，保留可编辑标题、列表、表格、超链接与常用公式。图表按 [Office SVG 扩展](https://learn.microsoft.com/en-us/openspecs/interopevents/interopevents/media/index/pdfs/whats%20new%20in%20file%20formats_redmond2021.pdf#page=23)同时存储 SVG 和 PNG。长图可选择宽度及渲染倍率。
- **图片**　粘贴保存至本地，支持主动上传到 S3、R2、OSS。远程图片链接保留为 Markdown，预览和离线导出不会自动请求外部主机。

![八种图表的本地排版样例](charts.png)

## 写作助手和隐私

| 功能 | 当前行为 |
| --- | --- |
| 问答与改稿 | `Ctrl+J` 打开侧栏，自动模式用本地措辞规则推断意图。可手动固定意图和范围 |
| 参考资料 | 手选文稿或按需检索已打开笔记与工作区。展示引用文件和节选行号，可预览请求 |
| 项目规范 | 可附加 `.inkk/style.md` 或 `.markverse/style.md`，按项目、规范版本和服务记录选择 |
| 长文修改 | 整篇超过 4,096 个 UTF-16 代码单元时采用按行核对的修改建议，原文匹配后逐条勾选。选中的修改组成一次撤销 |
| 行内改写 | `Ctrl+Shift+K` 打开选区改写，支持流式预览和停止。正文变化后拒绝套用旧结果 |
| 服务与密钥 | 对照 [MarkVerse 服务注册表](https://github.com/markverse-app/markverse/blob/main/src/ai/registry.rs)，提供 OpenAI 兼容接口、[Ollama](https://docs.ollama.com/api/chat)、[Claude Messages](https://platform.claude.com/docs/en/build-with-claude/streaming) 和 [Gemini](https://ai.google.dev/api/generate-content)。密钥可仅在当前会话使用，或保存到系统凭据库 |

**区别和限制**　跨文稿检索由用户开启，采用本地关键词匹配。助手没有自主运行外部命令、循环调用文件工具或直接改写磁盘的权限。当前未集成第三方编码代理 CLI。Windows 听写通过 [Win+H 系统入口](https://support.microsoft.com/en-us/windows/hardware/input-devices/open-the-dictation-toolbar) 启动。助手输出只显示正文，模型的思考字段不会写入文稿。

## 本地文件与系统

Inkk 支持外部文件先只读打开、修改冲突检测、原子替换写入、可选自动保存、草稿恢复点、上次会话恢复和临时配置试用。Windows 可选托盘、文件夹右键菜单和资源管理器空格预览。

构建脚本支持 Windows x64 免安装版和当前用户安装版、Debian 系的 DEB 包和 macOS 的应用包与磁盘映像。macOS 通过标准文件打开事件接收文稿，未提供访达扩展。项目没有配置 Developer ID 签名、公证或线上自动更新服务。发行文件不会访问 MarkVerse 的发布渠道。

## 验证范围

- `notelinks_test` 检查同名文件、标题、输入法合成事件、未保存改动、代码块、预览和链接定位。Windows 上的原生测试使用独立桌面，覆盖 100%、125%、150%、175% 和 200% 缩放。

- Windows 11 x64 上按 Qt 6.10.1、MinGW 13.1、C++20 构建。覆盖五种语言、文档读写、编辑操作、工作区、图表、会话、导出、助手、增量排版与配色。Python 3 可用时额外检查 DOCX 的文件引用和 XML 结构。
- `interaction_test` 模拟鼠标和键盘操作，检查文稿切换、选区、查找、侧栏、分栏、编辑与保存。`layout_test` 对 1,050 次随机编辑和 1,950 次多行增删比较增量与完整解析结果。`inkk_bench` 可复测长文输入延迟，数字不包括磁盘写入与分栏预览。
- 18 套内置配色对正文、辅助文字、选中项、链接、提示块和代码样例做了 [4.5∶1 对比度](https://www.w3.org/WAI/WCAG22/Understanding/contrast-minimum.html) 检查。此检查仅覆盖列出的文字组合。
- 模型请求采用本地回环和协议样例，图床使用固定样例校验请求构造与签名。未使用真实账号在线付费调用或上传。Word 由独立 ZIP、XML 与文档解析器检查。系统麦克风、真实 Explorer 集成、注册安装和卸载保留为手工验收项。
