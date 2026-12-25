# KURO 3.1.1 · 公开版审计 / Public release review

[中文介绍](../README.md) · [English guide](../README.en.md)

## 中文

审计对象为公开源码、测试、构建配置和文档。公开版基于 3.1.1，包含隐私调整，和设备上原有的固件不保证逐字节一致。

- 只导出所需源文件，使用独立 Git 历史和项目署名。排除设备镜像、NVS、个人配置、设备专用脚本、串口日志、诊断记录、私有交接材料及构建输出。预览图由示例数据生成。另有六张实拍图，仅保留设备区域，移除照片元数据。
- 新安装的默认坐标和 UTC 时差均为零。空白密码保留已保存的密码。配置 JSON 不返回网络名、密码、时区、坐标或时间服务器。移除了应用日志中的网络名称、IP、时区和服务器信息。
- 设备端用 ESP-IDF 的随机数接口生成临时热点凭据和表单令牌。主机测试使用可重复的模拟值。设置网页要求浏览器不要缓存页面。
- 本地验证通过 ESP-IDF 5.5.5 的 ESP32-S3 编译、18 组主机单元测试和 13 组模拟整机测试。检查了触摸区域、校时失败、低电保护、日历切换、显示刷新及配置导出。模拟测试不能代替实机检查。

### 仍需注意

设备把网络设置写入 NVS。热点网页通过本地 HTTP 提供，能看到配置页的人可看到当前网络名、坐标和时间服务器。仅在可信环境配置，勿分享闪存备份或配置页截图。固件没有默认启用 NVS 加密。公开仓库的所属账号与活动仍然可见。

混合 WPA2/WPA3 网络上曾观察到 Wi-Fi 认证错误 202。原因尚未确认。自动重试提示不能判断密码是否正确。公开版未做单独实机回归、续航标定或第三方安全认证。

## English

This review covers the published source, tests, build settings and documentation. The public tree contains privacy changes relative to 3.1.1 and is not expected to reproduce a previously installed image byte for byte.

- The export starts with a new Git history and a project author. It excludes device images, NVS, personal settings, device-specific scripts, serial logs, diagnostic captures, private handoff notes and build output. Rendered previews use synthetic inputs. Six additional device photos are cropped to the display area and stripped of metadata.
- Fresh installs use zero coordinates and a zero UTC offset. An empty password preserves the stored value. Configuration JSON omits the SSID, password, offset, coordinates and time server. Application logging of network names, IP addresses, offsets and servers was removed.
- Device builds use the ESP-IDF random number interface for temporary hotspot credentials and form tokens. Host tests use deterministic fixtures. The settings page requests no browser caching.
- Local verification passed an ESP-IDF 5.5.5 build for ESP32-S3, 18 host unit suites and 13 simulated application scenarios. Coverage includes touch boundaries, failed sync, battery protection, calendar navigation, refresh behavior and settings export.

### Limitations

The device stores network settings in NVS. The setup page uses local HTTP and shows the saved network name, coordinates and time server to anyone who can access it. Configure in a trusted environment. Keep flash backups and setup screenshots private. NVS encryption is not enabled by default. Repository ownership and account activity remain visible.

Wi-Fi authentication error 202 was observed on a mixed WPA2/WPA3 network. Its cause is unresolved. A retry message does not establish whether the password is correct. This public build has not undergone a separate hardware regression run, battery calibration or independent security certification.
