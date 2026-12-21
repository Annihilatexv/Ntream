# 网盘开发进展

用户已确认 v0.0.1 冒烟测试通过。接下来先验证 POC-02 HTTPS，再完成 POC-03 认证、目录浏览和授权测试文件下载。当前 v0.0.3 增加 HTTPS 验证入口，尚未实现网盘登录、目录 UI 或下载。

## 附件参考

本次仅提取 NRO 的公开可读字符串，没有执行附件，也没有复制二进制实现。字符串无法证明接口仍然可用，不能替代源码、许可审查和账号验证。

- cloud-quark.nro 中存在夸克扫码 Token、扫码 Ticket、账号信息、目录列表和下载接口字符串，包括 `uop.quark.cn`、`pan.quark.cn`、`drive-pc.quark.cn` 与 `open-api-drive.quark.cn`。
- 存在 `/file/sort`、`/file/download`、`file_name`、`download_url`、`pdir_fid` 等线索。尚未验证请求方法、签名、参数、Cookie 生命周期或响应结构。
- cloud-shop.nro 的字符串也包含夸克扫码 Token、Ticket 和账号信息接口，以及百度设备码登录和文件列表接口。尚未完成界面及行为分析。
- cloud-file.nro 超过附件工具 32 MiB 传输限制，未能读取。

后续实现按 CloudProvider 分离账号、目录和下载授权。先用用户自有测试账号验证 Cookie 导入和目录分页，再验证扫码协议。游戏展示基于用户自己的网盘文件元数据，封面及游戏信息需要明确的数据来源。下载仅保存文件，不自动安装。参考附件中的安装相关功能不属于本项目需求。

## v0.0.3 验证

主机运行 `python3 tests/run_http.py`。依赖 C++17 编译器、pkg-config、libcurl 开发库、Python 3 和 OpenSSL。测试创建临时本地证书及 HTTPS 服务，覆盖明文拒绝、不可信证书、可信响应、响应上限、HTTP 错误、重定向和 NUL 输入。

Switch 按 A 测试 `https://example.com/`，保持证书和主机名校验。网络请求当前在主线程执行，最长阻塞约 20 秒，后续目录 UI 需要异步任务。默认禁止重定向，响应上限 1 MiB。尚未添加账号凭证、代理配置或重试。

应用使用 Switch 系统 SSL 服务的默认信任机制，无需准备 `cacert.pem`。此前固定外部 CA 文件路径的要求已移除，证书与主机名校验保持开启。网络接口的可选 CA 参数仍用于主机本地 TLS 测试，不是 Switch 用户的操作要求。

依据如下。

- [switchbrew 的 curl 示例](https://github.com/switchbrew/switch-examples/blob/master/network/curl/source/main.c) 直接请求 `https://example.com/`，没有设置 `CURLOPT_CAINFO`，也没有关闭证书校验。
- [devkitPro switch-curl 构建配置](https://github.com/devkitPro/pacman-packages/blob/master/switch/curl/PKGBUILD) 指定 `--with-libnx` 和默认 libnx SSL 后端，与本项目镜像中的 curl-config 一致，版本为 7.69.1。
- [该版本的 libnx SSL 后端补丁](https://github.com/devkitPro/pacman-packages/blob/master/switch/curl/switch-curl.patch) 使用 `sslInitialize`、`sslCreateContext` 和系统 SSL 连接，仅在指定 CAfile 时额外读取证书文件，并将 PeerCa、HostName 等验证选项交给系统。
- [libnx SSL API](https://github.com/switchbrew/libnx/blob/master/nx/include/switch/services/ssl.h) 定义了系统内置的公开 CA 证书及其状态。

另查到 [HB App Store 的 libget 公开实现](https://github.com/fortheusers/libget/blob/master/src/Utils.cpp) 在 `setPlatformCurlFlags` 中设置了随程序资源提供的 `res/cacert.pem`。这说明第三方应用做法存在差异，用户没有手动放置证书并不等于应用完全没有使用证书。该公开实现不代表所有发行版本的行为。

上述系统后端及示例依据支持本项目默认使用系统信任机制，不能证明所有网站都能在所有固件上成功连接。当前电脑可以验证代码和构建，Switch 系统证书、固件及目标网站的实际兼容性仍需真机确认。测试时无需任何 CA 文件，联网按 A，预期为 HTTP 200、非零字节数及 PASS。如果失败，记录系统版本、Atmosphère 版本、运行模式及完整错误文字，按具体原因排查。


使用原有 devkitpro/devkita64 镜像运行 `make -j2`。依赖 Switch portlibs 的 libcurl、zlib 和 libnx。生成的 NRO 需重新真机验证，主机测试不能证明 Switch 网络栈工作。

## 2026-12-21 更新

本文前述 v0.0.3 为历史记录。用户新增合法游戏安装需求，并提供 MIT 参考仓库；cloud-file.nro 本次已可直接静态读取。最新调查及范围以 [CLOUD_INSTALL_PLAN.md](CLOUD_INSTALL_PLAN.md) 为准，当前实际软件基线 v0.0.27，见 [HANDOFF.md](HANDOFF.md)。
