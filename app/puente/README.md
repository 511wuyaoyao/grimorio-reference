# 桌面命令桥

src/comandos.rs 校验素材归属。carpetas_de_elementos 的来源和目标均为单个不同索引时，一次更新目标和来源并刷新当前视图。目标已存在也移除来源引用。普通来源拖入索引保留来源。索引操作不进入网络写回队列。验证使用 cargo test -p grimorio-puente --lib，含 src/lib.rs 的 index_drop_preserves_source_and_removes_only_reference。

ReadCollection 通过 network/core/collections.rs 按平台和列表 ID 合并网页快照。ReviewCollection 只返回本次未见的候选项，DetachCollection 只解除手动勾选的关联。PlanCollection 和 CommitCollection 分别准备和复核单条列表移动，普通成员命令禁止直接写入这两个来源。

项目通过 crear_proyecto 创建。eventos.rs 输出 source=project 和 indice=true。comandos.rs 只在同类引用目录之间移动引用，跨索引与项目保留原引用。index_drop_preserves_source_and_removes_only_reference 覆盖持久化和移动。

本地、索引和项目目录允许在已有素材时新建或移入子文件夹。require_group_target 仅限制网络镜像的占用情况。仍禁止循环和跨来源混放，新增素材仍应选择末级目录。
