# 游戏源接入开发规范

适用版本：v0.0.17 及之后。本文为新增、维护游戏源的长期规范；历史版本的“最新更新／热门推荐”入口说明不再作为新源设计依据。

## 1. 架构原则

- 左侧统一入口为「游戏源」，顶部按照配置顺序显示网站来源。一个网站对应一个稳定的 source ID；同站多个栏目是该源内部的选项，不新增多个顶层来源。
- 以目标网站自己的栏目、分类、标签、排序及分页为准。不要强制网站支持 Ntream 的“最新”“热门”，不要猜测热度、分类 ID 或 URL 参数。
- 游戏源页面只读取当前选定来源、栏目、筛选结果，保留网站返回的条目顺序；聚合搜索独立使用搜索适配器和跨源去重规则。
- 筛选按来源及栏目独立记忆。切换来源或筛选后回到第一页，丢弃旧请求结果；重启后恢复选择。
- 保留共享封面加载、缓存、详情及通用控制逻辑。适配器只负责来源差异，不为每个网站复制整个页面。
- 仅处理有权访问的公开游戏元数据，保持 HTTPS 证书验证和资源限制，不绕过验证码、付费、登录或其他访问限制。

## 2. 新源接入流程

### 步骤 A：调查原站

先记录用户指定的入口页面和实际可访问的栏目。用正常浏览器或公开 API 查看：

| 项目 | 要记录的内容 |
| --- | --- |
| 来源身份 | 稳定 ID、显示名称、HTTPS origin |
| 栏目 | 实际入口 URL、显示名称、默认栏目 |
| 筛选 | 每组名称、全部真实选项、真实参数值、依赖关系、默认值 |
| 请求 | HTTP 方法、实际路径和参数、组合筛选、第一页及后续页 |
| 列表 | 条目容器、标题、详情 URL、封面及懒加载属性 |
| 分页 | 路径或参数、是否有下一页、末页和空结果表现 |
| 搜索 | 是否存在独立且实际可用的搜索 API、关键词编码 |
| 验证 | 调查日期、证据 URL、测试状态、尚未确认的字段 |

逐项操作网站筛选，对比结果与请求；至少检查一个组合筛选及第二页。搜索索引可以作为线索，不能替代实际页面或网络响应。若源无法访问，明确记录原因，不把猜测的请求参数或合成 HTML 标记为真实验证通过。

### 步骤 B：注册来源

编辑 [resources/sources.json](../resources/sources.json)。配置 schema 仍为 1，最多 8 个来源，每个 ID 唯一（建议小写 ASCII、短且稳定）。ID 最长 64 字节，名称最长 64 字节，endpoint 必须是 HTTPS，最长 2048 字节。配置文件最大 64 KiB。

以下是虚构示例，仅展示配置结构：

```json
{
  "schema": 1,
  "sources": [
    {
      "id": "example-feed",
      "name": "示例游戏源",
      "format": "json",
      "endpoint": "https://example.com/games.json"
    }
  ]
}
```

添加到原有 sources 数组，不要覆盖其他源。format 目前只能是 json 或 wordpress。endpoint 是现有通用订阅／聚合搜索入口，并非原生栏目 URL；原生栏目由代码中的 siteRequestUrl 决定。只有网站确实存在可用接口才应填写；若新网站没有兼容搜索接口，需要扩展搜索能力声明及调度逻辑，不能填造假的接口或悄悄请求不相关页面。

SD 卡的 SD:/switch/Ntream/sources.json 若存在，将完整覆盖 ROMFS 内置配置（非合并），重启生效。配置无效时显示错误而不是静默回退。内置新增来源未显示时先检查此覆盖文件。

### 步骤 C：选择适配方式

| 类型 | 实现 |
| --- | --- |
| 标准 JSON 订阅 | 配置 format=json；复用 parseListings 和 requestUrl |
| 标准 WordPress REST API | 配置 format=wordpress；复用通用文章解析与请求 |
| 具有原生栏目／筛选的网站 | 注册来源后，在 core/source/site.cpp 添加网站专用适配逻辑 |

当前 JSON 订阅是完整快照，搜索在本地过滤；WordPress 通用请求每页 20 条。两种通用适配器均没有原生筛选面板。当前代码不是动态插件系统：仅修改 sources.json 不会为未知网站自动生成原生筛选器。

### 步骤 D：实现原生栏目和筛选

当前接口见 [search.hpp](../core/include/ntream/search.hpp)，实现见 [site.cpp](../core/source/site.cpp)。

