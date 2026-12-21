# Ntream 开发交接记录

更新日期：2026-12-21。本文是当前开发状态及后续 Agent 的入口；历史开发计划不是实际完成情况。接手时先核对 main 最新提交以及本文件更新日期。

## 1. 当前基线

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
