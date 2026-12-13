# 内封字幕依赖

libass 0.17.5，Windows x64，来自 MSYS2 官方 mingw64 包。其 C ABI 可供本工程的 MSVC x64 调用，和当前 FFmpeg 的使用方式一致。字体查找明确使用 Windows DirectWrite，不依赖用户安装 MSYS2 或配置 fontconfig。

bin 包含 libass 和实际递归依赖的 20 个 DLL（合计约 11.7 MB）。include/ass 来自同一官方包。lib/ass.def 按 libass-9.dll 导出表生成，ass.lib 为 MSVC 导入库，不包含 libass 实现；可在 x64 Visual Studio Developer Command Prompt 中重新生成：

```
lib /nologo /machine:x64 /def:lib/ass.def /out:lib/ass.lib
```

package-manifest.txt 记录下载包的官方地址和官网公布的 SHA256。下载后已逐项校验；gcc-libs、winpthreads 是上游依赖元包，不增加运行 DLL。许可证及包信息保存在 licenses。各 LGPL 库保持动态链接。相应源包可从 https://packages.msys2.org/ 对应包页面的 Source-Only Tarball 获取，构建配方见 https://github.com/msys2/MINGW-packages 。libass 项目地址：https://github.com/libass/libass 。

运行时携带全部 bin/*.dll 和 licenses；WYPlayer.pro 会复制到 Debug/Release 的可执行文件目录。不要混用其他版本的同名运行库。源代码的 libass/FFmpeg 内存均由对应库自己的释放函数归还，避免跨运行库分配和释放。
