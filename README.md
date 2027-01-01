# ViperConfig · Razer Viper V3 Pro

> [!WARNING]
> **使用前必读 · 非官方 · 本批仅离线验证**　这是 Windows 配置工具，不是官方驱动。普通调参无需刷固件。误写可能导致按键失效、指针异常或设置丢失。
> [完整风险和责任边界 / Read before use](DISCLAIMER.md) · [许可 / License](LICENSE) · [反馈 / Issues](https://github.com/qimosakuyu/ViperConfig/issues)
> Unofficial Windows configuration tool. Settings may be lost or impair input. Offline checks only; no hardware validation.

**v1.15.09-r6 · Windows x64** · [ViperConfig.exe](https://github.com/qimosakuyu/ViperConfig/releases/download/v1.15.09-r6/ViperConfig.exe) · [SHA256SUMS.txt](https://github.com/qimosakuyu/ViperConfig/releases/download/v1.15.09-r6/SHA256SUMS.txt) · [Release](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r6)

295,424 B · SHA-256: `854daf002e82890cbc6e74cfd81b7cb092aa621f7c9f1bc86f2756da7668c682`

PowerShell：`Get-FileHash .\ViperConfig.exe -Algorithm SHA256`，核对一致后再运行。仅离线验证，未做真机验收。 / Offline tests only; not hardware tested.

> **毒蝰 V3 Pro 专用版 / V3 Pro specialist · v1.15.09-r6 正式版** · [版本、校验与适用范围 / Verification](VERIFICATION.md)

| 工具 / Tool | 适用范围 / Scope |
|---|---|
| [RazerConfig](https://github.com/qimosakuyu/RazerConfig/releases/latest) · RazerConfig.exe | 日常主力，按型号和连接方式选择支持项。 / Main for supported stock settings. |
| [ViperConfig](https://github.com/qimosakuyu/ViperConfig/releases/latest) · ViperConfig.exe | 毒蝰 V3 Pro 专用。 / Viper V3 Pro specialist. |
| [ViperV4ProConfig](https://github.com/qimosakuyu/ViperV4ProConfig/releases/latest) · ViperV4ProConfig.exe | 毒蝰 V4 Pro 专用（有线 00E5 / 接收器 00E6），不是炼狱蝰蛇 V4 Pro（00BE / 00BF）。 / Viper V4 Pro, not DeathAdder V4 Pro. |

Windows x64。同一时间只运行一套。普通调参不用刷固件；DPI、回报率、LOD 和按键等支持情况以型号、连接方式和读取状态为准。 / Use one tool at a time. Supported stock settings do not require a firmware update.

![界面参考，非本轮实机截图 / Reference preview](assets/preview.png)

![界面参考，非本轮实机截图 / Reference preview](assets/preview-curve.png)

## 历史版本与离线记录 / Previous builds

| 公开标签 / Published tag | 附件 / Asset | SHA-256 | 附带 SHA256SUMS.txt |
|---|---|---|---|
| [v1.15.09-r4](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r4) | `ViperConfig.exe` · 150,016 B | `772ab24461cdeac41f5b78cf4245265dc2775d04c2f2706d2e24a3de8cac9182` | 有 / Yes |
| [v1.15.09-r5-rc2](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r5-rc2) | `ViperConfig.exe` · 251,392 B | `04fea0322e4712fcf04fb105dc179bccd7e0547989f57e8dfd54f7c212f98f11` | 有 / Yes |
| [v1.15.09-r5](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09-r5) | `ViperConfig.exe` · 286,208 B | `e8bde7911231e3bdcc6888d6774fc74175e7005a985ce6688401c4c8b63873bc` | 有 / Yes |

- **v1.15.09-r4**：历史发行说明：141 项设置检查，14 + 2 项传输与握手检查，本轮未重跑旧标签。
- **v1.15.09-r5-rc2**：公开预发：154 项设置检查，14 + 2 项传输与握手检查及 L3/R3–R5 回归；[CI Gate #52047220316](https://github.com/qimosakuyu/ViperConfig/actions/runs/52047220316)。

没有独立校验清单附件的标签，请直接核对 GitHub 公开附件摘要。摘要只对应各自标签的 EXE，不能用于本地重编，不代表真机已验收。 / Public asset digests identify the matching builds only.

## 使用说明 / Usage

- `ViperConfig.exe --preview --zh` 或 `ViperConfig.exe --preview --en` 使用模拟数据，不访问物理 HID；直接双击不是离线预览。
- F1 看读回状态；F2 看待应用差异、未确认保存值及覆盖范围；F3 只在预览中模拟缩放；Ctrl+Shift+D 会用诊断文字替换剪贴板。
- `%LOCALAPPDATA%\MouseSuiteHistory` 保存同工具同 PID 的部分已读设置；不能确认的字段可能省略。导入只生成草稿，请先用 F2 核对。它不是完整键位备份、事务回滚或固件备份。
- 预览或界面显示在线时，手动刷新可撤回待重试的回报率保存。若已显示离线，重连后按设备身份和回读结果处理。该行为仅在离线回归与桌面模拟中检查过。
- 离线结果不是设备写入、断电保持或恢复验收。 / Local mock results are not hardware acceptance.

[发行说明校订稿，仅供审阅](RELEASE-candidates.md) · [草稿行为与验证边界](VERIFICATION.md)

## 曲线与导出 / Curves and export

便携配置使用 `.v3p`。五个控制点用于编辑，支持的曲线以 250 点保存；曲线读数不完整时不把空数据当作可恢复备份。导入先载入草稿，不直接写设备。 / A portable profile loads into a draft. The five editing nodes are distinct from the 250-point curve table.

## 构建与资料 / Build and documentation

- Windows PowerShell：`.\build.ps1`。构建回归使用离线模拟检查。
- [中英功能资料 / Technical feature notes](USAGE_AND_FEATURES_ZH_EN.md)。高级传感器能力取决于型号、连接和固件支持，并非通用功能。

<!-- LEGAL-NOTICE:START -->
## 安全红线与免责声明 / Safety Redline & Disclaimer
- **使用前自检 / Pre-Use Check**：修改底层寄存器前请先导出配置备份；知晓非官方工具可能影响保修，风险自担。
- **非官方与零原厂二进制 / Non-Affiliation & No Binaries**：独立社区研究项目，与 Razer Inc. 及 PixArt Imaging 无隶属关系，不含亦不分发任何受版权保护的原厂固件镜像；依据本仓 [LICENSE](LICENSE)（非商用许可）按原样（AS-IS）提供，反作弊与赛事合规由用户自负。
- **免费防骗 / Free & Anti-Scam**：完整源码与脚本均在 GitHub 免费获取，严禁商用与二手平台付费倒卖；作者不提供付费售后，请警惕二次打包篡改。
- **权利人通道与完整条款 / Contact & Full Terms**：权利人如有异议请通过 [GitHub Issues](https://github.com/qimosakuyu/ViperConfig/issues) 联系核实处理；完整条款见 [DISCLAIMER.md](https://github.com/qimosakuyu/qimosakuyu/blob/main/DISCLAIMER.md)。
<!-- LEGAL-NOTICE:END -->
