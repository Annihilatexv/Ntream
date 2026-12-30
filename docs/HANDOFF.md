# Ntream 开发交接记录

更新日期：2026-12-21。本文是当前开发状态及后续 Agent 的入口；历史开发计划不是实际完成情况。接手时先核对 main 最新提交以及本文件更新日期。

## 1. v0.0.26 故障调查基线（保留历史证据）

- 项目：Nintendo Switch 1 / Atmosphère 原生客户端 Ntream（原 NXCloud）。
- 软件版本：**v0.0.26**。本次交接仅更新文档，不改变 NRO、NACP、User-Agent 或软件版本。
- 最近代码提交：[`40ce6ffb112cf558420f8ba078f2f723bde0e32a`](https://github.com/Annihilatexv/Ntream/commit/40ce6ffb112cf558420f8ba078f2f723bde0e32a)。
- 对应 [main Actions #38](https://github.com/Annihilatexv/Ntream/actions/runs/50728162948)：build 与 host-tests 均已完成且 success，NRO 校验及上传成功。
- 产物：Ntream-v0.0.26，artifact ID 17407118873，ZIP 1,692,195 字节，核对时未过期。这个大小是 Actions 产物大小，不是 NRO 文件大小。
- 用户已提供 v0.0.26 新诊断格式的真机反馈；资源区故障仍未解决。没有独立回读用户 SD 卡上的 NRO 哈希。

## 2. 用户确认的约束

- 所有修改直接提交 main；代码提交英文标题以 in vX.Y.Z 结尾。代码改动同步软件版本、NACP、HTTP User-Agent、构建产物和文档；纯文档改动不递增版本。
- 严禁调用 Switch 系统浏览器/Web applet；原生 UI、系统软键盘、HTTPS 数据接口。不要以浏览器作为任何登录失败的回退方案。
- 一个网站一个来源 ID，顶部切换；内部栏目与分类使用原站标准，不强加全局最新/热门。聚合搜索独立。
- 以真实证据定位故障，不编造接口或宣称通过未进行的测试；仅处理用户有权访问的内容，不绕过访问控制。
- 以 GitHub Actions 产物交付；回读运行状态、提交 SHA 和真实产物。真机、在线网页、离线测试分别记录。
- 不提交真实分享地址、提取码、账号 Cookie、Token、验证码、未脱敏响应或截图。不要为了排查而下载商业游戏。

## 3. 当前功能进度

| 模块 | 状态 |
| --- | --- |
| Switch 原生 NRO、手柄/触屏、卡片式看板 | 已实现；有用户使用反馈 |
| 多来源切换、栏目/筛选、翻页及选源记忆 | 已实现；具体网站筛选完整性仍需核对 |
| 聚合搜索、列表/封面后台加载及缓存 | 已实现基础功能 |
| JPEG/PNG/WebP 静态封面解码 | 已实现；部分来源图片真机效果仍需验收 |
| Gamer520 | 列表与详情基础界面已实现；资源区仍无法在用户真机识别 |
| Switch618 | 列表与公开详情解析已实现基础版本；登录面板未完成认证，用户决定暂缓 |
| NS头号玩家（nsthwj） | 已加入公开目录及详情适配；无已验证筛选/搜索/登录接口，不宣称登录可用 |
| 通用 QR 识别 | quirc v1.2 已集成，PNG/JPEG/WebP 离线测试通过；授权测试链接格式校验通过 |
| 夸克授权、转存、下载 | 尚未实现实际端到端功能；以后参考有合法授权机制的开源 Switch 网盘客户端并核查许可证 |
| 下载队列、断点续传、FAT32 分片、后台服务、代理配置、自动更新 | 产品目标，尚不能视为已交付 |

现阶段只解决公开页面内容诊断和合法授权测试资源的显示，不扩大到网盘认证、转存、下载或访问控制绕过。Switch618 账号适配保持暂停。

## 4. 当前最高优先级：Gamer520 真机资源区域为空

### 最新用户提供的诊断（保留数值，非 Agent 推测）

```text
详情 HTTP 200 | html | 59530 B
资源区 0 | 区内图片 0 | 候选 0
原文标记 1 | 原文二维码盒 3 | 容器标签 0 | 隐藏排除 0 | 正文外 0
扫描 59530/59530 B | 完整
```

用户此次未提供游戏名或详情页 URL，故不能认定为 CI 样本中的同一篇文章。

### 已核实证据

2026-12-21 Windows Agent 提供脱敏调查报告、页面结构和网络摘要：两篇调查页面在桌面环境中具有静态内嵌资源容器；原始 HTML 与渲染 DOM 一致。四张 150×150 PNG 的图像识别在该报告的桌面测试中均成功。原始未脱敏 HTML 和真实凭据未随报告交付。此前“需要独立资源页”的假设已被该样本否定。

Actions #38 使用本项目 HTTPS 模块请求两篇真实公开文章，日志中记录：

| 指标 | CI 样本 P1 | CI 样本 P2 | 用户 Switch |
| --- | ---: | ---: | ---: |
| HTTP | 200 | 200 | 200 |
| MIME 分类 | html | html | html |
| 解压后响应字节数 | 63977 | 59580 | 59530 |
| 资源区 | 1 | 1 | 0 |
| 区内图片 | 2 | 2 | 0 |
| 候选 | 2 | 2 | 0 |
| 原文标记 | 2 | 2 | 1 |
| 原文二维码盒 | 5 | 5 | 3 |
| 容器标签 | 1 | 1 | 0 |
| 隐藏排除 | 0 | 0 | 0 |
| 正文外 | 0 | 0 | 0 |
| 扫描 | 完整 | 完整 | 完整 |

证据：[Actions #38 host-tests](https://github.com/Annihilatexv/Ntream/actions/runs/50728162948/job/156535667491)，PUBLIC PROBE 日志约 UTC 04:28。该探测只检查公开文档结构，不验证分享有效性或授权。

### 当前结论与不确定性

- 用户真机候选数为零，故障出现在 QR 图像解码之前。不能继续归因于 quirc 或第三方图片网络错误。
- 完整扫描、零容器标签、零排除，加上原文字面计数差异，支持“返回页面可能缺少真实容器，仅剩 CSS 等文字标记”的假设，但未证明服务器原因。
- 59530 与 59580 相近不代表同一篇文章；未核对相同文章、时间、版本、响应指纹。不能将 50 字节差异当作证据证明正文被删除。
- 仍需区分文章本身不提供资源、页面版本差异、正常访问条件、响应或解析异常。HTTP 200 不能证明响应内容完整或获得授权。
- 上一开发环境直接访问站点曾遇到 DNS 失败；GitHub CI 可访问公开文档。未获得 Switch 原始响应。
- **根因未确认，真机验收未通过。不要将 v0.0.26 标记为已彻底修复。**

### 下一位 Agent 应做什么（按顺序）

1. 核对用户失败条目的名称/规范详情页 URL、客户端版本、运行模式和时间；如用户尚未提供，只需补充条目身份，不重复要求此前 Windows 抓包。
2. 对同一条目进行正常公开访问的响应对照，仅记录 HTTP 状态、响应类型、字节数、非敏感结构计数与必要的本地响应指纹。确认是否真有内容差异；保留 HTTPS 校验、站点访问限制。
3. 如果确有公开正文缺失，明确提示源未提供可用内容或当前正常访问条件不满足；不要猜测隐藏接口、伪造身份、改变请求以绕过限制或从其他未经授权的渠道补齐资源。
4. 如果响应有合法公开结构但解析遗漏，用脱敏最小样本复现，修复通用解析器，新增可失败可通过的回归测试。不要直接根据字面 CSS 标记恢复所谓资源。
5. 使用自建或明确授权的测试页面/二维码验证完整展示流程；另检查零候选不缓存、重试、切换条目、取消旧任务。只用合成分享地址编写测试。
6. 如确实修改代码，再递增至下一版本、执行全部 host-tests 和 Switch Actions、报告实际产物，最终以用户真机验收为准。

## 5. 代码定位与验证入口

| 文件 | 职责 |
| --- | --- |
| core/include/ntream/search.hpp | GameListing、GameDetail、来源模型、诊断与状态 |
| core/source/site.cpp | 网站列表/详情、HTML 扫描、资源诊断 |
| core/source/search.cpp | 通用 JSON/WP 来源、配置、HTML 实体处理 |
| app/source/main.cpp | 详情与资源任务调度、原生 UI、重试、内存缓存 |
| app/source/cover.cpp | 图片解码、缩略图及缓存 |
| app/source/qr.cpp | 通用本地图像二维码识别 |
| core/source/share_link.cpp | HTTPS 分享地址语法校验 |
| core/source/http.cpp | HTTPS 请求、响应大小限制、TLS、错误和 MIME 分类 |
| resources/sources.json | 内置来源；SD 同名配置会完整覆盖 |
| tests/search_test.cpp | HTML/来源及异常结构回归 |
| tests/probe_public_markup.cpp | 仅公开页面的结构计数探测 |
| .github/workflows/build.yml | 主机测试与 NRO 交叉编译 |

主机测试（需要 C++17、libcurl、libwebp、Python 测试依赖，见 Actions 安装步骤）：

```sh
python3 tests/run_http.py
python3 tests/run_search.py
python3 tests/run_cover.py
python3 tests/run_qr.py
python3 tests/check_native_ui.py
```

可选公开文档观察：`python3 tests/run_public_probe.py`。其网络失败是观察结果，不等价于离线回归失败。CI 的额外探测条件目前只针对 v0.0.26 的 push；不会自动在每个后续版本运行。

## 6. 阅读顺序与更新要求

1. [AGENTS.md](../AGENTS.md) — 强制约束。
2. 本文 — 当前状态、阻塞和证据。
3. [QR_DIAGNOSTICS.md](QR_DIAGNOSTICS.md) — 资源诊断历史。
4. [SOURCE_INTEGRATION.md](SOURCE_INTEGRATION.md) / [SOURCE_TEMPLATE.md](SOURCE_TEMPLATE.md) — 数据源适配规范。
5. [SEARCH.md](SEARCH.md) — 实现和验收。
6. [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md) — 长期产品目标（历史计划，不能当作实时状态）。

每次阶段完成后，更新本文基线、实际验证、已知故障、下一步与未实现内容；不要覆盖历史证据或将推测写成事实。

## 7. 网盘模块后续参考（用户提供，2026-12-21）

用户指定：网盘文件展示主要参考 cloud-shop；下载功能参考 cloud-shop、cloud-file、cloud-quark 三个应用。用户提供的是 NRO 二进制样本，不是源码。未将样本或提取资源加入仓库。

| 样本 | NACP 版本 | 已观察到的功能线索（静态检查） |
| --- | --- | --- |
| cloud-shop.nro | 1.0.0 | 文件夹与子目录、排序、多选、百度/夸克账户入口、下载目录与任务中心、暂停/恢复、低速重连、异常退出与历史任务提示；Dear ImGui/Deko3D 相关资源 |
| cloud-file.nro | 2.0.6 | 本地/网盘文件浏览、文件类型图标、批量下载、任务取消、单流与分块下载相关字符串；Borealis 资源 |
| cloud-quark.nro | NACP 版本字段为空 | 夸克扫码授权提示、本地/网盘文件浏览、文件类型图标、批量下载、速度/任务状态及分块下载相关字符串；Borealis 资源 |

NACP 作者字段为 Hahappify（cloud-shop 为小写）。这些线索仅证明样本含相应文字或资源，未运行样本、未确认完整交互布局、协议、实际下载性能、断点续传行为或源码许可。不得直接复制二进制代码、资源、认证接口或凭据；如后续获得公开源码，先核查许可证与授权机制。

后续设计建议：保持 Ntream 现有原生 UI，独立网盘入口提供账户状态、目录路径、文件列表、排序、多选及文件下载操作；统一任务中心展示状态、进度、速度、剩余大小及错误，提供取消、重试和经服务端验证的暂停/续传。下载模块与网盘 provider 解耦，使用有权访问的普通测试文件验证 HTTPS、磁盘容量、临时文件、断点一致性、FAT32 大文件处理和任务持久化；不绕过服务限制，不将安装或商业游戏下载纳入此次参考范围。应用内后台任务与退出应用后继续运行须分别验证，不能混为已支持。

本节只记录用户指定的参考方向与静态观察，不代表网盘模块已实现，不改变 v0.0.26，也不改变第 4 节的当前故障排查优先级。

## 8. v0.0.27 文件与下载中心第一阶段（2026-12-21）

用户明确要求优先实现上一节参考设计。此次新增原生文件与下载入口、独立下载引擎和 host TLS 回归；不修改 Gamer520 解析器或声称原故障解决。入口：游戏列表触屏左侧，或按右摇杆；L/R 在文件、任务间切换。网盘标签明确表示夸克未连接，只显示本地 SD:/switch/Ntream/downloads；支持目录导航、名称/大小排序、刷新。任务页用 -/A 输入授权 HTTPS 直链及 ASCII 文件名，串行队列上限 32，显示实际写入字节和平均速度，X 取消/清理、Y 从头重试。应用内后台运行，退出取消并回收线程；未持久化任务和 URL。单文件上限 4 GiB-1，TLS 验证开启、拒绝重定向和非 HTTP 200、拒绝覆盖、临时文件完成后发布。异常退出可能残留 .ntream.part，用户核实后手动清理。没有复制参考 NRO 代码或资源。真实网盘授权、远程列表、多选转存、可靠续传、分片、持久化、代理和应用退出后下载仍待实现。

测试入口：tests/run_http.py 增加本地 TLS 文件传输、文件名校验、禁止覆盖、错误清理、体积限制和取消测试。首次 Actions #41（4cd4307）host-tests 通过，Switch 编译因 fdopen 未声明失败。修复为 write/close 后，[Actions #42](https://github.com/Annihilatexv/Ntream/actions/runs/50750190331) 对 main 代码提交 `3444b1719f096fae1599230534d8b9bf0b556d91` 的 host-tests 与 build 均 success；NRO 校验及上传通过。产物 `Ntream-v0.0.27`，artifact ID 17416455852，ZIP 1,704,997 字节，回读时未过期。未独立下载 ZIP 或运行 Switch 真机。主机测试包括文件内容与字节数、TLS、取消、非 200、禁止覆盖、体积限制、临时文件清理和现有搜索/封面/QR/原生 UI 回归。Gamer520 仍需相同条目身份以继续定位。

当前后续安排：先使用上述 NRO 真机验证文件管理、授权测试直链下载、任务取消及切换页面后台运行；再核查夸克合法授权及文件列表协议。官方开放平台页面此次未能访问，未确认可用的 Switch 授权接口。不要将本地文件列表冒充真实网盘列表，或将重新下载称为断点续传。

## 9. 用户新增网盘、下载与安装目标（2026-12-21）

用户指定 [switch-cloud-quark](https://github.com/Piz-liu/switch-cloud-quark/tree/main) 并重新提供三个 NRO 样本，开发优先级调整为网盘浏览、下载、合法安装。参考仓库 MIT 许可，含认证、分页目录及下载源码；尚未核实真实账户接口。三个样本本次均已静态读取，未运行、未复制。新增安装范围仅限有权安装的内容，不能绕过系统校验或授权。详细证据、架构、候选里程碑及验收见 [CLOUD_INSTALL_PLAN.md](CLOUD_INSTALL_PLAN.md)。v0.0.27 仍为当前软件基线，本次只有文档变更。

## 10. v0.0.28 远程目录基础（2026-12-21）

新增 core/include/ntream/cloud.hpp、core/source/cloud.cpp 与 app/source/cloud_ui.hpp；独立远程网盘页和本地文件页，沿用任务中心。X 显式从 SD:/switch/Ntream/quark-cookie.txt 导入本人账号单行 Cookie（最大8192字节，应用不自动保存或删除文件）；- 清除内存会话。后台请求固定夸克 HTTPS 目录端点，启用 TLS 校验、拒绝重定向、限制响应，连接状态仅在成功解析服务端状态及列表后显示；根目录、子目录、刷新、分页与取消，失败不伪造列表。参考 MIT 源码的目录协议，保留许可证，未测试真实接口；服务拒绝时停止，不降低校验。tests/run_cloud.py 为合成目录、状态码、文件类型、非法会话/ID、取消等回归；Actions 结果另记录。扫码认证仍需核实真实接口，未开启；网盘文件下载、转存、安装、断点续传仍待实现。原有下载与搜索保持不变。真机测试先用自有账号目录与普通文件，不向聊天或仓库提供会话。

首次 Actions #45（cd2ee12）host-tests 全部通过，Switch 编译因 libcurl/multi.h 的 fd_set 未声明失败；cloud.cpp 补齐与现有 HTTP 模块相同的 sys/select.h，重试同版本构建。修复后的实际结果待核对。

修复后的 [main Actions #46](https://github.com/Annihilatexv/Ntream/actions/runs/50753144093) 对代码提交 `a2c5ac46ab5878dd16e90299b349c7d5e799f22d` 的 host-tests 和 build 均 success，NRO 校验及上传成功。产物 Ntream-v0.0.28，artifact ID 17416114495，ZIP 1722350 字节，核验时未过期；未独立下载产物，未安装真机，未验证真实夸克账号。下一步先验证本人账号目录，核实扫码授权流程及远程文件下载授权，保持 TLS 与凭据隔离；安装仍待开发。

## 11. 用户确认扫码优先及开源致谢（2026-12-21）

用户不希望手工 Cookie 登录，因 Switch 操作不便；下一阶段优先原生二维码、手机 App 确认、后台轮询、服务端会话验证和目录联动。v0.0.28 手工导入仅为历史试验，不要求用户以此验收；后续正常入口不再要求手工提取或写入 Cookie。扫码取得的内部会话与手工 Cookie 登录是不同概念。README 新增上游致谢，明确 Piz 的 MIT 参考仓库和目录协议/分页/扫码方案，保留原许可证和现有 NOTICE；未进行定量代码相似度测量。此次纯文档调整不改变软件版本，真实扫码接口仍待验证。

## 12. v0.0.29 原生扫码登录（2026-12-21）

新增 cloud_auth.hpp/cpp 及 Project Nayuki QR 生成库（原始 MIT 声明和独立许可证保留，README 致谢）。参考固定 Piz 上游提交的扫码、轮询和授权确认流程，不伪造浏览器身份、TLS 验证开启、拒绝重定向；后台请求有上限、取消与5分钟过期。只保存原始域/路径/安全/过期属性适用网盘域的 Cookie 记录，交给 libcurl 进行域路径判断；不将其他域的 host-only Cookie 扩大范围。扫码后真实目录返回成功才保存会话到 SD:/switch/Ntream/quark-session.dat，首次打开自动验证已保存会话；X 重登、- 清理、B 取消；旧手工导入不再读取。FAT32 本地会话没有加密，不能共享。二维码仅在原生 UI 渲染，不输出 token/ticket/响应正文。新增合成扫码状态、URL 编码、Cookie 域隔离、取消和 QR 生成测试；真实端点和账号未核实（开发环境 DNS 不通），构建结果另记录，真机需用户手机确认。网盘文件下载、转存、安装仍未实现。

初次 Actions #49（c5c6b24）build 与 host-tests 通过。正式交付前改用 libnx randomGet/svcSleepThread 生成请求 ID 及轮询休眠，避免依赖 Switch 上的通用随机设备与线程休眠实现；增加一次性 QR challenge 探测：仅获取未授权二维码挑战，立即取消，绝不轮询账号、不输出 URL 或凭据。探测失败独立记录，不冒充离线回归或真机结论。最终构建结果另记。

最终 [Actions #50](https://github.com/Annihilatexv/Ntream/actions/runs/50755115574) 对代码提交 `1718aa7f261113a3ea520ca919557dca0107084c` 的 host-tests、Switch build、NRO 校验及上传均 success。产物 Ntream-v0.0.29，artifact ID 17417289266，ZIP 1749475 字节，核验时未过期。host-tests 日志明确输出 “QR endpoint probe: service challenge received; cancelled before phone authorization”，证明 CI 环境能通过保持 TLS 校验的 Ntream 实现获得真实二维码挑战；没有扫码、轮询账号、获取登录会话或读取真实目录，Switch 网络、手机确认、登录保存和恢复仍需真机验收。未独立下载 ZIP。下一步以用户真机反馈定位认证/目录问题，再接网盘授权文件下载。

## 13. v0.0.30 网盘文件下载（2026-12-21）

用户本轮明确反馈 v0.0.29 登录与目录浏览真机正常；未逐项反馈重启恢复、取消等，不能自动标记全部通过。此次不改登录流程和游戏源。新增 Quark 单文件下载授权请求与严格响应解析，参考上游 MIT 源码的端点和 fids 结构，拒绝服务错误、非法 URL、文件ID/大小不匹配；仅在任务开始时申请授权，不保存短效 URL，不修改登录 Cookie 域。传输复用原有流式临时文件机制，支持合法 UTF-8 文件名、HTTPS 限定重定向、libcurl 原始域 Cookie、目录记录精确字节数验证、不覆盖；切换账号取消旧会话活动任务，旧任务不能用新账号重试。我的网盘 A 下载/进目录、X 本页多选、触屏文件左侧勾选、顶部下载所选、R 切任务。批量队列最多32项，串行，取消/从头重试，应用内后台，文件保存 SD:/switch/Ntream/downloads。单文件最多4 GiB-1，超限/目录/同名冲突明确拒绝；不含续传、分片、持久化、安装。新增合成授权响应和本地 TLS 下载、重定向、Cookie 域隔离、中文名、长度不符测试；真实账号下载接口未实测，需用户自有普通文件真机验证。构建结果另记。

最终 [Actions #52](https://github.com/Annihilatexv/Ntream/actions/runs/50757130868) 对代码提交 `00ec744fec292f9b7cee89641ad9deed008b9afc` 的 host-tests、Switch build、NRO 校验及上传均 success。产物 Ntream-v0.0.30，artifact ID 17419376317，ZIP 1759225 字节，核验时未过期。新增本地 TLS 下载、大小校验、UTF-8 文件名、重定向及 Cookie 域隔离、合成授权响应测试均通过；真实账号下载授权和传输仍待真机验证。未独立下载 ZIP。下一步依据用户使用本人有权访问的测试文件的真机反馈，再开发续传和大文件支持。

## 14. v0.0.31 默认下载目录（2026-12-21）

用户指定默认下载目录必须是 SD:/downloads/。DownloadCenter 的共享 root 改为 sdmc:/downloads，网盘下载、直链下载、临时文件、目标同名检查、本地文件列表均沿用该 root。启动尝试创建目录，旧路径下文件不自动迁移或删除；账号会话及配置仍在原位置。此版只调整目录与版本号，不改变下载协议、续传、并发、安装等功能。原定 v0.0.31 续传里程碑顺延。真实网盘下载仍待验收；构建结果另记。

最终 [Actions #54](https://github.com/Annihilatexv/Ntream/actions/runs/50757562210) 对代码提交 `700e0a64b09a67b69fac8a7feda1d14ca066e50f` 的 host-tests、Switch build、NRO 校验及上传均 success。产物 Ntream-v0.0.31，artifact ID 17417959505，ZIP 1759227 字节，核验时未过期。未独立下载 ZIP，真实网盘下载及新目录仍待真机验收。

## 15. v0.0.32 原生操作菜单与授权 400 排查（2026-12-21）

用户反馈 A 直接下载过于简陋、实际下载提示 Download authorization HTTP 400。说明失败发生于文件授权 POST 阶段，未确认根因。比对 pinned Piz 参考源码，现有 endpoint、fids JSON 与参考相同；参考另有 Origin/Referer/Accept-Language/Accept 和不同 UA、Cookie 域提升。补齐正常请求上下文头、允许保留真实 drive.quark.cn Cookie 原始域/路径，保留 Ntream UA、TLS、禁止授权请求重定向、不复制上游扩大 Cookie 域行为。非 200 安全诊断仅 HTTP、数字 status/code、响应分类，不显示原始 body/message/URL；测试覆盖恶意域与诊断脱敏。尚未使用真实账户验证 400 是否修复。

原生文件/目录操作菜单，A 或触屏名称打开，A 确认、B 返回，支持下载、属性、勾选/取消、批量下载、清除选择、打开文件夹；顶部进入批量菜单，不直接执行。未核实远程修改接口不启用。模态输入隔离避免触屏穿透或切页。保留 SD:/downloads、登录及任务中心。后续请用户用有权访问的普通小文件复测；若失败，提供界面显示 HTTP/status/code（不要提供 Cookie 或 URL），确认具体服务拒绝原因再修改。构建结果另记。

最终 [Actions #56](https://github.com/Annihilatexv/Ntream/actions/runs/50760109617) 对代码提交 `1dfb5e8bd581c95fca942e8d446296e6156e13bd` 的 host-tests、Switch build、NRO 校验及上传均 success。产物 Ntream-v0.0.32，artifact ID 17420660616，ZIP 1766142 字节，核验时未过期。新增授权数字诊断及域名校验的合成测试通过。未独立下载 ZIP；菜单真机交互及真实账号 HTTP 400 是否消失均待验证。

## 16. v0.0.33 目录交互与 23018 诊断（2026-12-21）

用户确认 v0.0.32 下载仍失败 HTTP 400/status 400/code 23018，并要求文件夹直接进入、文件下载确认后跳转任务中心。查阅夸克官方项目 issue #5 https://github.com/quark-clouddrive/quarkclouddrive_offical/issues/5 和 #15 https://github.com/quark-clouddrive/quarkclouddrive_offical/issues/15：用户报告同一账号小文件成功、大于 50 MiB 文件返回同码，服务端消息 download file size limit[52428800]；不是本项目实测，也非官方正式确认。该错误发生在授权前，不能用分片或续传解决。保留原有授权请求和 TLS/UA/Cookie 域；不绕过限制。新增安全识别 23018 及严格数字限制提取（原始文本不显示），覆盖 HTTP 和业务响应测试。真实下载仍未通过，先用本人普通小文件对照验证，再核查服务商支持的授权通道。

A/触屏文件夹直接进入，B 返回父目录恢复页码和选中项；普通文件仍打开菜单；成功入队自动进入任务中心定位新任务，B 返回原目录；任务 A 查看详情、- 新建直链，文件图标和勾选框改进，SD:/downloads/ 不变。构建及真机结果另记。

最终 [Actions #58](https://github.com/Annihilatexv/Ntream/actions/runs/50764710402) 对代码提交 `ee9ca305a222c981ce6b6ff93aee32239f301888` 的 host-tests、Switch build、NRO 校验及上传均 success。产物 Ntream-v0.0.33，artifact ID 17422141705，ZIP 1769651 字节，核验时未过期。23018 诊断合成测试通过；未独立下载 ZIP 或运行 Switch。目录交互及任务跳转待真机验收，实际网盘下载仍未通过用户验证，23018 限制未解除。


## 17. v0.0.34 文件传输 403 排查

用户反馈小文件显示 HTTP 403。当前提示与传输阶段一致，授权通常已取得，但未证实具体拒绝原因。对照 MIT 参考项目的下载请求，增加固定的公开夸克页面 Referer，保持 TLS 校验和 Cookie 原有域限制，不在跨域重定向中手工附加 Cookie。新增本地 HTTPS 对照测试；实际夸克下载、23018 问题及真机效果仍待验收。授权 URL、Cookie 及账号信息不写日志。构建结果以本次 main Actions 为准。


## v0.0.35 授权会话连续性

下载授权响应后的 Cookie 容器按原域及路径传递至传输任务，避免丢失刷新记录。尚未验证真实账号下载与 23018 问题。构建结果以本次 main Actions 为准。

## v0.0.36 下载传输诊断

夸克文件取得授权后若传输失败，任务详情显示最终 HTTP 状态、重定向次数与 libcurl 错误码。真机将最近一次非取消的传输失败覆盖写入 `SD:/switch/Ntream/download-diagnostic.log`，含响应状态序列、预期与实际写入字节数。日志不含请求地址、文件名、账号、Cookie 或原始响应头。23018 仍由授权阶段提示，真实下载根因待真机复测。

## v0.0.37 真机日志编译修正

FTP 确认 v0.0.36 未生成日志，真机 NRO 含版本号但缺少日志路径。Switch 的 download.o 现显式定义 NTREAM_SWITCH，日志实现使用同一条件编译开关。Actions 对最终 NRO 校验固定路径和日志格式标记。实际日志写入及小文件 403 来源待真机复测。

## v0.0.38 夸克下载授权请求对照

按用户要求，仅下载地址申请使用 Piz-liu/switch-cloud-quark 的 User-Agent。登录、目录和文件传输仍使用 Ntream 自身版本标识。保留原有端点、TLS 和会话域限制。462 MB 文件的 23018 是否消失待同文件真机对照。参考 MIT 上游 source/main.cpp，原有致谢与许可证保留。

## v0.0.39 夸克传输缓冲与连接对照

用户确认 v0.0.38 可开始下载原先返回 23018 的 462 MB 文件，但速度慢。参考 Piz-liu/switch-cloud-quark 的文件传输设置，为夸克授权下载请求 64 KiB 的 libcurl 接收缓冲并启用 TCP keepalive，连接超时 20 秒，低速中止窗口 60 秒。沿用现有传输请求头、TLS 校验、HTTPS 跳转与 Cookie 域规则。真实吞吐待同文件、同网络真机对照。

## v0.0.40 夸克文件传输请求对照

用户报告 v0.0.39 的 462 MB 文件稳定低于 100 kB/s。参考 Piz-liu/switch-cloud-quark，将已授权夸克传输初始请求的 User-Agent 与取址一致，仅限原始下载地址属于 quark.cn。普通直链和非夸克域初始地址沿用 Ntream UA。继续使用 libcurl 原始 Cookie 作用域。吞吐变化待 Switch 对照验证。

## v0.0.41 双路 Range 下载

已授权、至少 1 MiB 的夸克文件先请求一个字节，验证 206、完整 Content-Range 和强 ETag。通过后用两个 libcurl 请求在同一任务中写入各自区间，仅在两个区间完整且 ETag 一致时发布。Range 不可用或区间响应不符时，从头使用单连接。取消和 SD 错误沿用清理。真机的 download-diagnostic.log 记录传输模式、各路及总平均字节每秒，不记录链接、ETag 或会话。性能待用户使用 462 MB 原文件验收。

## v0.0.42 四路 Range 下载

用户报告 v0.0.41 速度约 2 MB/s。真机 FTP 最近完成日志为双路 1,116,300 B/s。v0.0.42 在相同 Range 和强 ETag 验证通过后优先并行四路；区间响应失败时降为双路，仍失败回退单连接。取消和 SD 写入失败不重试。速度日志增加实际路数、每路速度及总速度。真机峰值待同文件验证。

## v0.0.43 临时文件冲突恢复

下载继续独占创建临时文件。存在前次残留时，尝试带编号且仍以 .ntream.part 结尾的文件名，最多 32 个，保留旧文件，只清理本次任务创建的临时文件。空间不足、只读和其他 I/O 错误显示独立提示。主机用合成旧残留覆盖成功和失败清理，真机待验收。

## v0.0.44 下载历史

任务从入队起保存元数据，结束、取消、重试和清除时更新。启动恢复最多 32 条历史；上次未完成的队列和传输标为已中断，不自动重试。历史仅存文件名、类型、状态与进度，不存 URL、Cookie、文件 ID 或账号。使用临时文件和上一版备份保存；X 清除历史记录不删除下载文件。任务页增加完成数、状态颜色和历史操作提示。历史从此版开始记录，旧下载仍可在本地文件查看。真机重启验收待确认。

## v0.0.45 SD 临时路径

用户反馈所有下载报 SD error 2。FTP 可读下载目录且有三份旧临时文件，未确认 Switch 返回 ENOENT 的原始原因。传输前检查目标目录，缺失时重建；用固定长度的独占临时名隔离旧版同名临时文件。区分目录检查和文件创建错误，继续保留旧文件。主机覆盖目录重建与保留占用的临时槽；Switch 真机待复测。

## v0.0.46 下载管理操作

本地文件页更名为下载管理，移除手工 HTTPS 入队。X 打开删除或取消确认，A 确认、B 返回，触屏提供等价按钮。仅删除普通文件，正在传输的临时文件由下载线程清理。删除完成任务时删除对应本地文件；可在管理页清理闲置的旧临时文件。真机交互与取消待验证。

## v0.0.47 下载进度显示

文件大小和平均速率在 MiB/GiB 保留一位小数。任务列表和详情分开显示进度、速率与倒计时；不足一小时用 MM:SS，达到一小时用 HH:MM:SS，速率未知时显示占位。主机测试覆盖格式边界；Switch 界面观感待验证。

## v0.0.48 下载文件与任务操作菜单

下载管理普通文件与下载任务按 A 或触屏条目打开上下文菜单。默认选中详情，按任务状态提供重试或取消，删除和取消都经过独立确认，B 返回菜单。移除 X 删除捷径。目录继续直接打开，Y 刷新和 ZR 排序保留。参考 Firefox 下载面板的文件操作菜单；真机按键及触屏待验收。

## v0.0.49 紧凑菜单、当前速度与暂停

下载列表将大小、约一秒采样的当前速度和倒计时放在同一行。操作菜单缩小，运行中可暂停或继续，失败和取消任务可在原会话重试。暂停保留当前 HTTP 连接和临时文件，继续时从当前连接写入位置接着传输；退出、会话切换或连接断开后不提供持久续传。恢复的历史行不包含文件 ID 和下载凭据，仍需从网盘重新添加。主机覆盖暂停后恢复，真机待验证。

## v0.0.50 下载列表对齐与行内菜单

文件和任务操作菜单锚定选中行右端，靠近屏幕底部上移保证可操作。文件名区域加宽。下载中右侧上下显示大小及当前速度和倒计时，数值右对齐；完成后仅显示一个跨两行区域的文件大小。主机及构建和真机观感分别验证。

## v0.0.51 NRO 下载与安装

网盘中合规 .nro 文件增加「下载并安装 NRO」，完成任务和下载管理中的 NRO 可手动安装。确认后后台校验 NRO 头、文件长度及段边界，将完整文件复制到 SD:/switch/，保留源文件及已有安装。按 Homebrew Menu 的 SD 布局独立实现，无外部安装器、自动执行或系统标题注册。NSP、NSZ 与 XCI 未接入。主机验证合成 NRO、损坏文件及同名保护，真机待验收。

## v0.0.52 合并下载管理

以 Ntream 任务历史作为唯一管理列表，移除 SD 下载目录浏览页。网盘下载后进入下载管理，仍可从完成任务安装 NRO。任务菜单只操作记录所对应的目标路径，文件不存在时可清除记录，文件大小变化时拒绝从历史删除。升级不会全盘扫描或清理下载目录。零售游戏包 NSP/NSZ/XCI 安装未接入，真机交互待验收。

## v0.0.53 长文件名

下载管理和网盘列表按实际字形宽度从中间省略长文件名。下载详情和网盘文件属性横向滚动，起点与末尾短暂停留，短名称静止。使用 UTF-8 边界截取；主机测试覆盖中英文、文件后缀和滚动边界。真机布局待验证。

## v0.0.54 安装功能审查与范围确认

本轮先审查安装链路：`app/source/nro_install.hpp` 的 NRO 安装已包含 `NRO0` 头、镜像尺寸、三个段边界、独占临时文件、不覆盖和取消；`app/source/download_ui.hpp` 的网盘「下载并安装 NRO」与任务菜单安装共用该实现。发现的主要缺口是目标同名只在安装线程末尾检查，用户可能等到安装阶段才收到失败；现改为在网盘入队、任务菜单确认和 `queueInstall` 三处提前调用 `nroInstallTargetAvailable`，保持一致提示且不覆盖现有文件。

NSP/XCI 仅完成只读容器结构预检：`app/source/package_inspect.hpp` 解析 NSP 的 PFS0 和 XCI 的 HEAD(0x100)/根 HFS0(0x130/0x138)，核对表项数量、字符串区、条目偏移/大小边界、重复名称和数据区间重叠，并要求 NSP 含 .nca 条目、XCI 含 secure 分区且无未知根分区。XCI 布局与 SwitchBrew 公开规范一致。任务菜单新增「检查 NSP/XCI 结构」，后台线程执行，显示格式、大小、表项数和结果；NSZ/XCZ 不支持。预检不解析包内容、不校验签名或安装授权、不访问分享地址。

**明确边界**：Atmosphère 不原生安装/挂载 NSP/XCI，第三方安装器通常涉及签名绕过；本项目硬性约束禁止改签名、绕过授权或调用系统浏览器，因此本应用不安装 NSP/XCI，结构预检通过不代表可安装或内容有效。合法游戏安装请使用系统认可的安装器与有权获取的内容；本版不接入 NSP/NSZ/XCI 安装，不伪造成功状态。

新增 `tests/run_package.py` 并在 Actions host-tests 接入；`tests/package_test.cpp` 覆盖有效合成 NSP/XCI、越界、重叠、重复名称、缺 NCA/secure、未知分区、截断、空文件、不支持格式和缺失文件。`tests/http_test.cpp` 新增 NRO 目标预检用例。Makefile 将 `package_inspect.hpp` 加入 main.o 依赖，避免增量构建漏编。版本号同步 main.cpp、NACP、HTTP UA、下载日志、界面、Actions 产物名和 README。构建结果另记；真机需验收：网盘 NRO 下载后自动安装、任务菜单手动安装、同名拒绝、NSP/XCI 预检弹层与取消/切换条目。

## v0.0.59 NSP / NSZ 安装

用户确认 v0.0.58 的 XCI 安装已成功，要求继续适配 NSZ 与 NSP。NSP 的 PFS0 安装链路沿用现有实现并纳入同一套测试；新增 NSZ 支持：扩展名统一纳入下载、网盘「下载并安装」、任务菜单「安装游戏」与结构预检。NSZ 与 NSP 同为 PFS0 容器，条目可为 `.nca` 或 `.ncz`；安装时按 CNMT 内容 ID 优先匹配同名未压缩 `.nca`，否则对 `.ncz` 调用新 `app/source/ncz_reader.hpp`。

NCZ 格式对照 nsz 1.5.x 实现与公开格式说明：首 `0x4000` 字节为原 NCA 头（原样写回）；`0x4000` 处 `NCZSECTN`、u64 区段数、每区段 64 字节（offset、size、cryptoType、padding、16 字节 key、16 字节 counter）；其后为 zstd 固体流或 `NCZBLOCK` 分块表。解析时校验区段连续、无溢出、解压总大小与 CNMT 期望值一致；分块模式支持每块独立 zstd 解压、不可压缩块原样拷贝与末尾非整块，限制块指数 14..26。解压流按 NCA 绝对偏移对 `cryptoType 3/4` 区段做 AES-128-CTR 重加密（counter block = counter 前 8 字节 + 大端 u64(offset>>4)），再写入 `ncmContentStorage` 占位；首区段落在 NCA 头内的边缘情况按绝对偏移保留头部并续接加密。压缩 CNMT NCA（`.cnmt.ncz`）也走同一解压路径。

Switch 端 AES-CTR 调用 libnx `aes128CtrContextCreate`/`aes128CtrCrypt`（硬件加速），主机单测使用新 `app/source/aes128.hpp` 软件实现并通过 FIPS-197 已知向量；zstd 在 Actions 构建步骤从官方 v1.5.6 校验 SHA-256 后交叉编译静态库（`-lzstd`，`ZSTD_MULTITHREAD=0`），主机测试安装 `libzstd-dev`。`package_inspect.hpp` 新增 `Nsz` 格式枚举与 NCZ 头/分块表边界预检；`download_ui.hpp` 文案更新为 NSP/NSZ/XCI。版本号同步 0.0.59。

本地主机测试（g++ 16 链接本地 libzstd 1.5.7）`game_install_test`（含合成 NSZ、NCZ 固体、分块、头部内首区段、大小不符、截断流与 AES 向量）与 `package_test` 均通过。首次 Actions #93 在 Switch 链接阶段失败：zstd 静态库未以 PIC 编译，PIE 可执行文件报 `read-only segment has dynamic relocations`；补 `-fPIC` 后 [Actions #94](https://github.com/Annihilatexv/Ntream/actions/runs/51114582917)（提交 `0f65d0a250`）host-tests 与 build 均 success，产物 Ntream-v0.0.59（artifact ID 17570447490，ZIP 1,956,924 字节），NRO 3,835,028 字节，SHA-256 `7987692706e9685aa2e96b778c43f916b02987977a117dc428cd81e254c7c60d`。NRO 已通过 FTP 上传并回读核对，旧版备份为 `Ntream-before-v0.0.59.nro`，已替换为 `SD:/switch/Ntream/Ntream.nro`。真机 NSP/NSZ 安装验证与安装日志待用户验收；未实现 XCZ 与 NSP 分片。

## v0.0.60 XCZ 安装

XCZ 与 XCI 使用相同的 HEAD 卡头、根 HFS0 与 secure HFS0 容器，区别是 secure 分区条目可为 `.ncz`（也可与 `.nca` 混合）。`package_inspect.hpp` 新增 `Xcz` 格式枚举与 `.xcz` 识别，并补全 XCI/XCZ 预检：校验 secure HFS0 文件表边界、名称唯一性、区间重叠与 `.nca`/`.ncz` 内容存在性，对 `.ncz` 逐项执行 `NCZSECTN`/`NCZBLOCK` 结构校验；停止显示过时的「本应用不安装 XCI」摘要。`game_install.hpp` 将 `.xcz` 纳入 XCI 容器读取路径，安装时复用现有 CNMT 内容 ID 匹配逻辑：优先未压缩 `.nca`，否则对 `.ncz` 调用 `ncz_reader.hpp` 解压与重加密（压缩 CNMT 同样支持）。UI 提示与预检弹层更新为 NSP/NSZ/XCI/XCZ，格式映射新增 XCZ。版本号同步 0.0.60。

主机合成测试覆盖 XCZ 有效/无效 NCZ 预检以及 XCZ secure 分区 `.cnmt.ncz`/`.ncz`/`.nca` 混合条目解析；Actions 构建与真机验证结果待本次提交运行后补充。仍未实现 NSP 分片。

## v0.0.61 Gamer520 夸克分享转存

用户要求开发夸克网盘链接转存，先从 game520（Gamer520）接入。新增 `core/include/ntream/share_save.hpp` 与 `core/source/share_save.cpp`：从经 `quarkShareLink` 校验的 `https://pan.quark.cn/s/<id>` 链接解析 `pwd_id` 和可选 `pwd=` 提取码；按 OpenCLI 49907e53dc（Apache-2.0，已附 third_party/OPENCLI.LICENSE 与致谢）记录的夸克分享接口布局，向 `drive-h.quark.cn/1/clouddrive/share/sharepage/token|detail|save` 与 `drive-pc.quark.cn/1/clouddrive/task` 发起原生 HTTPS 请求，默认转存到网盘根目录 `to_pdir_fid=0`（`pdir_save_all=true`），提交失败且具备 `share_fid_token` 时回退到显式 `fid_list`/`fid_token_list`，随后轮询 `data.status==2` 最多 60 次（每次 0.5 秒，支持取消）。响应解析只输出数字 status/code 和清理后的目录名，不泄露原始响应、URL、提取码或凭据；保留 TLS 校验、禁止重定向与原 Cookie 域。`CloudBrowser::connectedSession()` 与 `DownloadCenter::quarkSession()` 向详情页提供已登录会话。

`app/source/main.cpp` 在 Gamer520 详情中对可转存的夸克分享行显示 `[X 转存]`：按 X 或触屏点击该行打开转存菜单，↑/↓ 选择、A 确认、X 取消运行中任务、B 关闭；未登录时按 A 打开「我的网盘」扫码登录，成功后提示可在「我的网盘」下载。转存任务在后台线程执行并在退出/切换详情时取消回收。主机测试 `tests/run_share_save.py` 覆盖 URL 解析、请求构造、令牌/详情/提交/任务状态解析与授权失效/取消，已接入 Actions。版本号同步 0.0.61。本版不接入其他来源、不自动下载转存文件；真实账号转存与任务轮询需用户真机验收。


## v0.0.62 自选保存目录、转存并安装与批量安装

用户要求转存不再固定根目录（可记住目录）、分享链接增加「直接保存并下载安装」，且支持多个文件/文件夹选中后一起安装（主程序 + 升级 + DLC）。

核心层：`QuarkSaveResult` 增加 `entryNames` 与 `toPdirFid`；`saveQuarkShare` 接受任意有效目标目录 fid；新增 `isInstallableCloudName` 与 `collectQuarkInstallables`（按分享条目名在目标目录匹配，BFS 展开文件夹，深度 ≤4、结果 ≤32，支持取消与错误提示）。`tests/run_share_save.py` 扩充相应测试。

主界面：`app/source/save_target.hpp` 以 `fid\tname\n` 持久化记住目录（`save-target.dat`，关闭记住时删除文件）；`main.cpp` 增加 `ShareDirJob` 目录浏览与三层弹层（链接选择 / 转存方式 / 保存目录选择），支持按键与触屏；转存方式含「仅转存」与「转存并下载安装」，后者在转存任务完成后调用 `collectQuarkInstallables` 并通过 `DownloadCenter::enqueueCloud` 与 `accountGeneration()` 自动加入下载安装队列。

下载中心：`CloudBrowser` 允许勾选文件夹、`batch()` 包含目录、新增 `Menu::InstallBatch` 与后台 `expandInstallables` 展开筛选；`Menu::Batch` 增加「下载并批量安装」，文件夹菜单增加「下载文件夹并批量安装」；`DownloadCenter::enqueueCloudImpl` 取消单文件安装限制，多文件均设 `installAfterDownload`，由既有 `installQueue` 逐个安装；`tick()` 向 `cloud.tick()` 传入 enqueue 回调。版本号同步 0.0.62。首次 Actions #99（51513474775）构建失败：download_ui.hpp 中两行校验语句在批量替换命名空间时被误写成 lambda 行，修复后 [Actions #100](https://github.com/Annihilatexv/Ntream/actions/runs/51514431097)（提交 `6f057309e8`）host-tests 与 build 均 success，产物 Ntream-v0.0.62 （artifact ID 17738362589），NRO 3,925,140 字节，SHA-256 `4e5114ff57bb626c0530953966f2f151b0d0408913781daaf355cb7ba070f057`，与 checksums.sha256 一致。部署时 Switch 192.168.1.186:5000 无响应（ARP 表无该主机，22/5000 均超时），待设备唤醒并确认 FTP 服务后上传换入；真机验收待用户完成。


## v0.0.63 资源分享界面

资源区将转存操作显示为按钮，成功识别分享时隐藏技术诊断。分享选择使用简洁名称，点按条目直接进入保存方式。原有转存、目录选择及安装流程保留。真机交互待验证。


## v0.0.64 转存与目录选择

资源入口直接打开转存选项。顶部展示上次保存目录，支持更改，目录列表跟随手柄和触屏拖动。自动清理仍待精确文件关联与安装结果确认。


## v0.0.65 分享拒绝与保存路径

转存接口拒绝时展示具体阶段和可用的 HTTP 状态，不把单个分享拒绝提示为整个账号失效。目录选择从根目录浏览，保存实际层级路径并记住；旧版只存文件夹名称时须重新选择一次。长路径横向滚动。


## v0.0.66 下载完成时间

新任务保存完成时间，旧任务在原文件仍存在且大小匹配时使用文件修改时间。按 Switch 本地日期简洁显示，当天显示时分，今年显示月日，跨年显示年月日。


## v0.0.67 下载排序与转存登录

已完成任务按完成时间降序置顶，待下载队列顺序保留。分享面板主动恢复并验证已保存的夸克会话，登录入口打开我的网盘。


## v0.0.68 下载批次折叠

同一批入队的多个文件共享一个本地下载分组。A 展开并操作单个文件，B 返回分组列表。下载顺序和 SD 文件位置保持现有行为。旧记录没有批次信息，仍逐个展示。分享预览、选择性转存与原目录层级待接入。


## v0.0.69 分享选择与文件夹下载

分享转存先读取目录树，默认全选，支持子目录勾选。部分转存先检查目标冲突并创建所需父目录，再提交指定条目。网盘文件夹以及保存后下载保留相对目录。分享目录最多 200 项、8 层，每次最多加入 32 个下载文件。创建目录协议参照公开字段说明，需真实账号验收。


## v0.0.70 转存确认与下载翻页

转存先确认目标和所选条目，运行中锁定选择，结果保留在面板。仅在成功加入下载队列后进入下载管理。下载列表支持 ZL/ZR 与顶部上一页和下一页按钮，文件夹内显示组名和返回提示。真机待复测。


## v0.0.91 大文件上限、同名跳过、行距与剩余时间

download.hpp MaxDownloadBytes 0xffffffff → 64GiB；download_ui.hpp enqueueCloudImpl 逐项跳过已存在/重复文件并计数；main.cpp 两处已选计数排除目录；download_ui.hpp 行高 62/步距 66/每页 7 行（menuTop/分页/触摸热区 y<646/rowSelection 全部同步），组行与组头部显示 formatDownloadEta 剩余时间。版本号 0.0.91。 CI run 51659504059（提交 c39eec8，首轮 2b4399d 因 MaxDownloadBytes 缺 ntream:: 前缀编译失败）build+host-tests 均 success，ZIP sha256 `1cef26ddd66c19c68320a080ead1a1bd783ae4ab004d54a91d7d3ffc931ea66f`，NRO sha256 `b96372043262e383be47aabd0ff4befc3cfe848aba2dc5c509d8a7bea11629d4`（4031964 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.91.nro）。

## v0.0.90 自动安装、分组行信息、浅色弹窗与资源布局修复

main.cpp 转存完成回调 autoInstall 改为 shareJob.mode==SaveAndDownload 且全为可安装文件；download_ui.hpp 组行第二行显示 groupRate/完成日期；分享/筛选/登录弹窗改用 theme::card/cardElevated/separator/focus/imageAlpha 等；资源面板 rx=x+326 rw=w-338、链接文本宽 rw-116、按钮 80px 右对齐、截图计数右对齐。版本号 0.0.90。 CI run 51654665647（提交 55c580d）build+host-tests 均 success，ZIP sha256 `f9a3b0a08b689c5c4d7f766bf2436b49a8492167a7860a0ad650029257659c33`，NRO sha256 `2f06694e81ae7dbe03f9e5c9a57788a0f1123db42be750917ea3533990fb2c32`（4027868 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.90.nro）。

## v0.0.89 分享保存提示、间距收紧、对比度与详情布局修复

main.cpp 新增 shareHint（在 previewMark 前声明）：confirmSaveOptions/startShareSave 在未勾选时设置提示并 dirty，不再静默返回；弹窗底部显示提示。browseFilterY()/browseGridTop() 动态计算筛选行与网格起点；筛选/页码/卡片触摸热区同步。theme.hpp 新增 cardBorder 与 shadowFar/shadowNear，ui.cpp shadowRect 按主题取强度；游戏卡片加 1px 描边。资源按钮改「转存」「详情」右对齐。详情页 galleryBlockH 修正高度累计、右箭头 kind=11、缩略图 thumbW=272/gap=10 按实际数量布局、介绍宽 w-28。版本号 0.0.89。 CI run 51649887789（提交 71271ff）build+host-tests 均 success，ZIP sha256 `8c096797462b88249b8f7b30bde528c45684d712b127ee8875b3789c330978b3`，NRO sha256 `ef5f99fd4bd5e38871851f6cc92d5663fb03b85d79fabae1890cd699051be2e3`（4027868 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.89.nro）。

## v0.0.88 图标解码修复、顶部重排与截图查看器闪屏修复

themedIcon 改为 data[py*24+px] 单 hex 字符解码（v0.0.87 误按每字节 2 像素解码导致图标错位）；icons.hpp 增加 file/package/archive；download_ui 类型映射改为 分组=文件夹(2)、游戏包=archive(14)、NRO=package(13)、普通=file(12)。main.cpp 顶部：来源胶囊 y=16、主题按钮 (1178,14)、筛选 y=110（宽 360）、页码 (1024,110)，网格 y=160 步长 158 高 150。详情 x=293 w=940；资源条目高 56 含 link.url；截图查看器移入同帧绘制避免二次提交闪屏。版本号 0.0.88。 CI run 51646662624（提交 4602c8a）build+host-tests 均 success，ZIP sha256 `f1fdec95421e422c0f9eb031e75b95deb842bf75709a02585bd393d4f974260e`，NRO sha256 `fdceb84096498e113031fcab36d8ea166c129c82d8c4c9da3f1d2d966b8d8cbc`（4027868 B）。部署时设备报 Device or resource busy（Ntream 运行中锁定 NRO），用户退出应用后完成换入，已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.88.nro）。

## v0.0.87 开源图标、精简资源区、截图放大与紧凑卡片

app/source/icons.hpp 由 MIT Phosphor Icons regular SVG 离线栅格化（24×24 4-bit alpha）；ui.cpp SearchUi::themedIcon(kind 0..12) 按主题色着色；替换 iosIcon/fileIcon/triangle* 调用。详情首卡动态高度 heroH，右侧紧凑资源面板最多 3 行 + 状态，删除下方游戏资源分区。新增 screenshotViewer 与 coverImageScaled() 全屏放大查看截图。首页 4×3 卡片（232×132，间距 10/8），firstCard=selected/12*12，键盘上下 4 格，更新触摸命中与封面预取窗口。版本号 0.0.87。 CI run 51641864872（提交 f4cb776）build+host-tests 均 success，ZIP sha256 `54e5351a5609aae9c0e93ac4b359ce888eb0908665c0d4fc415b251523c4ba46`，NRO sha256 `798594cae9c6bb27d5d514fc2ea7f697a87701e277f4e2d49c3d9252df211c4c`（4027868 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.87.nro）。

## v0.0.86 Apple HIG 图标规范与详情页顶部标题/资源区重构

ui.cpp iosIcon 按 Apple HIG 重写（24×24 网格、2px stroke、弯月像素差集镂空、新增 kind 7/8）。main.cpp 详情顶部改 filename(game.title) + 来源/版本副标题；首卡右侧改为游戏资源快速面板（前 2 条链接卡片 + linkRowHits），下方资源区从 i=2 开始，linksHeight 同步调整。版本号 0.0.86。 CI run 51638704191（提交 1989794，首轮 495ed37 因 rect 多余参数编译失败）build+host-tests 均 success，ZIP sha256 `df4445e96279edff6b2ba6b0fe390697def25169eb9c08c6b48c5f9b1b9f2b7d`，NRO sha256 `3cd3ac973bca0340825668f095ad47cdd88813a7cecd42cdf72097d3617e1312`（4027868 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.86.nro）。

## v0.0.85 按游戏折叠下载列表与 iOS 风格统一

main.cpp blurredCover 改为 (sidebarWidth=246,0,1034,720)，detail 模式顶栏/底条用 panelAlpha 半透明；ui.cpp 新增 iosIcon(x,y,size,kind,color) 与 triangleDown/Left/Right；download_ui.hpp Task 新增 gameKey、gameKeyFor() 归一化，visibleTaskRows 按 gameKey 折叠，expandedGame 替代 openBatch，A 键展开/折叠，历史读写兼容 game 字段。弹窗统一 roundRect。版本号 0.0.85。 CI run 51635019121（提交 2c2266d，首轮 b8bd6a4 因 gameOf/expandedGame 声明遗漏编译失败）build+host-tests 均 success，ZIP sha256 `6aadbac4b96fd16d5111668ed5149d421bf8948ff38cb1fcb15d3adbb13f7b24`，NRO sha256 `59623dd5e5b1916fd4031a2bfd842a3459f67d88b8a5bd72b5b3baa98d739f8d`（4023772 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.85.nro）。

## v0.0.84 修复主题切换重复触发

复核发现 v0.0.83 非下载页有两段图标点击分支叠加，导致单次点击连续执行两次 toggleTheme 抵消切换。已删去多余分支，仅保留 themeIconTap 单次切换。CI run 51628706201（提交 8a3a8ce）build+host-tests 均 success，NRO sha256 `ea610b3304ebad5c02bbddaa3685216b7e9ca263d74d6342f3610cdbce3d2afc`（4019676 B），已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.84.nro）。

## v0.0.83 一键切换深浅色与界面细节修复

移除 settingsOpen / drawSettingsDialog / bindSettingsFlag（DownloadCenter 与 main.cpp），改为 themeIconTap 直接调用 toggleTheme()（theme::setMode + settings::save），并用 !themeIconTap 防止穿透底层触摸。blurredCover 改为 (274,0,1006,720)，置于侧栏绘制之前。ui.cpp/ui.hpp 新增 triangleDown/Left/Right，替换筛选按钮 ▾ 与弹窗 ‹ ›。版本号 0.0.83。 CI run 51628070247（提交 4c0837e）build+host-tests 均 success，ZIP sha256 `b89b9c0f35d6d95fae870f19e62d1a11cfaa46965aee3cbd020b81bceb81eb1d`，NRO sha256 `cb4b61c2d387306cc58d8e3a62cac266b6c520fd0c782dc07cbcfa82c868c539`（4019676 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.83.nro）。

## v0.0.82 下载勾选操作与亮/暗色主题切换

theme.hpp 改为 inline 可变 std::uint32_t 变量 + setMode(Mode)，settings.hpp 存 settings.json（schema:1, theme: light/dark）。main.cpp 启动 theme::setMode(settings::load().mode)，settingsOpen 绑定到 DownloadCenter::bindSettingsFlag 用于在 download_ui.hpp 内 end() 后叠加 beginOverlay() 弹窗；右上角太阳/月亮圆角按钮 x=1180 绘制。DownloadCenter 新增 MarkedInstall/MarkedClear、confirmMarkedRemove 与 finishMarkedRemove。版本号 0.0.82。 CI run 51623258914（提交 06ccca7，首轮 b06a93b 因 bindSettingsFlag 私有编译失败）build+host-tests 均 success，ZIP sha256 `bc0a3a8dbf8993b26aa8996e5a3202f0a47a7b5148b35c56ff2e123b45c74016`，NRO sha256 `2d6f0f7cf75d15db5c718f3ecaeeb3f0863df603208d4ee3b25083d9e8b2b209`（4019676 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.82.nro）。

## v0.0.81 iOS App Store 风格界面重构

theme.hpp 统一配色/圆角/间距；ui.cpp 新增 blendRect/roundRect/shadowRect/blurredCover（CPU 两遍盒式模糊，缓存键 cover.url+尺寸，避免逐帧重算）。main.cpp 详情页在 ui.begin() 后、绘制内容前调用 ui.blurredCover(0,0,1280,720,bgIt->second) + ui.blendRect(...,170) 暗色遮罩，面板改为半透明 0xd236241c / 0xd7281a12 圆角卡片；首页卡片与左侧栏、download_ui.hpp、cloud_ui.hpp 全部套用圆角玻璃风格。所有触摸坐标、交互与功能保持不变。版本号 0.0.81。 CI run 51617950784（提交 464e11d，首轮 5171556 因 auto 类型推导与 color alias 编译失败）build+host-tests 均 success，ZIP sha256 `12f5885090615aada1ec0d3fce5d432dbb9e1a4816d7924cfe5bf6850c5498bb`，NRO sha256 `440094dec8c68cdbf53a2bcf9387618c40b1e5b41c4e561bfb84013ccae2d06c`（4007388 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.81.nro）。

## v0.0.80 分享默认不勾选与目录触屏滑动手势

main.cpp previewOnly 完成分支由 selected.assign(n,true) 改为 false。新增 TouchGesture（threshold=26，按像素累积 accumY）处理分享面板与网盘目录触摸；shareDirOpen 行坐标对齐 draw() 的 222+i*47，松手 !dragged 才执行进入/勾选。CloudBrowser 新增 touchDrag(step)/touchTap(x,y,buttons)，DownloadCenter 转发 cloudTouchDrag，main.cpp 仅在非拖动时调用 downloads.input。版本号 0.0.80。 CI run 51615889526（提交 d11c5a3，首轮 a12570e 因局部类静态成员编译失败）build+host-tests 均 success，ZIP sha256 `f4d0458939ba2a512d5cd570ba778e1f9b36c3af0f311a870c0bd54c00d2b86b`，NRO sha256 `93e290dc6faaaa19b191a3508111aa3c3e063326501c70e2a4c538328b42dc29`（3999196 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.80.nro）。

## v0.0.79 下载管理图标与多选、浏览与布局优化

ui.hpp/ui.cpp 新增 fileIcon(x,y,kind,focused) 与 checkBox(x,y,size,checked,accent)，main.cpp 分享列表与 download_ui.hpp 下载列表共用。DownloadCenter 新增 markedTasks、toggleMark/toggleMarkAll/openMarkedMenu/applyMarkedAction 与 DownloadAction::Marked*；X/Y/A 与触屏左区(x<310)接入多选。main.cpp 移除 !sourceFocus && Up && selected%6<3 自动 sourceFocus，改为 StickLUp/点击来源栏；L/R 翻页加 !busy() 与 mode!=Search、空页提示与页码上限；顶部标题栏与底部提示加色块分隔。版本号 0.0.79。 CI #129（run 51613687836，提交 d90adfd）build+host-tests 均 success，ZIP sha256 `2daf872c1dab0580c48deb8b56e8ad811fc0b1ec1680b580a6ef2d6e467b1c50`，NRO sha256 `ac73484bf1422e63fc769a75b7951672b839189b1879ce624967eb7a7c88f907`（3999196 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.79.nro）。

## v0.0.78 文件夹汇总进度条与分段下载提速

download_ui.hpp：openBatch 视图顶部按 rows 汇总 received/total/currentRate 绘制 946×4 进度条与百分比；组行（t.batchId && !openBatch）同样汇总并在 y+44 绘制进度条。download.cpp：CURLOPT_BUFFERSIZE 256KB、TCP_NODELAY、#ifdef CURLOPT_TCP_FASTOPEN、curl_multi_poll 20ms、RangeSpeeds parts 与 complete 数组扩到 6、attempt(bytes>=8MiB?6:4) 回退 2；download-speed.log 模式文案补 six ranges。tests/run_http.py 与 tests/http_test.cpp 新增 /range-six、/range-etag-mismatch。版本号 0.0.78。 CI #128（run 51611177047，提交 0632372）build+host-tests 均 success，ZIP sha256 `853f74df377d773f156832d6acba0575d8651dfcf8ac4b3852a5882afe585c2c`，NRO sha256 `a277a61004a789d2686319b2bbbe871daac98f15a996c31273ebde8b5b5f609b`（3991004 B）。已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.78.nro）。部署前基线 download-speed.log（v0.0.77, four ranges）Total B/s 3261056；v0.0.78 实机下载速度待用户验证。

## v0.0.77 分享列表精确坐标对齐

按用户正式批准的 7 步计划对齐 main.cpp 精确坐标：勾选框 drawCheckBox(432,y+12,18)、图标 drawRowIcon(460,y+9)、类型文字 (494,y+11,宽52)、文件名 (552,y+9,宽378 即 552..930)、触屏勾选区分界 x<548。版本号 0.0.77。 CI #127（run 51602283863，提交 345213e）build+host-tests 均 success，ZIP sha256 `85b7873e18ebbb00ec49c70c91ab9a61bc666f4dc65916a0ffe16a0664610582`，NRO sha256 `85f217076b5cea26a44f027235caa96c7fd984cfa7cf53516a0e6d08389266d5`（3991004 B）。已通过 FTP 部署至 192.168.1.171 的 SD:/switch/Ntream/Ntream.nro，上传与最终回读哈希一致，内嵌版本串 Ntream/0.0.77，旧版备份 Ntream-before-v0.0.77.nro。

## v0.0.76 分享列表类型标签、像素图标与勾选方框

分享预览列表（main.cpp shareActionOpen 分支）每行布局改为：drawCheckBox(434, y+12, 18)（仅勾选时画实心 accent 方框+对勾像素）+ drawRowIcon(460, y+9)（金色文件夹/绿色游戏卡带/蓝色 NRO/灰色纸片）+ 固定类型文字（490, y+11）+ 文件名（550, y+9，maxWidth 380，仅光标行滚动）。gamePackageFormat() 来自 package_inspect.hpp（经 download_ui.hpp 包含），isNroName 来自 nro_install.hpp。触屏 x<544 切换勾选。版本号 0.0.76。 CI #121（run 51601568927，提交 a5306c3）build+host-tests 均 success，NRO sha256 `790ad98ade7d362f0a56a2238444b4a9e8363e41727bb93d869ccfdf40eb4d72`，已部署至 192.168.1.171（备份 Ntream-before-v0.0.76.nro）。

## v0.0.75 封面兜底、网盘目录加速与勾选标记

封面网络诊断：设备原无封面日志；v0.0.75 在 app/source/cover.cpp 新增 logCoverAttempt 写入 sdmc:/switch/Ntream/cover-network.log（上限 96KB 循环覆盖，记录 host 而非完整 URL 参数、阶段 direct/extra-roots/weserv-direct/weserv-roots/decode-failed、HTTP 码或 curl 错误）。主机实测 assets.nintendo.com 与 img-eshop.cdn.nintendo.net 直连 TCP connect timeout，images.weserv.nl 镜像 1.1s 返回 JPEG；img.odbgo.com 链为 Let's Encrypt Root YR。公开图片额外根包 resources/public-image-roots.pem（4 张自签根）。

网盘加速在 app/source/cloud_ui.hpp：cache 按 folderId:page 缓存 120s，schedulePrefetches 用独立小线程预取下一页与第一个子文件夹；start(login,forceRefresh) 在缓存命中或已有列表时 silentLoading=true 保留 entries，input 中 job 活动期间仍允许 Up/Down/A(enterFolderNow)。勾选 X 改由 drawCheckBox 画两条对角像素线（仅 mark>0 时画）。版本号 0.0.75。 首轮 CI 因 Makefile cover.o 未带 -DNTREAM_SWITCH 导致 cover-network.log 字符串未入包（build 校验失败），补 -DNTREAM_SWITCH 后 CI #120（run 51599078134，提交 026a492）build+host-tests 均 success。NRO sha256 `f0397199e0af6024d97e6c56cc7f79937da1c40360474099313926f1b5f17be4`，已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.75.nro）。

## v0.0.74 分享面板交互与视觉整理

openShareMenu 原先把 shareMenuOpen 与 shareActionOpen 同时置 true；返回根目录时按 B 只把 shareActionOpen=false，于是露出了遗留的 shareMenuOpen 列表页（显示「夸克分享 1」）。v0.0.74 让 openShareMenu 只置 shareActionOpen=true、shareMenuOpen=false，根目录按 B 直接调用 closeShareMenu 关闭弹窗；多夸克链接通过 ZR 切换 shareChoice 后 resetPreview。勾选框由 drawCheckBox 用 ui.rect 绘制，不再用文本符号；非光标行恢复 ui.filename。版本号 0.0.74。 CI #118（run 51595558096，提交 2ba30ea）build 与 host-tests 均 success，NRO sha256 `93fe6edf56bfee291051071bb6cf86e2f321c157d86bfee5903e7442a10d9c2a`，已部署至 192.168.1.171（回读一致，备份 Ntream-before-v0.0.74.nro）。

## v0.0.73 分享列表文件名滚动显示

分享文件预览面板（main.cpp `shareActionOpen` 分支）与保存目录选择面板（`shareDirOpen` 分支）此前文件名截断或只让光标行滚动，且 `scrollingFilename` 返回的布尔值从未触发 `dirty` 重绘，导致无按键输入时文字静止。

v0.0.73 将所有分享文件名行（非光标行用面板打开时刻 `sharePathOpened` 作为统一 `elapsedMs`，光标行在光标变化时重置 `previewNameSince`；目录行同理）改为 `scrollingFilename`（app/source/ui.cpp，底层 `filenameScrollOffset` 在 `filename_layout.hpp`），并在主循环每 80ms 在任一分享面板打开时置 `dirty=true` 驱动滚动动画。行高仍为 40px（`layoutText` 单行绘制），未引入换行。版本号 0.0.73。 CI #117（run 51593063488，提交 e96e256）build 与 host-tests 均 success，NRO sha256 `a7d2651924aa64856aa1482ec3c5f98baa6c2325dbc59c50e55c6288b4937e40`，已 FTP 部署至 192.168.1.171（回读哈希一致，旧版备份 Ntream-before-v0.0.73.nro）。

## v0.0.72 Gamer520 证书信任修复

用户反馈 Gamer520 详情显示 `HTTP 0: SSL peer certificate or SSH remote key was not OK`，说明失败发生在 TLS 握手阶段，二维码解析尚未开始。主机取证：`https://www.gamer520.com/` 当前由 Cloudflare 代理，证书链为 `CN=vip.gamers520.com` → Let's Encrypt `YR1` → ISRG `Root YR`（经 ISRG Root X1 签发）。Root YR 是 2025-09 生效的新根，旧版 Switch 系统信任库不含它，因此 libcurl 握手失败。资源二维码生成服务 `api.qrserver.com` 的证书链同样使用新根 Root YE，即使列表恢复后二维码图片请求也会以同样方式失败。

修复（core/source/http.cpp、resources/*.pem）：从官方 certificates 页面取 ISRG Root YR 与 ISRG Root YE 自签根内置到 romfs；`bundledCaFileForUrl` 仅对 `https://www.gamer520.com/` 与 `https://api.qrserver.com/` 两个精确公开主机前缀返回对应根证书，作为系统信任库缺失时的补充信任锚。用户自定义 CA 仍优先；证书校验、主机名校验、HTTPS 限制、重定向与响应大小限制全部保持不变，不影响夸克账号/分享/登录请求。

主机测试新增 `run_public_probe.py` 在启用捆绑根后对两个主机发送 HEAD 请求并断言 TLS 成功（curl 60/77 视为失败），证书指纹断言 Root YR `E5:7B:7E:6F...A8:6F`、Root YE `E1:4F:FC:AD...D5:66`。版本号同步 0.0.72。根因基于主机取证推断；旧 Switch 系统信任库的实际内容未直接检视，最终以用户真机验收为准。

构建与部署记录：CI #116（run 51584421395，host-tests 与 build 均 success，提交 81daee2），产物 Ntream-v0.0.72（ZIP sha256 37025daeafe94c2d34bb2cd4da4c0e83b885378a4ca4dff4039fc5f79c41fb7f），NRO sha256 bf559ff3abe551ad316e6aa4634f4b3b961b3aa48f9b70122bc80cd921bd8f78。已通过 FTP 部署至 192.168.1.171（设备 IP 有变化）的 SD:/switch/Ntream/，上传回读哈希一致，旧版备份为 Ntream-before-v0.0.72.nro。真机上的版本字符串确认为 Ntream/0.0.72。

## v0.0.71 文件夹任务操作与分享名称

下载组菜单可查看文件、整组暂停、继续、重试和二次确认删除。删除时先等待活动任务退出，只删除组内已核对的下载文件，失败保留对应任务。分享列表中选中的长名称横向滚动，目录名也支持滚动。真机验收待确认。


## v0.0.92 原生 UI 统一

统一 Phosphor 图标与共用侧栏，调整游戏封面、搜索摘要、截图和分页布局。Actions #164 的完整构建日志确认下载页引用了尚不可见的 `Version`；修复提交 `e22423cfd8419ed83dd54157eba3813d536e99ec` 显式传入版本，并分离分享分页触摸区、统一网盘拖动与行距。

- [Actions #165](https://github.com/Annihilatexv/Ntream/actions/runs/51734266875)：`build`、`host-tests` 均通过，产物 `Ntream-v0.0.92`（ID `17827379211`）。
- ZIP SHA-256：`7d653ddde4cbd88fb35f20636e6bbafdda3db750a057415f0c8ac750171b9def`，与 GitHub 产物摘要一致。
- NRO：4,031,964 字节，SHA-256 `cbded5d780687479c34bc2b2043b4152f2033048e1f51c39933d3903d40c648a`，与 CI 校验清单一致；内嵌 `Ntream/0.0.92`。
- 已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，回读与 CI NRO 逐字节一致。旧版 v0.0.91 的校验备份为 `Ntream-before-v0.0.92.nro`，另保留 `Ntream-v0.0.91-rollback-e22423c.nro`。
- 真机交互验收待完成：重启应用，检查分享预览第五行与翻页是否各自响应、网盘拖动及跨页、截图导航、亮暗主题可读性。FTP 回读只验证部署，不代表交互已通过。


## v0.2.6 详情页布局与滑动画廊

- ui.hpp/cpp：新增 clipHorizontal(left,right) 与 clipLeft/clipRight，所有绘制原语与 layoutText 改用 clipLeft/clipRight 做水平裁剪。
- 详情 Hero 恢复横向封面 300×160（contain），右侧来源徽章/状态/版本及可选登录按钮。
- 「游戏资源」标题移到独立标题行（y+4），下方圆角卡片内含最多 4 条资源行；转存/详情胶囊文字居中（ui.text(px,py+7,label,16,color,pw) 去掉右对齐）。
- 游戏截图：横向滑动视窗 viewL=x+56..viewR=x+w-56，thumbW=viewW-24、step=thumbW+10、offset=screenshotIndex*step，clipHorizontal 裁剪；箭头改为 32×44 radiusPill 竖条 + triangleLeft/Right(14)；触控 dx>10 横向滑动切换截图（保留左右箭头点击与垂直滚动）。
- 版本号同步 0.2.6。

构建与部署：提交 `a572c1d`，[Actions #203](https://github.com/Annihilatexv/Ntream/actions/runs/51866667199) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.6`（ID `17880411356`），ZIP SHA-256 `327af05966a9cee185776c46eb005ce653de6f2718df58b6b673cbce41eb95e6`，NRO 4,044,252 字节，SHA-256 `16548677569b046a6c287e583108b1722e77ff3fff916eb154018f414c2c56d8`，内嵌 `Ntream/0.2.6`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.6.nro`。待真机验收。

## v0.2.5 详情页小改

按 docs/superpowers/plans/2026-12-26-detail-smallfix.md 执行（v0.2.4 基础上小改，无重构）：

- 画廊分页：base=(screenshotIndex/show)*show，缩略图 (base+i)%n，高亮 i==cur=screenshotIndex-base，序号 screenshotIndex+1/n。
- Hero 封面：cw=168、ch=min(heroH-2*heroPad,200)，y+(heroH-ch)/2 垂直居中；rx 起点后移 4px。
- Hero 标题/状态：resTitleH 32→46，状态 filename 移到 y+heroPad+28 独占一行；rowH 56→60，ry 起点 +10；胶囊 py=ry+(rowH-32)/2 垂直居中，URL y+31。
- 版本号同步 0.2.5。

构建与部署：提交 `6264fcf`，[Actions #202](https://github.com/Annihilatexv/Ntream/actions/runs/51864975666) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.5`（ID `17879845845`），ZIP SHA-256 `50f04649f50d71d6f63f2e4a8205f11c8f6ab1457c5d658440f4a3b0939111ba`，NRO 4,044,252 字节，SHA-256 `f71a7d41b6d870cfb4ee70016e46ee004394d99d5d67e08a8a9110ccbf3bd39a`，内嵌 `Ntream/0.2.5`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.5.nro`。待真机验收。

## v0.2.4 游戏详情页布局重构

依据 docs/superpowers/plans/2026-12-26-detail-layout.md 执行（inline）：

- 详情绘制块重写：top=116、heroPad=14、rowH=56、rowGap=8；封面 cw=300、ch=heroH-2*heroPad（coverContained letterbox）；资源行 label 16px(y+7)/URL 14px(y+29)/右侧胶囊 84×32 垂直居中 (py+12)；登录胶囊在底部 (heroH-heroPad-40) 高 40。
- 画廊：删重复箭头（原 y+112 与 y+106 两套），箭头垂直居中 (ty+thumbH/2-11)；缩略图 280×156、gap 14、居中排布；高亮框为选中 cur=screenshotIndex%show 的 2px accent 外框（原先画在图片前被覆盖且固定 i==0）；序号 cur+1/N 在面板内右上角 py+8；空面板同 py/galleryPanelH=184。
- 滚动：totalH = heroH+16+(36+184+20)+36+introH+16 与绘制游标一致；触控 detailTouchY 范围 116..712，画廊命中 galleryTop..galleryTop+184（galleryTop 为屏幕坐标已含 -detailScroll）。
- 版本号同步 0.2.4。ledger：.superpowers/sdd/2026-12-26-detail-layout/progress.md。

构建与部署：提交 `58ee373`，[Actions #200](https://github.com/Annihilatexv/Ntream/actions/runs/51851733582) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.4`（ID `17874915005`），ZIP SHA-256 `448ac7c5b920f5d724b900adca3cdf3f3eb394773b24a6f35a7d77abb990a591`，NRO 4,044,252 字节，SHA-256 `09a1de21d078c656afed03382c3c04a54071b913cd780b3104acd472da877de4`，内嵌 `Ntream/0.2.4`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.4.nro`。待真机验收。

## v0.2.3 顶栏按钮排序调整

- 顶栏右区排序改为 筛选 → 搜索 → 页码（右到左依次锚定），搜索胶囊从「源胶囊之后」移入右区（searchX2=pageX-toolGap-searchW），绘制与触控同步；搜索在浏览/搜索两种模式都显示。
- 版本号同步 0.2.3。

构建与部署：提交 `7c99a3c`，[Actions #199](https://github.com/Annihilatexv/Ntream/actions/runs/51845418440) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.3`（ID `17871412242`），ZIP SHA-256 `557c5115e25276e984590af3eee1aa151b5ff850eaa52d4ad6964275de16885f`，NRO 4,044,252 字节，SHA-256 `0d0f4f3ddeea9d24962d7f634d49eed75af27723846a7e99737f9b4daeb21333`，内嵌 `Ntream/0.2.3`。首次部署因应用占用失败，用户退出后重试成功（清理残留 .new）；已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.3.nro`。待真机验收。

## v0.2.2 内容区右缘扩展

- 根因：theme.hpp contentRight=1244 而 framebuffer 1280，右侧 36px 从未利用。改 contentRight=1268（对称 12px 边距），contentW 1056→1080。
- 右缘元素同步：main.cpp 触控界 x<1244→contentRight、详情滚动条 1236→contentRight-8、详情副标题宽度 1244→contentRight、页码胶囊 1170→1206、主题胶囊 1186→1214/图标 1199→1227（touch 1210..1266）；cloud_ui 操作胶囊 985→contentRight-259、箭头 1204→contentRight-40、大小 1030→contentRight-214；download_ui 页码触控 994/1000、箭头 1158→1182、大小 966→990、进度条 700→724、主题胶囊同步。
- 版本号同步 0.2.2。

构建与部署：提交 `4fe391a`，[Actions #198](https://github.com/Annihilatexv/Ntream/actions/runs/51840401515) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.2`（ID `17870380749`），ZIP SHA-256 `7c1f990d9379327e0faf6b155403d6fc24cc3e0bd033cf1d30c23d7364c11563`，NRO 4,044,252 字节，SHA-256 `f92d93d27e3bfea229bdb431105ee2a26944c2823cc8c3d07d594fca6d647a7e`，内嵌 `Ntream/0.2.2`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.2.nro`。待真机验收。

## v0.2.1 看板封面与主题图标修正

- 看板卡片：移除 subtitle（来源/版本），coverH cellH-40→cellH-28，标题 y+coverH+6；coverCroppedTop 改名 coverStretchTop 并改为拉伸填满（不再居中裁切），整张封面完整显示。
- 网格：kBrowseGap 12→10、kBrowseSidePad 6→0，封面更宽延伸至右缘。
- 主题切换：moon 冷蓝 RGBA(170,190,255)、sun 暖黄 RGBA(255,200,60)、胶囊改中性 card 色（原来 moon 用黄色、sun 用靛蓝是反的）。
- 版本号同步 0.2.1。

构建与部署：提交 `b7d2189`，[Actions #197](https://github.com/Annihilatexv/Ntream/actions/runs/51837293814) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.1`（ID `17867584115`），ZIP SHA-256 `384fcee1fe055c7d4cb2d5724f1a0777b2fc8deb6eb785792a19ed849be10c9c`，NRO 4,044,252 字节，SHA-256 `c8593fd0cb2d99dc4a187902645ab67f6eee7bf668d76cc87a0b16a18d0c4fce`，内嵌 `Ntream/0.2.1`。首次部署因应用占用失败，用户退出后重试成功；已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.1.nro`。待真机验收。

## v0.2.0 iOS 风格全面重设计

依据 docs/superpowers/plans/2026-12-26-ios-redesign.md 执行。核心：统一设计令牌 + 逐面重设计 + 修复侧栏几何单一数据源 bug。

- theme.hpp：radiusCard 14→16、radiusSmall 8→10、radiusPill 18→999（roundRect 已 clamp）、新增 radiusMedium=12/gutter=12；sidebarExpandedWidth=176 作为单一数据源，applySidebarLayout 与启动初始值共用（修复折叠后宽度跳 218 的 bug）。
- ui.cpp：drawSidebar 重写为 w-relative（头部 mark+wordmark、导航 3 行 56px、提示卡分组、退出行）；新增 coverCroppedTop（仅顶圆角居中裁切）与 coverContained（letterbox）；公开 textWidth。
- main.cpp：看板 kBrowseGap=12/kBrowseSidePad=6，卡片=coverCroppedTop+标题17+副标题13；详情 hero 用 coverContained，subtitle 用 textWidth 实测宽度紧跟标题。
- cloud_ui.hpp：列表行图标/文件名改为 contentX 相对（修复 292/320 绝对坐标错位），文件夹用金色 folder 图标，选中加 4px accent 条，头部标题 26px/状态 15px，底部信息栏 radiusCard。
- download_ui.hpp：分组头/子任务行左坐标改 contentX 相对（修复 275/286/310 等错位），操作菜单圆角 radiusCard。
- 版本号同步 0.2.0。计划 ledger：.superpowers/sdd/2026-12-26-ios-redesign/progress.md。

构建与部署：提交 `c5d7fea`，[Actions #196](https://github.com/Annihilatexv/Ntream/actions/runs/51834056559) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.0`（ID `17866847486`），ZIP SHA-256 `a5ec4356ee19c660648ad2dad55353157c2fdd7812797479f7db9cf165460098`，NRO 4,044,252 字节，SHA-256 `3677cd4666abac4da120bfb0839696552bc1f9dcc479804d277b689d5ad60929`，内嵌 `Ntream/0.2.0`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.0.nro`。待真机截图验收。

## v0.1.16 详情画廊不变形裁切

- 新增 SearchUi::coverCropped（居中裁切、带圆角、clip 裁剪），详情页 drawImage 用于封面大图（300×160）与截图缩略图（272×156）替换原 coverRounded；看板卡片 coverRounded 保持拉伸填满（用户此前接受）。
- 版本号同步 0.1.16。

## v0.1.15 侧栏收窄与封面拉长

- theme.hpp：sidebarWidth 200→170（contentX=182、contentW=1062）。
- drawSidebar 元素按 170 重排：头部 x=66 宽 96、导航轨道 8..162（宽 154）、图标 x=20、文字 x=52 宽 112、退出卡片 8..162、hintRow x=14。
- 看板：kBrowseGap 6→4、kBrowseSidePad 2→0（封面全宽贴边）、cellW=(1062-16)/5=209、coverW=cellW 全宽、coverH=cellH-30（纵向拉长至 123px，label 135..151 在 cellH 153 内）。
- 版本号同步 0.1.15。

构建与部署：提交 `4e7e665`，[Actions #194](https://github.com/Annihilatexv/Ntream/actions/runs/51828090335) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.15`（ID `17864843936`），ZIP SHA-256 `48ec524f402de6bfcb2cef2156ac60a0da3d78008cce67f4cfd79fa7a064bb86`，NRO 4,044,252 字节，SHA-256 `7072d422d33bc907c2c3f248a22b5e59b9937dd39e7762a3126118c3ee8213a2`，内嵌 `Ntream/0.1.15`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.15.nro`。待真机验收。

## v0.1.14 封面横向加宽

- applySidebarLayout contentX = sidebarWidth+14 → +12（contentX=212、contentW=1032）。
- kBrowseGap 10→6、kBrowseSidePad 4→2：cellW=(1032-4-24)/5=200（+7px）、coverW=cellW-2；网格右缘 1238。
- 版本号同步 0.1.14。

构建与部署：提交 `e043009`，[Actions #193](https://github.com/Annihilatexv/Ntream/actions/runs/51821576481) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.14`（ID `17862870866`），ZIP SHA-256 `988cdc62fb2fb21d188ac907104f5aa96b6bf9fc4e6ed15aa954ed4e33035471`，NRO 4,044,252 字节，SHA-256 `5feb575981207f4fa0562edfe63c2866063656b455b29fffd78df5095294d618`，内嵌 `Ntream/0.1.14`。首次部署因应用运行占用失败，用户退出后重试成功；已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.14.nro`。待真机验收。

## v0.1.13 封面纵向拉伸铺满

- 用户澄清需求：不是要 4 列，也不是拒绝变形，而是希望封面盒纵向拉伸更长、页面两边边距更窄。回退 kBrowseColumns=4→5、gap 12→10、sidePad 保持 4；coverRounded 恢复拉伸填满；coverW=cellW-4、coverH=cellH-26（封面几乎占满整卡，标题紧贴下缘）。
- 版本号同步 0.1.13。

构建与部署：提交 `d570ee6`，[Actions #192](https://github.com/Annihilatexv/Ntream/actions/runs/51818518432) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.13`（ID `17861557150`），ZIP SHA-256 `a191c029646483f35cc2549f11df3f2330bbcb7bee313baa768f8ae618e41fde`，NRO 4,044,252 字节，SHA-256 `e1b9697cca23cd7d9037301e695cec794cf3dd472f3a616a4f01aaf06ce26ec7`，内嵌 `Ntream/0.1.13`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.13.nro`。待真机验收。

## v0.1.12 看板大封面与不变形裁切

- kBrowseColumns 5→4（每页 16），kBrowseGap 10→12，kBrowseSidePad 8→4：cellW=(1016-8-36)/4=243。
- coverRounded 核心修改：原实现 sx=dx*coverW/width 拉伸填满导致竖版封面纵向压扁；改为按盒子宽高比在源图上居中取 cropW/cropH 后缩放采样（srcAR>boxAR 裁宽，否则裁高），详情页与搜索页共用。
- 版本号同步 0.1.12。

构建与部署：提交 `2e74bd0`，[Actions #191](https://github.com/Annihilatexv/Ntream/actions/runs/51815415346) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.12`（ID `17860450341`），ZIP SHA-256 `76be33d4b47078798eb0163a8af53e716c8275330b41a7d4d3f39dbd51b3525f`，NRO 4,044,252 字节，SHA-256 `d01c22f2155e384aa29935449d54e26464b028aad5134cd0f3fa0dd349adaaa3`，内嵌 `Ntream/0.1.12`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.12.nro`。待真机验收。

## v0.1.11 侧栏适配与网盘底部信息栏

- drawSidebar 元素按 200px 宽重排：头部 Ntream/版本 x=78 宽 112；导航轨道 10..190（宽 180）、图标 x=24、文字 x=56 宽 130；退出卡片 10..190；折叠态 logo x=11、轨道 6..62、图标 x=19（rail 68）。
- cloud_ui 底部信息栏（y648..704）：job/错误时显示 notice，空闲显示「已选 N 项 · 本页 M 项」+ 右侧按键提示；notice 空闲文案（远程目录已同步等）不再单独显示。
- 看板 coverH cellH-42→cellH-34（+8px）。
- 版本号同步 0.1.11。

构建与部署：提交 `c2613d0`，[Actions #190](https://github.com/Annihilatexv/Ntream/actions/runs/51807752229) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.11`（ID `17857006981`），ZIP SHA-256 `68f5486e5dbfe16b98a6e3363d027ee521194bb14a1a5e2c5c94484261cd50a0`，NRO 4,044,252 字节，SHA-256 `d34c279e47222314f6305b9d99a444a74c3efe80320c7ab4d3ff8c1e1c9a9b94`，内嵌 `Ntream/0.1.11`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.11.nro`。待真机验收。

## v0.1.10 对比度与间距修复

- 依据真机相册截图诊断：浅色模式主题图标色(110,130,230)与胶囊底色同色系导致不可见，浅色模式图标改为深靛蓝 RGBA(72,92,208)；download_ui 同步。
- applySidebarLayout contentX = sidebarWidth+28 → +14（展开 214、折叠 82），看板贴近侧栏。
- 版本号同步 0.1.10。

构建与部署：提交 `4ec8190`，[Actions #189](https://github.com/Annihilatexv/Ntream/actions/runs/51805026599) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.10`（ID `17856217813`），ZIP SHA-256 `54841d39d446c32d4db151262e63188c600f1c1e69216b6e153cf5ada493d88a`，NRO 4,040,156 字节，SHA-256 `192f43c39a09425a5272291369e7092ecbd96cb79ad9726b90d47b456c64b399`，内嵌 `Ntream/0.1.10`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.10.nro`。诊断依据：用户 Switch 相册截图（album_sd:/2026/12/25）经 FTP 取回分析。待真机验收。

## v0.1.09 侧栏收窄与提示纵向化

- theme.hpp：展开 sidebarWidth 218→200、contentX 246→228、contentW 998→1016；折叠 rail 76→68。
- 看板 kBrowseSidePad 14→8。
- drawSidebar 提示块改为纵向一行一条（移除 labelHalfWidths 配对逻辑），hintY=max(430,652-hintCount*36)。
- 主题切换覆盖层绘制前 ui.resetClip()，修复 icon 被活动裁剪区（详情页 clipVertical 等）裁掉不可见的问题。
- 版本号同步 0.1.09。

构建与部署：提交 `5586df4`，[Actions #188](https://github.com/Annihilatexv/Ntream/actions/runs/51801527176) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.09`（ID `17854726483`），ZIP SHA-256 `265e006c538d3de4d9a52f8f5ac439ab9250be45826339190f9a227e665dc859`，NRO 4,040,156 字节，SHA-256 `c72c4efe1514be950bd02862b01877630cf845cc2e0d7bf147c7375b88a28874`，内嵌 `Ntream/0.1.09`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.09.nro`。待真机验收。

## v0.1.08 点按/滑动识别与主题图标绘制

- 网盘点按/滑动识别：主循环 open() 块内新增 releasedTap = 手指释放 && !cloudTouch.dragged（滑动阈值 10px），tap 坐标用按下时 startY/startX；downloads.input 的 touched 参数只在 releasedTap 帧为 true——滑动中不再触发 touchTap 误进目录；绘制条件加入 releasedTap。
- 深浅色切换图标移到帧末覆盖绘制（ui.end() 之前），筛选弹窗等不再覆盖；输入区 y10-78 不变。
- 版本号同步 0.1.08。

构建与部署：提交 `bed9ca4`，[Actions #187](https://github.com/Annihilatexv/Ntream/actions/runs/51795741390) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.08`（ID `17853035224`），ZIP SHA-256 `cc48ece780adb5f244119242f245888531455377f61588ca040fe430829c5d67`，NRO 4,044,252 字节，SHA-256 `f04e5955764aca685b7e2c223be0f890bae723c49b5bf18a0a57eb2222aa6c88`，内嵌 `Ntream/0.1.08`。已部署至 `192.168.1.171:5000`（首次因应用占用失败，用户退出后成功；FTP 上传偶发需清理残留 .new 重试），上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.08.nro`。待真机验收。

## v0.1.07 滚动方向触屏化

- main.cpp 网盘拖拽调用取反：cloudScrollDrag(-dyBefore)。手指上滑 dy<0 → scrollY 增加 → 内容上移；下拉在 scrollY=0 边缘触发上一页。
- 版本号同步 0.1.07。

构建与部署：提交 `ede27c6`，[Actions #186](https://github.com/Annihilatexv/Ntream/actions/runs/51793824128) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.07`（ZIP SHA-256 `10c48f6d05b33834dd52880285de194cf7a101311a0a3ae7b0d11aa360d4b390`），NRO 4,044,252 字节，SHA-256 `f7d8cd1f2bc0b8d72b32822ba709e49c7ff7c4d45fc9d36f4685a09f95450848`，内嵌 `Ntream/0.1.07`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.07.nro`。待真机验收。

## v0.1.06 网盘网页式滚动与任务入口修复

- CloudBrowser 新增 scrollY 连续滚动：scrollDrag(dy) 累计滚动并 clamp 到 [0, 项数*66-7*66]，到边缘自动翻页（向下加载下一页/向上回上一页）；渲染 base=scrollY/RowPitch，行 y=184+i*RowPitch-scrollY 并按 170..640 裁剪；触控命中 (y-184+scrollY)/RowPitch；高亮 clamp 在可见窗口；request() 重置 scrollY。
- main.cpp 网盘拖拽改传原始 dy（cloudScrollDrag），不再按行量化。
- 下载任务入口修复根因：downloads.input() 残留 4-tab 时代侧栏分区（y140-258 关闭、272-324 切网盘、338-390 切任务），与 3-tab 新布局错位——点「下载任务」(264-320) 命中「切到网盘」。已更新为 y136-199 关闭 / 200-263 网盘 / 264-327 任务。
- 版本号同步 0.1.06。

构建与部署：提交 `b24524e`（首推 07ed94d 两轮类型错误：const moved 缺 auto、clamp/min 的 size_t 混用，均已修复），[Actions #185](https://github.com/Annihilatexv/Ntream/actions/runs/51791690292) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.06`（ID `17851635029`），ZIP SHA-256 `65a8d513c481ca87e083df57ab8312aaca5ad51083dc926677af0068ca98b0ed`，NRO 4,044,252 字节，SHA-256 `2aabf4968ddb4f8fe08e7d3bc606017da6ed43e3b10985a508f8c3aa4b29cc78`，内嵌 `Ntream/0.1.06`。已部署至 `192.168.1.171:5000`（FTP 偶发 PASV 失败，重试成功），上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.06.nro`。待真机验收。

## v0.1.05 筛选弹窗位置与截图细节

- 图标重生成改用 @resvg/resvg-js（官方 SVG 光栅化，路径渲染质量远超手写扫描线）：192px 渲染 alpha 降采样至 24×24，24 个图标全量重生成；sun/moon/power 形状正确（此前手写扫描线的圆弧采样导致太阳射线错乱）。
- 筛选弹窗：filterX=min(444, 筛选胶囊中心-半宽)、filterY=68（紧贴顶栏筛选胶囊下方）。
- 截图板块：galleryBlockH 30→36（标题与箱体间距对齐游戏介绍 36px）；序号「n / N」移入箱体内部右上角（x+w-78, y+44）；缩略图/焦点框/箭头整体 +6px 下移（y+43/45/112）。
- 版本号同步 0.1.05。

构建与部署：提交 `e562c5b`，[Actions #184](https://github.com/Annihilatexv/Ntream/actions/runs/51788504246) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.05`（ID `17849093745`），ZIP SHA-256 `091b5a3a1c5da0a015deba0feab6d67fb6d872d689c0c9e53ac6b7222c1bab64`，NRO 4,044,252 字节，SHA-256 `d8a9d6fc887587254ef3b906739fa7df0effa277e08fe065ff132f163ff3d659`，内嵌 `Ntream/0.1.05`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.05.nro`。待真机验收。

## v0.1.04 触屏滑动与布局优化

- kTouchThreshold 26→10（shareTouch/cloudTouch 共用），网盘目录滑动起手更灵敏。
- 侧边栏：折叠 rail 64→76px（theme.hpp sidebarRailWidth），折叠态 logo 46×46、导航图标 30px（x=23）、轨道 60px；展开态导航图标 24→28px（x=25,y+12）。
- 看板：新增 browseGridX()=contentX+14，kBrowseSidePad=14，browseCellW 扣除两侧内边距；网格绘制与触控命中均按 browseGridX 计算。
- 版本号同步 0.1.04。

## v0.1.03 图标源全面更换与截图居中

- icons.hpp 由官方 Phosphor SVG 重新生成：gen 管线（/tmp/gen_icons2.js，node + npm @phosphor-icons/core）下载/读取 fill/regular SVG → parsePath（M/L/C/Q/S/A/Z，圆弧标准端点→圆心采样 16 段，修复了最初的 fy 映射错误 (y+0.5)/SS*256 → (y+0.5)*256/size）→ 4x 超采样扫描线 nonzero 填充 → 降采样为 24×24 十六进制画。24 个图标全量替换；phosphor 包临时装在 C:/Users/Jambo/AppData/Local/Temp/phosphor。
- 新增 power 图标（Phosphor power-fill），ui.cpp icon() switch 加 case 23；侧边栏退出按钮 icon kind 3（downloadsimple）→ 23（power），修复「退出图标和下载一样」的问题。
- 主题切换 moon/sun 图标由 Phosphor 矢量重生成，深色模式月亮形状正确。
- 截图板块：stripW=3*272+20=836，startX=x+(w-836)/2 居中；左右箭头 icon y+106（面板 y+30..204 垂直居中），左 x+18、右 x+w-40。
- 版本号同步 0.1.03。

构建与部署：提交 `1b16194`，[Actions #182](https://github.com/Annihilatexv/Ntream/actions/runs/51784405092) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.03`（ID `17848395946`），ZIP SHA-256 `2d9ada0055a66e49a81cf5d7823685fa23ca0d12bcb811eae113fa7fc8db0493`，NRO 4,044,252 字节，SHA-256 `52f9fec7321e6d578f3b52d6e8f0f5aa64099c547112963909d390362e3e244d`，内嵌 `Ntream/0.1.03`。已部署至 `192.168.1.171:5000`（首次失败因残留 .new，清理后成功），上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.03.nro`。待真机验收。

## v0.1.02 图标修复与顶栏避让

- icons.hpp 中 magnifyingglass 原画只剩 6×6 残片（16..21 行列的对角线小段），重绘为 24×24：圆环（中心 9.5,9.5 半径 6.8，亮/次双描边）+ 7 格斜向手柄；gamecontroller 重绘：机身 3..20×4..14 带暗色轮廓（11），十字键（8）+ 四枚按键（9/13），双握把向下收窄（15..19 行）。
- 顶栏：页码胶囊右缘 1244→1170、筛选随动，避开右上主题圆形胶囊（1186..1236）；页码跳页弹窗 px 1024→1010 对齐。
- 过程事故：正则重建 icons.hpp 时一度弄丢两条声明并留下孤儿字符串，已按名重插并全量语法检查（23 个图标全部 24×24、ui.cpp 编译 0 错误）。
- 版本号同步 0.1.02。

构建与部署：提交 `e600001`，[Actions #181](https://github.com/Annihilatexv/Ntream/actions/runs/51777615475) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.02`（ID `17845127178`），ZIP SHA-256 `d4464265bff0022fa2b63304feeaf7731eaf3de6d5d728975482a3131cbe9772`，NRO 4,044,252 字节，SHA-256 `b6b7db26468dc5b606f858af0d24169f4e338f2d944edfe0042707f52a7f5a96`，内嵌 `Ntream/0.1.02`。首次部署因应用运行中 Ntream.nro 被锁（Device or resource busy）失败，用户退出应用后重试成功；已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.02.nro`。待真机验收。

## v0.1.01 顶栏胶囊自适应与页码精简

- 游戏源胶囊改为动态宽度：选中 196px（完整名称），未选中 92px，间距 8px，逐个累计排布（不再固定 pitch），天然无重叠；触控按同一累计宽度映射命中，绘制与热区一致。
- 页码胶囊 176→150px，文案「第 X 页 / M」，M=max(page,pageJumpMax)（已知最远页，跳页列表会扩展它）；搜索/筛选胶囊 104→96px。
- 版本号同步 0.1.01。

## v0.1.00 顶栏单行化与彩色主题图标

- 顶栏单行：删除筛选行与「自定义来源」提示；筛选合并为单胶囊（openFilter(0)，弹窗内 tab 切组，L/R 也可切）；页码胶囊右移。布局常量：pageW=176 页码右缘锚定 1244（pageX=1068），筛选 W=104（954..1058），游戏源胶囊 pitch=min(246,(筛选左侧-内容左)/n)、宽=pitch-12，搜索胶囊在源胶囊之后 +4（W=104）。
- 触控：顶栏分支重写为按 pitch 槽位判定源胶囊，随后依次命中 搜索（=Minus 软键盘）/筛选（openFilter(0) 并收起页码弹窗）/页码（toggle pageJumpOpen）；删除原筛选行与旧页码位置的触控分支。
- 页码跳页弹窗位置不变（browseFilterY()=72 仍在顶栏下方）。
- 主题图标：圆形胶囊 roundRect 50x50 r=25，底色为图标色的 36/255 半透明；图标色 太阳 RGBA(255,205,80)，月亮 深色 RGBA(170,190,255)/浅色 RGBA(110,130,230)（main.cpp 与 download_ui.hpp 同步）。
- 版本号同步 0.1.00。

风险与未确认项：筛选弹窗（filterY=246）从顶部胶囊打开距离较远，观感需真机确认；源胶囊在 4 个源时压缩到 pitch≈174，文字宽度 150 需确认不截断。

构建与部署：提交 `fb76f9e`，[Actions #180](https://github.com/Annihilatexv/Ntream/actions/runs/51773678130) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.01`（ZIP SHA-256 `90377ffd119b18176970a71e83b69b722669b0736bd41e5bfac6db5b183059c1`），NRO 4,044,252 字节，SHA-256 `12b06855ca4164e3b439fb59322403d2bdd478d869e3018d3944fcaf7437da8f`，内嵌 `Ntream/0.1.01`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.01.nro`。待真机验收。

构建与部署：提交 `67993bc`（首推 173f007 因 std::min(int, size_t) 类型不匹配构建失败，已显式 cast），[Actions #179](https://github.com/Annihilatexv/Ntream/actions/runs/51769670864) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.1.00`（ID `17842326374`），ZIP SHA-256 `43e185208ab41038202a668400091d460e63dbb2c4d7026d3254e61a30609622`，NRO 4,044,252 字节，SHA-256 `9602f310c04cbf61c505f87d702bbc8f74cf128692e6fccc3ac91d63f2f37588`，内嵌 `Ntream/0.1.00`。部署时设备锁屏导致一次超时（用户解锁后重试成功，遇 DELE 清理残留 .new）；已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.1.00.nro`。待真机验收。

## v0.0.99 页码跳页与触控修复

- 搜索按钮触控修复：旧判定 off∈[234,360) 指向槽 0/1 间隙，永远命中不了位于 slot=sources.size() 的搜索胶囊；改为 slot==sources.size() && off<120 命中。
- 页码跳页：pageJumpOpen/pageJumpTop/pageJumpMax 状态；点页码胶囊（1032..1244 @ browseFilterY）打开弹窗，弹窗 px=1024 pw=220 rows=8，列表范围 1..max(page+5, 已知 max)，打开时 top=page-3（下限 1）；点行内页码跳转 requestReload 并收起；弹窗头尾条带为滚动区（每次 ±8 页）；打开筛选器/点击网格时自动收起。页码胶囊加 themedIcon caret 提示可点，打开时 focus 底色。
- 移除 drawSidebar 中孤立的折叠 chevron 图标（kind 14 @ 20,390）。
- 版本号同步 0.0.99。

风险与未确认项：弹窗打开时点击其他区域（网格外空白）不会自动收起，需观察是否困扰；跳页范围只到 page+5，无法跳到未知的更远页（源没有总页数 API）。

构建与部署：提交 `f06bcb3`，[Actions #177](https://github.com/Annihilatexv/Ntream/actions/runs/51767037920) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.0.99`（ID `17841800837`），ZIP SHA-256 `9c00585d1081a572cbae31d1363884d50f44e2ca9b24b975467b612400851d31`，NRO 4,044,252 字节，SHA-256 `4142c12259ad752928864bad74b88cefa6e56f38b2182480fa2302651e3d0fc8`，内嵌 `Ntream/0.0.99`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.99.nro`。待真机验收。

## v0.0.98 详情页底部空间与滑条

- 详情内容区 top=110/bottom=712（原 650），可视高度 +62px；触摸滚动判定（detailTouchY<712）与截图区可见性裁剪（detailScroll+712）同步。
- 滚动条：x=1236 宽 8px（原 1240/4px），右对齐内容右缘 1244；滑块 roundRect 圆角 4。
- 版本号同步 0.0.98。

风险与未确认项：无新增交互面；需真机确认介绍文字最后一行与屏幕底部留白观感。

构建与部署：提交 `5c54172`，[Actions #176](https://github.com/Annihilatexv/Ntream/actions/runs/51766198074) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.0.98`（ZIP SHA-256 `cc3be179231ad287d1fe9dd479db07dfd8ca768090473c1e412375d6a20e714b`），NRO 4,044,252 字节，SHA-256 `229ecfa649434da27ed1e08215fe9db4cbd6942dbe4249c4d34ead1be3935350`，内嵌 `Ntream/0.0.98`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.98.nro`。待真机验收。

## v0.0.97 侧边栏折叠与界面微调

- theme.hpp：sidebarWidth/contentX/contentW 从 constexpr 改为 runtime inline int，新增 applySidebarLayout(bool collapsed)（折叠 rail 宽 64、contentX=86、contentRight 固定 1244）；全部调用点已用 contentX/contentW 引用，网盘/下载页自动适配。
- drawSidebar：collapsed 分支仅绘制 logo 块与三个导航图标（居中 48px 轨道），隐藏文字/提示/退出卡片；展开态新增导航下方折叠 chevron 图标（kind 14）。提示块按 plan 预计算配对行数后 hintY=max(430,652-rows*36) 自适应贴近退出卡片。
- 搜索按钮 40×40→120×40（图标+「搜索」文字），触控区 off 234..360；内容区触控上界改为 contentX+1104 动态。
- 详情顶栏单行：title filename 宽 620、detailSubtitle 从 contentX+640 起接排。
- 主题切换图标去卡片底、颜色 gold→textTertiary，网盘/下载页同步。
- 折叠触发：StickL 按键（非下载/详情/筛选弹层时）或点侧边栏头部（y24-78）。
- 版本号同步 0.0.97。

风险与未确认项：折叠态下筛选/页码胶囊与网格是否溢出需真机确认；折叠触发触控区与导航行触控（y136-330）相邻，误触需观察。

构建与部署：提交 `62669dd`，[Actions #175](https://github.com/Annihilatexv/Ntream/actions/runs/51765054503) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.0.97`（ID `17840406647`），ZIP SHA-256 `0f134727fdbd239909673240ac4d80ea6db680bcf7ccec8838712b0e5a37b551`，NRO 4,044,252 字节，SHA-256 `e73b89806cbecfb2e815f45ba10f6e62076169e690cb5f0821177183e0da31db`，内嵌 `Ntream/0.0.97`。部署前已用主机 harness（stub framebuffer/FreeType）验证展开/折叠/空提示共 5 种 drawSidebar 组合无崩溃。已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.97.nro`。全部改动待真机验收。

## v0.0.96 搜索并入内容区与提示重排

- 重叠根因：v0.0.95 绘制侧改 pitch 217（旧值残留），触控侧 246、胶囊宽 234，相邻胶囊重叠 17px。统一为 pitch 246、行距 48，browseFilterY 行高同步 48+8。
- 聚合搜索去页面化：ui.cpp 侧边栏 labels 改为 3 项（游戏源/我的网盘/下载任务，icon kinds 0/2/3）；main.cpp 的 activeSidebar 恒为 0；download_ui 调用改为 cloudPage?1:2。内容区来源胶囊行尾新增 40×40 搜索图标按钮（themedIcon kind 1），点击等同 Minus 打开软键盘；胶囊与搜索按钮在浏览/搜索两种模式都绘制。搜索模式下筛选行显示「聚合搜索 · query · 各来源状态」胶囊，browseGridTop 与浏览统一。触控：侧边栏 y136-330 按 tab 映射（tab1=show(false) 云盘、tab2=show(true) 任务，均置 dirty）；内容区胶囊命中先于搜索按钮（off 234-274 且 row0 为搜索按钮）。StickR 仍打开网盘页。
- 提示两两排布：hintRow 返回宽度；drawSidebar 按 label 半角宽度估计（CJK 计 2）≤10 时同行排两项（列宽 (sidebarWidth-28)/2），否则独占一行；提示文案缩短（打开详情→详情、切换来源→切源/来源、安装记录→安装等）。
- 版本号同步 0.0.96。

风险与未确认项：搜索按钮位置假设来源数 ≤4（超过 4 个时按钮在第二行行尾，需真机确认）；搜索模式 L/R 翻页仍保留但提示未列。

构建与部署：提交 `c815771`（首推 d797f8f 因 hintRow 早退 return 无返回值构建失败，改为 return x），[Actions #173](https://github.com/Annihilatexv/Ntream/actions/runs/51757303329) `build` 与 `host-tests` 均 success（#172 run 51756758937 构建失败仅涉及该 return）。产物 `Ntream-v0.0.96`（ID `17837017434`），ZIP SHA-256 `934008997cd59f2f508de4a642666b540e47174a96cf321ebb1853d0b0298ff8`，NRO 4,040,156 字节，SHA-256 `f820c7646a3478d529cbbc02389d66342cadafd698af35a9c1b5a43f694bea41`，内嵌 `Ntream/0.0.96`。已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.96.nro`。胶囊间距、搜索按钮、提示两两排布待真机验收。

**黑屏事故与修复**：v0.0.96 首次部署后真机启动即黑屏卡死（无崩溃报告，creport 只有 hbloader User Break）。根因：hintRow 从 void 改为 int 时函数尾部缺少 return pen，非 void 函数落尾是未定义行为——主机复现环境（stub framebuffer/FreeType + gdb）确认 hintRow 尾部触发 ud2（编译器 unreachable 陷阱），Switch 上表现为启动即挂死。修复：补回 return pen 并让 label 宽度改用 labelWidth 精确测量。修复已用主机 harness 验证全部 5 种提示组合（浏览/搜索/详情两套/空）绘制正常。提交 3a30caa，Actions #174（run 51761607969）build+host-tests 均 success，产物 NRO SHA-256 17497c3538c31d4d711761ac20c5432b4aa5bea051aa9acce0d8a085c55e7f69，已部署真机（备份 Ntream-before-v0.0.96-fix.nro），待真机复测。黑屏旧版保留为 Ntream-v0.0.96-black.nro。

## v0.0.95 按键帽图标与看板放大

用户反馈三项：侧边栏按键提示希望用图形按键（X/Y/ZL/ZR/L/R 等）；详情页资源行的「转存」「详情」标签错位；「极速云盘下载」前有显示异常图标（emoji 缺字形绘制为 .notdef 方块）。另外侧边栏偏宽、看板希望更大。

修复（app/source/ui.cpp、ui.hpp、theme.hpp、main.cpp、cloud_ui.hpp）：

- SearchUi::hintRow 新增：解析提示串前缀按钮 token（L/R、ZL/ZR、←/→、↑/↓、单键 X/Y/A/B/L/R/ZL/ZR、-、+），绘制 22px（ZL/ZR 26px）圆角键帽 + 键帽内 13px 居中文字，后接 15px 标签；drawSidebar 的 hints 渲染全部走 hintRow，位于导航下方 y=402 起、行距 36、最多 7 行，底部保留「+ 退出」卡片（含 + 键帽）。
- 资源行标签：转存/详情统一为右侧 rx+rw-92 宽 80 高 30 胶囊，文字 x=rx+rw-100 右对齐（8px 内边距）；转存 accent 背景 + mint 字，详情 card 背景 + muted 字。
- emoji 修复在 layoutText：无字体命中该码位且属于符号/emoji 区段（U+2000 以上，排除弯引号 2018-201F、CJK 2E80-9FFF/3400-4DBF/F900-FAFF/3000-30FF/FF00-FFEF）时跳过，不画替用方块。
- 侧边栏 sidebarWidth 246→218（theme.hpp），contentX 274→246、contentW 970→998；main.cpp/download_ui.hpp/cloud_ui.hpp 中内容区原点坐标全部改为 contentX/contentW 引用；来源胶囊 4 列 pitch 217→246（宽 205→234），筛选按钮 pitch 372→330（宽 360→318），页码胶囊 x 1024→1032，详情面板 x=contentX+6 w=contentW-12，详情滚动条 1254→1240，触控边界同步更新。
- 版本号同步 0.0.95。

风险与未确认项：键帽内 ←→↑↓ 与 L/R 等字母依赖 Switch 共享字体（Nintendo 字体含箭头，未在本机验证）；内容区右缘固定坐标（如 1244、1032）为手工推算，真机需确认无溢出。

构建与部署：提交 `d211392`，[Actions #171](https://github.com/Annihilatexv/Ntream/actions/runs/51751318290) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.0.95`（ID `17833973978`），ZIP SHA-256 `f2c07a85f6eb03be3c395c9605387da71e31c821ca1927502ad8b5e10a4d9b1b`，NRO 4,040,156 字节，SHA-256 `3ed1aa24a3ef72beae0b3447493281ea0276aed63e3c5d69c0c786978a8712a0`，内嵌 `Ntream/0.0.95`。已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.95.nro`。键帽图形、资源行对齐、emoji 修复与看板放大待真机验收。

## v0.0.94 看板精简与侧边栏按键提示

看板页底部信息行（「本页共 N 项 · 5×4 看板 · 本地 x/y」）删除：条目数并入右上角已有「第 N 页」胶囊（「第 N 页 · M 项」），本地换页提示保留在按键提示中。浏览页、详情页、搜索页、下载管理、我的网盘的底部按键提示条全部删除，按键提示改为侧边栏导航下方的分区（y=446 起，最多 6 行 15px 文字），按状态切换：浏览（L/R 翻页等 6 条）、聚合搜索（5 条）、详情（转存/普通两套）、网盘（登录后 6 条/未登录 4 条）、下载任务（6 条）。

底部条释放后看板网格 kBrowseBottom 由 648 延至 712，行高增加约 16px，封面显示更大。drawSidebar 新增 hints/hintCount 参数（默认空保持兼容）。版本号同步 0.0.94。

构建与部署：提交 `236a2e5`（首推 8c46f05 因访问 CloudBrowser 私有成员 connected 构建失败，改为公开的 connectedSession()），[Actions #170](https://github.com/Annihilatexv/Ntream/actions/runs/51740942484) `build` 与 `host-tests` 均 success（#169 run 51740568837 构建失败仅涉及该访问权限，host-tests 本身 success）。产物 `Ntream-v0.0.94`（ID `17831120986`），ZIP SHA-256 `6e584cb3b4a3ef8d7631b017e0bba10d437e42c2a8d8ab52face194780e000d9`，NRO 4,036,060 字节，SHA-256 `146fda0ea2200f85c3c074f09e7e99253ee6bb419269b483479191def4aa1a20`，内嵌 `Ntream/0.0.94`。已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.0.94.nro`。看板精简、侧边栏按键提示与封面放大待真机验收。

## v0.0.93 分享大小、下载分组层级与看板布局

- 分享转存列表新增文件大小列。
- 下载管理页游戏分组改为常驻组头：A 键直接在组头原位展开/折叠，子任务以缩进卡片和连接线显示，子任务 A 再打开操作菜单；删除/重试等单文件操作不再依赖展开进入二级页面。
- 游戏源看板改为 5×4 自适应网格，单页完整显示最多 20 项，移除内部分组造成的二次上下翻动；搜索聚合超过 20 项时使用 ZL/ZR 本地换页。
- 版本号同步 0.0.93。

构建与部署：提交 `1beb03fa1a41ad1e0da4ca094d8967e6053b2138`，[Actions #167](https://github.com/Annihilatexv/Ntream/actions/runs/51737307924) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.0.93`（ID `17830185674`），ZIP SHA-256 `aa93cb2b816a6c476f5b7a2ef13f99438a0ed8455ae49ff9fc81c2b56697b302`，NRO 4,036,060 字节，SHA-256 `8a5c3fa02bf713a9ca268ff35e364cd629ba8f01a2e5ad2e04ab954b617975ae`，内嵌 `Ntream/0.0.93`。已部署至 `192.168.1.171:5000` 的 `SD:/switch/Ntream/Ntream.nro`，回读与 CI NRO 逐字节一致；旧版备份为 `Ntream-before-v0.0.93.nro`，并保留滚动回滚文件 `Ntream-v0.0.92-rollback-cbded5d780687479c34bc2b2043b4152f2033048e1f51c39933d3903d40c648a.nro`。真机界面交互仍待重启后验收。

## v0.2.7 封面右侧整合游戏资源，截图支持循环拖动、点按全屏和等比显示。截图单独解码至最高 1280×720，实际清晰度取决于来源。

截图不读写封面缩略图缓存，预取前后各两张。main d3f0b3c Actions #239 (51868167291) build + host-tests success. ZIP 17881115197 SHA-256 verified. 待真机验证。

## v0.2.8 详情页精简

v0.2.8 详情页标题栏贴顶，长标题优先换行，超长末行滚动显示。移除来源名称、资源标题和识别数量，资源列表垂直居中。保留版本、日期和加载异常提示。main 187f889，Actions #240 (51909833598) build 与 host-tests 通过。产物 17897162397 下载后 NRO SHA-256 与清单一致，未部署，待真机验证。

## v0.2.9 分享列表

v0.2.9 分享文件和保存目录列表按字宽换行，按实际行高分页，选中和未选中均显示完整名称。main a7e4b34，Actions #241 (51917479016) build 和 host-tests 通过，新增换行分页测试本地及 CI 均通过。产物 17900073417 下载后 NRO SHA-256 与清单一致，未部署，待真机验证。

## v0.2.10 详情页

v0.2.10 详情页贴顶横幅按标题行数增高，来源与资源数量合并为一行，截图底部显示序号。main 8194d97，Actions #242 (51918833229) build 和 host-tests 通过。产物 17900772443 的 ZIP 及 NRO SHA-256 均已校验。已部署至 192.168.1.171 的 SD:/switch/Ntream/Ntream.nro，回读 SHA-256 与 CI NRO 一致。旧版备份 Ntream-before-v0.2.10.nro 回读 SHA-256 为 e7e848e04be1d10bc30c952e5db005dbb873374f36b4192d72fb7d658111aaba。待重启后真机界面验收。

## v0.2.11

v0.2.11 全屏预览隐藏主题按钮，封面优先加载当前页并预取下一屏，详情背景平滑缩放。点击页码或同时按 L+R 打开滚轮，上下选择、A 确认、B 返回。

v0.2.11 已从 main ce4ab3c 的 Actions #243 (51924933898) 部署，build 和 host-tests 均成功。NRO 回读 SHA-256 cab6c38d6f041f43bdbeed576ffd78849dd54802ecad6e6c834b4f01fcf7a78c，原 v0.2.10 备份 Ntream-before-v0.2.11-51924933898.nro。Windows 计划任务 Ntream Deploy Successful Build 每五分钟检查新构建。真机 UI 待重新打开确认。

## v0.2.13 收藏、侧边栏与按键提示

- 新增 app/source/favorites.hpp：以 pageUrl 行格式持久化到 favorites.txt（load/save/has/toggle，上限 500，不含凭据）。
- main.cpp：favoriteUrls/favoritesOnly 状态；recompute 中 favoritesOnly 过滤 games；顶栏筛选前新增「收藏」胶囊（icon 15 star）与触控；详情页 L- 切换收藏（L 与 R 同时按下时保留切源）；侧边栏触控 y132..320 / tab=(y-132)/56 修复错位。
- ui.cpp hintRow：L+R 与 L- 的 + / - 画在 L/R 方框外侧（pen+=14），browseHints 增补「L-  收藏」。
- 版本号同步 0.2.13。

构建与部署：提交 `8a7f6d9`（首推 4c91aaa 因 gold 未加 theme 命名空间失败），[Actions #246](https://github.com/Annihilatexv/Ntream/actions/runs/51932126806) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.13`（ID `17906276040`），ZIP SHA-256 `1847f6bc5c1fa5c296da070dcc9a3050945f9323e8369967951ba378beb4613a`，NRO 4,060,636 字节，SHA-256 `3085610f0fb67cc4038221167127921d091d0db044fcacd54834ab19faba4d4a`，内嵌 `Ntream/0.2.13`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.13.nro`。待真机验收。

## v0.2.12

v0.2.12 翻页滚轮仅移动数字，组合键提示分行。翻页请求期间保留上一页卡片，收到新列表后替换。

main 4b976ad，Actions #244 (51928900502) build 与 host-tests 均成功，产物 17903823895 已下载，ZIP 与 NRO 校验通过。部署时暂存文件回读成功，FTP 重命名旧版返回 553 Device or resource busy，正式安装文件回读仍为 v0.2.11。

## v0.2.21 左摇杆切换诊断

- 用户反馈按左摇杆不能循环切换侧栏。经静态审查 StickL 检测/switchSidebarTab/绘制门控均正确，无法定位，故加诊断日志实证：buttons.log（"w" 覆盖，记录最近非零按键帧的 buttons 值 + stickL/minus 标志）、switchtab.log（"a" 追加，记录每次 switchSidebarTab 的 from→to）。
- 删除主触控链 else-if 中旧侧栏触摸残留（原 y132..320 分支直接 show/hide 但不更新 sidebarTab，是 v0.2.18 之前 sidebarNavTap 的遗留死代码）。
- 版本号同步 0.2.21。

构建与部署：提交 `4132b50`，[Actions #258](https://github.com/Annihilatexv/Ntream/actions/runs/51990867540) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.21`（ID `17929155114`），NRO 4,093,404 字节，SHA-256 `e55bf41f6a832399a64155f59bafe905c42f2ee997b1921db2328ba3ae62978e`，内嵌 `Ntream/0.2.21`。部署时 Switch 锁屏离线（connect ETIMEDOUT/ping 100% 丢包），待解锁后部署。诊断说明：用户按左摇杆后，从 SD:/switch/Ntream/ 取回 buttons.log 与 switchtab.log 即可判断 L3 是否被检测到。

## v0.2.20 侧栏按键语义修正

- 上版把「左摇杆=折叠」「- =搜索」搞反了，用户澄清：左摇杆（按下）=循环切换侧栏选项（游戏源/网盘/任务），「-」=折叠/展开侧栏。
- 新增持久变量 sidebarTab（0/1/2）+ switchSidebarTab lambda（resetDetail 之后定义），触摸点击与左摇杆循环共用；drawSidebar 的 activeIndex 从硬编码 0 改为 sidebarTab，侧栏高亮跟随当前页。
- 主循环：StickL → switchSidebarTab((sidebarTab+1)%3)；Minus → applySidebarLayout(!collapsed)（全局，除截图查看器）。
- detail hints 恢复「- 折叠侧栏」。
- 版本号同步 0.2.20。

构建与部署：提交 `cd294e5`，[Actions #257](https://github.com/Annihilatexv/Ntream/actions/runs/51986248339) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.20`（ID `17927097451`），ZIP SHA-256 `dc7d7a4c7c2a9c40a034c7c3ab216569312744eec0634c9b89c1effdbcd7d37e`，NRO 4,093,404 字节，SHA-256 `ae9e98883fa4ff8d2eb79bfa6978c19a31d3cb510d23a76ac37eb3fa81ed3eef`，内嵌 `Ntream/0.2.20`。已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.20.nro`。待真机验收：左摇杆切侧栏选项、「-」折叠侧栏、侧栏高亮跟随页面。

## v0.2.19 侧栏交互整理

- 退出图标：drawSidebar 退出行 icon(…,23,power) 改为 text "+"。
- 侧栏折叠唯一入口 = HidNpadButton_StickL（L3 按下）；删除 Minus 折叠、触摸头部折叠(y24..78)、StickR 打开网盘、download_ui 里 L/R selectTab 与侧栏触摸热区。Minus 恢复 openSearchKeyboard（仅 browse/search，非 detail）。
- 侧栏触控失灵根因：旧 sidebarNavTap 位于 downloads.open() 分支之后，网盘/任务页侧栏点击走 downloads.input 的 releasedTap+cloudTouch 状态机；跨页点击（A 页按下、B 页释放）会让 cloudTouch 未 begin 却把 (0,0) 当 tap 送进 input，多次切换后状态错乱。修复：侧栏 3 项导航移到主循环最前、按 newTouch 按下帧统一处理，downloads.open() 时先 dismissCloudMenu()，切完立即 draw+continue。
- 页码胶囊 pageW 150→118（两处：搜索态 1221、浏览态 1824）。
- 网盘多选后 A：cloud_ui input 两处 A 分支（job 中/末尾）加 !marked.empty()→openMenu(Menu::Batch)。cloud_ui 删除 Minus logout 残留与 touchTap 底部 Minus 映射。
- 详情页 hints：去掉不存在的「L- 收藏」，改为「左摇杆 折叠」，条数 6/7→5/6。
- 版本号同步 0.2.19。

构建与部署：提交 `334f8a7`，[Actions #256](https://github.com/Annihilatexv/Ntream/actions/runs/51982320934) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.19`（ID `17925701786`），ZIP SHA-256 `3ab2a1e3b158888c2bc4c00517a666396f607cf120c466a1201d8e9920122798`，NRO 4,093,404 字节，SHA-256 `67fedeb4001d5ea04e7069ccaa6f65507053643104c1c8d3ebb1c2d7bfaa3c57`，内嵌 `Ntream/0.2.19`。已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.19.nro`。待真机验收侧栏触控、「左摇杆」折叠、页码胶囊、网盘多选后 A。

## v0.2.18 侧边栏触控与「-」键折叠

- 侧边栏点击失效的 3 处拦截：①详情页分支 detailTouchX<sidebarWidth 触发 B（位置在主侧栏分支之前）；②分享/确认弹层把弹窗外部侧栏点击当作关闭弹层；③download_ui.hpp 的侧栏热区 y136/200/264 与实际绘制 y132/188/244（56px 行距）错位。修复：main.cpp 在触控链最前面新增 sidebarNavTap（y132..300，按 56px 分行；弹层未打开、未登录弹窗、非全屏看图时生效，tab0/1/2 分别回列表/开网盘/开任务），删除详情分支的侧栏 B 拦截；download_ui.hpp 热区对齐 y132..188/188..244/244..300。
- 「-」键折叠：HidNpadButton_Minus 全局切换 applySidebarLayout（下载/网盘页切换后立即重绘），软键盘搜索改由顶部「搜索」胶囊直接调 openSearchKeyboard lambda（不再借用 Minus）；cloud_ui 原「-」退出登录移到「批量操作」菜单项。
- 版本号同步 0.2.18。

构建与部署：提交 `2ac3d81`，[Actions #254](https://github.com/Annihilatexv/Ntream/actions/runs/51979169352) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.18`（ID `17923503346`），ZIP SHA-256 `2d6736e7bbad92d79e6a6d502549a93f55b5d1a016d65c81f88ae52be76fd9f5`，NRO 4,093,404 字节，SHA-256 `04ebd9c98627dc802b61dbc672e9256c167da2fbc509ea110d03eecae0ef702b`，内嵌 `Ntream/0.2.18`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.18.nro`。待真机验收侧栏点击与「-」折叠。

## v0.2.17 夸克分享转存修复

- 根因定位（实测复现）：18165 二级页夸克分享顶层是 1 个文件夹，但其子目录含 273 个 DLC 文件；旧 previewQuarkShare 递归遍历全树，遇 tree.nodes.size()>=200 返回 false，报「分享目录读取失败或超过 200 项 / 8 层」。
- 修复：QuarkShareNode 增加 expanded 字段；新增 loadQuarkShareFolder(tree, folderIndex, session, error, cancel) 只拉指定目录的直子项（分页读直子，上限 10 页，不做深层递归）；previewQuarkShare 只读根目录。saveSelectedQuarkShare 对 all[i] 直接提交 fid/share_fid_token，天然支持未展开文件夹整体转存。
- main.cpp 新增 enterPreviewFolder(row) 统一处理触控与 A 键进入目录（未展开则同步拉取该层并把新增子项默认勾选为 true）；初始 selected 默认全 true。清理了临时 cookie 文件。
- 端到端实测：使用真机 quark-session.dat cookie，直接提交顶层文件夹 fid+share_fid_token 到根目录，save 任务 poll status=2 成功完成。
- 版本号同步 0.2.17。

构建与部署：提交 `ed48fa2`，[Actions #253](https://github.com/Annihilatexv/Ntream/actions/runs/51970137704) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.17`（ID `17920437821`），ZIP SHA-256 `e291630458621bc6ec537f22ed9f92e526325534d1c0ec33c5e3d205616d8833`，NRO 4,093,404 字节，SHA-256 `2bc7014d633a24c8d8e6221bf264fa1ea4364640bdb279445cefed001c0bdeae`，内嵌 `Ntream/0.2.17`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.17.nro`。待真机复测转存。

## v0.2.16 Gamer520 二级下载页资源

依据 docs/superpowers/plans/2026-12-26-gamer520-secondary-resource.md 执行，已用真实网络请求与本地 C++ 链路验证：

- 真实链路取证：18165.html 无正文 bdp-container，侧边栏 href="https://www.gamer520.com/go?post_id=18165" class="go-downblank"（原解析器因同源过滤与 aside 排除丢弃）；/go 返回 136B 脚本 window.location='https://520.gamers520.com/437.html'；该页 entry-content 下 bdp-container 含夸克/百度/迅雷卡片，二维码为 api.qrserver.com URL（&#038; 实体）。
- site.cpp 新增 findSecondaryDownloadUrl / resolveSecondaryDownloadUrl（仅接受 gamer520.com/go?post_id=数字 引号内链接、520.gamers520.com/数字.html 严格格式）；解析二级页时保持原 listing（pageUrl 仍为 gamer520.com 以通过 supportsSiteDetail，图片为绝对 URL 不受影响）。
- main.cpp fetchDetail：当主页面 links 与 resourceImages 均为空且来源为 gamer520 时串联 goUrl（256KB 限制）→ target（4MB 限制），合并 links（≤16）与 resourceImages（≤8，排除封面），再复用 resolveEmbeddedResources 离线提取内嵌夸克/百度链接；记录"二级页 HTTP ... 链接+X 图+Y"于诊断。
- http.cpp bundledCaFileForUrl 加入 https://520.gamers520.com/ → BundledRootGamer520（该域证书链 issuer 为 YR1，已实测）；run_trust_probe.py 增加 520.gamers520.com 探针。
- tests/search_test.cpp 增至 96 checks（新增 /go 入口匹配、域名拒绝、window.location 解析与拒绝、合成 bdp-container + &#038; 实体内嵌夸克链接提取），本机全部通过。
- 版本号同步 0.2.16。

构建与部署：提交 `efda4d5`，[Actions #251](https://github.com/Annihilatexv/Ntream/actions/runs/51959258324) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.16`（ID `17916007606`），ZIP SHA-256 `73cca1af5ab703aa64981e70b9d0a268fcfff43880ae3d218d5904ed05d1cb27`，NRO 4,093,404 字节，SHA-256 `938423a18c9192e8622f92e40f7ba20a475038775e6f0ada2fc312d30352cf52`，内嵌 `Ntream/0.2.16`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.16.nro`。待真机打开 18165 详情页验收。

## v0.2.15 详情页滚动条贴右

- main.cpp 详情滚动条 x：contentRight-8 → 1272（8px 宽，右缘 1280）。其余沿用 v0.2.14（跨源收藏 favorites.json + 详情页收藏胶囊 1078..1200 触摸区）。
- 版本号同步 0.2.15。

构建与部署：提交 `670bd5e`，[Actions #249](https://github.com/Annihilatexv/Ntream/actions/runs/51939058601) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.15`（ID `17908447054`），ZIP SHA-256 `8d271619de829ce907eb91f47a2603ce432f61a09160845de265513ab63c8cc0`，NRO 4,089,308 字节，SHA-256 `14e5543072e5a681042a602ef6c142b837d9c3e22ddaa5cf930bcf6b720351a1`，内嵌 `Ntream/0.2.15`。已部署至 `192.168.1.171:5000`，上传回读与最终回读哈希一致；旧版备份 `Ntream-before-v0.2.15.nro`。待真机验收。

## v0.2.14 独立收藏列表

- 收藏保存完整公开游戏卡片元数据（不保存登录凭据、分享链接或详情资源）。浏览页顶栏筛选前的收藏按钮及 ZL+ZR 打开独立跨来源收藏列表，L/R 本地换页，B 返回；详情页可点收藏按钮或按左摇杆收藏/取消。
- 兼容 0.2.13 的 URL-only 收藏，旧条目保留并在再次加载同一游戏时恢复卡片信息；新收藏重启后可直接显示。保存失败不改变内存收藏，文件替换保留回滚备份。
- 主机测试覆盖跨来源持久化、取消、多来源匹配、旧格式升级和写入失败。真机触控、手柄和详情待验证。

构建：main 9e6ba8de16beedf31f7f940e01d1ac3d74892646，Actions #248 (51938191896) build 与 host-tests 均 success；产物 Ntream-v0.2.14 (17908213559)，GitHub 报告 ZIP SHA-256 581649fad582c1a643b2838396979cdd763404b680bafaeb78867ac1af480a6f。未核实设备安装或真机交互。验收：跨源、跨页添加两款游戏，退出重启后进入收藏，分别打开详情并取消收藏；确认列表立即同步且常规浏览/筛选不受影响。

## v0.2.22

v0.2.22 左摇杆上推或下推切换侧栏，回中后可再切换。转存期间保留分享面板，显示进行中和失败原因，入队成功打开下载管理。

main da39c8a，Actions #263 (51994948122) build 与 host-tests 成功。已部署 v0.2.22 并回读确认，NRO SHA-256 25839bd40a09672c9aa8fb0b27769787c72cff181949ab5ca70650b027ef7a33。摇杆实操及真实账号转存下载待验证。

## v0.2.23

v0.2.23 目标目录同名时可确认下载已有副本。网盘多选支持删除、逐项重命名和选择目录移动，按 B 返回。 接口字段参考 OpenList drivers/quark_uc/driver.go。

main 0ceb9eb，Actions #265 (51999374276) build 与 host-tests 成功，已部署并回读验证 NRO SHA-256 ea2fe438bbf0dde3e7be97832bc710cb8f1a5f56c80a0d97f0972a8221fca2b6。未使用真实账户执行文件修改，待真机验收。

## v0.2.24

v0.2.24 网盘方向键滚动跟随选中行，部分转存冲突时可下载已匹配副本，下载管理保留入队提示。

main 84f0ebb，Actions #266 (52001546596) build 与 host-tests 通过。已部署并回读确认 v0.2.24，真实网盘交互待验证。

## v0.2.25

v0.2.25 同名转存冲突始终提供下载副本或打开网盘目录的入口。

Actions #267 (52002414921) 编译与主机测试通过，v0.2.25 已部署并回读校验。真实账号同名冲突待验收。

## v0.2.26

v0.2.26 同名文件直接使用网盘文件 ID 发起下载确认，同名文件夹展开后下载。分享列表默认不选，复选框区分未选、部分选中和全选。

Actions #268 (52003011169) 编译与主机测试通过，已部署 v0.2.26 并回读校验。真实账号下载及分享页界面待验收。

## v0.2.27

v0.2.27 同名网盘副本确认下载时，本地同名文件保留，重新下载使用独立子目录。入队失败保留可见提示。

Actions #269 (52005352615) 编译与主机测试通过，已部署 v0.2.27 并回读校验。旧版设备下载历史为空，实际点击入队待验收。

## v0.2.34

构建记录：提交 `d2e7ef8`，Actions run `52086471840` 的 `build` 与 `host-tests` 均 success；产物 `Ntream-v0.2.34`（artifact ID `17966453639`），NRO SHA-256 `eeee2f8901f9533e6091569634d6c824c2374c150cb639fe62aadb635e9bb6bc`，内嵌 `Ntream/0.2.34`。 侧栏进度合并、并发多任务下载、修复并发退化

- 真机日志定位（v0.2.31，download-diagnostic.log 07:57）：`transfer HTTP 200 | curl 28 | range SD 0 | transfer SD 0`、`Response statuses: 200`、`Written bytes: 0`、`Mode: single fallback / Ranges: 0`。curl 28 = CURLE_OPERATION_TIMEDOUT（LOW_SPEED_TIME=60）。证明并发 range 从未成功，每次都落到单线程慢速通道。
- 并发退化根因：downloadRanges 探测 `Range: bytes=0-0` 后判断 `!completeRange(...) || probe.etag.empty()`；夸克 CDN 的 ETag 可能为弱/无引号/缺失，导致探测必然失败。修复：去掉 `probe.etag.empty()` 硬要求（ETag 可选，rangeBody 仅在 expectedEtag 非空时校验），206 与精确 Content-Range 校验保留；`CURLOPT_LOW_SPEED_TIME` 60→120；Writer 增 rangeProbeStatus/rangeProbeResult/rangeProbeContentRange 并写入 download-diagnostic.log（probe HTTP/curl/CR）。
- 侧栏进度合并：ui.cpp drawSidebar 删除独立进度卡片与 hint 上移逻辑，改为在 i==2「下载任务」导航行内显示：展开态两行（18px 标签 + 13px「N 下载中 · M 排队  X/s」），折叠态图标下方 12px 数字；`hasProgress = progress.show && (active||waiting)`，无任务零显示。
- 多任务并发：download_ui.hpp 单 `Task* running; Thread worker` → `std::array<ActiveWorker,2> workers` + `hasRunningWorker()`；tick() 回收所有 done worker、按空槽从 Waiting 补位启动、对所有 worker 采样 currentRate；finishRemoval 对整组所有 worker 发 cancel；stop() 逐个 cancel+join。
- UI 主机 harness 6 个进度变体复测通过；下载器 -Werror stub 语法校验通过。
- 版本号同步 0.2.34。

构建：提交 `f84c8d1` + `6477db0`（修复 t.name→t->name），[Actions #266](https://github.com/Annihilatexv/Ntream/actions/runs/52083927732) `build` 与 `host-tests` 均 success（前一次 run 52083662764 的 host-tests 因外部站点 520.gamers520.com TLS 抖动失败，workflow_dispatch 重跑全绿）。产物 `Ntream-v0.2.34`（ID `17965209478`），NRO SHA-256 `0f13fbeda262d82dd7a44e166cdf51cb52df8b2114272f82d28fe36226deeca5`，内嵌 `Ntream/0.2.34` 与 `probe HTTP`。待部署至 `192.168.1.171:5000`（Switch 离线）。

## v0.2.32 下载中心多组展开、侧栏下载进度、下载提速

- download_ui.hpp：`expandedGame`(string) → `expandedGames`(std::set)，允许多组同时展开；`show()` 不再清空展开状态；`toggleGameExpanded`；B 键只 clear 展开集合；`visibleTaskRows`/`isGroupHeader`/child 行判断同步改用 gameExpanded(key)。顶部组进度条改为 headGroup=光标所在行所属组（折叠或展开均显示），pct 用 groupCount 校验。
- 「看不到部分任务」根因：旧实现单组展开 + show() 清空，展开组占据 7 行窗口后其余组头被挤出且无法同时查看多个组。
- 侧栏进度：ui.hpp 新增 `SearchUi::SidebarProgress{show,active,waiting,bytesPerSecond}`，drawSidebar 增加第 5 参数 `const SidebarProgress* = nullptr`（不能用 `SidebarProgress{}` 作类内默认实参，GCC 报 "default member initializer required before end of enclosing class"）。ui.cpp 在导航图标下方 y=132+3*56+8 绘制：展开态 58px 卡片（图标+「N 个任务下载中 · M 排队」+速度），折叠态 44px 徽标；hint 卡片在有进度时上移 66px 避免与退出卡片重叠。DownloadCenter 新增 `progressSummary()`（Running 计 active、Waiting 计 waiting、ΣcurrentRate）。main.cpp 新增 `lastSidebarRatePaint`，下载进行中每 500ms 置 dirty 刷新。
- 提速：download.cpp 新增 `kMaxLanes=8`、`lanesForBytes()`（≥32MB→8，≥8MB→6，否则 4），`RangeSpeeds::parts`/`complete` 数组扩到 8，速度日志加 "eight ranges"。写聚合：Writer/RangePart 各加 `pending`+`flushed`+`kFlushAt=256KB`；`receive` 走 `flushChunk(Writer&)`（前置声明于 recordResponse 之前），`rangeBody` 在 pending≥256KB 或 lane 末尾时刷盘，offset=first+flushed；`transferFile` 在 close 前 flushChunk 收尾。
- 聚合初始化器必须补全新字段（CI -Werror=missing-field-initializers 对有默认成员初始化器的字段也报）：RangePart 为 {writer,first,last,total,probe,written,contentRange,etag,expectedEtag,writePaused,fd,partPath,pending,flushed}，Writer 为 {fd,progress,limit,written,responses,responseCount,tooLarge,ioFailed,expectedKnown,writePaused,ioError,pending,flushed}。
- 本地验证：curl/posix stub -fsyntax-only -Werror 通过；UI 主机 harness 新增 6 个进度卡变体（展开/折叠 × 活跃/排队/空闲）全部无崩溃。
- 版本号同步 0.2.32。

构建：提交 `8a37350`，[Actions #264](https://github.com/Annihilatexv/Ntream/actions/runs/52029309717) `build` 与 `host-tests` 均 success（一次通过）。产物 `Ntream-v0.2.32`（ID `17943436998`），NRO SHA-256 `d9b71928796d2f3b362ba93397e2d73d9301ebb1bbf40439bb31f6c2ac0daab6`，内嵌 `Ntream/0.2.32` 与 `eight ranges`。已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.32.nro`。待真机验收多组展开、侧栏进度与下载提速。

## v0.2.31 预分配并发下载器（完善下载器）

- 完整审查 v0.2.30 分片方案后发现 4 个缺陷：①分片 + 合并期间磁盘需 2 倍空间（6~12GB 文件会 ENOSPC）；②attempt(6) 失败后 writer.ioFailed 可能已置位，attempt(2) 被错误阻止；③合并 6GB 是单线程顺序 IO 约 60~120s，进度条 100% 却卡住无反馈；④聚合初始化字段错位（fd 写入 bool 位置），CI -Werror 必炸。
- 最终方案：downloadRanges 开头对 writer.fd 做 ftruncate(bytes) + fstat 校验 → preallocated。preallocated 模式下各 lane 的 part.fd = writer.fd，rangeBody 在每次 write 前 lseek 到 first+written（文件已是完整大小，seek 落在 EOF 内，不触发 exFAT 填 0）；curl multi 回调单线程串行，lseek→write 原子，无竞态。磁盘 1 倍、零合并。
- preallocated 失败 → 退回独立 .seg 分片 + mergeSegmentFiles 顺序合并（空间 2 倍但能完成）→ 再失败退回 transferFile 的单线程 fallback。
- 失败路径：attempt 结尾若 !merged 则 ftruncate(0) 截断空壳并 return false；分片模式 cleanupParts 关 fd + unlink。transferFile fallback 用 O_TRUNC 重开兜底。
- 修正 RangePart 聚合初始化顺序为 {writer,first,last,total,probe,written,contentRange,etag,expectedEtag,writePaused,fd,partPath}。
- tests/http_test.cpp 新增 6 条断言：range 六个端点下载后不残留 .ntream.part.seg0..5。
- 本地用 curl/posix stub 以 -std=c++17 -Wall -Wextra -Werror -fsyntax-only 校验通过（抓出并修复了 #4 字段错位）。
- 版本号同步 0.2.31。

构建与部署：提交 `edcd9ea`（预分配方案）+ `257d614`（Switch newlib 需显式 extern "C" 声明 ftruncate，libnx devoptab 实际实现了 ftruncate_r→fsFileSetSize），[Actions #263](https://github.com/Annihilatexv/Ntream/actions/runs/52022582018) `build` 与 `host-tests` 均 success（host-tests 覆盖预分配 range 六端点内容精确匹配 + .seg 零残留）。产物 `Ntream-v0.2.31`（ID `17941360738`），NRO 4,113,884 字节，SHA-256 `84b7e608f63cc24da252834747fca95db9a2d06337685ffb248be9e941737c3b`，内嵌 `Ntream/0.2.31`。已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.31.nro`。待真机验收大文件并发下载：download-speed.log 应显示 Mode: six ranges 且 Completed: 1。

## v0.2.30 分片并发下载（完善下载器）

- 用户要求不要逃避问题，要「既加速又能完成」的完善下载器。改为分片方案替代 v0.2.29 的直接禁用：
  - RangePart 增加 fd + partPath；rangeBody 去掉 lseek(writer.fd, first+written)，改为直接顺序 write(part.fd) 到自己的分片文件。
  - downloadRanges 增加 partialBase 参数，attempt 每 lane 打开 partialBase+".seg"+i 的独立分片文件（O_WRONLY|O_CREAT|O_EXCL），下载完成后 close 所有分片 fd，新增 mergeSegmentFiles 按顺序 read 分片 + write 主 fd（lseek 到 0 顺序 append，绝不越界），最后 unlink 全部分片。
  - 失败路径（分片创建失败/copyCookies 失败/curl_multi_init 失败/下载不完整/合并失败）均清理分片；attempt(6) 失败后再 attempt(2) 会重新创建分片（已清理故 O_EXCL 成功）。
  - 主 fd 在 range 阶段不写（probe 不写、分片写分片文件），合并时才顺序写入；writer.written 只在下载回调累加，合并不重复计数，仍满足 expected 校验。
- 版本号同步 0.2.30。

## v0.2.29 修复 Switch 大文件下载失败

- 真机日志（v0.2.27 生成）：夸克下载怪物猎人崛起 NSZ（6.4–12.6GB）全部 failed；download-diagnostic.log = 「transfer HTTP 0 | curl 2」、download-speed.log = 「Mode: single fallback / Ranges: 0」、Written 126262 字节。curl 2 = CURLE_FAILED_INIT，旧逻辑 range 阶段 SD 写失败（ioFailed）后 fallback 被 !writer.ioFailed 跳过，code 保持 2。
- 根因：downloadRanges 的并发 lane 各自 lseek 到不同偏移（beyond EOF）写入，Switch SD exFAT/FAT32 不支持稀疏文件，write 越界需要填 0，大文件必然失败。
- 修复：core/source/download.cpp 的 downloadRanges 在 #ifdef NTREAM_SWITCH 下直接 return false（并 (void) 参数），fallback 单线程顺序下载；#else 保留原 range 逻辑供 host 测试。v0.2.28 已把 fallback 改为 close+open(O_TRUNC) 重开，本版让 Switch 不再先空转一次注定失败的 range 探测。
- 版本号同步 0.2.29。

构建与部署：提交 `2495bd6`，[Actions #261](https://github.com/Annihilatexv/Ntream/actions/runs/52012334024) `build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.29`（ID `17936992684`），NRO 4,097,500 字节，SHA-256 `3a5d6affd1a337a5a80de15112217b578f093276dbc956c6598006106dd69ae8`，内嵌 `Ntream/0.2.29`。已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.29.nro`。待真机验收大文件下载。

## v0.2.28

v0.2.28 分段下载定位或写入失败时，清空本次临时文件并回退顺序单连接。下载日志区分分段和最终传输的 SD 错误码。

Actions #270 (52009728137) 编译与主机测试通过，v0.2.28 已部署并回读校验。上一版失败日志有部分写入，分段 SD 错误细节未记录，真机大文件下载待验证。

## v0.2.35

v0.2.35 下载线程使用固定存储，管理页显示队列状态、总速率和整行进度，侧栏分行显示速度和任务数。

main 54114d0，Actions #286 (52091580564) 编译及主机测试通过，已校验产物。FTP 超时，已设置本地重试。旧版崩溃截图显示 98%，已修正工作线程对象生命周期，实际原因待真机确认。

Actions #286 (52091580564) 的 v0.2.35 已于 2026-12-27 手动部署至 192.168.1.171。NRO 回读 SHA-256 18d344facadcaaa9bff499a79d464881e55787b74edcfad92c107aa2b01b85ef，与已校验构建产物一致。本次临时重试任务已移除。

## v0.2.36

v0.2.36 下载分组标题与任务独立，展开显示完整任务。速度采用平滑采样，持续无数据约四秒归零。

Actions #287 (52096281350)，编译与主机测试通过，已部署并回读 v0.2.36。分组与速率真机界面待验收。

## v0.2.37

v0.2.37 侧栏设置提供并发任务滑条和关于。夸克分段按并发配置尝试两至四路。

Actions #288 (52097540489) 编译与主机测试通过，v0.2.37 已部署并回读校验。设备旧日志两路共 1398489 B/s，四路提速与设置交互待真机复测。

## v0.2.38

v0.2.38 下载管理右上角调整并发，侧栏任务入口整合速度及进度，单任务大文件支持最多八路分段。

Actions #289 (52098559351) build 与 host-tests 通过，v0.2.38 已部署并回读校验。设备此前最近完成记录约 1.33 MiB/s，新版八路实测速率待验证。

## v0.2.39

v0.2.39 设置贴底、退出归入按键提示、下载页显示当前组进度。按实际队列分配连接，并记录运行中的分段数和速度。

Actions #290 (52099617195) build 和 host-tests 通过，v0.2.39 已部署并回读校验。新版吞吐与界面待真机验收。

## v0.2.40

- v0.2.39 真机实时日志确认 8 路并行、838390 B/s、分段文件模式。该次下载没有新的完成或失败日志，不能判断随后是否回退。
- 尝试为夸克 TCP 连接设置 512 KiB 接收缓冲，并记录已建立连接、分段写入耗时占比及单连接回退。实际提速待真机复测。
- Actions #293 (52107583341) 通过，ZIP 已校验。本次部署尝试两次均因 Switch FTP 连接超时而未完成。

## v0.2.41

- 真机日志钉死慢速根因：v0.2.40 `download-live.log` = `2 lanes, 2 running, 2 new connections | 209576 B/s | segment files | SD writes 1.1%`，v0.2.34 `download-speed.log` = `Mode: two ranges / Ranges: 2 / 各 lane ~0.7 MB/s`。结论：SD 写盘只占 1.1% 非瓶颈；8 路从未存活——`attempt()` 里 `failed |= !complete[i]` 使任意一条 lane 偶发失败即整轮推倒重来，8→4→2 级联降到两条连接。
- 修复：单 lane 失败改为原地续传（`range()` 从该 lane 已落盘偏移继续请求剩余区间，`part.written=part.flushed`），每 lane 最多重试 3 次，仅在取消/SD I/O 错误/重试耗尽时才算整轮失败；新增 `rearmed` 标志修正“最后一条 lane 失败时 running 已归零导致重试被吞”的边界。live 日志新增 retries 计数。
- 强制 HTTP/1.1（`CURLOPT_HTTP_VERSION=CURL_HTTP_VERSION_1_1`），保证每个 range 用独立 TCP 连接，避免 HTTP/2 多路复用把 8 路挤到单连接窗口。
- 新增 host 测试 `/range-flaky`：首条 range 首次请求返回 500，验证原地续传后 payload 完整且无 .seg 残留。
- 版本号同步 0.2.41。

## v0.2.41 部署

- CI run `52130093508`（提交 `b8f40d0`）`build` 与 `host-tests` 均 success（host-tests 新增 `/range-flaky` 原地续传用例通过）。产物 `Ntream-v0.2.41`（ID `17984147068`），NRO 4,126,172 字节，SHA-256 `6a46d83977e219da1a26b14e90307e44a5b4c6961eabbfdc6c91692842f6de76`，内嵌 `Ntream/0.2.41`。
- 已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.41.nro`。待真机复测大文件：`download-live.log` 应显示 `8 lanes` 且 `retries>0` 时仍保持 8 路；`download-speed.log` 应显示 `eight ranges`。

## v0.2.42

- 真机日志（v0.2.41 部署后）：`download-live.log` = `2 lanes, 2 running, 0 retries, 2 new connections | 264420 B/s | segment files | SD writes 1.0%`。关键：**0 retries** 说明 8/6 路并非“单 lane 失败触发续传”，而是整轮在 `added != lanes` 或 `curl_multi_perform` 返回非 OK 时直接失败，随后 8→4→2 级联到 2 路；`segment files` 说明 Switch 上 ftruncate 预分配失败。
- 修复：lane 数固定为 4（历史 v0.0.77 四 range 达 3.26 MB/s，是最快稳定点）；`rangeConnections = clamp(8/parallelDownloads,2,4)`，默认 2 任务并发时每任务 4 路、总连接恒 8；去掉依赖队列长度的 16/demand 怪异公式。
- 新增 `download-fallback.log`：当一轮多路尝试失败时记录 lanes/added/result/running 与每 lane 的 complete/code/status/retries，用于一次性定位 4 路是否还会失败及原因。
- 关于“两任务速度一样”：采样逻辑每个 worker 独立（EMA），非显示 bug；速度一致是共享带宽被平分的信号（WiFi 或夸克 CDN 对同一 IP 限速），需真机对照实验确认（暂停一个任务看单任务速度是否翻倍）。
- 版本号同步 0.2.42。

## v0.2.42 部署

- CI run `52132758353`（提交 `3077541`）`build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.42`（ID `17985228654`），NRO 4,130,268 字节，SHA-256 `5371eefd83549f1530b9636c5ee66d884cedeade14a69212b29494239f43713f`，内嵌 `Ntream/0.2.42`。
- 已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.42.nro`。待真机复测：`download-live.log` 应显示 `4 lanes`，若仍回退则 `download-fallback.log` 会给出失败原因。

## v0.2.43

- 真机反馈：单文件下载速度正常，按组下载明显变慢（且可能因文件大被放大）。根因：`rangeConnections = 8/parallelDownloads` 在默认 2 任务并发时每任务 4 路 = **8 个并发 TLS 连接**，Switch TLS/socket 层扛不住 8 连接（单文件只有 4 连接所以正常），吞吐反而崩溃。
- 修复：总连接预算固定为 4（历史实测最快稳定点）。`rangeConnections = clamp(4/min(demand, parallelDownloads), 2, 4)`：单任务（demand=1）4 路；多任务（demand≥2）每任务 2 路，2 并发合计 4 连接，与单文件一致。
- 暂停可靠性：`CURLOPT_LOW_SPEED_TIME` 从 120s 改为 0（禁用）。原来暂停（CURL_WRITEFUNC_PAUSE）会使平均速度归零，120s 后触发低速超时把暂停的任务判失败；禁用后暂停/继续可长期可靠（连接建立仍由 CONNECTTIMEOUT 守护，卡死可手动取消）。
- 按组暂停/继续入口已存在：下载页组头按 A → 操作菜单 →「暂停整组 / 继续整组」；组头与文件行状态栏显示「已暂停」。
- 版本号同步 0.2.43。

## v0.2.43 部署

- CI run `52136182436`（提交 `47b8f72`）`build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.43`（ID `17986895882`），NRO 4,130,268 字节，SHA-256 `33427ce0ba4fb94fbbf29891e5001932da8cb56f8b2e1774f92146d1c3f87dd9`，内嵌 `Ntream/0.2.43`。
- 已部署至 `192.168.1.171:5000`（首次上传遇 PASV 瞬时失败，重试成功），上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.43.nro`。

## v0.2.44

- 本地 node 基准（localhost，无限速）：1 lane 381MB/s、4 lanes 365、8 lanes 356、2 任务×2 lanes 总 412（A/B 各 206）、2 任务×4 lanes 总 414。结论：多任务并发在下载逻辑层面无任何变慢，按组慢的根因在环境而非代码。
- 真机 `download-fallback.log` 决定性证据：`lanes=4 added=4 result=0 running=3`，`lane 3 code=7 status=0 retries=3`。curl 7 = CURLE_COULDNT_CONNECT，第 4 个并发 TLS 连接重试 3 次均无法建立，而前 3 路正常——夸克 CDN（或 Switch 网络栈）只放行约 3 个并发连接。
- 修复：lane 上限 3（`lanesForBytes` 固定 3）；降级由 4→2 改为逐级 3→2→1；`rangeConnections = clamp(3/min(demand,parallelDownloads),1,3)`，单任务 3 路、多任务共享 3 连接；`download.cpp` 的 lanes clamp 下限 2→1；fallback 日志新增 `osErrno`（区分 CDN 拒绝 ECONNREFUSED vs 本地 socket 耗尽 EMFILE）。
- 含义：夸克每连接 ~0.7MB/s、每 IP ~3 连接 → 总带宽约 2.1MB/s。按组并发（多任务）只会平分这 3 个连接，不会更快；大文件按组建议串行（并发=1，每个文件 3 路满速）。
- 版本号同步 0.2.44。

## v0.2.44 构建

- CI run `52149377602`（提交 `fd3155d`，含 `c273ce0` + return-path 修复）`build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.44`（ID `17992310277`），NRO SHA-256 `34a8a105d0aeb408205fcb8dd1cfbf630776fb3c7b89188a4997ba8ef21aab5e`，内嵌 `Ntream/0.2.44`。
- 已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.44.nro`。

## v0.2.45

- v0.2.44 真机日志：`download-live.log` = `switched to single connection`，而 `download-fallback.log` 仍是旧的 `lanes=4` 数据——说明本次 range 探测（1 字节 probe）失败，直接回退单连接，未进入多路 attempt；history 显示 batch=2 任务全部 interrupted / received=0。
- 根因：probe 对瞬时 CDN 拒绝/超时零容错，一次 probe 失败就让整个大文件退化成单连接慢速通道（这正是「单文件快、有时又极慢」的来源之一）。
- 修复：probe 重试一次（两次尝试）；新增 `download-probe.log`，记录 probe 的 result/status/contentRange/osErrno，便于区分 CDN 拒绝 vs 超时。
- 版本号同步 0.2.45。

## v0.2.45 部署

- CI run `52153654658`（提交 `72894bb`）`build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.45`（ID `17993662912`），NRO 4,130,268 字节，SHA-256 `9508fa1ae699f34be3e5028629867fb92e354dd11bcf44705abc3cf53d07ac1f`，内嵌 `Ntream/0.2.45`。
- 已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.45.nro`。

## v0.2.46

- v0.2.45 真机日志：`download-live.log` = `switched to single connection`，`download-probe.log` 不存在（probe 成功），`download-fallback.log` 仍是旧 lanes=4——定位到新 bug：按组时 `rangeConnections = 3/min(demand,parallelDownloads) = 3/2 = 1`，`lanes=1`，而上一版降级循环下限写成 `count>=2`，导致 `lanes=1` 时循环一次都不执行，`downloadRanges` 直接 return false → 回退单连接。
- 修复：降级循环下限改为 `count>=1`（lanes=1 也走 attempt 单路 range）；`rangeConnections = demand>1 ? 2 : 3`（单任务 3 路，多任务每任务 2 路 → 2 任务共 4 连接、被拒的第 4 路降级到 1，净剩 3 个连接，而非塌到 1 个）。
- 版本号同步 0.2.46。

## v0.2.46 部署

- CI run `52154714894`（提交 `661e093`）`build` 与 `host-tests` 均 success。产物 `Ntream-v0.2.46`（ID `17994272018`），NRO 4,126,172 字节，SHA-256 `a8fa4494b3c5086979af1ec12ef195687c5984e36651a254f7af6198c6e28b6c`，内嵌 `Ntream/0.2.46`。
- 已部署至 `192.168.1.171:5000`，上传/最终回读哈希一致；旧版备份 `Ntream-before-v0.2.46.nro`。

## v0.2.47

真机 v0.2.46 并发 2，最近同批 4 个大文件，实时日志记录单连接回退，具体触发原因未确认。改为同批 ≥64 MiB 网盘文件逐个调度，空闲时启动 3 路，独立任务仍可并行。首次扩容失败时直接使用分段文件，保护已有临时文件，补充回退日志。待真机复测。
CI #302 (52156731875, 314fc34) build 与 host-tests 均通过（外站 HTTP/2 错误后重跑）。Switch 已部署，回读 SHA256 DBBCF190802610E7D5AB9DDACF1C49EE7AB3DECC498BA360588CB52DE1909295。组下载速度待实测。

## v0.2.48

v0.2.47 真机日志 switched to single connection, lanes=3 SD=17。组目录第 8 号主临时文件为本次创建，同号 seg0、seg1 为旧文件，独占创建失败。新版本分段重名时独占申请其他文件名，不覆盖或清理旧文件。新增模拟无法预分配且分段重名的 HTTPS 测试，验证合并结果与文件归属。待真机复测。
CI #303 (52157639737, c486e75) build 与 host-tests 通过（外站 HTTP/2 错误后重跑），重名分段测试、合并内容和旧文件保留检查通过。已部署 Switch，回读 SHA256 C937FC53DC2D04E768F1BD5292E9FB7B48F883AD6CE3E898924FF9ADD5B99BBF。速度待真机验证。

## v0.2.49

v0.2.48 真机最新实时样本 3/3 路，重试 0，313808 B/s，SD 写入占 0.7%，最近单独任务约 26.25 GB。无证据确认 CDN 按大小限速。改用每路连续 16 MiB Range，复用连接池，保持 64 位累计偏移，逐块检查 206 与 Content-Range。日志增加文件大小、耗时、逐路速度。新增直写和分段合并的多窗口测试，实机吞吐待测。
CI #304 (52159036006, ca25150) build 与 host-tests 通过。已部署 Switch，回读 SHA256 6470423EF191871CF13E82047212296F4EEF8DA30AEC638A5F9D22D2CBEB5F9C。49 MiB + 7 字节跨块测试通过，26 GB 单文件速度待真机验证。

## v0.2.50

- 实现断点续传：中断（退出应用、网络断开、失败、暂停后取消）后保留已下载字节，重新连接后继续而不从头下载。
- 核心：`core/include/ntream/resume_state.hpp` 新增 `ResumePlan`（总字节、lane 数、每 lane 已落盘字节）序列化与恢复校验；`core/source/download.cpp` 使用确定性 `.Ntream-<fnv1a>.part` 临时文件，分段模式下打开已有 `.seg` 读取偏移并从中断处继续请求；每个窗口完成写 `.resume` 元数据；失败/取消保留 `.seg` 和 `.resume`（仅 SD I/O 损坏或用户主动删除任务时清理）。
- UI：`app/source/download_ui.hpp` 历史记录保存夸克文件 `fid`；重启后恢复的夸克任务用当前已登录会话重新申请下载授权，A 键「继续下载（断点续传）」加入队列；组头菜单继续保留「暂停整组 / 继续整组」；删除任务/整组时清理 `.part`/`.seg`/`.resume`。
- Host 测试：`tests/resume_state_test.cpp` 覆盖序列化、窗口与损坏元数据拒绝；本地 g++ 通过。
- 版本号同步 0.2.50。

## v0.2.50 构建

- CI run `52161924457`（提交 `8843065`）`build` 与 `host-tests` 均 success（新增 `tests/resume_state_test.cpp` 通过）。产物 `Ntream-v0.2.50`（ID `17997320442`），NRO 4,146,652 字节，SHA-256 `c248de4c695024ef263009a88b253b8c53564745d02086ac0e1ffa8c985d21a6`，内嵌 `Ntream/0.2.50`。
- `.nro.new` 已上传至 `192.168.1.171:5000` 并回读一致，但替换正式 NRO 时遇 `553 Device or resource busy`（Ntream 运行中）；用户退出 Ntream 后，通过 swap.js 完成替换，备份 `Ntream-before-v0.2.50.nro`，最终回读哈希一致，部署完成。

## v0.2.51

v0.2.50 真机历史为 0 字节但同组存在 3 个未完成分段，没有元数据。新任务先持久化分段布局，按文件 ID 区分临时文件，使用实际落盘长度恢复，兼容旧版无清单的三路分段。恢复时保留原布局，跳过已完成分段，校验可用的 ETag，合并发布成功后再清理。A 菜单支持手动续传单项、整组或多选，不自动重启中断任务。新增 HTTPS 断流、重建任务、变更并发、校验变更及旧分段用例。待真机验收。
CI #309 (52164030428, 27d87d0) 主机测试与 Switch 构建成功。已部署并回读 SHA256 BC1916C86963FD5BE50B36A2224E58963F24BCB11102C31C308612D056859B5F。核对旧分段路径匹配首个 12.66 GB 文件，待真机重启并手动续传验证。

## v0.2.52

冷启动直接进下载管理时未加载网盘会话，旧版点击续传提前返回且整组提示覆盖错误。现在手动继续时加载并验证保存的会话，验证期间等待，完成后按账号代次获取下载授权。合并暂停和中断任务的继续操作；统一为暂停下载、继续下载、重试、全部暂停、全部继续，分组显示进度和连接状态。临时主机测试用模拟网盘调用实际的方法，覆盖冷启动、四任务共用一次验证、保留进度、未登录和已登录重试。真机待验收。
CI #310 (52165004327, 2a19a9a) 主机测试与 Switch 构建成功。已部署并回读 SHA256 5F642891515F96FCC0AF8FCEB8E14C74B6C0CFFCED5D2022670AA27537E5FB0A。待验证冷启动直接进入下载任务后点击全部继续。

## v0.2.53

去除同批大文件强制串行，R3 的 1–5 个任务上限跨页共享；单任务可用三路，多个新任务按队列分配连接，已有分段沿用原布局。L/R 或触摸切换游戏下载、网盘下载，ZL/ZR 翻页。游戏源转存下载和同名直下保存游戏标题及封面，复用异步封面缓存，按游戏标题分组；网盘直接下载和无来源的旧历史按文件展示，保留断点路径。多选仅限当前页，排序跟随任务对象。临时主机测试提取实际调度与列表方法，模拟线程启动，验证五档并发、单文件游戏、展开、网盘列表和分类全选；真机待验收。
CI #311 编译问题已修复。#312 (52250141890, 304e231) 主机和 Switch 构建通过，部署并回读 SHA256 0A5C98B41DC28AC68CA9BA2D2962C57EE333827215BEB3C952A0B47AE6763B57。待真机验收封面、分页、同组多文件并发。

## v0.2.54

合并下载管理，全部中多文件游戏可展开，按状态筛选后只显示匹配文件，支持手柄、触屏及鼠标。主机模拟验证 6 种筛选、混合列表、多选和 1–5 档调度。尼尔任务进度 0，Switch FTP 原目录 MKD 返回 550，去掉方括号前缀的英文目录已创建并回读，尚未确认具体字符或长度限制。队列启动时检查原路径，创建失败且无进度时使用兼容路径，保留错误码，避免覆盖。待实机重试。
CI #313 (52251706202, 2357989) 主机与 Switch 构建通过，部署回读 SHA256 B7634C27CE2DBF7D1AF1C102F109CE251C6DEDC8846E67BF06B10571059757B1。模拟原路径 ENOENT、目标冲突、进度保留及兼容路径复用均通过；真实鼠标和尼尔实际传输待验收。
 
## v0.3.0
统一深浅色和焦点，游戏库等比裁切、双行标题，详情快捷收藏与获取游戏。网盘当前页排序和批量操作，下载空间检查和保留文件移除记录。设置可调整启动项、截图、动效、缓存及通知，手动查询 GitHub 成功构建。待真机体验验证。
CI #314 (52339505041, b8a70d9) 主机测试和 Switch 构建通过。设置读写本地模拟 32 组通过。已部署并回读，SHA256 3B9A97AC3748DBE3BACCF0D593B642499154B0274315C44E168DBAAAC42808A7，旧版备份已校验。真机交互、联网更新检查及空间不足场景待实测。

## v0.3.1
恢复资源原始链接。网盘改为名称、类型、大小列表，触摸名称和大小或 R3 切换服务器排序，按排序隔离缓存和预取。独立线程读取容量和昵称，头像仅从限定 HTTPS 域名读取且不落盘，失败显示首字。多选工具栏保留。补充游戏库加载占位和网盘列表裁切。仅合成样例测试，真实账号字段、大小排序需真机验证。

## v0.3.2
更新检查改用完整提交首行，避免 GitHub 截断版本号。用公开 API 返回的 #314 数据在 Windows 提取实际 C++ 解析段，当前和旧版判断均通过。网盘切换排序无缓存时显示占位，加载失败仍可改回名称排序。
CI #315 和 #316 主机测试与 Switch 构建通过。最终部署 #316 (52341992206, 72cd23e)，回读 SHA256 146B27E904B44CA2722967BCC914D6AE259CE5E685317F57D7AEFA63DC0B7EFC。Windows 提取列表代码模拟 10100 次焦点位置及名称、大小表头和 R3 通过，未实测账号和触屏。

## v0.3.3
网盘增加鼠标指针、表头和文件悬停、账号栏点击刷新。大小顺序异常时本页稳定排序并标明范围。下载完成提醒覆盖浏览、设置和网盘，避开全屏截图。并发启动时扣除运行中任务的剩余写入和分段合并预算，空间紧张时保留排队，单文件续传按剩余字节核算。加入排序、空间边界测试。未导出 Switch 账号会话，真实网盘数据和交互待实机验收。
CI #317 (52343429459, 6f6fcf8) 主机测试与 Switch 构建通过。Windows 本地模拟 202 组排序、10000 组并发空间预算通过。已部署并独立 FTP 回读，SHA256 90997E871D7CC1AA204542FC973787501C98BE2F21ED7A16B0A6F83DF1A0F5EA。

## v0.4.0
合并原定 v0.3.4 至 v0.4.0 的界面改进。共享行、滑动开关、空状态、焦点、颜色与动效。游戏库来源标签、筛选摘要和 Y 清除、游戏信息标签。详情渐变、资源图标与原始链接、介绍排版、截图回弹。网盘分段路径、两行文件名、按实际返回显示修改时间并支持本页排序。下载列表、进度动画、操作菜单、错误提示与 SD 空间条。设置内可二次确认恢复偏好，保留账号、队列与收藏。下载及续传核心不变。真实账号字段、动画帧率和手柄触屏体验待实机确认。
修复 #318 编译报告的主题间距重定义。补充网盘图片、视频、游戏包、压缩包和文档图标与属性类型。
CI #319 (52346859450, 5d0398f) Switch 成功，外部站点 HTTP/2 错误后重跑主机测试通过。部署并独立 FTP 回读 SHA256 FA0EC0F468679739B0027BC9B3910CBA635AF2A85136D46147A84E77AADB84A7。Windows 提取代码模拟 202 组日期排序、64 组路径布局、101 个进度目标和关闭动效，设置 32 组读写和 10 行触控范围通过。路径显示根目录和末四级。时间字段仅在当前页提供有效值时显示。未实测掌机帧率及真实网盘交互。

## v0.4.1
统一对话框、标题、确认/返回/危险操作按钮、勾选框、主题切换、进度条和翻页控件。分享入口与确认共用按钮坐标，修复轻触映射后被清空、横向拖动误选和链接列表页偏移。网盘批量操作排除按钮间隙，退出账号新增确认。清理缓存及恢复偏好使用独立确认弹窗，屏蔽底层导航。登录验证码仍不提交。新增 tests/ui_controls_test.cpp，覆盖弹窗、批量按钮边界、分页与拖动取消。
CI #320 (52360011819, 647be0e) 主机测试、Switch 编译与 NRO 校验通过，已下载并确认 v0.4.1，SHA256 F62E6DF702FD56F7488C6BE9FF2B93C0297CEC05C16D120E4B8A60915A7F729C。首次部署 FTP 列目录超时，未写入设备或回读，上次成功 v0.4.0。计划任务仍启用，后续请检查 last-success.txt。真机触控及两种主题视觉待确认。
FTP 恢复后已部署 #320 v0.4.1，独立回读 SHA256 F62E6DF702FD56F7488C6BE9FF2B93C0297CEC05C16D120E4B8A60915A7F729C 与构建产物一致，备份与 v0.4.0 一致。

## v0.4.2
尼尔三段合计 11688841028 字节，旧输出停止于 4294739222，符合 FAT32 限制，文件系统类型未确认。Switch 大文件改用 BigFile。分段完整可手动离线合并，保留原分段直到输出成功。下载管理增加待处理和合并进度，分享页汇总所选大小，转存下载后由用户手动安装。待 CI 和真机验证。

v0.4.2 main 91466a7 Actions #323 (52363721533) build 和 host-tests 通过。已下载并核对 NRO 版本、SHA256 25800C06CBBC600E4513DD19F72C92A201AF4AC601EF812D33DA8D3ACE4BBB39。首次部署 FTP 不可达，最后回读 v0.4.1。恢复后核对 NtreamDeploy/last-success.txt。真机验证请选中尼尔任务，A → 合并文件，检查输出大小，勿删除任务。

## v0.4.8
合并交付下载管理更新。筛选计数、游戏分组、手动排序与等待队列分离、快捷操作、批量重试与合并分开、搜索、历史总容量 160、空间估算、触控滑动、任务诊断。诊断显示 libcurl 运行中的请求数，并非 TCP 连接数。保留原下载目录与手动恢复。v0.4.2 已完成 FTP 校验。v0.4.8 待构建和实机检查。

已补充下载子目录、按任务限速、手动输入 SHA-256 后后台校验、触屏惯性与长按拖动等待任务、长按 A。仅默认队列顺序支持拖动。首次构建 #324 通过，交付以最后一次包含全部功能的 SHA 为准。

v0.4.8 交付版本 main 1a6605a，Actions #325 (52450204949) build 和 host-tests 均成功。版本及校验清单匹配，FTP 部署后独立回读 SHA-256 710E78FF420B1B97D55CA6A9692CA31065F66C9A9FA3F239C0E79AFB79E64B9D。Windows 临时 C++ 测试抽取实际列表方法验证分组、筛选隔离、半选、置顶、选中项、搜索和排序通过。尚未在真机启动验收。验证入口为列表首行向上打开工具、任务详情 X 查看诊断、长按 A 快捷操作。注意下载速度按采样统计，未单测 SD 写入速率；已取消保留独立标签；存储展示为剩余下载和最大单项合并估算。

## v0.4.9
下载管理精简为全部、进行中（含暂停）、已完成和需处理，已取消在全部查看。右上角统一 R3 设置，保留并发、排序、限速、目录和搜索，批量动作集中到多选菜单。完成行和游戏组统一文字标识，不再使用状态勾。Windows 筛选与队列逻辑模拟通过，待构建与真机验证。

Actions #326 (52456645331，a31eddf) 主机测试及 Switch 构建均通过。Windows 模拟四标签、暂停与取消归类、菜单按键及触控通过。FTP 上传 Ntream-52456645331.part 回读 SHA256 282CBBB7AE0D879EB33C7E7E38777844C3CB55CE3536D024C552D4722E14B770，旧版 Ntream.nro 改名被拒，尚未替换。待退出程序后用同一产物部署并回读。

退出应用后 v0.4.9 #326 已成功部署。正式 Ntream.nro 独立 FTP 回读 SHA256 282CBBB7AE0D879EB33C7E7E38777844C3CB55CE3536D024C552D4722E14B770，FC 二进制逐字节比对一致。旧版 v0.4.8 备份哈希匹配。未启动验收。

## v0.4.10
下载设置首层并列并发与单文件限速滑条，独立搜索图标（右杆上推），设置按钮仅文字设置和齿轮。列表及弹窗手柄提示随上下文切换至侧边栏，移除底部提示和旧触控区。Windows 提取代码模拟滑条全部档位、边界拖动、手柄调整和关闭、分组与队列通过。待构建与实机验收。

v0.4.10 Actions #327 (52458147538，58eaa27) host-tests、Switch build 通过。已备份并部署到 Switch，正式文件独立回读 SHA256 9A2D27C75C1F0301DF464E523CF7F336DAA2E5967D2BB451941D2066B2B98B62 与构建一致。尚未真机启动检查。

## v0.4.11
游戏库卡片底部只显示游戏名，长标题仍可两行；语言、地区、补丁版本、DLC 数量、格式等移入右下角最多两行标签。仅展示层处理，保留详情和收藏原始标题。五项 Windows C++ 标题测试通过，待构建和实机验收。

v0.4.11 Actions #328 (52459409439，63602ee) 主机测试和 Switch 构建通过。部署后独立 FTP 回读正式 NRO SHA256 041683CA71C006E21E31E054D55B664BCEDABFD8E810A5DBD1719AE893BE2112 匹配。设备尚未启动检查卡片显示。

## v0.4.12
封面右下角仅单行显示原版或移植、语言、DLC，不显示数量或版本号。游戏名单行、双行按实际字宽分别居中。Windows C++ 八项卡片用例通过。待构建与实机确认。

v0.4.12 Actions #329 (52460295690, 639d285) host-tests、Switch build 通过。部署并独立回读 SHA256 94B8BF5ED9CA969ED0588B3354B60BA5D05AEB0290E1466F81E1EFBD51C7CB28 一致。尚未启动真机检查。

## v0.4.13
分享文件面板增高并拓宽，列表可容纳 11 个短名称，保留长名换行，R3 切换 5×4 图标。网盘右摇杆上推切换视图，R3 保留排序。两处支持触屏切换和方向键网格导航。Windows 控件与换行分页测试通过；待构建和设备验收。

v0.4.13 Actions #330 (52461316377，dfbbd9e) 主机测试及 Switch 构建通过。部署并独立回读正式 NRO SHA256 F259224C4481138E52D6ABDD0A3EEFA9C8AF2217D0A95A1D32F7BB2D9C8CFCE3 匹配。真机启动、手柄及触控操作待验收。

## v0.4.14
分享列表与网盘各自保存 shareGrid 和 cloudGrid，两页 R3 或触摸按钮切换，网盘右杆上推排序。图标视图不重复显示文件夹类型。DLC 标注明确数量，未知时仅显示 DLC。Windows 模拟旧设置读取及 20 组视图/并发读写、13 项标签测试通过。

v0.4.14 Actions #331 (52462249301，0d21033) Switch build 成功，外部站点 HTTP/2 错误后重跑 host-tests 通过。已部署，正式文件独立 FTP 回读 SHA256 2512166A3073FDBCAB915F646BB23CC9B989E56A9FE5D0E75E90D0501486C8DF 一致。未实机启动验证重开两页。

## v0.7.3 候选
暂停释放、空间调度、安装回执、分享分类、多页目录、网盘本页筛选、收藏备份、最近浏览、游戏任务联动、安装记录、设置备份及更新比较。本地策略测试与源码检查，待 Actions 和真机。限制包括常用目录仅本次登录、搜索仅本页、安装状态依赖明确 ID、安装记录仅本次运行、更新仅检查。

v0.7.3 e447c9b，GitHub Actions #332 (52818499467) host-tests 和 build 通过。NRO SHA256 164C2A97EC0F44E5D010B9DDBCF400A4A2B84D65C011255B2B6C02BBB5C78C78。FTP 上传临时文件并回读匹配，重命名旧文件 RNTO 被拒，之后连接超时。最后确认的正式版仍为 v0.4.14。恢复后以正式文件回读和 last-success.txt 为准。未启动验证。
范围限制：分类判断依赖文件名，未展开目录不参与智能选择。搜索只覆盖本页，最近浏览保留 50 个。自定义收藏组、完整搜索历史及跨重启浏览位置、跨源 ID 归并、在线刷新收藏版本、孤立文件分析、安装顺序与安装后按需清包、应用内升级仍需后续开发。安装记录及常用目录仅当次使用。存储统计只检查任务记录。未改原始链接、自动重试策略和用户安装文件。

## v0.8.0
v0.7.3 后续正式 FTP 回读已通过。新增资源分类查看、预检、安装记录持久化、手动安装成功后可选删除、批量安装确认、游戏搜索历史与筛选、分类、浏览位置、网盘目录跨页检索及收藏、存储检查、诊断报告。仅识别明确的 Title ID 与数字更新版本。手动搜索按文件夹范围，分享预检仅顶层，存储扫描不自动删除分段。主机单元测试通过，待 Actions 和真机。

## v0.8.1
v0.8.0 Actions #333 52821714706 0c16b0d 成功，Switch 正式文件回读 09F00FF9D04D71201D3EF317ADBF2848B38F879C002A5C90A8C8EF6348AE0383。v0.8.1 增加收藏页 Y 手动检查（公开页面标注及资源入口，不保证分享可用）、下载联动和文件核实、筛选、批量信息。历史 schema 2 在同一备份文件内分表存储已完成记录，兼容旧记录，旧程序不能读取新格式。使用正式 GitHub Release 资产及 SHA-256 验证后并列安装新版，当前仓库无正式发布包，未进行实际升级。合成元数据与 1024 条记录回归通过。
