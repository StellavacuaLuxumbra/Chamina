# chamina — 单头 C++ 音乐可视化成片引擎

**chamina.h** 是整套 Chamina 渲染管线的 C++ 实现：stb 风格单头库，一个 `.cpp`
里 `#define CHAMINA_IMPLEMENTATION` 后 include 即可渲染。仓库另带一个薄壳
命令行（`chamina_cli.cpp`）与最小嵌入示例（`example/main.cpp`）。

`chamina.h` 是生成物：可编辑源码在 `src/`，每个文件不超过 1000 行；
`tools/amalgamate.cpp` 按固定顺序把它们拼成完整的单头文件。构建前会自动
重新生成，**不要直接改 `chamina.h`**。

与此前的 Rust 参考实现功能对等：字体解析、排版、挤出字形网格、
动画求值、相机编排、背景时间线、软件光栅、全套音频可视化、后处理、视频
编码，以及 `gen`（LRC → 场景 JSON）与 `audio`（音轨 → 频谱包络）两个
子命令。不依赖 Rust、Node、浏览器或 GPU。

## 功能面

| 模块 | 内容 |
|---|---|
| 字体引擎 | stb_truetype 轮廓 → 二次曲线展开 → even-odd 孔洞分组 → earcut → 挤出（盖面/侧壁/法线）→ 描边 |
| 排版 | hmtx 步进、光学行居中、fit-width 自动缩放、锚点/旋转/缩放/倾斜/z 序、逐字配色/渐变、字距动画、竖排、弧形路径 |
| 动画 | fall / fade / slide / pop / jitter / wave / spin + impact / slam / wipe / spacing / block_rotate / block_scale；逐字符 stagger、trail 残影、hit-stop |
| 材质 | neon 填充、多层描边、近似字重（weight）、阴影、程序纹理（条纹/网格/噪点）、渐变/逐字配色 |
| 相机 | orbit + movement（dolly/crane）+ shake + cue punch + 横向 kick + 逐词 stops 轨道（yaw/roll 为偏移量） |
| 背景 | 时间线关键帧交叉淡化（top/bottom/accent 三色板）+ skydome（fbm 星云 / 星点 / 地平线 / 漂移） |
| 光栅 | 三角形深度 + alpha、加性圆点精灵、roll 烘进视基 |
| 可视化 | 彩虹频谱环 ×2、3D 频谱条、落词火花、甩镜风线（需要音频包络） |
| 后处理 | bloom（UnrealBloom 同构）→ DOF → ACES + sRGB → grade（色差/暗角/饱和/闪白）→ RGB 分离 / 块状 glitch / 扫描线 / 颗粒 / 运动模糊 / 缩放模糊 / 速度线 |
| 音频驱动 | beat onset 检测、频段→缩放/位移/旋转/发光/字距、bloom 与饱和度侧链 |
| 管道 | ffmpeg rawvideo rgb24 → libx264；静帧走 stb_image_write（不需要 ffmpeg） |
| 抗锯齿 | FXAA（three.js FXAAShader 同款移植，场景 `fxaa:true` 开启，模板默认开）+ 可选 2× SSAA（场景 `ssaa:2` / CLI `--ssaa 2`，整链超采样后 2×2 box 降采样） |
| gen | LRC 解析 + 两种布局（单行 / field 蛇形世界位），与 node 版输出字节级一致 |
| audio | ffmpeg 解码 + radix-2 FFT → 频谱包络 JSON，与 node 版字节级一致 |
| SIMD | AVX2 运行时分发（tonemap / grade / skydome / 云场 / atan2f 多项式）；`CHAMINA_NO_SIMD=1` 强制标量 |

## 现代文字 PV 扩展

除原有逐字入场外，场景 JSON 现在可以描述“版式表演”：

