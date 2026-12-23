# 桌面命令桥

src/comandos.rs 校验素材归属。carpetas_de_elementos 的来源和目标均为单个不同索引时，一次更新目标和来源并刷新当前视图。目标已存在也移除来源引用。普通来源拖入索引保留来源。索引操作不进入网络写回队列。验证使用 cargo test -p grimorio-puente --lib，含 src/lib.rs 的 index_drop_preserves_source_and_removes_only_reference。
