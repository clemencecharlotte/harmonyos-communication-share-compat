# RouteService 的独立构建说明

适配源码 adaptation/RouteService.cpp 是经授权的 BetterPCManager 上游衍生源码，不受本仓库新增 MIT 覆盖。参照原开发环境，在自己明确选定的隔离构建目录内拷贝该源码，使用 Visual Studio x64 Native Tools 命令提示符（C++17、Windows SDK；标准工具链自合法渠道取得）进行本地编译。不要在实际安装目录构建，也不要以构建为由停止或替换运行服务。

来源及源码 SHA-256：6223240D313FAD7120F0978C897A456748B5C7964DD3A4D58CCA691B48EFE226。

原本地构建采用以下编译选项：

~~~bat
cl /nologo /W4 /utf-8 /O2 /MT /EHsc /std:c++17 /guard:cf /Fe:RouteService.exe RouteService.cpp /link /DYNAMICBASE /NXCOMPAT
~~~

此命令只编译，不要运行新生成的 RouteService.exe，不要把它直接复制到正在使用的通信共享安装。源文件及编译环境、工具链的差异可能影响产物字节：本次公开实机验证二进制的 SHA-256 为 38EFFC2A801F69442935F3920C9605A9A2D00D119652B1EE1998374232626FB3，173568B；编译成功不代表字节相等或完成实机验证。任何非该精确 SHA 的新构建均不属于本版已验收可部署文件，不强行替换。

历史编译命令另见 developer-historical/Failover/Build.cmd；该旧脚本会编译并运行产物，固定开发环境且可能触发实际网络相关操作，不建议直接执行。使用上述独立编译步骤即可。trace.js 已提供精确实测脚本，只需核验摘要；无需运行历史生成器 build.py 或复制整树运行库。
