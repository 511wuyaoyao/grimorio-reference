# 抖音收藏夹接入调研 · 2026-12-15

仅静态审阅公开代码和文档，未登录抖音或发起真实收藏操作。以下链接锁定审阅版本。项目内部参数只描述其实现，不能推导出平台许可额度或零风控保证。

## 项目对照

| 项目 | 源码证据 | 对 Grimorio 的意义 |
| --- | --- | --- |
| MyLike | [请求通道](https://github.com/Hannah2227/douyin-favorite-MyLike/blob/26e7c3b49855c2b7c8002138f821f18f8af70584/apps/desktop/src/main/request-lane.ts#L6-L38) 对等待任务设置 8 个的上限，按优先级出队。[采集循环](https://github.com/Hannah2227/douyin-favorite-MyLike/blob/26e7c3b49855c2b7c8002138f821f18f8af70584/apps/desktop/src/main/collection.ts#L124-L223) 按页数或耗时分段，区分保存成功和未保存的等待时间。[配置](https://github.com/Hannah2227/douyin-favorite-MyLike/blob/26e7c3b49855c2b7c8002138f821f18f8af70584/apps/desktop/src/main/collection-policy.ts#L1-L9) 中对应间隔为 800、3000 毫秒，段间等待 1500 毫秒。 | 借鉴有界排队、按页让出通道、暂停时保留进度。不能把未保存时的等待当作服务器限流后的重试许可。 |
| douyin-favorites-mcp | [收藏读取](https://github.com/sunshuai0319/douyin-favorites-mcp/blob/bc8d1d9285cb89ac593c9810ad2b5ef1733e7e4e/src/douyin_favorites/tools.py#L124-L175) 返回游标和后续页标记，[登录检查](https://github.com/sunshuai0319/douyin-favorites-mcp/blob/bc8d1d9285cb89ac593c9810ad2b5ef1733e7e4e/src/douyin_favorites/auth.py#L134-L145) 对加载超时做一次重试。 | 适合参考只读数据模型。页面等待不等同于全局预算，未找到可靠的跨进程限流实现。 |
| 抖藏家 | [同步逻辑](https://github.com/RickeyRen/douzangjia/blob/db2a0d40bd8e9d7eea44c153783e8cadfd83159d/src/douyin_archive/sync_service.py#L98-L190) 记录分页检查点，对全量修复设置六小时冷却。[分页](https://github.com/RickeyRen/douzangjia/blob/db2a0d40bd8e9d7eea44c153783e8cadfd83159d/src/douyin_archive/provider/douyin.py#L255-L277) 检查重复游标。[下载任务](https://github.com/RickeyRen/douzangjia/blob/db2a0d40bd8e9d7eea44c153783e8cadfd83159d/src/douyin_archive/worker.py#L35-L60) 对 429 延后 900 秒，其他临时错误采用有上限的指数退避。 | 借鉴检查点、重复游标停止和错误分类。下载任务的 15 分钟退避不代表收藏接口的恢复时间。 |

## 接入建议

1. 首版只读。按账号、收藏夹保存已确认页和游标，写入成功后推进。重复游标、空响应或读取不完整都不能推断为用户取消收藏。
2. 合并重复任务并限制积压。先处理用户主动查看，再处理增量检查，最后补封面。后台扫描按页让出执行机会。所有请求遵守平台授权和服务端冷却。
3. 网络超时只对幂等读取做有限重试。遇到明确限流优先遵守服务端 Retry-After，持久化等待截止时间。登录失效或要求验证时暂停，交由用户完成。写入结果未知时先读回，避免重复提交。
4. [官方嵌入播放](https://developer.open-douyin.com/docs/resource/zh-CN/dop/develop/openapi/video-management/douyin/iframe-player/get-iframe-by-video) 可用于公开视频。尚未确认官方个人收藏夹双向移动能力，不能把取消收藏再添加当作等价移动。