```json
"events": [{ "at": 2.4, "strength": 0.9 }],
"fx": {
  "beats": true, "hitstop": 0.06, "kick": 0.3, "speed_lines": 0.8,
  "rgb_split": 5, "glitch": 0.3, "scanlines": 0.1, "grain": 0.1,
  "motion_blur": 0.2, "zoom_blur": 0.4, "bloom_pulse": 0.3
},
"texts": [{
  "text": "力量", "anchor": "left", "rotation": [0, 0, -7], "z": 2,
  "trail": { "count": 3, "delay": 0.04, "alpha": 0.35 },
  "material": {
    "color": "#ff3b6b",
    "gradient": { "from": "#ff3b6b", "to": "#ffd166" },
    "outline": [{ "color": "#ffffff", "width": 0.03 },
                { "color": "#ff9ec4", "width": 0.02 }],
    "shadow": { "color": "#000000", "alpha": 0.6, "offset": [0.06, -0.06] },
    "texture": "stripes", "weight": 0.01
  },
  "audio": { "band": "bass", "scale": 0.2, "glow": 0.3, "beat": 0.15 },
  "animations": [
    { "type": "impact", "start_at": 0.8, "direction": [0, -1, 0],
      "distance": 1.2, "overshoot": 1.2, "squash": 0.2, "flash": 0.6 },
    { "type": "block_rotate", "start_at": 0.8, "duration": 1,
      "from": -14, "to": -7 },
    { "type": "wipe", "start_at": 2.4, "duration": 0.8, "from": 0, "to": 1 }
  ]
}]
```

- 版式：`anchor`（left/right/top/bottom/center）、`rotation`、`scale`、`skew`、`z`、`letter_spacing`；`mask` 为归一化屏幕空间的矩形/圆形遮罩；
- 动画：`impact` / `slam`（力量感）、`wipe`（擦除）、`spacing`（字距）、`block_rotate` / `block_scale`（整块变换）；
- 材质：`gradient`、`char_colors[]`、多层 `outline`、`shadow`、`texture`（stripes/grid/noise）、`weight`（描边近似加粗）；
- 布局：`layout: "vertical"`（竖排）或 `"layout": "arc"` + `arc: {radius,start,sweep}`（弧形路径）；
- 音频：`audio.band`（0–63，或 `"bass"`）驱动 `scale/x/y/rot/glow/spacing/beat`；`fx.beats` 用 onset 检测驱动闪白/推拉；
- `weight` 通过同色描边近似字重，不读取可变字体轴。

可直接对照 `examples/impact.json`（力量感）、`examples/layout.json`（版式/遮罩）、
`examples/type_lab.json`（多层描边/阴影/纹理/竖排/弧形）与
`examples/audio_demo.json`（节拍/频段驱动）。

当前边界：`weight` 用同色描边近似字重，不读取可变字体轴；弧形排版是
圆弧路径（任意路径与多行正文可用多个文字块组合）；文字遮罩是屏幕空间
矩形/圆形，不支持视频/贴图采样；Studio 的风格面板仍只覆盖 `gen` 的经典
参数，新增字段通过场景 JSON / CLI 使用。

## 构建

Windows + MinGW-w64（已验证；`D:\mingw64` 或 `C:\winlibs` 优先，否则 PATH 上的 g++）：

```bat
build.bat        → 生成 chamina.h → dist\chamina-cpp.exe（静态链接，无运行时 DLL）
build_studio.bat → 生成 chamina.h → dist\chamina-studio.exe（GUI 工作台）
```

## Chamina Studio — 可视化 GUI 工作台

`dist\chamina-studio.exe` 是围绕同一引擎的桌面 GUI（Win32 + D3D11 + Dear ImGui，
渲染仍走引擎的软件光栅，UI 本身硬件加速）：

- **歌词面板**：直接粘贴纯文本或打开 .lrc；「自动时间戳」一键铺排；列表双击跳转。
- **实时预览**：三档画质（25%/50%/100% 分辨率）+「草稿」模式（关 bloom/DOF），
  渲染在后台线程，UI 永不卡顿；可播放/暂停/拖动 scrub（空格 / ← → / Home）。
- **风格面板**：五个情绪预设（温柔/活泼/燃/梦幻/纪念）+ 全部 gen 参数：
  文字、入场动画（none/slide/fall/pop/overshoot）、抖动/波浪、相机、舞台三色
  渐变与星云/星点、特效（暗角/色差/闪白/bloom/DOF）、时间与片头片尾卡片。
  参数改动 300ms 防抖后自动重生成，改动即所见。
- **时间线**：歌词行色条、背景关键帧菱形标记、播放头，点击/拖动跳转。
- **音频**：打开 mp3/wav/m4a/flac → ffmpeg 解码为 48k 单声道内存 PCM →
  waveOut 播放（预览与歌词逐字同步），同时生成频谱包络点亮频谱环/条/火花。
- **导出 MP4**：全分辨率（1920×1080）出片，实时进度（fps/剩余时间），可随时
  取消；完成后一键打开所在文件夹。
- **运行日志**：gen/audio/导出错误都进入日志窗口，引擎 stderr 落到
  `%TEMP%\chamina-studio\engine.log`。

