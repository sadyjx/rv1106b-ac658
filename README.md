# AC658 / AB5682C_240

Bluetrum AB5682C 手表 SDK（工程 `AB5682C_240`）的本地构建树。源码解压在 `sdk/`，不改 `data/` 里的原始压缩包。

`sdk/` 单独放一层，是因为 zip 里的树根是 `app/`（`platform/`、`projects/` 都在其下）。放到 `ac658/sdk/app/` 后，工具链、wine 前缀和源码互不覆盖，`data/` 仍只做只读资料。

## 目录

```
ac658/
  Makefile              转到下面的工程 Makefile
  build.sh              make -j$(nproc)
  README.md
  .wine/                WINEPREFIX（不入库）
  tools/rv32-toolchain/ RV32-V2（不入库）
  data/                 原始 zip / 手册（不入库）
  sdk/app/              SDK 源码
    projects/AB5682C_240/Makefile
    projects/AB5682C_240/Output/bin/app.dcf   最终烧录包
```

## 用法

工具链是 Windows PE32，用 wine 跑。前缀和编译器路径已写在工程 Makefile 里：

- `WINEPREFIX=/home/yjx/rv1106b/ac658/.wine`
- `tools/rv32-toolchain/RV32-V2/bin/riscv32-elf-gcc.exe`（gcc 10.2.0）

```sh
cd /home/yjx/rv1106b/ac658
make -j"$(nproc)"    # 或 ./build.sh
make clean
```

也可以进入工程目录：

```sh
cd sdk/app/projects/AB5682C_240
make -j"$(nproc)"
```

产物：`sdk/app/projects/AB5682C_240/Output/bin/app.dcf`。

`make clean` 只删 `Output/obj` 和 xmaker/链接产物（`app.rv32`、`app.bin`、`app.dcf`、`map.txt`、资源 bin、生成的头文件）。`ui/`、`res/`、`*.xm`、`header.bin`、`updater.bin` 这些构建输入会保留。

增量编译靠各 `.c` 的显式规则和 `gcc -MMD` 依赖文件。改一个源文件再 `make`，只重编该文件并重新链接。

## 和 Code::Blocks 的对应关系

- 编译参数、include、源文件顺序来自 `app.cbp`。
- `prebuild.bat`：对 `ui.xm`、`ui_external.xm`、`res.xm`、`xcfg.xm` 执行 `xmaker -b`，并把 `ui_external.bin` 改名为 `app.xbf`。
- `ram.ld`、`app.xm` 用 `gcc -E -P -x c -c` 预处理，分别得到 `Output/obj/ram.o`（链接脚本）和 `Output/bin/appxm.o`。
- 链接用 `riscv32-elf-ld`，不是 gcc。RV32-V2 的 `lib/gcc/riscv32-elf/10.2.0/` 里没有目标机 `libgcc.a` / `libc.a`（只有 MinGW32 宿主的 libgcc）。SDK 闭源库已带运行时，直接 ld 即可。
- 目标文件必须按 `.cbp` 的 Unit 顺序链接，按文件名排序会让 `.text` 少 2KB。
- `postbuild.bat`：`objcopy` 出 `app.bin`，`xmaker -b appxm.o` 出 `app.dcf`，再 `xmaker -b download.xm`。不调用 `C:\upload\upload.bat`。
