# 来源、署名及第三方声明

- 本项目维护者账号 clemencecharlotte；非官方适配，不代表华为、BetterPCManager 或其它第三方产品的官方立场。
- 上游 BetterPCManager，原作者维护者账号 lqsxy：https://atomgit.com/lqsxy/betterpcmanager
- 参考 [v0.6.7 永久提交](https://atomgit.com/lqsxy/betterpcmanager/commit/fee17b6e5b0c0e42a4439693ef02eaa0c98a0bf6)，核查时 main/v0.6.9 为 [永久提交](https://atomgit.com/lqsxy/betterpcmanager/commit/4efc4a1ae9e23b2479b8afef39f77e49bdc4e5e9)。平台 [AtomGit 服务条款](https://docs.atomgit.com/docs/help/home/protocol/terms-of-service/) 非上游作品许可。
- 所查上游版本未见标准开源许可证声明。维护者确认本次指定上游衍生内容、原安装器及相关运行库已获得公开再分发授权；该确认不替原权利人对所有下游使用行为重新授权。
- adaptation/trace.js 与 adaptation/RouteService.cpp 是经授权的上游衍生完整源码；发布适配包的 RouteService.exe 为其本地构建衍生产物，不适用根目录新增 MIT。两完整实机适配文件的 SHA 与历史实际验证文件相符，源归属和许可按本说明及 LICENSE_SCOPE.md。

## 原版安装器

上游 v0.6.7 发布资产 [CommunicationShare-Setup.exe](https://atomgit.com/lqsxy/betterpcmanager/releases/download/v0.6.7/CommunicationShare-Setup.exe)，[Release API](https://api.atomgit.com/api/v5/repos/lqsxy/betterpcmanager/releases/tags/v0.6.7) 给出 66,657,783 字节和 SHA-256 929B3ACB5777AB09B8EC3F5F73286813E961C6C32990FB995BC193C154758274，与本机两份原始文件一致，组件产品版本 0.6.6。未重新封装，Windows Authenticode 为 NotSigned，不称华为官方签名或经过安全认证。未独立逐件解包检查此安装器内部文件。

## 第三方许可

third_party/licenses/ 的 13 份文件为已安装原版组件的许可通知目录中的明确文件，逐字节保存，不是从本次安装包内逐件抽取比对的结果。安装器原始字节不变，随附原许可应保留；各组件分别适用其许可及义务，包括：

- btree v1.1.3：Apache 2.0；gVisor：Apache 2.0 及 MIT 相关声明；
- Frida：wxWindows 3.1；Go、x/sys、x/time：BSD 系列许可；
- tun2socks v2.6.0、WireGuard Windows、Go Wintun/WireGuard：MIT；
- Wintun 独立预编译许可；PyInstaller/Python 多层许可。

以所附原始许可文本、实际组件文件和相应版权声明为准，名称罗列不构成新许可。未复制整个本机安装树、私有配置、原始日志、备份、中间版本、密钥或用户数据，也不单独发布裸 Wintun DLL。

历史开发脚本另存于 developer-historical/，存在旧固定路径和实际副作用，不能作为可直接执行的安装入口；混合和衍生材料不默认重新许可。MIT 只覆盖本项目独立原创内容（详见 LICENSE_SCOPE.md），不改变上游、原厂及第三方材料的权利。名称仅用于说明来源/兼容环境。
