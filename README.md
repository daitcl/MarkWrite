<h2 align="center">📝 MarkWrite</h2>

<div align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/许可证-MIT-yellow?style=flat-square" alt="MIT 许可证"></a>
  <a href="https://github.com/daitcl/MarkWrite/releases"><img src="https://img.shields.io/badge/发布-Releases-blue?style=flat-square" alt="发布页"></a>
  <a href="docs/功能说明.md"><img src="https://img.shields.io/badge/文档-功能说明-green?style=flat-square" alt="功能说明"></a>
  <a href="https://www.daitcc.top"><img src="https://img.shields.io/badge/个人主页-daitcc.top-blue?style=flat-square" alt="个人主页"></a>
  <a href="https://ifdian.net/a/daitcc"><img src="https://img.shields.io/badge/爱发电-赞助-946ce6?logo=afdian" alt="爱发电"></a>
</div>

MarkWrite 是一款使用 **C++17、Qt 6 Widgets 和 Qt WebEngine** 开发的桌面 Markdown 编辑器，提供接近 Typora 的单栏即时写作体验，并内置离线公式与图表渲染、图片管理、版本历史、公众号排版和多平台发布能力。

MarkWrite 采用独立重写方式：只参考 Typora 的公开界面和交互习惯，不包含 Typora 的源码、`app.asar`、密钥、主题资源或任何绕过许可证校验的代码。源码基于 [MIT 许可证](LICENSE) 开源。

![MarkWrite 实时渲染界面](shots/webengine-live8.png)

## 主要特性

- **多种编辑模式**：支持实时渲染、阅读、源码和分栏预览；切换模式时保留光标位置，并把当前编辑行滚动到视口中央。
- **Markdown 扩展**：支持数学公式、Mermaid 图表、表格与代码块编辑、提示框指令，以及 GitHub、Gitee、GitCode 等平台的仓库卡片。
- **图片管理**：输入 `![]()` 会在括号内显示图片路径输入框，可手动输入地址或点击文件夹按钮选择本地图片；支持插入本地图片、上传单张或全部本地图片，以及完整的图片右键 / `格式 → 图片` 菜单，可缩放、转换 Markdown / HTML 语法、复制、移动、重命名、删除、批量整理和重新加载图片，线上图片也可下载到指定文件夹并自动改为本地路径。
- **文件与协作**：多标签、文件树、大纲、快速打开、文件夹搜索、单实例打开、外部修改自动同步和本地版本历史。
- **排版与发布**：内置 5 套公众号主题、可自定义代码块配色，支持多平台排版发布以及带样式的 HTML / PDF 导出。

完整功能说明和界面截图见 [功能说明](docs/功能说明.md)。

## 下载与安装

推送 `v*` 标签后，GitHub Actions 会自动构建各平台安装包并发布到 [Releases](https://github.com/daitcl/MarkWrite/releases)；普通提交和 Pull Request 不会触发构建。

| 平台 | 发布文件 | 使用方式 |
|---|---|---|
| Windows x64 | 安装程序、免安装压缩包 | 运行安装向导，或解压免安装包后打开 `MarkWrite.exe` |
| Linux x86_64 | `tar.gz` 免安装包 | 解压后运行目录内的 `./MarkWrite` |
| macOS Universal | `.dmg` 磁盘映像 | 打开后将 `MarkWrite.app` 拖入“应用程序” |

每个版本同时提供 `SHA256SUMS.txt` 校验文件。Linux 和 macOS 的平台差异见 [开发与发布指南](docs/开发与发布指南.md#平台支持说明)。

## 从源码构建

需要 CMake 3.16 及以上版本、支持 C++17 的编译器，以及包含 Widgets、PrintSupport、WebEngineWidgets、WebChannel、Network、Concurrent 和 Positioning 模块的 Qt 6.10 及以上版本。各平台的依赖安装、构建打包和 Qt 配置方法见 [开发与发布指南](docs/开发与发布指南.md)。

## 文档

- [功能说明](docs/功能说明.md)：完整功能介绍、公众号排版说明和截图。
- [开发与发布指南](docs/开发与发布指南.md)：各平台构建、打包、GitHub Actions 发布流程、测试命令和项目结构。
- [第三方资源与许可](THIRD_PARTY_NOTICES.md)

## 已知限制

1. 分栏预览使用 `MarkdownRenderer + QTextBrowser`，公式和 Mermaid 的完整效果以实时渲染 / 阅读模式为准。
2. 部分格式化菜单在实时渲染 / 阅读模式下会先切到源码模式；常用格式快捷键由 Vditor 原生处理。
3. 表格源码行编辑只支持修改当前行，不支持增删列或合并单元格，结构调整请切到源码模式。
4. 粘贴图片一次只处理第一张；批量上传和右键单图上传只处理本地图片，上传失败时保留原链接并提示。

## 支持与赞赏

如果 MarkWrite 对你有帮助，欢迎通过 **爱发电** 或下方的 **支付宝 / 微信赞赏码** 支持项目继续维护和更新。

- **爱发电**：[赞助作者](https://ifdian.net/a/daitcc) — 点击链接即可支持  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/ifdian.png" alt="爱发电" width="150" />

- **支付宝赞赏**：扫一扫下方二维码  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/alipay.png" alt="支付宝收款码" width="150" />

- **微信赞赏**：扫一扫下方二维码  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/wechatpay.png" alt="微信赞赏码" width="150" />

> 独行快，众行远。感谢你的每一次阅读、点赞和分享。

## 第三方资源与许可

MarkWrite 源码基于 MIT 许可证发布。安装包和免安装包中附带 Qt、Vditor、MathJax、mermaid.js、highlight.js、WaveDrom、Hunspell 词典等第三方组件，许可证和说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 以及 `licenses/` 目录。

MarkWrite 采用独立重写方式：只根据 Typora 公开的界面、文档和实际表现，独立实现相关功能与交互，未使用 Typora 的源码、`app.asar`、密钥、主题文件或任何绕过许可证校验的代码。Typora 是 Abner Lee 的注册商标和商业软件，本项目与 Typora 官方没有任何关联。