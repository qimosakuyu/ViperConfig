# ViperConfig · Razer Viper V3 Pro

> **提示 / Note**：本仓库为毒蝰 V3 Pro 早期单机型工具；如需多型号支持、最新协议加固或硬件帧同步，请优先使用统一版 **[RazerConfig](https://github.com/qimosakuyu/RazerConfig)**。

轻量、离线的 Windows x64 原生 Win32 配置工具（零外部运行时依赖），内置中英文双语界面，参考 OP1 8k v2 四页布局。**原厂固件开箱即用，无需刷机**；若设备刷有 **v1.15.09 livehook**（或 v1.15.08）固件，则自动开放实时传感器寄存器项。

An offline, single-file native Win32 x64 configuration utility for the Razer Viper V3 Pro with bilingual EN/ZH UI. **Works out of the box on stock firmware**; automatically enables live sensor register controls on **v1.15.09 livehook** (or v1.15.08).

## 界面预览 / Preview

![基础设置 / Basic Settings](assets/preview.png)

![高级传感器与动态灵敏度曲线 / Advanced Sensor & Dynamic Sensitivity Curve](assets/preview-curve.png)

## 快速开始 / Getting Started

前往 [Releases 最新版本](https://github.com/qimosakuyu/ViperConfig/releases/latest) 下载发布压缩包，解压并运行 `ViperConfig.exe`。接好有线鼠标，或晃动无线鼠标唤醒接收器后点 **刷新 / Refresh**。首次修改前建议先点 **导出 / Export** 备份当前板载基线（导出采用临时文件写入并回读验证后替换，失败不会破坏旧备份）。可使用 `ViperConfig.exe --preview --zh` 或 `--preview --en` 进行离线预览（不访问任何 HID 设备）。

> **测试状态提示 / Testing Note (`v1.15.09-r4`)**：本次迭代在 `v1.15.09-r2` 基础上完成了增量缺陷闭环（覆盖已有备份防丢项保护、导入后旧草稿刷新防复活、空配置/全跳过导入保护、`-1` 非法值导入校验收口、静止死区 `220` 与高 DPI 平滑 `221` 未收录只读占位项及跨路径回归），PAW3950 传感器过滤项（落地平滑 `0C:4D+18:54`、静止死区 `06:6B`、高 DPI 平滑 `0D:4F`）与接收器双槽状态/版本（`00:BA` / `00:93`）均已通过全量离线单测（`151 + 16` 项）、双语 `--selftest`（断言至 `143`）与独立静态源码复审（PASS），但**作者暂未在真机上实测 `r2/r3` 新增选项**。请务必先导出 `.v3p` 备份再测试，如追求已真机完整验收的上一版，可下载 [`v1.15.09`](https://github.com/qimosakuyu/ViperConfig/releases/tag/v1.15.09)。使用本工具修改板载或实时寄存器请自担风险。

## 固件支持 / Firmware Support

| 功能 / Feature | 原厂 / Stock | v1.15.09 livehook |
|---|---|---|
| 有线/无线回报率（无线双态持久化验证） / Polling rate (runtime + persistent) | 原生 / Native | 原生 / Native |
| 板载 1–5 档独立 X/Y DPI 与快速切档 (`04:00`) / Onboard 1–5 CPI stages & quick switch | 原生 / Native | 原生 / Native |
| 对称与非对称 LOD（首次切换自动预填 2/1） / Symmetric & asymmetric LOD | 原生 / Native | 原生 / Native |
| 动态灵敏度（经典/自然/跳跃/自定义四预设 + GDI 实时曲线画布、起效速度阈值 `0B:12/92`、`0–250`、自定义 5 控制点 `0.25x–3.00x` 拖拽与 `0B:13/93` 250 点浮点读写回读）、原生角度微调（-44..44） / Dynamic sensitivity (4 presets, GDI canvas, `0B:12/92` onset, 5-node drag `0.25x–3.00x`, `0B:13/93` 250-point readback, `[0.10, 5.00]` protocol range) & angle | 原生 / Native | 原生 / Native |
| 休眠（0–65535 s）、电量、充电状态 (`07:84`)、低电阈值 / Sleep, battery, charging | 原生 / Native | 原生 / Native |
| 无线接收器 LED 灯效模式 (`07:90/10`)、双槽在线位 (`00:BA` / `00:B8`) 与双槽版本 (`00:93`) / Receiver LED, dual-slot link & versions | 原生 / Native | 原生 / Native |
| 双层按键映射读取（双层基线校验）与共享字段安全同层复制 / Dual-layer mapping read & safe copy | 原生 / Native | 原生 / Native |
| 配置文件导入导出 (`.v3p`，`ViperProfile 2` 含 `CustomCurve250` 250 点无损存储并自动兼容旧版 `ViperProfile 1`)、点击测试与主机回报测速 / Profiles (`ViperProfile 2`, v1 compatible) & Raw Input timing | 主机 / Host | 主机 / Host |
| 传感器帧率（全 14 张固件模式表识别 + 自定义提示）、Motion Sync / Sensor FPS & MS | — | 需要接口 / Hook |
| CPI 降档 (`05:44`)、落地平滑 (`0C:4D + 18:54`，含模式原值识别)、静止死区 (`06:6B`)、高 DPI 平滑 (`0D:4F`)、直线修正、禁止传感器休眠 / Downshift, landing smooth, rest deadzone, high-DPI smooth, snapping | — | 需要接口 / Hook |

## 边界说明 / Technical Notes

- **实时传感器设置与模式切换**：高级传感器寄存器项（FPS、Motion Sync、CPI 降档、落地平滑、静止死区、高 DPI 平滑、直线修正、禁止休眠）为当前模式实时写入。切换 DPI 档位、回报率、低电模式或传感器复位后，固件可能重新加载内置模式表并覆盖这些实时寄存器；本工具在同一次应用同时修改 DPI/回报率与传感器项时会自动分阶段刷新基线，但无法承诺跨休眠或跨模式永久保持。多寄存器项写入半途失败时会自动尝试有限回滚并强制回读确认。
- **FPS 预设与实测含义**：完整识别固件 14 张运行期模式表组合（`14 02 02`、`25 01 01`、`28 01 01`、`28 02 01`）、出厂高帧（`14 01 01`）以及 20K / 13K 候选 / 动态预设；未收录组合显示「自定义配置」，不会留白。Raw Input 测速记录主机收到移动报告的到达间隔，不等同于传感器光学 FPS。
- **BUSY 状态兼容**：配合 **v1.15.09** 固件，SPI 总线忙返回 `status=0x03 + 0xBB` 会自动退避重试，不再误判为原厂兼容模式。
- **动态灵敏度曲线与配置范围**：GDI 实时曲线画布支持自定义模式 5 控制点交互拖拽编辑（`0.25x–3.00x`），协议与 `.v3p` 读写支持 `[0.10, 5.00]` 单精度浮点数组并拒绝 NaN 与越界值。`.v3p` 仅保存已验证的板载/接收器设置，优先使用 `CustomCurve250` 无损保存 250 点曲线（向下兼容旧版 `CustomCurveNodes` 五节点格式）；当自定义曲线未成功读取时，禁用拖拽、重置、草稿还原与曲线提交，导出也会省略曲线字段以防止未知基线或旧备份被静默覆盖。不含设备身份、按键映射或未公开原始数据；兼容 LF 与 CRLF 行尾。
- **部分应用与草稿保护**：遇到首个失败或设备断开时停止后续写入并保留未确认的编辑草稿，不会静默清空；此前已确认写入的项目可能继续生效。
- **休眠与接收器灯效**：休眠协议支持 0–65535 整秒（极端值行为以真机为准）；接收器 LED 支持 0–3 档，具体颜色与灯效表现以实机为准。

## 编译与离线验收 / Build and Test

需要 Windows PowerShell 与 **x64 TinyCC** 或 **MinGW-w64 GCC**：

```powershell
.\build.ps1
.\build.ps1 -Compiler '<path-to-tcc.exe>'
.\build.ps1 -Compiler gcc
```

脚本会自动运行 `check-settings.c`（`151` 项设置层检查）与 `check-transport.c`（`14 + 2` 项传输层与握手单测）、校验 AMD64 PE 架构，并运行中英文 `--selftest` 后生成 `ViperConfig.exe`。

## 关联仓库 / Related Repository

- **[ViperV3ProFirmwareTools](https://github.com/qimosakuyu/ViperV3ProFirmwareTools)**（独立仓库，不含任何厂商二进制）：仅用于可选生成 `v1.15.09 livehook` 固件或 `StockRollback v1.14.00_r2` 原厂回滚包。**原厂固件开箱即用，无需刷机**；如需解锁实时传感器寄存器扩展功能或回滚原厂固件，可前往该仓库了解。

## 免责声明 / Disclaimer

本项目为独立社区开源工具，与 Razer 及 PixArt 无任何隶属或背书关系。发布包仅含主机端工具与源码，不含厂商固件或升级器。修改板载配置请自担风险。

## 中英使用说明与功能详解 / Bilingual Usage & Feature Guide

- 完整功能开/关对比、专业术语说明、大白话解读及中英使用步骤，请查看：[USAGE_AND_FEATURES_ZH_EN.md](./USAGE_AND_FEATURES_ZH_EN.md)
- Full Chinese/English feature breakdown (ON vs OFF, technical + plain language) and step-by-step usage guide: [USAGE_AND_FEATURES_ZH_EN.md](./USAGE_AND_FEATURES_ZH_EN.md)

<!-- LEGAL-NOTICE:START -->
## 免责与合规边界 / Disclaimer & Boundaries
- **非官方与商标 / Non-Affiliation**：独立社区项目，与 Razer Inc. 无关联或背书，商标归原权利人所有；依据本仓 [LICENSE](LICENSE)（非商用许可）按原样（AS-IS）提供，底层配置写入风险自担。
- **纯用户态与反作弊边界 / User-Mode HID Only**：仅通过标准用户态 HID/WinUSB 读写设备参数，零内核驱动、零游戏进程注入/内存读写、零宏或自动化；建议写入板载后完全退出程序再启动竞技游戏，反作弊与赛事合规由用户自负。
- **免费防骗 / Free & Anti-Scam**：完整源码与官方发布包均在 GitHub 免费获取，严禁商用与二手平台付费倒卖；第三方渠道文件不保证未被篡改，作者不提供付费售后。
- **权利人通道与完整条款 / Contact & Full Terms**：权利人如有异议请通过 [GitHub Issues](https://github.com/qimosakuyu/ViperConfig/issues) 联系核实处理；完整条款见 [DISCLAIMER.md](https://github.com/qimosakuyu/qimosakuyu/blob/main/DISCLAIMER.md)。
<!-- LEGAL-NOTICE:END -->