1. origin：按来源 ID 注册允许的站点 origin。
2. siteFilters(source, prefs)：返回当前来源及栏目可用的 SiteFilter 列表，每组包含 key、label、options（value、label）。第一项为默认值，options 不能为空。使用原站实际的参数值。
3. siteRequestUrl(source, prefs, page)：依据当前选择和网站实际分页规则构建 URL；未知通用来源返回空字符串，继续既有订阅逻辑。不要复制其他站的参数。第一页、组合筛选、URL 编码、末页等都需要测试。
4. parseSiteListings(source, body)：解析列表，生成 SourceResult，按原网页顺序收集 GameListing。若新站 DOM 或文章 URL 结构与已有站不同，增加按 source.id 分派的解析逻辑，不要放宽所有站点的匹配规则。
5. siteGames：将原站条目转换为游戏卡片，保留顺序及来源身份，不使用 aggregateGames 的跨源排名。

筛选键必须具有命名空间，如 example.section、example.console.genre、example.console.order、example.port.genre。不同栏目即使展示相同标签，也应使用独立键，避免选择互相覆盖。不要保存数组下标，保存稳定的原站值。

**当前 UI 容量限制（v0.0.18）：** 顶层最多 8 个来源；原生筛选面板目前按最多 2 组、每页最多 16 项的四列紧凑布局绘制（v0.0.18 增加选项分页）。需要更多栏目层级、筛选组或选项时，先完善可滚动／分页筛选面板、触屏命中区域及手柄导航，然后完整接入原站；不要为了适应现有布局任意删减原站分类。当前 siteGames 调度还以是否存在筛选组判定原生显示模式，若接入没有筛选组的原生网站，应先将该判断改为明确的适配器能力。

### 步骤 E：解析游戏数据

GameListing 至少需要 title、pageUrl、sourceId、sourceName；封面、版本、更新时间、摘要等仅在网站真实提供时填充。不要伪造缺失字段。封面优先采用与卡片匹配的实际缩略图、懒加载地址，再考虑普通 src；正确解析相对路径及协议相对 URL，排除占位图。图片仍交给共享 cover.cpp 下载、解码与缓存。

现有 HTML 解析器针对同源数字文章路径 /123.html、h2/h3 标题链接及关联图片；它并非适用于任意 HTML 的通用 DOM 解析器，且当前不提取真实详情或完整分页状态。新增源需用该站自己的结构验证条目范围，防止侧栏、广告、导航或推荐文章误入列表。只接受允许的 HTTPS URL，过滤重复条目、脚本与无效链接。保留网站原始列表顺序。

现有 HTML 响应上限 4 MiB，最多 200 条；通用 JSON/REST 响应上限 2 MiB。空页面、网络错误、验证码或结构变化应有明确状态；不能将挑战页当作成功游戏列表。当前解析器尚不能可靠区分真实空结果与无法识别的页面，新源应在可取得证据时补足这部分。

### 步骤 F：记忆、加载及性能

复用 BrowsePreferences、siteFilterIndex、setSiteFilter 及 saveBrowsePreferences，不在适配器直接写 SD 文件。当前持久化文件 SD:/switch/Ntream/browse.json，site_selections 保存筛选键和值；latest_source_id 是历史字段，目前保存统一「游戏源」入口的最后选中来源，popular_source_id 仅保留兼容性。

```json
{
  "schema": 1,
  "latest_source_id": "gamer520",
  "popular_source_id": "",
  "site_selections": {
    "gamer520.section": "gameswitch",
    "gamer520.gameswitch.order": "date",
    "gamer520.yzb.order": "modified",
    "switch618.category": "365",
    "switch618.tag": "14"
  }
}
```

配置读取上限 4096 字节、最多 64 个筛选键，每个键和值最多 128 字节；大规模扩源前需要评估并同步调整限制。缺失或已失效的值回退至首项，切换网站不清空其他来源的选择。保存失败须提示，当前会话仍能使用。

网络请求放在后台工作线程，不能阻塞渲染；切源、筛选时隔离旧结果。复用 3 路封面下载、72 张内存缓存、256 槽 SD 缩略图缓存及当前屏优先策略，不为新源另建无上限缓存。封面格式支持取决于现有解码器，不能仅因 URL 存在就视为显示成功。

## 3. 已有来源参考

以下参数是 v0.0.17 代码中的当前映射，作为维护参考；并非宣称原始 HTML、所有筛选及实际响应均已验收。

### Gamer520（gamer520）

