# MarkWrite

MarkWrite 是一款使用 **C++17 + Qt 6 Widgets + Qt WebEngine** 开发的桌面 Markdown 编辑器，目标是提供接近 Typora 的单栏即时写作体验，并内置适合中文内容创作者的公众号排版、多平台发布和版本历史能力。

项目只参考 Typora 的公开界面行为与交互习惯，从零实现，不包含 Typora 的源码、`app.asar`、密钥、主题资源或任何许可规避代码。MarkWrite 以 [MIT License](LICENSE) 开源。

![WebEngine + Vditor：MathJax、mermaid.js 与代码块同时渲染](shots/webengine-live8.png)

## 功能特性

### 编辑与预览

- **LiveMode（默认）**：基于 Vditor 4.0.1 IR（即时渲染）模式，光标所在位置显示 Markdown 标记，其余区域按渲染态显示，接近 Typora 的所见即所得体验。
- **阅读模式**：同一套 Vditor 页面以只读状态渲染，MathJax、mermaid.js、highlight.js 均可用。
- **源码模式**：保留 `QPlainTextEdit` 编辑器，支持行号、当前行高亮、Markdown 语法着色和精确源文件编辑。
- **分栏预览**：左侧源码编辑、右侧预览，滚动位置双向同步。
- **模式切换与光标体验**：在源码 / 实时渲染 / 阅读等模式之间切换时保留光标位置，并自动把当前编辑行滚动到视口中间；专注模式（`F8`）、打字机模式（`F9`）、全屏（`F11`）与侧边栏（`Ctrl+Shift+L`）均可使用。
- **字体与版式**：正文使用 16px sans-serif、1.6 行高；对齐 Typora GitHub 主题的版心、引用、代码块与行内样式；滚动条贴靠窗口右侧，宽屏上限 1200px。
- **本地离线资源**：Vditor、MathJax 字体、mermaid.js、highlight.js 全部打包进 Qt 资源，不需要联网、Node 进程或额外本地服务。

### Markdown 扩展

- **数学公式与图表**：支持块级/行内公式、mermaid 流程图/时序图等，全部通过本地 MathJax 与 mermaid.js 渲染。
- **表格源码行编辑**：光标进入表格单元格时，表格上方出现当前行 `| ... |` 的单行可编辑输入框，改源码行会更新网格，改网格会回写源码行；列数不一致时红框提示，Enter 提交、Esc 恢复。
- **代码块源码编辑**：光标进入代码块后显示原始代码与语言标签；语言标签位于代码框右下方，点击即可编辑 fence 语言并实时更新高亮。
- **仓库卡片指令**：
  - `::github{repo="owner/repo"}`：显示 GitHub 仓库卡片，包含仓库名、GitHub 标记与地址；Live 模式联网时会补充描述、星标、Fork、许可证和语言，离线时保留静态卡片。
  - 同时支持 `::gitee{repo="owner/repo"}`、`::gitcode{repo="owner/repo"}`，以及 `::gitlab`、`::bitbucket`、`::codeberg` 和通用 `::repo{provider="..." repo="owner/repo"}`。
- **提示框指令**：支持 `:::note`、`:::tip`、`:::important`、`:::warning`、`:::caution` 语法，渲染为带类型标识的提示块。
- **原始 HTML 块**：`<h1>~<h6>`、`<div align="center">`、`<a><img></a>` 徽章行等原始 HTML 块会按 HTML 渲染（剔除脚本、样式、`on*` 事件和 `javascript:` 链接），不会显示成灰色代码块。
- **行内 HTML 图片**：支持 `<img src="..." width="150" />` 这类行内图片的只读预览，不修改原始 Markdown。

### 文件、编辑与协作体验

