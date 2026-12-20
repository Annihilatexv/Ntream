# 第三方依赖

nlohmann/json v3.12.0，MIT 许可，原始单文件头及许可文件随仓库保存。

- 项目 https://github.com/nlohmann/json
- 来源 https://raw.githubusercontent.com/nlohmann/json/v3.12.0/single_include/nlohmann/json.hpp
- json.hpp SHA-256 `aaf127c04cb31c406e5b04a63f1ae89369fccde6d8fa7cdda1ed4f32dfc5de63`

现有 Switch 二进制还链接 devkitPro 提供的 libnx、libcurl 和 zlib。正式发布前仍需完成全部依赖许可审查。

libwebp 1.6.0（BSD-3-Clause）：Actions 从 https://storage.googleapis.com/downloads.webmproject.org/releases/webp/libwebp-1.6.0.tar.gz 获取并验证 SHA-256 e4ab7009bf0629fd11982d4c2aa83964cf244cffba7347ecd39019a9e38c4564 后交叉编译；COPYING、PATENTS 随产物提供。主机测试使用系统 libwebp-dev。

## quirc
Vendored unmodified lib/ sources and LICENSE from https://github.com/dlbeer/quirc at v1.2, commit 542848dd6b9b0eaa9587bbf25b9bc67bd8a71fca. ISC license. Used for local QR recognition only.