| 栏目 | 入口 | 独立保存的排序键 |
| --- | --- | --- |
| Switch 游戏 | https://www.gamer520.com/gameswitch | gamer520.gameswitch.order |
| 移植 N | https://www.gamer520.com/yzb | gamer520.yzb.order |

当前映射：发布日期 date、修改时间 modified、评论数量 comment_count、随机 rand、热度 hot；参数名 order，栏目选择键 gamer520.section。代码生成 /栏目/page/2?order=date 形式的后续页。若原站在栏目中另外提供分类、类型、语言等筛选，调查后按原站规则追加，不使用其他来源的分类补齐。

### Switch618（switch618）

入口：https://www.switch618.com/switch 。当前两组筛选：分类 c2 与标签 t，可组合；全部为空值并省略参数。

| 分类 | c2 |
| --- | --- |
| 全部 | 省略 |
| A级 | 365 |
| B级 | 366 |
| C级 | 367 |
| S+级 | 4 |
| S级 | 364 |
| 合集整合 | 442 |
| 未定级 | 372 |
| 置顶 | 402 |

| 标签 | t |
| --- | --- |
| 全部 | 省略 |
| 动作冒险 | 14 |
| 角色扮演 | 15 |
| 射击游戏 | 17 |
| 格斗类 | 320 |
| 魔改+原版 | 317 |
| 模拟经营 | 11 |
| 策略游戏 | 318 |
| 魔改 | 321 |
| 休闲益智 | 68 |
| 即时战略 | 72 |
| 体育运动 | 101 |
| 赛车竞速 | 92 |
| 街机格斗 | 322 |
| 第一方 | 319 |
| 其他游戏 | 323 |

代码示例：https://www.switch618.com/switch/page/3?c2=365&t=14 。此处保留当前代码的映射；实际组合、分页、标签列表与站点改版情况仍应重新核对。现有 README 记录：已调查网站索引和 618 筛选链接，但未取得原始 HTML，当前测试使用合成 HTML，真机可达性和解析结果待验收。

## 4. 测试与交付

新增来源时在 tests/search_test.cpp 中添加测试。若取得允许使用的真实响应，可保存最小化、脱敏的 HTML／JSON fixture 到 tests/fixtures/，注明来源、采集日期、实际或合成；不要提交 Cookie、账号信息、访问令牌或下载凭据。执行：

```bash
python3 tests/run_search.py
python3 tests/run_http.py
python3 tests/run_cover.py
python3 tests/run_browser.py
```

验收清单：

- [ ] 栏目与全部已确认筛选同原站一致；组合参数、编码、分页正确。
- [ ] 标题、封面、详情链接、来源 ID 正确，网页原始顺序保留。
- [ ] 空结果、无封面、重复条目、无效链接、HTTP 错误、访问验证、异常 HTML 不崩溃、不伪造数据。
- [ ] 切源、切栏目、筛选、翻页时不混入旧请求；重启独立恢复。
- [ ] 手柄与触屏可访问所有选项，长文本不重叠。
- [ ] 现有来源、聚合搜索及封面缓存没有回归。
- [ ] 主机自动测试和 GitHub Actions Switch NRO 构建通过，产物属于 main 对应提交。
- [ ] 真机使用实际网站验证至少两个筛选组合、翻页、切源、封面及重启；记录固件和运行模式。
- [ ] 文档明确区分已确认的网站数据、合成测试、实际网络验证和真机验证。

按 [AGENTS.md](../AGENTS.md) 的交付规范提交。代码变更递增版本并同步版本号与产物名称；仅文档变更不需要改变软件版本。维护本文件中与代码相关的映射及限制，避免说明和代码脱节。

## 5. 新源接入记录模板

复制 [SOURCE_TEMPLATE.md](SOURCE_TEMPLATE.md)，按站点填写后保存到 docs/sources/<source-id>.md。每次更新来源适配器时同步更新记录。未验证项写“待验证”，不要留作隐含通过。

## 6. 原生详情适配（v0.0.19）

扩展 supportsSiteDetail 与 parseSiteDetail，输出 GameDetail（cover、screenshots、links、introduction、error），优先识别目标网站正文区域并排除导航、广告、隐藏、受限内容。保持图片和链接真实来源，限制数量及响应大小；只处理公开可读的合法资源地址，不执行脚本或绕过访问限制。详情 UI 使用共享画廊和纵向滚动、后台加载及缓存；新增网站应先检查真实正文结构并添加 fixture，不能假定 Gamer520 的结构适用于全部来源。