自检截图模式（CI/调试用，渲染数帧 UI 后抓取窗口并退出）：

```bat
dist\chamina-studio.exe --shot check.png --frames 12 --lrc examples\bird.lrc
```

GUI 源码在 `studio/`（每文件 ≤1000 行，与 src/ 同一约定），Dear ImGui v1.93
置于 `vendor/imgui/`。导出与音频需要 ffmpeg（PATH 或 `CHAMINA_FFMPEG`），
缺失时预览/歌词/场景生成不受影响，仅在导出与频谱包络时报错。

`build.bat` 先编译 `tools/amalgamate.cpp`，用它把 `src/*.cpp` 拼成
`chamina.h`，再编译 CLI。任何 chunk 超过 1000 行都会直接报错。

手动构建：

```bat
g++ -O2 -std=c++17 tools/amalgamate.cpp -o dist\amalgamate.exe
dist\amalgamate.exe
g++ -O2 -std=c++17 -fopenmp -static -static-libgcc -static-libstdc++ ^
    -Ivendor chamina_cli.cpp -o dist\chamina-cpp.exe -lshell32
```

- 依赖全部在 `vendor/`：nlohmann/json、stb_truetype、mapbox/earcut.hpp、
  stb_image_write。无包管理器。
- `-fopenmp` 可选（多线程光栅；不加则单线程，同样可编）。
- Windows 链接需要 `-lshell32`。
- 视频编码需要 ffmpeg：`PATH` 上的 `ffmpeg`，或环境变量
  `CHAMINA_FFMPEG` 指向完整路径。静帧不需要 ffmpeg。

## 快速开始

```bat
:: 1) 歌词 → 场景 JSON（examples/gift.json 为模板）
dist\chamina-cpp.exe gen examples\sample.lrc -o out\scene.json -t examples\gift.json

:: 2) 音轨 → 频谱包络（可选，有音乐才有频谱环/条/火花）
dist\chamina-cpp.exe audio song.mp3 -o out\audio_env.json

:: 3) 出片（--audio-env 可省；--frames 0 = 到片尾）
dist\chamina-cpp.exe out\scene.json --audio-env out\audio_env.json -o out\video.mp4

:: 静帧抽查（不需要 ffmpeg）
dist\chamina-cpp.exe out\scene.json --still 8 --png out\check.png
```

## CLI 用法

```
chamina-cpp <scene.json> [--audio-env f] -o out.mp4 [--from n] [--frames n]
chamina-cpp <scene.json> --still t --png f
chamina-cpp gen <song.lrc> -o scene.json [options]
chamina-cpp audio <audio-file> -o audio_env.json [--fps 60 --bands 64 --lo 40 --hi 14000]
```

渲染命令附加 `--ssaa 2` 即整链 2× 超采样（几何级抗锯齿，出片约慢 4×，
适合静帧与短视频）；场景 JSON 里的 `ssaa: 2` 等效。`gen --ssaa 2` 会把该
设置写进生成的场景。

`gen` 的完整参数组（`--help` 为权威清单）：

| 组 | 参数 |
|---|---|
| 文本 | `--size --y --depth --color --strength --outline --outline-width` |
| 运动 | `--entrance --jitter --jitter-rot --jitter-freq --jitter-hit --jitter-hit-dur --wave --wave-freq --wave-spacing --wave-hit --wave-hit-dur` |
| 相机 | `--dolly --crane --move-at --move-dur --shake --shake-roll --shake-freq --shake-hit --shake-hit-dur --yaw-drift --radius --keep-camera` |
| 时间 | `--offset --fade-in --fade-out --stagger --tail --duration --fit-width --keep-open` |
| 卡片 | `--title --subtitle --title-in --title-out --title-size --outro-at --outro-text --outro-subtitle --outro-wish --outro-out` |
| 舞台 | `--bg-look --bg-cut --bg-fade --fx --fx-flash --fx-punch --fx-vignette --fx-chromatic --fx-sat --bloom --fps --palette --ssaa` |
| field 布局 | `--layout field --groups auto --roll-power --force-whip --energy-file` |

## 当库用