- **多标签与文件树**：内置文件树、大纲、标签页、最近文件和主题切换。
- **单实例与双击打开**：同一时间只保留一个主实例；在资源管理器中双击新的 `.md` 文件时，会作为新标签追加到已有窗口，而不是启动第二个窗口或复制整套标签。
- **外部修改自动同步**：打开的文件被其他软件修改时，编辑器自动同步磁盘内容；存在未保存改动或冲突时给出提示，避免卡死、无法关闭或异常闪退。
- **查找、替换与快捷打开**：支持文档内查找替换、快速打开文件和文件夹内搜索。
- **偏好设置**：`文件 → 偏好设置…`（`Ctrl+,`）在主窗口内打开整页设置，含文件、编辑器、图像、Markdown、导出、外观、通用与云端版本历史等分类，修改即时生效。
- **拼写检查**：右下角 `A✓` 开关控制英文拼写检查，内置离线 Hunspell `en_US` 词典（`typo.js` + `en_US.aff/dic`），错误词显示红色波浪线，状态通过 `QSettings` 记忆。
- **粘贴与上传图片**：在 LiveMode 下按 `Ctrl+V` 粘贴剪贴板图片，由 `ImageUploader` 处理；检测到 PicGo-Core 或 PicGo 应用时上传图床并插入远程 URL，否则保存到文档旁的 `assets`（或偏好设置中的目录）并插入相对路径。上传失败会自动回退到本地保存，正文不会写入 base64。
- **图片管理**：`格式 → 图片`（或“编辑”菜单）提供“插入图片…”与“上传所有本地图片”。批量上传会按文档顺序依次处理本地图片，只把成功上传的引用替换为图床链接，并跳过 `http(s)` 图片、代码块与行内代码中的示例；失败项保留原路径并汇总提示。在 Live / Read 模式下右键点击图片会弹出原生菜单，可选择“上传此图片”。单张与批量上传都要求先在 `偏好设置 → 图像` 中配置可用的 PicGo-Core 或 PicGo 应用；未配置时只给出提示，不会把已有图片再次复制到 `assets`。
- **本地版本历史**：按文档保存历史快照与增量记录，可在内置“云端版本历史”页查看和恢复；云端同步支持 WebDAV。
- **远程图片缓存**：分栏预览和 PDF 导出会下载 `https://img.shields.io/...` 等远程图片并缓存；SVG 通过 qsvg 插件过采样后交给 `QTextDocument`。
- **导出**：支持导出带样式的 HTML 与 PDF，导出的文件同样支持块级 HTML 和远程图片。

### 公众号排版与多平台发布

