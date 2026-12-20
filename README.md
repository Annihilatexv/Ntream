# Ntream

面向 Nintendo Switch 1 的纯本地聚合搜索、夸克网盘与下载客户端。

**开发状态：v0.0.16 并发封面加载、内存与 SD 缩略图缓存；实际加速效果待真机验证，尚无正式发行版。**

## 下载与更新

1. 在 [Switch build 的 main 构建](https://github.com/Annihilatexv/Ntream/actions/workflows/build.yml?query=branch%3Amain+event%3Apush) 中选择目标版本，确认 `build` 和 `host-tests` 均通过。不同分支可能生成同名同大小的 ZIP，请按分支和运行编号核对。
2. 从该次运行的 Artifacts 下载并解压。将 `Ntream.nro` 的 SHA-256 与同包的 `checksums.sha256` 比较。Windows 可在解压目录用 PowerShell 执行 `Get-FileHash .\Ntream.nro -Algorithm SHA256`。
3. 校验一致后退出应用，备份旧程序，只替换 `SD:/switch/Ntream/Ntream.nro`，保留配置。重新启动并核对左侧版本号。

v0.0.13 的已核验构建为 [main #23](https://github.com/Annihilatexv/Ntream/actions/runs/50648162050)（`0db3b50aeb`）。该次构建的 `Ntream.nro` 为 2,987,000 字节，SHA-256 为 `a070b7842f0ea37f72b9ad331441fc3ff02e48fdaa99c47cb10dff509e151441`。该校验值仅对应这次构建。

## 功能目标

- 现代卡片式界面与多源授权资源搜索
- 夸克网盘转存及下载，无需自建服务器
- 可选后台下载服务，默认不限速
- FAT32 分片、断点续传、HTTP/SOCKS5 代理
- 自动检查更新，手动确认安装

## 开发文档

- [开发计划书](docs/DEVELOPMENT_PLAN.md)
- [搜索原型与真机验证](docs/SEARCH.md)
- [网页访问与夸克链接回传](docs/BROWSING.md)

## 平台

Nintendo Switch 1 / Atmosphère；具体固件兼容范围待真机测试。

仅用于用户有权获取的资源。项目许可证待依赖审查后确定。

v0.0.13 仅打包在线来源配置。按 A 进入原生详情，B 返回看板，L/R 切换条目来源，详情页会在后台请求来源提供的封面 URL 并显示 JPEG 或 PNG。图片响应上限 8 MiB、800 万像素；新增触屏点击和跨来源封面回退。WebP 与真实详情数据仍待完善。来源访问与真机显示需分别验证。

## v0.0.14 单源看板

- 最新更新和热门推荐的顶部显示配置中的全部来源按钮（最多 8 个）。点击或按 ZL/ZR 切换；方向键上进入来源栏，左右切换，下或 A 返回卡片区。
- 两个页面独立记忆来源 ID，立即保存至 `SD:/switch/Ntream/browse.json`；首次使用或来源被删除时默认第一个已配置来源。更新 NRO 时保留该文件。
- 看板仅请求所选来源，切换后从第一页加载；旧请求完成时丢弃过期结果。聚合搜索仍使用全部来源。
- 热门仅使用来源明确提供的热门榜单。目前内置来源没有已验证的热门端点，会显示暂无榜单，不用最新更新伪造排名。
- 本版构建状态以 main Actions 的实际运行结果为准；真机验证步骤见 [搜索功能](docs/SEARCH.md)。

**v0.0.15：** 加固 Switch SD 卡上的选源配置替换与中断恢复，兼容目标文件已存在时不支持覆盖式 rename 的文件系统。界面和功能继承 v0.0.14。请以 v0.0.15 对应的 main 构建为准。

## v0.0.16 封面性能优化

- 3 路后台封面请求，完整图片解码串行以限制内存；当前选中与可见卡片优先，首屏就绪后预取下一屏。
- 72 张内存缓存，按最近使用淘汰而非全部清空；Y 刷新保留成功封面并重试失败项。
- SD 缩略图缓存位于 `SD:/switch/Ntream/cover-cache/`，最多 256 个槽位、约 42 MiB（不含写入中的临时文件），7 天过期；不保存原图、不缓存错误，碰撞或损坏视为未命中。
- 翻页/切源后取消不再需要的图片请求；图片连接/总超时分别为 5/12 秒，列表请求不变。TLS 校验不变。
- 缓存可直接删除，不能删除选源配置 browse.json。实际加载时间及 applet 模式稳定性须真机测试。
