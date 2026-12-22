# 第三方资源与许可

MarkWrite 自身的源码以 [MIT License](LICENSE) 发布。安装包和便携包中还包含以下开源组件，它们分别遵循各自的许可证；打包时会随附本文件和 `licenses/` 目录。

| 组件 | 版本/说明 | 许可证 | 许可文本或来源 |
|---|---|---|---|
| Qt 6 / Qt WebEngine / Qt WebChannel / Qt Positioning | 动态链接的 Qt 运行库 | LGPL-3.0 / GPL-3.0 / 商业许可 | `licenses/LGPL-3.0.txt`、`licenses/GPL-3.0.txt`；https://www.qt.io/licensing/ |
| Vditor | 4.0.1，离线打包于 `resources/vditor/dist/` | MIT | `licenses/Vditor-MIT.txt`，原始文件 `resources/vditor/dist/LICENSE` |
| highlight.js | 随 Vditor 分发 | BSD-3-Clause | `licenses/highlight.js-BSD-3-Clause.txt` |
| MathJax | 随 Vditor 分发 | Apache-2.0 | `licenses/MathJax-Apache-2.0.txt` |
| WaveDrom | 随 Vditor 分发 | MIT | `licenses/WaveDrom-MIT.txt` |
| Hunspell en_US 词典 | SCOWL / Hunspell 词表 | 见说明文件 | `resources/vditor/dict/DICTIONARY-README.md` |
| 其他 Vditor 内置库 | 包括 mermaid、KaTeX、ECharts、Lute、Graphviz 等 | 各自上游许可证 | 见 `resources/vditor/dist/` 内文件头部及上游项目 |

## Qt 许可说明

- 本项目使用 Qt 6 开源版构建，发布的 Windows/Linux/macOS 构建产物中包含未经修改的 Qt 动态库、插件和 Qt WebEngine 运行资源。
- Qt 组件继续受 LGPL-3.0 / GPL-3.0 或 Qt 商业许可约束，不因本项目整体采用 MIT 而改变。
- 发布包保留 Qt 的许可证文本，并维持动态库形式以便用户替换 Qt 库。若需要闭源静态链接或商业分发，请向 The Qt Company 获取商业许可。
- Qt WebEngine 基于 Chromium，包含其自身的第三方开源组件；相关声明随 Qt 发行包一并分发，详见 Qt 官方文档与发行包中的许可文件。

## 词典许可

`resources/vditor/dict/` 中的 en_US 词表来自 SCOWL / Hunspell 项目，其版权和许可说明完整记录在 `resources/vditor/dict/DICTIONARY-README.md` 中。

## 独立重写声明

MarkWrite 采用独立重写方式：仅参考 Typora 的公开界面行为、公开文档和可观察交互实现功能与交互，不包含 Typora 的源码、`app.asar`、密钥、主题文件或任何绕过许可校验的代码。Typora 是 Abner Lee 的商标与商业产品，本项目与 Typora 官方无关联。