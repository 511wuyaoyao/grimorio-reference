<p align="center"><img src="app/icono/grimorio-256.png" alt="" width="88"></p>

# Grimorio Reference

**把散落在硬盘、B 站和抖音里的视觉参考，放进同一个按主题整理的素材库。**

Windows 桌面开发版 · 简体中文 · Rust / Qt 6 / WebView2 · [AGPL v3](LICENSE.md)

[使用指南](README.zh-CN.md) · [构建与测试](docs/REFERENCE.md) · [MCP 接入](app/mcp/README.md) · [数据与隐私](PRIVACY.md) · [上游项目](https://github.com/Dohkku/grimorio)

比如你在为一场追逐戏找镜头。硬盘里有分镜，B 站收藏了摄影拆解，抖音里有一段运镜。新建一个「追逐 · 跟拍」索引，把三条素材拖进去，就能连续查看。删掉索引里的引用，原文件和网站收藏都保留。

## 两个侧栏，三类文件夹

| 类型 | 管理什么 | 拖动会发生什么 |
| --- | --- | --- |
| 本地来源 | 磁盘文件，可引用已有目录或导入副本 | 拖到索引只增加引用 |
| 网络来源 | B 站、抖音的收藏夹镜像 | 在同平台已绑定收藏夹之间移动，可能写回真实账号 |
| 主题索引 | 已有素材的引用，可混合不同来源 | 索引之间默认移动引用。右键可保留原引用并添加到另一索引 |

**第一次使用建议先建一个空库，引用一个小目录，再建索引。** 只做参考整理时，把素材拖向索引栏即可。网络账号、同步和 MCP 都可以按需启用。

## 这版增加了什么

- **整理**　分开浏览本地和网络来源。向末级索引粘贴支持的视频链接，已有素材可复用。
- **观看**　B 站官方播放与直连共用桌面控制栏。抖音支持普通视频和多页图集。可自动识别黑边、标记多个播放片段、用暂停帧设封面。
- **同步**　按收藏夹筛选可见范围，查看任务进度。遇到访问限制或写回结果不明确时暂停或核对。
- **自动化**　内置 MCP 支持搜索、目录管理、索引引用和收藏移动。写入先预览。

网络功能依赖第三方网页和账号权限，可能因页面更新、登录过期或访问限制而失效。使用官方播放器可能留下观看记录。建议先阅读[数据说明](PRIVACY.md)。

## 从源码运行

在已配置 MSVC x64、Qt 6.8、Rust、CMake 和 Ninja 的 Windows 终端运行。将 Qt 路径改为本机安装位置。

```powershell
$qt = 'C:\Qt\6.8.3\msvc2022_64'
$env:Path = "$qt\bin;$env:Path"
cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qt"
cmake --build app/build --target grimorio
.\app\build\grimorio.exe
```

本仓库发布源码，未提供安装包或便携版。其他平台没有验证这些扩展。更多细节见[开发指南](docs/REFERENCE.md)。

## 来源与许可

Grimorio Reference is an independent Windows-oriented derivative of [Grimorio 0.1.31](https://github.com/Dohkku/grimorio/tree/ee79fd9a7b61b9fbe123de4c168105d218828428). Modified 2026-12-23. This edition adds Chinese localization, online collections, reference indexes, playback tools and MCP. Upstream documentation and release notes describe the original project.

Copyright © 2026 Frederick Andrade Pérez. Distributed under the [GNU Affero General Public License, version 3](LICENSE.md), without warranty. See [third-party notices](installer/AVISOS-TERCEROS.txt) and [dependencies](docs/DEPENDENCIAS.md).
