# 第三方依赖

nlohmann/json v3.12.0，MIT 许可，原始单文件头及许可文件随仓库保存。

- 项目 https://github.com/nlohmann/json
- 来源 https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
- json.hpp SHA-256 `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63`

现有 Switch 二进制还链接 devkitPro 提供的 libnx、libcurl 和 zlib。正式发布前仍需完成全部依赖许可审查。

libwebp 1.6.0（BSD-3-Clause）：Actions 从 https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz 获取并验证 SHA-256 e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564 后交叉编译；COPYING、PATENTS 随产物提供。主机测试使用系统 libwebp-dev。

zstd 1.5.6（BSD-3-Clause 或 GPL-2.0 双许可，按 BSD-3-Clause 使用）：用于解压 NSZ/NCZ 的 zstd 流。Actions 从 https://github.com/facebook/zstd/releases/download/v1.5.6/zstd-1.5.6.tar.gz 获取并验证 SHA-256 8c29e06cf42aacc1eafc4077ae2ec6c6fcb96a626157e0593d5e82a34fd403c1 后交叉编译静态库；LICENSE 随产物作为 ZSTD.LICENSE 提供。主机测试使用系统 libzstd-dev。

## quirc
Vendored unmodified lib/ sources and LICENSE from https://github.com/dlbeer/quirc at v1.2, commit 542848dd6b9b0eaa9587bbf25b9bc67bd8a71fca. ISC license. Used for local QR recognition only.

## 内置根证书
resources/gamer520-root-yr.pem 与 resources/qrserver-root-ye.pem 取自
https://letsencrypt.org/certificates/（ISRG Root YR、ISRG Root YE 自签根），
仅用于上述两个公开主机的 TLS 信任锚，未修改证书内容。


resources/public-image-roots.pem 为公开图片请求兜底使用的额外信任锚组合（均为自签根证书，内容未修改）：
ISRG Root YR、ISRG Root YE、ISRG Root X1（https://letsencrypt.org/certificates/）以及 GlobalSign Root CA。仅用于封面、截图等公开图片请求。

app/source/icons.hpp 中的图标掩码由 MIT 许可的 Phosphor Icons (regular) SVG
离线栅格化生成（https://github.com/phosphor-icons/core），运行时按主题色着色。
