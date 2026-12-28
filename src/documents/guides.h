#pragma once

#include <QList>
#include <QObject>
#include <QString>
#include <utility>

namespace inkk {

struct Guide {
    QString title;
    QString body;

    Guide(QString name,QString content) : title(std::move(name)),body(std::move(content))
    {
#ifdef Q_OS_MACOS
        body.replace("Ctrl + H","Option + Command + F")
            .replace("Ctrl + ","Command + ").replace("Alt + ","Option + ");
#endif
    }
};

inline const QList<Guide> &guides()
{
    static const QList<Guide> entries{
    {QObject::tr("欢迎使用 Inkk.md"), QObject::tr(R"md(# 欢迎使用 Inkk
这是一篇可以直接编辑的笔记。按 `Ctrl + N` 新建文稿，或从左侧打开一个文件夹。

## 动笔试试
选中几个字，试试 **加粗**、*斜体* 和 `行内代码`。
在空行输入 `/`，可以插入表格、公式和图表。

> 一句话也值得记下来。标题可以留到最后再想。

## 今天的清单
- [x] 打开第一篇 Markdown 笔记
- [ ] 点击方框，完成这件事
- [ ] 按 `Ctrl + S` 保存到本地

## 安静写作
按 `F8` 聚焦当前段落，`F9` 让光标保持居中。按 `F11` 隐藏工具栏，`Esc` 返回。
)md")},
    {QObject::tr("Markdown 语法速查.md"), QObject::tr(R"md(# Markdown 语法速查
按 `Ctrl + Shift + M` 查看源码，或用「分栏」对照排版。

## 文字
**加粗**、*斜体*、==重点==、<u>下划线</u>、`代码` 和 [链接](https://www.qt.io/)。

## 清单
- [x] 确定主题
- [ ] 列出提纲
  - 补充例子

> [!TIP]
> 在单元格内按 Tab 跳到下一格，拖动表格上方或左侧的把手可以调整顺序。

## 表格
| 项目 | 完成度 |
| :--- | ---: |
| 初稿 | 100% |
| 修订 | 40% |

## 公式和图表
$$
\int_0^1 x^2\,dx=\frac{1}{3}
$$

```mermaid
flowchart LR
  Draft --> Review --> Publish
```

## 代码
```cpp
#include <iostream>

int main() {
    std::cout << "Hello, Inkk!";
}
```
)md")},
    {QObject::tr("快捷键指南.md"), QObject::tr(R"md(# 快捷键指南
`Ctrl + /` 可以查看和修改快捷键。这里列出默认组合。

## 文稿
- `Ctrl + N` 新建文档
- `Ctrl + O` 打开文件
- `Ctrl + Shift + O` 打开文件夹
- `Ctrl + S` 保存
- `Ctrl + Shift + S` 另存为
- `Ctrl + Shift + E` 导出
- `Ctrl + P` 搜索文稿与命令
- `Ctrl + Shift + F` 搜索工作区正文

## 编辑
- `Ctrl + B` 加粗
- `Ctrl + I` 斜体
- `Ctrl + K` 编辑链接
- `Ctrl + F` 查找，`Ctrl + H` 替换
- `Tab` 和 `Shift + Tab` 调整列表缩进
- `Alt + ↑ / ↓` 移动内容块
- `Ctrl + J` 写作助手
- `Ctrl + Shift + K` 改写选区

## 视图
- `Ctrl + 1 / 2 / 3` 写作、分栏、阅读
- `Ctrl + Shift + M` 切换源码
- `Ctrl + \` 显示或隐藏侧栏
- 输入 `[[` 选择笔记，按 `#` 选择章节
- `Ctrl + G` 快速跳转到标题
- `Ctrl + Shift + 1 / 2 / 3` 文件、大纲、文档链接
- `Ctrl + Shift + G` 知识图谱
- `F8 / F9 / F11` 段落聚焦、打字机、沉浸写作
)md")}
    };
    return entries;
}

} // namespace inkk
