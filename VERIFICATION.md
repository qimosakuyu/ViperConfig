# ViperConfig · 毒蝰 V3 Pro 专用版 / Viper V3 Pro specialist

**v1.15.09-r6 · Windows x64** · [ViperConfig.exe](https://github.com/qimosakuyu/ViperConfig/releases/download/v1.15.09-r6/ViperConfig.exe) · [SHA256SUMS.txt](https://github.com/qimosakuyu/ViperConfig/releases/download/v1.15.09-r6/SHA256SUMS.txt) · [Release](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r6)

295,424 B · SHA-256: `854daf002e82890cbc6e74cfd81b7cb092aa621f7c9f1bc86f2756da7668c682`

PowerShell：`Get-FileHash .\ViperConfig.exe -Algorithm SHA256`，核对一致后再运行。仅离线验证，未做真机验收。 / Offline tests only; not hardware tested.

主力版是日常入口，专用版只在对应需求下选用。请只运行一套配置工具。普通调参无需刷固件。Only one configuration tool at a time. No firmware update required for ordinary settings.

- 离线预览 / Preview：`ViperConfig.exe --preview --zh`，英文用 `--en`。直接双击不是预览。
- F1 查看读取状态；F2 查看 DPI、回报率与待应用类别；预览时 F3 在三档模拟缩放间循环。Ctrl+Shift+D 会替换剪贴板，复制诊断字段。
- 自动历史路径：`%LOCALAPPDATA%\MouseSuiteHistory`。适用本工具同 PID 的已读配置字段，不含完整按键映射或全部独立操作；不是事务回滚，也不是固件备份。未确认的 DPI、缺少成对读数的抬升/落地距离和不可选的自定义占位项可能省略。导入历史只生成草稿，回报率优先采用已读的保存值；请用 F2 核对后再决定是否应用。普通配置仍支持旧格式。
- 无真机承诺。F1/F2 reflect readback and pending edits; preview data is simulated. History is a partial settings snapshot, not a firmware recovery image.

## 历史文件 / GitHub release digests

- [v1.15.09-r4](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r4) · ViperConfig.exe · `sha256:772ab24461cdeac41f5b78cf4245265dc2775d04c2f2706d2e24a3de8cac9182`
- [v1.15.09-r5-rc2](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r5-rc2) · ViperConfig.exe · `sha256:04fea0322e4712fcf04fb105dc179bccd7e0547989f57e8dfd54f7c212f98f11`
- [v1.15.09-r5](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r5) · ViperConfig.exe · `sha256:e8bde7911231e3bdcc6888d6774fc74175e7005a985ce6688401c4c8b63873bc`

以上校验值只对应各自标签下的 EXE，不适用于本次正式版或本地重编文件。

## 操作边界 / Draft behavior

1. F2 只读草稿。回报率有两种值：设备当前使用的值和设备报告已保存的值。待重试时没有确认的保存值会显示为 `-1`；这不是频率。计数不含独立操作。
2. 界面显示在线或正在预览时，手动刷新会撤销待保存重试；已显示离线时，刷新用于重连，同一设备回读确认后再清除重试。判断依据是上次读到的状态，不保证即时发现休眠。
3. 导入不含回报率的配置不应清掉原重试。历史快照有工具及 PID 限制，不能代替同一物理设备的身份核对。空白、超范围或尚未输入完的阈值切换语言/缩放后仍保留；请先纠正再检查。

F2 inspects drafts only. A stored value of -1 means unconfirmed. Manual refresh discards retry state in preview or when last seen online. Reconnecting from a known offline state preserves the retry for readback. Importing a profile without a polling field does not cancel it.

[历史版本发行说明校订稿](RELEASE-candidates.md) 只供审阅，不是新版本公告。配置工具不包含固件恢复服务。旧合集中的 31 个更新器均暂停使用；硬件异常请核对型号并联系[雷蛇支持](https://mysupport.razer.com/)。
