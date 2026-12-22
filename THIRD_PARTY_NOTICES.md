# 第三方资源与许可

MarkWrite 自身的源码基于 [MIT 许可证](LICENSE) 发布。安装包和免安装包中还附带以下开源组件，它们分别遵循各自的许可证；打包时会随附本文件和 `licenses/` 目录。

| 组件 | 版本/说明 | 许可证 | 许可证文本或来源 |
|---|---|---|---|
| Qt 6 / Qt WebEngine / Qt WebChannel / Qt Positioning | 动态链接的 Qt 运行库 | LGPL-3.0 / GPL-3.0 / 商业许可证 | `licenses/LGPL-3.0.txt`、`licenses/GPL-3.0.txt`；https://www.qt.io/licensing/ |
| Vditor | 4.0.1，离线打包于 `resources/vditor/dist/` | MIT | `licenses/Vditor-MIT.txt`，原始文件 `resources/vditor/dist/LICENSE` |
| highlight.js | 随 Vditor 分发 | BSD-3-Clause | `licenses/highlight.js-BSD-3-Clause.txt` |
| MathJax | 随 Vditor 分发 | Apache-2.0 | `licenses/MathJax-Apache-2.0.txt` |
| WaveDrom | 随 Vditor 分发 | MIT | `licenses/WaveDrom-MIT.txt` |
| Hunspell en_US 词典 | SCOWL / Hunspell 词表 | 见说明文件 | `resources/vditor/dict/DICTIONARY-README.md` |
| 其他 Vditor 内置库 | 包括 mermaid、KaTeX、ECharts、Lute、Graphviz 等 | 各自上游许可证 | 见 `resources/vditor/dist/` 内文件头部及上游项目 |

## Qt 许可证说明

- 本项目基于 Qt 6 开源版本构建，发布的 Windows、Linux 和 macOS 安装包中包含未经修改的 Qt 动态库、插件和 Qt WebEngine 运行资源。
- Qt 组件仍受 LGPL-3.0 / GPL-3.0 或 Qt 商业许可证约束，不会因为本项目整体采用 MIT 许可证而改变。
- 发布包会保留 Qt 的许可证文本，并保持动态库形式，方便用户替换 Qt 库。若需要闭源静态链接或商业发行，请向 The Qt Company 购买商业授权。
- Qt WebEngine 基于 Chromium，包含其自身的第三方开源组件；相关声明已随 Qt 发行包附带，具体见 Qt 官方文档和发行包中的许可证文件。

## 词典许可证

`resources/vditor/dict/` 中的 en_US 词表来自 SCOWL / Hunspell 项目，其版权和许可证说明完整记录在 `resources/vditor/dict/DICTIONARY-README.md` 中。

## 独立重写声明

MarkWrite 采用独立重写方式：只根据 Typora 公开的界面、文档和实际表现，独立实现相关功能与交互，不包含 Typora 的源码、`app.asar`、密钥、主题文件或任何绕过许可证校验的代码。Typora 是 Abner Lee 的注册商标和商业软件，本项目与 Typora 官方没有任何关联。