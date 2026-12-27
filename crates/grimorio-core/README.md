# Grimorio 核心库

目录定义见 src/folder.rs，Library 的创建、移动和撤销逻辑见 src/library.rs。folders.json 保存目录，素材成员关系由原卡片维护。项目同时设置 indexOnly 和 project，子目录继承两者。旧库的 project 默认为 false。跨类别移动目录会被拒绝，创建和重新打开无需迁移原库。通过桌面桥的 index_drop_preserves_source_and_removes_only_reference 测试验证。

移动磁盘引用子目录仅修改库内层级。folders.json 的 diskParent 记录移动前的磁盘父级 ID，移回原位后清除。vigiladas.rs 重扫按磁盘父级和 diskName 匹配。linked_move_keeps_disk_parent_and_direct_items 覆盖重启、重扫、同名目录和移回。
