# Grimorio Reference · 开源视觉素材管理器

将 **本地素材、B 站（Bilibili）和抖音（Douyin）收藏夹** 放在同一个 Windows 视频参考库里。用主题索引整理分镜、动作与镜头，让 AI Agent 通过内置 MCP Server 搜索和归类素材。

[**下载 Windows x64 安装包**](https://github.com/511wuyaoyao/grimorio-reference/releases/download/v0.1.31-r1/Grimorio-Reference-0.1.31-r1-windows-x64.exe)　·　[版本与校验值](https://github.com/511wuyaoyao/grimorio-reference/releases/latest)　·　[中文指南](README.zh-CN.md)　·　[English](README.en.md)　·　[MCP 接入](app/mcp/README.md)　·　[隐私](PRIVACY.md)

![Grimorio Reference 中文界面，左边并列素材来源与主题索引，中间是色彩脚本，右侧显示色板与标签](docs/showcase/library.png)

**Grimorio Reference** is an open-source Windows digital asset manager and video reference library for artists, animators and editors. It combines local files, Bilibili and Douyin favorites sync, video bookmarks, clip markers and a local Model Context Protocol (MCP) server.

## 从色彩脚本到镜头精选

![将一张素材从色彩脚本拖到镜头精选，然后打开目标索引查看](docs/showcase/index.gif)

拖动一次，原索引从 36 项变为 35 项，目标索引从 8 项变为 9 项。磁盘原件保持原位。演示使用独立示例库和原创插画。

## 安装与 Release

[**0.1.31-r1 · Windows 10 / 11 x64**](https://github.com/511wuyaoyao/grimorio-reference/releases/tag/v0.1.31-r1)。下载安装程序后，从开始菜单打开 **Grimorio Reference**。安装包未签名，下载后请按发布页校验 SHA-256。网络功能需要 WebView2 Runtime。首次试用建议新建一个空库。

## 常见使用场景

- **如何统一整理 B站收藏夹、抖音收藏夹和本地视频？** 关联所需来源，在第二栏建立跨来源索引。只做分类时请用索引，移动网络收藏可能修改真实账号。
- **如何给视频标记多个片段？** 在查看器中设置播放范围，保存起止位置。仅保存范围不会重新编码。
- **如何让 AI 搜索本地素材库？** 先打开目标库，再通过 [MCP Server](app/mcp/README.md) 调用 `status`、`list_folders`、`search_items`。支持元数据查询，不提供视觉向量检索。
- **想找 Eagle 或 Billfish 的开源替代方案？** 如果重点是整理视觉参考、管理视频书签和混合来源，可以试用本项目。未提供这两款产品的专用库迁移工具。

[项目主页](https://511wuyaoyao.github.io/grimorio-reference/) · [Agent 速查](llms.txt) · [构建与测试](docs/REFERENCE.md) · [上游项目](https://github.com/Dohkku/grimorio)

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

![Grimorio Reference 查看器，选中一张分镜查看评级与细节](docs/showcase/viewer.png)

## 从源码运行

在已配置 MSVC x64、Qt 6.8、Rust、CMake 和 Ninja 的 Windows 终端运行。将 Qt 路径改为本机安装位置。

```powershell
$qt = 'C:\Qt\6.8.3\msvc2022_64'
$env:Path = "$qt\bin;$env:Path"
cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$qt"
cmake --build app/build --target grimorio
.\app\build\grimorio.exe
```

Windows 安装程序见 Release。其他平台没有验证这些扩展。更多细节见[开发指南](docs/REFERENCE.md)。

## 来源与许可

Grimorio Reference is an independent Windows-oriented derivative of [Grimorio 0.1.31](https://github.com/Dohkku/grimorio/tree/ee79fd9a7b61b9fbe123de4c168105d218828428). Modified 2026-12-23. This edition adds Chinese localization, online collections, reference indexes, playback tools and MCP. Upstream documentation and release notes describe the original project.

Copyright © 2026 Frederick Andrade Pérez. Distributed under the [GNU Affero General Public License, version 3](LICENSE.md), without warranty. See [third-party notices](installer/AVISOS-TERCEROS.txt) and [dependencies](docs/DEPENDENCIAS.md).
