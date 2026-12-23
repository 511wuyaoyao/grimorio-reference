# Windows 开发指南

[首页](../README.md) · [使用说明](../README.zh-CN.md) · [隐私边界](../PRIVACY.md)

## 编译环境

使用 Visual Studio x64 开发者终端，安装 C++ 桌面工具、Windows SDK、CMake、Ninja、rustup、Qt 6.8 MSVC x64（含 Qt Quick 和 Multimedia）及 WebView2 Runtime。Rust 版本由 [rust-toolchain.toml](../rust-toolchain.toml) 固定。首次配置需联网获取 Rust 依赖和 WebView2 SDK。运行测试脚本另需 Node.js。

从仓库根目录执行[首页构建命令](../README.md#从源码运行)。Dev 指本地开发使用的桌面目标，采用 Release 优化。若提示缺少 Qt DLL，确认 Qt 的 bin 在当前终端 PATH 中。链接时若程序被占用，请先退出旧窗口。

## 从哪里读代码

| 层 | 入口 | 职责 |
| --- | --- | --- |
| 素材库 | [grimorio-core](../crates/grimorio-core/src/lib.rs) | 文件、元数据、查询和索引 |
| 桌面命令 | [puente](../app/puente/README.md) · [Qt 宿主](../app/src/README.md) | 命令校验、队列、事件与界面刷新 |
| 浏览与交互 | [QML](../app/qml/README.md) | 来源栏、索引栏、网格、查看器 |
| 网络 | [公共模块](../app/network/README.md) · [B 站](../app/network/bilibili/README.md) · [抖音](../app/network/douyin/README.md) | 目录绑定、远端核对、变更日志、访问预算 |
| 播放 | [播放设置](../app/playback/README.md) · [黑边检测](../app/playback/auto_crop/README.md) · [B 站播放](../app/network/bilibili/playback/README.md) | 帧传递、裁切、封面与片段 |
| 本机自动化 | [MCP](../app/mcp/README.md) | 标准输入输出、本机管道、预览和提交 |

以拖动视频为例，Celda 记录所选素材和来源，FilaCarpeta 接受投放，Nucleo 提交命令。Rust 桥判断操作是添加引用、移动引用还是变更来源。仅涉及索引时不生成网站写回任务。

## 回归测试

```powershell
cargo test -p grimorio-puente --lib
node app/network/core/startup.test.cjs
node app/network/bilibili/sync.test.cjs
node app/network/bilibili/playback/media.test.cjs
node app/network/douyin/playback/media.test.cjs
node app/network/douyin/playback/frames.test.cjs
```

MCP 集成检查另需编译 CLI，在 app/build 目录运行。

```powershell
cargo build --release -p grimorio-cli
Push-Location app/build
node ../mcp/smoke.cjs
Pop-Location
```

新增平台时先用模拟页面、虚构标识和临时素材库验证。至少覆盖空目录、重复添加、跨平台拒绝、请求超时与写回结果未知。测试中不要写入真实账号。上游的打包与发布说明仅供了解原项目。

## 发布 Windows 安装包

1. 在干净目录按首页命令构建，CMake 配置额外传入 -DGRIMORIO_DEV_PATHS=OFF。Rust 构建可通过 RUSTFLAGS 的 --remap-path-prefix 替换用户目录和项目绝对路径。编译 CLI，保持 GRIMORIO_PAQUETE 关闭。
2. 创建 dist/Grimorio，复制 grimorio.exe、grim.exe 和 grim-recorte.exe。按 [Windows 构建指南](WINDOWS.md) 用 windeployqt 部署 Qt、媒体插件及运行库，包含对应架构的 MSVC CRT、dxcompiler.dll 和 dxil.dll。
3. 复制 LICENSE.md、PRIVACY.md、installer/AVISOS-TERCEROS.txt、installer/licencias 与 WebView2 SDK 的 LICENSE.txt 和 NOTICE.txt。检查文件清单，不包含调试符号、库、真实路径和会话数据。
4. 使用 Inno Setup 6 编译 installer/windows/reference.iss。更新版本号后在临时路径验证安装、启动、MCP 与卸载。为最终文件计算 SHA-256。发布时同时提供对应源码。安装目录和快捷方式独立，程序仍可能与原版共用用户偏好和最近打开记录。