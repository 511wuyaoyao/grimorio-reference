# 网络素材库公共模块

桌面端和 MCP 共用网络来源注册表。同级适配器包括 [B 站](bilibili/README.md) 和 [抖音](douyin/README.md)。两个平台均采用收藏夹镜像，支持同平台已绑定收藏夹之间的作品移动、回读确认和在线回看。详见[实现对照](douyin-research.md)。

## 共用界面

[NetworkProgress.qml](core/NetworkProgress.qml) 显示同步状态。[NetworkSource.qml](core/NetworkSource.qml) 统一关联卡片的标题、连接状态、说明和操作区。各平台按能力提供按钮。[FolderScope.qml](core/FolderScope.qml) 统一收藏夹搜索、多选、保存和待同步保护。B 站与抖音分别在设置页传入各自的收藏夹清单并保存选择。离屏布局测试见 [settings-layout.test.ps1](bilibili/settings-layout.test.ps1)。

## 边界

- [mod.rs](core/mod.rs) 的 Provider 提供稳定的平台键、文件夹归属、可见性和同步偏好、链接识别、可选的变更记录入口。SOURCES 统一注册。不同平台不能绑定同一本地文件夹。索引可跨来源，直接跨平台移动收藏会被拒绝。
- hidden_folders 展开排除的子树。hidden_cards 仅过滤所有归属均被排除的网络链接。索引或其他可见归属保留卡片。桌面视图、计数、MCP 查询和 B 站封面目录使用同一规则。
- Entry 对每个远端作品的收藏关系保存目标状态和已发出待确认的端点。提交前连续 A → B → C 合并成 A → C，撤销回原处可抵消。已经在途的写入要先核对。B 站适配器在素材库 bilibili.json 的 pending 中保存记录，按相关收藏夹读取并核对，平台目录、登录及冲突处理仍由适配器负责。
- [RequestBudget.h](core/RequestBudget.h) 管理文件锁、共享时间窗口、冷却和恢复探测。每个平台必须使用独立目录和 Limits 参数。B 站保留既有目录和阈值，不迁移用户数据。公共模块不执行网络请求。
- [Checkpoint.h](core/Checkpoint.h) 原子发布 JSON 检查点。平台负责数据结构和有效期。媒体播放、封面获取、账号授权、具体远端协议仍在各自模块。

## 新增来源

先定义平台键、账号作用域、稳定作品 ID 与收藏夹 ID，提供只读目录、链接识别和本地选择范围。注册前确认导入、菜单和 MCP 的操作能力与真实权限一致。读写能力要分别验证，写回未验证时禁用移动、改名和删除入口。测试时使用模拟快照和隔离素材库，覆盖跨平台拒绝、共享索引、部分读取、断点恢复、账号变化和写入结果未知。

在 app/build 运行 cargo test --offline --release -p grimorio-puente、node ../network/bilibili/sync.test.cjs、node ../network/douyin/navigate.test.cjs、node ../network/douyin/move.test.cjs、node ../mcp/smoke.cjs。Qt 模拟时钟预算测试位于 bilibili/budget_test.cpp。

点击右下角平台状态展开同步任务列表，查看当前进度、待处理变更和封面进度。列表只读，查看不触发同步。

任务面板随当前平台切换。B 站展示本轮剩余核对顺序及手动队列，抖音展示当前读取与手动队列。两端按作品列出日志里的待同步、待核对关系。标题缺失时显示作品 ID。封面按本夹和全平台统计。点击设置可进入原平台配置。
[index_links.rs](core/index_links.rs) 在后端队列中按作品标识匹配 B 站（区分分 P）、抖音、YouTube 和小红书的非回收站网页卡片。短链按域名和路径匹配，不联网展开。未命中时先创建独立网页卡片，再添加索引引用。仅保存链接、占位封面及元数据，不下载视频，不改账号收藏。测试覆盖链接变体、拒绝父节点及引用复用。
B 站直连播放只预取下一块视频。单块暂时失败可重试一次，播放中报错可重新解析一次并恢复进度。请求仍须通过播放策略检查。

索引间拖拽移动引用，保留原素材和其他索引。来源拖入索引只添加引用。同平台已绑定收藏夹之间的移动按原有队列同步，索引间移动不写回网站。

## 网页列表来源

[YouTube](youtube/README.md) 和 [Instagram](instagram/README.md) 各自实现页面读取，复用 core/Collections.inc 的 WebView2 工具栏、core/collections.rs 的列表关联和 core/collectionMove.js 的选择核对。与 B 站、抖音分开运行。仅在用户打开窗口时读取，不在后台代替账号发请求。

- 在关联文件夹中进入平台，打开具体列表后点「读取已加载作品」。开启「跟随滚动」后每 2.4 秒检查当前网页已渲染的内容，每批最多 500 条，上一批提交完才继续。换列表需要再次确认。关闭网页即停止读取。
- 本次未读到的作品可能尚未加载。点「核对缺失」逐条选择已在网站移除的作品，默认不选。只解除本地列表关联，原卡片和已有索引保留。空白页、空列表和登录页不能用来清空列表。
- 同平台拖动一张卡片后，先核对当前账号、作品和两个列表原名，再打开网站的保存菜单。点「加入目标」，在网页保存并重新打开菜单，点「核对并同步」。确认两项均已勾选才能点「移出来源」。在网页保存后重开菜单并再次核对。本地只在看到目标已选、来源未选时变更。网页选择状态不能保证远端已持久化，必要时重读列表。关闭窗口不自动回滚已执行的网站操作。
- 作品地址、列表名和平台列表 ID 属于私有素材库数据。social-collections.json 存平台与列表 ID 到库内目录的映射。封面仅缓存 JPEG 到 cache/social，使用区分大小写的作品标识编码作文件名。禁止公开素材库、登录配置和缓存。
- 测试命令为 node network/core/collections.test.cjs 和 cargo test --locked -p grimorio-puente --lib。模拟网页不能代表登录后的真实 DOM。
新增平台先对照 B 站与抖音。登录与读取统一放在「设置 → 平台」和「关联文件夹 → 平台」中，关联卡片复用 NetworkSource.qml。左侧来源栏仅用于浏览，空状态可提示登录路径，不另建登录按钮。
Windows 官方网页帧播放的音频路由由 Grimorio 主进程承接，跟随 Windows 为应用指定的输出设备。

已绑定的 B 站和抖音收藏夹在侧栏按 Backspace 或使用右键隐藏，确认后提交现有可见性设置，不删除远端收藏。
