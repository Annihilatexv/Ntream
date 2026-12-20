# Ntream v0.0.1 技术验证

- [x] devkitA64 编译成功（[CI #7](https://github.com/Annihilatexv/Ntream/actions/runs/50613498685)）
- [x] 真机启动并显示版本（用户确认冒烟测试通过）
- [x] 按 + 正常退出（用户确认冒烟测试通过）
- [ ] HTTPS 和代理测试
- [ ] 授权网盘测试文件下载
- [ ] FAT32 分片验证
- [ ] 后台服务验证

当前源码增加 HTTPS 验证入口，尚不包含网盘或后台功能。详见 [网盘开发进展](CLOUD_REFERENCE.md)。

## 真机测试

下载 CI #7 的 Ntream-poc，解压并复制 Ntream.nro 至 SD:/switch/Ntream/Ntream.nro。通过 Homebrew Menu 启动，确认版本文字及 + 退出。记录固件、Atmosphère 版本、运行模式及异常。CI 已通过 NRO 文件头检查并上传产物，v0.0.1 冒烟测试已由用户确认通过。
