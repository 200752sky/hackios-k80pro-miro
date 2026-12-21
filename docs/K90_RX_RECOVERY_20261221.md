# K90 RX：GPU 停转恢复候选与 6 小时浸泡（2026-12-21）

## 背景

fix8 + k90full 在连续使用约 39 分钟后出现 GPU 提交长时间未完成 → freeBuffer 延迟释放表满 → retaining ... until reset → gGPUReported 粘滞 → 后续所有 BO 分配返回 kNotReady，backboardd 崩溃后 SpringBoard 循环重启。日志没有 NO_RANGE/NO_TABLE 地址空间耗尽，表层 fd bo new failed 是 GPU 已停转后的次生现象。

## 候选

- 复用 k90full 内核与 fix8 root，不重编内核；仅在启动参数末尾增加 gpu_recover=1（原默认为 0，恢复函数第一层直接 terminal abort）。
- boot-ios-dual-k90rx.img SHA-256 ba8f05918be3e6002475a21846d8f781429594e166d668dd4662b8e09d7c0625；standalone payload SHA-256 29ea61822ebf042066c76f1ceca1a7dcf0e7771fa99457973a5a4d81c69e193a。
- 启动日志确认 gpu_recover=1 与 at most 3532/4320 MHz 均在，初始无 BO/提交错误。

## 6 小时浸泡（约 04:30–10:45）

- 设备保持运行，用户正常使用（PiliPlus、酷安在后台/前台存活）。
- SpringBoard PID 28、backboardd PID 39、PosterBoard PID 34、duetexpertd PID 173 六小时后均未重启；GPU 频率状态 205 次 speed change，持续正常渲染。
- 全程日志：GPU recovery completed 0、AnnibaleGPU no answer/faulted/the ring is full 0、retaining 0、fd bo new failed 0、would not allocate 0、submit failed 0、SMMU fault 0、无 panic。
- 结束时空闲温度约 cluster 51 °C / GPU 49 °C。

## 结论与边界

- 该候选在 6 小时正常使用中未再出现 BO 耗尽或图形崩溃，明显优于无恢复参数的 39 分钟失败样本。
- 本轮没有触发 GPU 停转，因此 GPU recovery completed 尚未在真机实际发生；gpu_recover=1 是恢复保障，具体触发停转的着色器/绘制仍未知。不能把 6 小时无故障等同于根因已消除。
- 继续保留原稳定镜像作为回滚；下一步应做可控的高负载/相册编辑器压力，争取复现并核对 recovery 日志。

## 可控压力轮（10:52–10:55）

- 唤醒后打开 PiliPlus 播放视频（bili 持续活跃，约 24–27% CPU），随后连续 4 轮返回主屏 → 设置 → 墙纸画廊/动态预览；尝试启动 GlFanTest。
- 全程 SpringBoard 28 / backboardd 39 / PosterBoard 34 / Preferences 462 未重启，bili 450、CoolMarket 404 存活。
- GPU speed change 从 205 增至 370；温度峰值约 CPU 69.5 °C、GPU 61.1 °C。
- 日志仍为零 retaining、零 fd bo new failed、零 would not allocate、零 submit failed、零 SMMU fault；未出现 AnnibaleGPU no answer 或 GPU recovery completed。
- 结论：该压力强度不足以触发原停转，恢复链路仍未被实际执行；候选继续运行观察。
