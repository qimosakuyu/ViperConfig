# ViperConfig · 发行说明核验候选 / Release-note candidate

仅供审阅，未修改历史 Release。公开文案核对基线：`11b187f759ed0c2c3f66d1485d0870de2770d51c`。核对范围见[仓库版本说明](https://github.com/qimosakuyu/ViperConfig/releases)。

| 工具 / Tool | 适用范围 / Scope |
|---|---|
| [RazerConfig](https://github.com/qimosakuyu/RazerConfig) · RazerConfig.exe | 日常主力，按型号和连接方式选择支持项。 / Main for supported stock settings. |
| [ViperConfig](https://github.com/qimosakuyu/ViperConfig) · ViperConfig.exe | 毒蝰 V3 Pro 专用。 / Viper V3 Pro specialist. |
| [ViperV4ProConfig](https://github.com/qimosakuyu/ViperV4ProConfig) · ViperV4ProConfig.exe | 毒蝰 V4 Pro 专用（有线 00E5 / 接收器 00E6），不是炼狱蝰蛇 V4 Pro（00BE / 00BF）。 / Viper V4 Pro, not DeathAdder V4 Pro. |

Windows x64。同一时间只运行一套。普通调参不用刷固件；DPI、回报率、LOD 和按键等支持情况以型号、连接方式和读取状态为准。 / Use one tool at a time. Supported stock settings do not require a firmware update.

## 公开附件和离线记录 / Public assets and test records

| 公开标签 / Published tag | 附件 / Asset | SHA-256 | 附带 SHA256SUMS.txt |
|---|---|---|---|
| [v1.15.09-r4](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r4) | `ViperConfig.exe` · 150,016 B | `772ab24461cdeac41f5b78cf4245265dc2775d04c2f2706d2e24a3de8cac9182` | 有 / Yes |
| [v1.15.09-r5-rc2](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r5-rc2) | `ViperConfig.exe` · 251,392 B | `04fea0322e4712fcf04fb105dc179bccd7e0547989f57e8dfd54f7c212f98f11` | 有 / Yes |

- **v1.15.09-r4**：历史发行说明：141 项设置检查，14 + 2 项传输与握手检查，本轮未重跑旧标签。
- **v1.15.09-r5-rc2**：公开预发：154 项设置检查，14 + 2 项传输与握手检查及 L3/R3–R5 回归；[CI Gate #52047220316](https://github.com/qimosakuyu/ViperConfig/actions/runs/52047220316)。

没有独立校验清单附件的标签，请直接核对 GitHub 公开附件摘要。摘要只对应各自标签的 EXE，不能用于本地重编，不代表真机已验收。 / Public asset digests identify the matching builds only.

LAB3 及后续候选构建、mock 结果和摘要不得套到历史标签。本轮未对历史稳定版源码做完整回归，未验收真机刷写、掉电或恢复。


## 编辑备注（不放入旧标签正文）

本地 LAB3 UI 候选仅做配置界面回归。F2 将当前回报率与已保存值分开，未确认显示 -1；刷新按上次读取状态区分撤销与重连。以上改动不属于旧版发布说明。本文不包含新版本号、正式附件或发布授权。