发布中心参考 [doocs/md](https://github.com/doocs/md) 的公众号排版思路：先生成只包含内联样式、不含 `<style>` 标签的 HTML，再写入剪贴板，避免公众号编辑器过滤外链 CSS。

`发布 → 发布到多个平台…` 打开“发布中心”，可调：

- **5 套主题**：mdnice 经典蓝、红白热点、极简黑、墨绿长文、暖橙生活。
- **主题色**：默认跟随主题，也可用取色器覆盖标题、引用和链接色。
- **字体与字号**：无衬线 / 衬线 / 等宽；更小 / 小 / 标准 / 大 / 特大（14 / 15 / 16 / 18 / 20px）。
- **代码块样式**：深色 GitHub Dark / 浅色 GitHub Light 两套预设。仿 macOS Terminal 窗口：10px 圆角卡片、1px 边框和外阴影效果，顶部带红/黄/绿三色圆点标题栏与右侧语言名，底部有分隔线；**不显示行号**，代码按语言做轻量内联高亮。背景色与文字色都可以用取色器单独覆盖并随设置保存；按背景亮度自动切换深浅语法调色板，文字色留空时自动选择对比色，“跟随代码主题”可一键恢复预设。
- **整体版式**：H2 为主题色反白居中胶囊，H3 左侧 3px 主题色竖线，H4 用主题色文字；行内代码为主题色文字 + 8% 主题色底 + 20% 主题色边框的圆角标签；加粗文字用主题色；引用为浅灰底 + 4px 主题色左边框；表格使用内联边框；分隔线为 2px 浅灰线。
- **微信外链转文末引用**：把正文里的外部链接变成 `[n]` 上标，并在文末生成“参考链接”。
- **手机预览**：预览宽度收窄到 430px，模拟公众号文章在手机上的阅读效果。
- **平台多选**：微信公众号、知乎、掘金、CSDN、简书、小红书。程序复制 HTML 并打开对应官方编辑器，登录后 `Ctrl+V` 粘贴；不会代替用户在平台上点击“发布”。

微信公众号使用应用内的“公众号发布助手”：打开 `mp.weixin.qq.com`，扫码登录后从当前会话的 URL 或页面链接中读取 `token`，自动进入 `appmsg_edit_v2` 图文编辑器。

![公众号发布助手：应用内扫码登录，登录后自动进入图文编辑器](shots/wechat-assistant-crop.png)

![发布中心：主题、主题色、字体、字号、代码块主题与自定义配色、手机预览与外链引用](shots/publish-dialog-crop.png)

![MarkWrite 内嵌图像偏好设置页](shots/preferences-image.png)

## 下载与运行

推送 `v*` 标签后，GitHub Actions 会自动构建各平台安装包并发布到 [Releases](https://github.com/daitcl/MarkWrite/releases) 页面；普通提交和 Pull Request 不会触发构建。

| 平台 | Release 产物 | 运行方式 |
|---|---|---|
| Windows x64 | `MarkWrite-Setup-<version>-win64.exe`、`MarkWrite-<version>-webengine-win64.zip` | 安装程序按向导安装；或解压便携包后运行 `MarkWrite.exe` |
| Linux x86_64 | `MarkWrite-<version>-linux-x86_64.tar.gz` | 解压后运行目录内 `./MarkWrite` |
| macOS（Universal） | `MarkWrite-<version>-macos-universal.dmg` | 打开 DMG，将 `MarkWrite.app` 拖入“应用程序” |

Release 同时提供 `SHA256SUMS.txt` 校验文件。

### 平台支持说明

- **Windows x64**：主要开发和验证平台，功能完整；安装程序支持覆盖升级，并保留原有 AppId。
- **Linux / macOS**：与 Windows 共用同一套 Qt 6 源码，由 GitHub Actions 自动构建。核心编辑、预览、导出和发布功能可用。平台差异：
  - WebDAV 密码加密保存在 Windows 上使用 DPAPI；Linux / macOS 尚未接入系统密钥环持久化，重启应用后需要重新输入。
  - Windows 使用原生 `CF_HTML` 写入剪贴板；Linux / macOS 使用 Qt HTML 剪贴板。
  - Linux 便携包需要系统提供常见的 X11 / OpenGL / fontconfig 运行库（下文列出各发行版依赖），未封装成自带全部系统桌面依赖的 AppImage。
  - macOS 产物未做 Apple Developer ID 公证；首次打开如被 Gatekeeper 拦截，可执行一次 `xattr -dr com.apple.quarantine /Applications/MarkWrite.app`。

## 从源码构建

### 构建要求

- CMake ≥ 3.16，C++17 编译器。
- Qt 6.10 或更高版本，必须包含以下模块：
  - `Qt6::Widgets`、`Qt6::PrintSupport`
  - `Qt6::WebEngineWidgets`、`Qt6::WebChannel`
  - `Qt6::Network`、`Qt6::Concurrent`、`Qt6::Positioning`
- 仓库内已包含 Vditor 与前端离线资源，不需要 Node.js 构建。
- Qt WebEngine 在 Windows 上不支持 MinGW，请使用 MSVC 2022 64-bit kit。

> 本地开发已验证 Qt 6.12.1 MSVC/windows 套件；GitHub Actions 使用 Qt 6.10.1 构建三个平台（该版本的 Qt WebEngine 等扩展模块可通过 `aqtinstall` 自动安装）。使用 Qt 在线安装器时，请勾选 Qt 6.x 以及 Qt WebEngine、Qt WebChannel、Qt Positioning。

### 准备 Qt 6.10.1（可选，aqtinstall 方式）

如果不想使用 Qt 在线安装器，可用 `aqtinstall` 安装 CI 同款 Qt 与模块：

```bash
python -m pip install -U aqtinstall
# Windows（PowerShell）
py -m aqt install-qt windows desktop 6.10.1 win64_msvc2022_64 -m qtwebengine qtwebchannel qtpositioning -O C:\Qt
# Linux
python -m aqt install-qt linux desktop 6.10.1 linux_gcc_64 -m qtwebengine qtwebchannel qtpositioning -O "$HOME/Qt"
# macOS
python -m aqt install-qt mac desktop 6.10.1 clang_64 -m qtwebengine qtwebchannel qtpositioning -O "$HOME/Qt"
```

安装后分别得到 `C:\Qt\6.10.1\msvc2022_64`、`$HOME/Qt/6.10.1/gcc_64`、`$HOME/Qt/6.10.1/macos`。

### Windows（MSVC 2022 + Ninja）

在“x64 Native Tools Command Prompt for VS 2022”或已加载 `vcvars64.bat` 的终端中执行：

```powershell
$env:QT_ROOT = "C:\Qt\6.10.1\msvc2022_64"

cmake -S . -B build -G Ninja `
      -DCMAKE_BUILD_TYPE=Release `
      -DCMAKE_PREFIX_PATH="$env:QT_ROOT"
cmake --build build --parallel

# 运行本地测试
$env:MARKWRITE_NO_SESSION = "1"
.\build\MarkWrite.exe --selftest
.\build\MarkWrite.exe --feature-test
.\build\MarkWrite.exe --history-test
.\build\MarkWrite.exe --publish-test
```

直接运行前，把 Qt 的 `bin` 目录加入 `PATH`（或先部署 Qt 运行库）：

```powershell
$env:Path = "$env:QT_ROOT\bin;$env:Path"
.\build\MarkWrite.exe
```

打包便携目录与安装程序（需要 Inno Setup 6 的 `ISCC.exe`）：

```powershell
$version = "0.3.0"
$bundle = "dist\MarkWrite-$version-webengine-win64"
New-Item -ItemType Directory -Force $bundle | Out-Null
Copy-Item .\build\MarkWrite.exe "$bundle\MarkWrite.exe"
& "$env:QT_ROOT\bin\windeployqt.exe" --release --no-translations `
  --no-system-d3d-compiler --no-opengl-sw "$bundle\MarkWrite.exe"
Copy-Item LICENSE, THIRD_PARTY_NOTICES.md -Destination $bundle
Copy-Item licenses -Destination "$bundle\licenses" -Recurse
& 'C:\Program Files (x86)\Inno Setup 6\ISCC.exe' "/DMyAppVersion=$version" installer\MarkWrite.iss
```

安装包脚本位于 `installer/MarkWrite.iss`，版本号通过 `/DMyAppVersion=<version>` 注入。GitHub Actions 的 Windows 任务会自动完成 Qt 运行库部署、ZIP 打包与安装程序生成。

### Linux（Ubuntu / Debian）

安装编译与运行依赖（Ubuntu 22.04 已验证列表，较新发行版包名可能略有差异）：

```bash
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build patchelf \
  libgl1-mesa-dev libxkbcommon-dev libxkbcommon-x11-0 \
  libx11-xcb-dev libxrender-dev libxi-dev libfontconfig1-dev libfreetype6-dev \
  libxcb1-dev libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 \
  libxcb-render-util0 libxcb-shape0 libxcb-sync1 libxcb-xfixes0 libxcb-xkb1 \
  libxcb-xinerama0 libnss3 libnspr4 libasound2 libgbm1 libxss1 libxtst6 \
  libegl1 libopengl0 libxdamage1 libxrandr2 libxcomposite1 libxfixes3 \
  libxext6 libxshmfence1 libdrm2 libcups2
```

```bash
export QT_ROOT="$HOME/Qt/6.10.1/gcc_64"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$QT_ROOT"
cmake --build build --parallel

# 无显示环境运行核心测试
QT_QPA_PLATFORM=offscreen MARKWRITE_NO_SESSION=1 QTWEBENGINE_DISABLE_SANDBOX=1 \
  ./build/MarkWrite --selftest

# 本地直接运行
./build/MarkWrite

# 打包便携 tar.gz（输出到 dist/）
QT_ROOT_DIR="$QT_ROOT" bash scripts/package-linux.sh 0.3.0
```

`scripts/package-linux.sh` 会复制 Qt 库、Qt 平台/图像/网络插件、`QtWebEngineProcess`、Qt WebEngine 资源与 `qtwebengine_locales`，生成 `dist/MarkWrite-<version>-linux-x86_64.tar.gz`。解压后运行目录内 `./MarkWrite`。

### macOS

需要 Xcode Command Line Tools、CMake、Ninja 与 Qt 6（Qt 6.10.1 官方包同时包含 x86_64 与 arm64 切片，可构建 Universal 应用）：

```bash
xcode-select --install
brew install cmake ninja

export QT_ROOT="$HOME/Qt/6.10.1/macos"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="$QT_ROOT" \
      -DCMAKE_OSX_ARCHITECTURES="x86_64;arm64"
cmake --build build --parallel

# 运行测试
MARKWRITE_NO_SESSION=1 ./build/MarkWrite.app/Contents/MacOS/MarkWrite --selftest

# 部署 Qt 框架并生成 DMG
"$QT_ROOT/bin/macdeployqt" build/MarkWrite.app -always-overwrite
"$QT_ROOT/bin/macdeployqt" build/MarkWrite.app -always-overwrite -dmg
```

CMake 会自动生成带图标和版本信息的 `MarkWrite.app`（`MACOSX_BUNDLE`），`macdeployqt` 会把 Qt 框架、WebEngine 插件与资源打进应用包。GitHub Actions 的 macOS 任务会自动附加许可证文件并生成 Universal DMG。

## 自动化构建与发布

工作流位于 [`.github/workflows/build-release.yml`](.github/workflows/build-release.yml)：

- **触发条件**：只有推送 `v*` 标签，或在 Actions 页面手动执行 `workflow_dispatch` 才会触发；普通提交、合并和 Pull Request 都不会触发构建。
- **构建矩阵**：Windows x64、Linux x86_64、macOS Universal，三平台并行构建；每个平台都会运行核心测试并打包产物。
- **手动试构建**：在 GitHub Actions 页面点击 **Run workflow**，即可构建一次三平台安装包；产物在该次运行的 Artifacts 中下载，不会创建 Release。
- **正式发布**：
  1. 确认 `CMakeLists.txt` 中的项目版本为 `X.Y.Z`。
  2. 创建并推送版本标签，例如：

     ```bash
     git tag v0.3.0
     git push origin v0.3.0
     ```

  3. 工作流会校验标签版本与 CMake 版本一致，全部构建成功后自动创建 GitHub Release，并上传各平台安装包和 `SHA256SUMS.txt`。

## 测试命令

应用内置多个命令行自检入口，不打开主界面也能验证核心功能：

```bash
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --selftest          # 文档基础能力
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --feature-test      # 编辑/偏好/图片引用与替换
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --history-test      # 本地版本历史
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --publish-test      # 发布中心与排版
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --external-sync-test # 外部修改自动同步
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --single-instance-test # 单实例多标签
MARKWRITE_NO_SESSION=1 ./build/MarkWrite --image-ui-test      # Live/Read 图片右键菜单桥接（会短暂打开窗口）
```

Windows 下如需避免读写真实会话配置，请设置 `$env:MARKWRITE_NO_SESSION=1`。Linux CI 为无桌面环境，需同时设置 `QT_QPA_PLATFORM=offscreen` 和 `QTWEBENGINE_DISABLE_SANDBOX=1`。

## 项目结构

```text
CMakeLists.txt                  CMake 构建、Qt 模块与平台打包配置
src/                            C++ 源码（MainWindow、DocumentTab、VditorView、发布与历史等）
resources/vditor/               离线 Vditor 4.0.1 资源与 editor.html
resources/icons/                应用图标（ico / icns / png）
installer/MarkWrite.iss         Windows Inno Setup 安装脚本
scripts/package-linux.sh        Linux 便携 tar.gz 打包脚本
licenses/                       第三方许可证文本
shots/                          README 截图
.github/workflows/              GitHub Actions 构建与发布工作流
```

架构概览：

```text
MainWindow（QMainWindow，多标签 / 文件树 / 大纲 / 主题 / 历史 / 查找 / 发布）
└── DocumentTab
    ├── MarkdownEditor（QPlainTextEdit，源码 / 分栏模式）
    ├── PreviewView（QTextBrowser，分栏模式兼容预览）
    └── VditorView（QWebEngineView + QWebChannel）
        ├── resources/vditor/editor.html
        ├── Vditor 4.0.1（IR 模式，本地 qrc 资源）
        ├── MathJax / mermaid.js / highlight.js
        └── VditorBridge（C++ ↔ JS 内容、主题、只读状态与图片右键）
```

## 已知边界

1. 分栏预览仍使用 `MarkdownRenderer + QTextBrowser`；公式 / Mermaid 的完整效果以 Live / Read 模式为准。
2. 部分格式化菜单项在 Live / Read 模式下会先切换到源码模式，以免直接修改后台缓冲区；常用格式快捷键在 Live 模式下由 Vditor 原生处理。
3. 表格源码行编辑只支持修改当前行内容，不支持新增 / 删除列或合并单元格，需要切到源码模式处理结构变化。
4. 粘贴图片时一次只处理第一张；插入图片上传失败时会回退到文档旁的 `assets` 本地保存。批量上传和右键单图上传只处理本地图片，上传失败时保留原链接并给出提示。
5. Linux / macOS 构建的核心功能与 Windows 一致，但系统集成存在差异（见“平台支持说明”）；如遇具体平台问题欢迎提交 Issue。

## ☕ 支持与赞赏

如果 MarkWrite 对你有帮助，欢迎通过 **爱发电** 或下方的 **支付宝 / 微信赞赏码** 支持项目继续维护和更新。每一份支持，都是我持续改进的动力。

- **爱发电**：[赞助作者](https://ifdian.net/a/daitcc) — 点击链接即可支持  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/ifdian.png" alt="爱发电" width="150" />

- **支付宝赞赏**：扫一扫下方二维码  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/alipay.png" alt="支付宝收款码" width="150" />

- **微信赞赏**：扫一扫下方二维码  
  <img src="https://raw.gitcode.com/daitcl/picgo/raw/main/wechatpay.png" alt="微信赞赏码" width="150" />

> “独行快，众行远。” 感谢你的每一次阅读、点赞和分享。期待在技术道路上，与你并肩前行。

## 第三方资源与许可

MarkWrite 源码以 MIT License 发布；安装包/便携包内包含 Qt、Vditor、MathJax、mermaid.js、highlight.js、WaveDrom、Hunspell 词典等第三方组件，各自的许可证与说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) 与 `licenses/` 目录。

- **Vditor 4.0.1**：MIT，原许可证文本位于 `resources/vditor/dist/LICENSE`。
- **MathJax / highlight.js / WaveDrom**：随 Vditor 分发，许可文本已整理到 `licenses/`。
- **Qt 6 / Qt WebEngine**：LGPL-3.0 / GPL-3.0 / 商业许可；发布包使用动态链接并附随许可证文本。
- **Hunspell en_US 词典**：版权与许可说明见 `resources/vditor/dict/DICTIONARY-README.md`。

MarkWrite 是洁净室实现（clean-room implementation）：仅依据 Typora 的公开界面、公开文档和可观察行为进行功能与交互层面的复刻，没有使用 Typora 的源码、`app.asar`、密钥、主题文件或任何规避许可校验的代码。Typora 是 Abner Lee 的商标与商业产品，本项目与 Typora 官方无关联。