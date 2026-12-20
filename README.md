# Ntream

面向 Nintendo Switch 1 的纯本地聚合搜索、夸克网盘与下载客户端。

**开发状态：v0.0.13 原生游戏看板与详情，系统浏览器入口已移除，封面兼容性待真机验证，尚无正式发行版。**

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
