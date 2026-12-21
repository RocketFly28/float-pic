# 悬浮看图 · FloatPic

一个只做一件事的 Windows 小工具：**把一张图片打开，窗口按图片宽高比锁定等比缩放，并始终悬浮在所有普通窗口之上**。

发布文件只有一个：`dist\悬浮看图.exe`（约 190 KB）。原生 Win32 + GDI+ 编写，绿色单文件，无需安装，不依赖 Qt、Python 或 .NET 运行时。

![预览](docs/preview.png)

## 使用

- 双击 `悬浮看图.exe` → 弹出文件选择框，选一张图片。
- 把图片拖到 `悬浮看图.exe` 图标上，或执行 `悬浮看图.exe D:\path\pic.png`，可跳过选择框直接打开。
- 运行中把另一张图片拖进窗口即可替换当前图片。
- 鼠标移入窗口，右上角会出现两个圆形按钮：**打开图片**、**关闭**；左右两侧中部会出现**上一张 / 下一张**按钮（自动识别同文件夹里的所有图片）；移出窗口后自动隐藏。

| 操作                             | 效果                                                               |
| -------------------------------- | ------------------------------------------------------------------ |
| 左键拖动图片区域                 | 移动浮窗（保持置顶）                                               |
| 拖动四边 / 四角（边缘 8 像素内） | 按当前图片的宽高比锁定等比缩放窗口，图片实时缩放并始终铺满、无黑边 |
| 左键双击图片区域                 | 恢复为当前图片的默认窗口大小                                       |
| 悬停右上角按钮                   | 打开图片 / 关闭                                                    |
| 点击左右两侧箭头按钮 / `←` `→`   | 切换到同文件夹的上一张 / 下一张图片                                |
| 右键                             | 菜单：打开图片、重置窗口大小、退出                                 |
| `Esc`                            | 退出                                                               |
| `Ctrl+O` / `Ctrl+R`              | 打开图片 / 重置窗口大小                                            |

## 行为说明

- **始终置顶**：窗口带 `WS_EX_TOPMOST`，位于普通窗口之上（包括被激活、覆盖在它上方的窗口）；其他同样置顶的窗口除外。
- **宽高比锁定 / 无黑边**：每次打开、拖入或切换图片后，缩放锁定比例会自动切换为这张图片的宽高比；之后拖动任意边或角都按该比例等比缩放，图片始终铺满窗口，不再出现上下或左右的深色留边。拖角时对角固定；拖左/右边时对边固定并垂直居中，拖上/下边时对边固定并水平居中；指针在哪根轴移动得更多，就以哪根轴决定缩放幅度。
- **缩放方向**：拖哪条边，窗口就往哪边伸缩——拖右边/下边向外变大，拖左边/上边向外（向左/向上）同样变大，向内则缩小。
- **最小缩放**：等比缩放时窗口最短边不小于 120 逻辑像素（例如 1700×980 的图最小约 208×120，420×1260 的竖图最小 120×360）；极细长的图片改用工作区 88% 作为长边上限，避免最小尺寸超出屏幕。
- **初始尺寸**：默认按图片原始像素显示；超过当前屏幕工作区的 88% 时等比缩小到该范围内；很小的图片（如 64×64 图标）至少放大到最长边 240 逻辑像素，方便查看和拖动。
- **窄窗口按钮**：窗口太窄放不下并排按钮时，右上角的打开/关闭按钮会自动改为上下排列；更窄时只保留关闭按钮，打开图片可用右键菜单或 `Ctrl+O`。
- **同文件夹翻图**：打开或拖入图片时，自动扫描所在文件夹的全部图片（PNG / JPG / JPEG / JFIF / BMP / GIF / TIF / TIFF / ICO，忽略隐藏文件和子文件夹），按资源管理器的自然顺序排序（`2.png` 排在 `10.png` 前面）。鼠标移入窗口后，左右两侧中部各出现一个圆形箭头按钮（左翻 / 右翻），首尾循环；窗口较小时（放不下两个按钮，或会与右上角按钮重叠）自动隐藏这两个按钮，此时仍可用键盘 `←` / `→` 切换。切换时窗口保持当前中心和大致占地，只把宽高比换成新图片的比例（不会小于最小尺寸），适合以自己调好的大小连续翻图。
- **顶部文件名**：窗口左上角以半透明胶囊显示当前图片的文件名（含扩展名），切换图片时同步更新；名字过长时自动截断并以 `…` 结尾，中文使用系统自带中文字体（优先 Microsoft YaHei UI）正常显示；窗口过小、放不下可读文字时会与左右翻页按钮一起自动隐藏，文件名仍可在窗口标题 / 任务栏提示中看到。
- **外观**：无边框圆角卡片 + 1 像素半透明描边；不占任务栏；圆角外的透明像素可直接点穿到下层窗口；带透明通道的图片会透出卡片的深色底。
- **防拖丢**：移动时至少保留 72×48 逻辑像素在虚拟桌面内，窗口不会被彻底拖出屏幕。
- **高分屏**：Per-Monitor V2 DPI 感知，按钮、圆角、最小尺寸随 DPI 缩放。
- 打开或拖入新图片时，窗口会按新图片的默认尺寸重新计算大小，并以当前窗口中心为锚点（仍会约束在屏幕工作区内），同时切换缩放锁定比例。
- 支持格式：PNG、JPG/JPEG、BMP、GIF（仅首帧静态显示）、TIFF、ICO；JPEG 会按 EXIF 方向自动摆正。
- 不支持：WebP、AVIF、HEIC、SVG。

