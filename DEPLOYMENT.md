# 手动部署与回滚（0.6.6 精确版本限定）

**先读 README 的风险。适配含非官方运行时 Hook；主动关闭、撤销等边缘条件未全部实测。** 仅在自己有权管理且已合法配对的设备上操作。新发布的便携化组合未在其它机器完整复现；以下是明确前置条件、只读预检和受控手动操作指导，不是自动安装命令。不要直接运行 developer-historical 中的旧脚本。

## 1. 验证原版和组件

下载彼此独立的原版 CommunicationShare-Setup.exe 与适配 ZIP，并用 Release 附件摘要核对文件。示例只读命令：

~~~powershell
Get-FileHash -Algorithm SHA256 -LiteralPath .\CommunicationShare-Setup.exe
~~~

原版来自 BetterPCManager v0.6.7，组件版本 0.6.6，66,657,783 B，SHA256 929B3ACB5777AB09B8EC3F5F73286813E961C6C32990FB995BC193C154758274，未签名。不要关闭系统防护。按原项目合法文档安装，确认原版组件能正常工作、现行安装文件及服务路径和版本明确。

本版仅适配两个文件（相对于实际安装的通信共享组件目录）：

| 层 | 目标 | 原版 SHA-256 | 本次适配 SHA-256 |
| --- | --- | --- | --- |
| 连接 | _internal/trace.js | FA23C061AF9AF5E7DF2C31BE724E478ACC0EF4A60539E72D3930E4580E0232A6 | 5FF4B8537222B6FAC293449F31B113D9664DFCE2F3CE9FDE2D5995E31AC5C735 |
| 回落 | RouteService.exe | 27B277371053472A33C4E84E6E45BE7CE7276DA7795D6ACE805762F03817DE07 | 38EFFC2A801F69442935F3920C9605A9A2D00D119652B1EE1998374232626FB3 |

不匹配即停止，不推测其它版本。

## 2. 备份与只读预检

先确保真实独立主网在线且有备用控制方式；正常停止控制面板自动连接、主动断开共享并核实手机端实际关闭、相关共享进程退出。正在手机接管、远程连接依赖当前手机出口或状态不明，一律不操作。不要依赖单纯存在某个虚拟网卡或默认路由判断主网可用。

将安装器生成的两个原版文件分别备份至使用者自己选定的独立目录，保持原字节并核对上表。记录合法服务的现行启动方式、二进制路径与状态，不公开设备、账号、网络或日志。备份不能是当前目标的同一文件、符号链接、重解析点或指向同一文件的硬链接。

使用 tools/Test-Adaptation.ps1 对明确指定的三份文件做只读校验（采用实际路径替换以下占位符）。脚本不会替换、启动服务或检查实际手机/主网状态：

~~~powershell
.\tools\Test-Adaptation.ps1 -Layer Link -Direction Install -Current "CURRENT_FILE" -Candidate "PATCH_FILE" -Backup "ORIGINAL_BACKUP"
.\tools\Test-Adaptation.ps1 -Layer Route -Direction Install -Current "CURRENT_FILE" -Candidate "PATCH_FILE" -Backup "ORIGINAL_BACKUP"
~~~

结果 VERIFIED_FOR_MANUAL_REVIEW 只表示文件长度与摘要匹配；当前服务、网络、备份独立性、权限和风险仍需设备所有者检查。ALREADY_DESIRED 不需要替换；BLOCKED 即停止。未知版本、备份缺失或权限不清不强行继续。

## 3. 受控手动替换及检查

所有管理员变更由拥有设备权限的使用者自行明确确认，工具不自动提权。确认通信共享进程已退出、相关合法服务（回落层使用 CommunicationShareRoute；先在服务管理界面核对准确路径、状态和恢复方式）正常停止并未被活动手机接管使用后，仅替换预检通过的对应文件，在原路径保留备份和权限；不要整目录覆盖。

先处理连接兼容层，确认其新文件 SHA；按正常原厂面板连接及主动断开，核实手机共享确实停止。回落层必须在合法服务路径仍与原安装一致且服务安全停止时替换，核对新 SHA、恢复原服务状态。对于任一步无法确认服务状态、关闭结果或文件版本，立即停止，不继续另一项变更。单层组合并未全部实测。

重新正常连接共享后，先验证单站出口，再在独立备用控制方式可靠且你明确允许的情况下，逐步验证主网断开时接管和恢复；不得自动断开网络做测试。保留 Clash/Mihomo 原配置，不清理配对、不改手机权限、不执行未经确认的原生操作。

## 4. 回滚

出现握手异常、接管失败、连接残留、手机端未关闭或主网无法正常恢复时，先使用原面板正常停止重试并断开，确认手机共享真的关闭、电脑临时连接退出、独立主网和备用控制途径可用。

仅在以上条件成立并有授权的情况下，对受影响层再次预检：

~~~powershell
.\tools\Test-Adaptation.ps1 -Layer Link -Direction Rollback -Current "CURRENT_FILE" -Candidate "PATCH_FILE" -Backup "ORIGINAL_BACKUP"
.\tools\Test-Adaptation.ps1 -Layer Route -Direction Rollback -Current "CURRENT_FILE" -Candidate "PATCH_FILE" -Backup "ORIGINAL_BACKUP"
~~~

对应当前适配哈希、原版备份及路径均一致才进入人工回滚复核。正常停止相应进程/服务，再恢复已核原版；确认文件哈希对应原版、原服务状态和主网/原代理正常。不要用中间版本、未知文件或他人的备份替代。必要时由设备所有者从已核合法原版安装器恢复；遇未知状态停止并寻求帮助。不得在活动手机接管中回滚。

SHA 仅识别指定字节，不证明安全性、适用性或授权。发布流程未在其它机器完整重装/回滚测试；所有主动撤销路径的行为并未完全验证。