```cpp
#define CHAMINA_IMPLEMENTATION   // 恰好一个 .cpp
#include "chamina.h"

int main() {
    std::string scene, env;
    chamina::read_file("examples/bird.json", scene);   // UTF-8，中文路径安全
    chamina::read_file("out/audio_env.json", env);     // 可省：无音频组件
    char err[512];
    auto* e = chamina::engine_create(scene.c_str(), env.c_str(), err, sizeof err);
    if (!e) { fprintf(stderr, "error: %s\n", err); return 1; }

    std::vector<unsigned char> rgb((size_t)chamina::engine_width(e) *
                                   chamina::engine_height(e) * 3);
    chamina::engine_render_rgb(e, 8.0f, rgb.data());   // RGB24 直出
    chamina::engine_still_png(e, 20.35f, "frame.png");
    chamina::engine_encode_video(e, 0, 0, "out.mp4");  // frames=0 到片尾
    chamina::engine_destroy(e);
}
```

- 其余翻译单元只 include 头文件用 API（已验证可编）。
- `engine_create` 不抛异常：失败返回 `nullptr` 并填 `err`。
- 帧缓冲是函数级 static（与原引擎一致），跨引擎实例不线程安全。
- 完整 API：`engine_create / engine_destroy / engine_width / engine_height /
  engine_fps / engine_total_frames / engine_render_rgb / engine_still_png /
  engine_encode_video / engine_encode_video_cb（带逐帧进度回调与取消标志，
  GUI 导出用；取消返回 2）/ read_file / set_trace / gen_main / audio_main`。
- 最小可编译示例见 `example/main.cpp`。

## 运行时开关（环境变量）

| 变量 | 作用 |
|---|---|
| `CPP_TRACE=1` | 每帧打印相机状态与各文本块状态（求值诊断） |
| `CPP_NOVIZ=1` | 关闭音频可视化组件（隔离文字/背景问题） |
| `CPP_PROF=1` | 渲染结束打印 render/finish 每帧毫秒数（`[prof]` 行） |
| `CPP_SKIP_CLOUD=1` / `CPP_SKIP_STARS=1` | 分别关闭星云 / 星点（排查 skydome） |
| `CPP_SKIP_PARTICLES=1` | 关闭常驻淡蓝粒子云（排查 bloom / 背景污染） |
| `CHAMINA_NO_SIMD=1` | 强制全标量路径（与 SIMD 版对照排错） |
| `CHAMINA_FFMPEG` | ffmpeg 完整路径（默认找 PATH） |

## 性能

开发机（Windows / MinGW-w64 g++ 15.2 / 24 线程）实测，1920×1080：

| 口径 | 数值 |
|---|---|
| render（`gift.json`，3 行大字） | **26.8 ms/帧** |
| render（`bird.json`，单行字） | 8.9 ms/帧 |
| finish（bloom/DOF/ACES/grade/pack） | 81.3 ms/帧 |
| finish 增量：FXAA（`fxaa:true`） | **≈13 ms/帧**（只处理边缘像素） |
| 视频整段（30–40 帧，H.264 编码） | **6.2 fps** |
| 2× SSAA（`--ssaa 2`） | 整帧约 5×（几何级抗锯齿，画质拉满） |

finish 比早期版本高，是因为 bloom/DOF 的高斯模糊从「仅垂直」修成了
可分离二维卷积；这是正确性修复，不是回退。

SIMD 说明：AVX2 内核在运行时按 CPU 能力分发（`__builtin_cpu_supports`），
数值政策分两级——位精确内核（tonemap/grade/skydome 全幅/云场 prepass，
与标量逐字节一致）与近似内核（atan2f 向量多项式，region 门禁 ±0.05）。
`CHAMINA_NO_SIMD=1` 可随时退回纯标量。

## 仓库结构

```
chamina.h            生成物：完整单头库（stb 风格，实现 TU 定义 CHAMINA_IMPLEMENTATION）
src/                 可编辑源码分片（00_api.h + 01..10 *.cpp，每片 ≤1000 行）
tools/amalgamate.cpp 单头文件生成器（顺序拼接 + 行数门禁）
chamina_cli.cpp      CLI 薄壳（渲染 / gen / audio）
studio/              Chamina Studio GUI 源码（Win32 + D3D11 + ImGui，每文件 ≤1000 行）
build_studio.bat     GUI 构建脚本 → dist\chamina-studio.exe
example/main.cpp     最小嵌入示例
examples/            gift.json 模板、sample.lrc / bird.lrc 歌词、bird.json（gen 产物参考）
vendor/              vendored 单头依赖（json/stb/earcut + imgui/）
build.bat            一键构建（先生成 chamina.h，再编译）
README.md            本文件
TUTORIAL.md          从零出片教程（歌词 → 场景 → 视频）
PROMPT.md            给 AI 的成片提示词（把需求直接变成 chamina 视频）
```
