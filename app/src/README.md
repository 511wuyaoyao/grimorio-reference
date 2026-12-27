# 桌面应用入口

main.cpp 创建 Qt 应用并向 QML 提供当前素材库的服务。Windows 下注册 [CardStore](../playback/CardStore.h) 为 cardStore，向来源与索引提供同一份显示设置。

Nucleo 为同步任务面板提供抖音待更新目录和收藏变更，只读展示。

本地文件夹改名由桌面端发往素材库引擎，引用目录需要保持磁盘关联。

回收站永久删除由桌面端提交到引擎，完成后刷新列表和数量。
本地剪辑的时间记录走 ClipStore，另存视频走单独的导入命令。
Traer::pegar 从索引粘贴文本中提取最多 50 个不同的受支持地址，保留库内文件引用粘贴。video_web.cpp 为链接生成网页卡片，Nucleo::indexVideo 提交给后端，不触发收藏夹写回。
VideoWeb 为官方播放复用登录环境与独立控制器。关闭后空白控制器最多保留 30 秒。只有官方播放允许同一 HTTPS 来源、路径及分 P 下的附加查询参数和片段变更。
B 站官方播放与抖音共用 network/core/WebFrames.h 传递画面。B 站网页在查看器打开期间负责播放，画面和操作使用 Grimorio 原生查看器。

索引间拖拽移动引用，保留原素材和其他索引。来源拖入索引只添加引用。同平台已绑定收藏夹之间的移动按原有队列同步，索引间移动不写回网站。

video_web.cpp 规范化 YouTube 与 Instagram 作品链接。network/core/Collections.inc 复用 VideoWeb 显示官网、读取列表和核对移动。网页账户保存在本机 WebView2 配置中，Instagram 最近使用的列表路径写入本机 QSettings，素材库不保存网页会话。
侧栏登录按钮通过 loginCollection 打开平台登录页，读取列表按钮直接打开列表入口。两个入口复用 WebView2 登录会话和读取工具栏。
Windows 官方网页帧播放的音频路由由 Grimorio 主进程承接，跟随 Windows 为应用指定的输出设备。

Nucleo::crearProyecto 发送 crear_proyecto。项目行的 source 为 project，indice 为真，沿用索引的粘贴、卡片和移除引用流程。

main.cpp 在首次读取 QSettings 前应用非空 GRIM_TEST_SETTINGS，包含不带 --bench 的 Qt 界面测试。测试时另传 --lib 指向临时库。Bibliotecas::olvidar 只移除非当前库的最近记录。