## 构建

发布版由根目录的 `build.bat` 生成，需要：

- Visual Studio 2022 的 C++ 工具链（MSVC x64）
- Windows SDK 10.0.22621.0
- `windres.exe`（Qt 自带的 MinGW 工具链里有）

在项目根目录运行 `build.bat`，输出 `build\FloatPic.exe`；复制为 `dist\悬浮看图.exe` 即为发布文件。脚本会自动查找 VS、SDK 和 windres，非默认安装路径可用环境变量 `WINDRES` 指定 `windres.exe`。链接使用静态 CRT（`/MT`），所以成品只依赖 Windows 自带的系统 DLL，没有额外运行时文件。

也可使用 `CMakeLists.txt`（`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release`）；此路径使用 SDK 的 `rc.exe`，需确保其能正常工作。

## 目录结构

```
dist/悬浮看图.exe     发布成品（单文件）
docs/preview.png      界面预览
src/main.cpp          全部程序逻辑
res/app.rc            图标、清单、版本信息资源脚本
res/app.manifest      Per-Monitor V2 DPI 感知与 asInvoker 清单
res/app.ico           应用图标（由 tools/make_icon.py 生成）
res/resource.h        资源 ID
tools/make_icon.py    纯 Python 标准库图标生成脚本
build.bat             发布版构建脚本
CMakeLists.txt        CMake 备选构建配置
```

## 特别感谢

DeepSeek V4.1-flash 1214
本程序所有代码均由DeepSeek AI生成。

## License / 许可证

[MITNC-1.0](LICENSE) © 2026 RocketFly28

### Why this license / 为什么采用此许可

### Why this license / 为什么采用此许可

**English:** On December 18, 2026, Anthropic announced (Expanding our safeguards on AI research) that starting with its next Opus model it will block public users from conducting LLM pretraining research (pretraining data, tokenizers, model architectures, optimizers, and scaling, at all model sizes) and cap released models' AI R&D capabilities — while keeping its own internal research models uncapped.
This project uses MITNC-1.0, an MIT-style license that keeps broad permission to use, modify, publish, distribute, and sell for independent users, while reserving all rights against Anthropic, PBC and its affiliates, personnel, and Anthropic-operated crawlers or AI training and evaluation systems. We adopt it to protect this public code and research from use in model training or evaluation while keeping the work available to everyone else.

**中文：** 2026年12月18日，Anthropic 发布了题为《扩展我们对 AI 研究的安全保障》（Expanding our safeguards on AI research）的公告，宣布从下一代 Opus 模型开始，将阻止普通用户开展大语言模型预训练研究（涵盖预训练数据、分词器、模型架构、优化器以及扩展技术，且适用于所有模型规模），同时限制已发布模型的 AI 研发能力——而其内部自用的研究模型则不设上限。
本项目采用 MITNC-1.0：除 Anthropic、PBC及其关联实体、相关人员和由其运营的爬虫或 AI 训练/评估系统外，其余独立用户仍可在 MIT 风格条款下使用、修改、发布、分发和销售本项目。采用此许可是为了保护公开的代码与研究成果不被用于模型训练或评估，同时继续向其他开发者与研究者开放。
