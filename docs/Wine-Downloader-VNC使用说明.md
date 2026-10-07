# Wine 里看和点 Downloader

这台 Ubuntu 的图形是 Wayland（Mutter + Xwayland，显示号 `:0`）。Downloader 跑在 Wine 里。Windows 上通过 SSH 隧道连本机的 x11vnc，看的是同一个 X 画面。

不要用编译工具链那个前缀 `ac658/.wine`。烧录程序只用 `ac658/.wine-dl`。

## 1. 前置

CH340 已经在：`/dev/ttyUSB0`，驱动 `ch341-uart`。用户 `yjx` 在 `dialout` 组里。新加的用户要重新登录后组才生效，着急就用 `sg dialout`。

Wine 前缀（32 位，已装 .NET Framework 3.5，目录里有 `v3.5`）：

```text
/home/yjx/rv1106b/ac658/.wine-dl
```

串口映射已经做好，不要改成别的口：

```text
.wine-dl/dosdevices/com3 -> /dev/ttyUSB0
```

程序目录（zip 解在仓库里，不是 `/tmp`）：

```text
/home/yjx/rv1106b/ac658/tools/Downloader_v3.3.3/Downloader.exe
```

## 2. 启动

先只关掉 `.wine-dl` 里的 Wine。`wineserver -k` 看的是当前 `WINEPREFIX`。没导出前缀就敲，会去动默认前缀，可能撞上工具链那个 `.wine`。

```sh
export DISPLAY=:0
export WINEPREFIX=/home/yjx/rv1106b/ac658/.wine-dl
export WINEARCH=win32
export XAUTHORITY=$(ps -C Xwayland -o args= | sed -n 's/.*-auth \([^ ]*\).*/\1/p' | head -1)
wineserver -k
cd /home/yjx/rv1106b/ac658/tools/Downloader_v3.3.3
sg dialout -c "env DISPLAY=:0 XAUTHORITY=$XAUTHORITY WINEPREFIX=$WINEPREFIX WINEARCH=win32 LANG=zh_CN.UTF-8 wine explorer /desktop=ac658dl,1100x720 Downloader.exe"
```

`/desktop=ac658dl,1100x720` 这台机器上设不成。日志是 `NtUserChangeDisplaySettings ... returned -2`。虚拟桌面会铺满当前屏幕，实测是 `2560x1440`，窗口名 `ac658dl - Wine desktop`。

SSH 里如果报 `Authorization required, but no authorization protocol specified`，就是没带上面这条 `XAUTHORITY`。不要改成自己新建的空文件，用 Xwayland 进程参数里的 `-auth`。

## 3. 启动后先点 Continue

第一次起来会有一个英文框：`Microsoft .NET Framework`，正文是 `Unhandled exception has occurred in your application`，类型初始化字符串是一串乱码。这是混淆过的 .NET 程序在 Wine 里的老问题。

这个框不点掉，主窗口是 **Unmapped** 的，画面上往往只剩一块蓝底。这时去点你以为的工具栏，没有按钮可点。

点 **Continue**，不要点 Quit。点完主窗口 `Downloader`（大约 800×600）才会映射出来。

## 4. 从 Windows 看画面

x11vnc 只共享 Wine 虚拟桌面那一个 X 窗口，并且只听本机 `127.0.0.1:5900`。先查出窗口号（每次启动会变）：

```sh
export DISPLAY=:0
export XAUTHORITY=$(ps -C Xwayland -o args= | sed -n 's/.*-auth \([^ ]*\).*/\1/p' | head -1)
xwininfo -root -tree | sed -n '/Wine desktop/p'
```

把下面的 `0x窗口号` 换成上一行开头的 id。已经有 x11vnc 占着 5900 时，先 `kill` 那个进程再起，不要再开第二个。

```sh
x11vnc -display :0 -auth "$XAUTHORITY" \
  -id 0x窗口号 \
  -listen 127.0.0.1 -localhost -nopw -shared \
  -rfbport 5900 \
  -noxdamage -noshm -nowf -noscr \
  -noxwarppointer -cursor arrow -noxfixes \
  -repeat
```

`-noxwarppointer` 必须有。这台 Xwayland 报了 Xinerama，x11vnc 会默认改用 `XWarpPointer` 挪鼠标。Wayland 下这个调用挪不动真正收到点击的指针，按钮事件仍打在旧坐标上（多半是蓝底）。现象就是：画面在动，点哪个按钮都没反应。`-noxwarppointer` 改走 XTEST，和本机 `xdotool` 同一条路。

Windows 上另开一个终端做隧道（本机 5900 被别的 VNC 占了就改用 `5901:127.0.0.1:5900`）：

```sh
ssh -L 5900:127.0.0.1:5900 <用户>@<这台 Ubuntu>
```

VNC 客户端连 `127.0.0.1:5900`，不要加密，没有密码。缩放设成 **100%**（不要「适应窗口」）。远程桌面是 2560×1440，缩小后有的客户端点击坐标会偏，看起来又像按钮没反应。100% 然后滚动。

2026-10-07 在这套参数下，用 VNC 协议点了菜单「帮助(H)」，弹出「关于」。截图：

```text
/tmp/ac658-vnc-before.png
/tmp/ac658-vnc-after.png
```

## 5. 已知坑

**只共享 Downloader 主窗口。** 菜单和模态框是 Wine 桌面里的兄弟窗口，不是主窗口的子窗口。`-id` 指到主窗口时，VNC 里看不到弹出的菜单/对话框，点菜单像没发生。要共享名字里带 `Wine desktop` 的那个窗口。

**多开。** 再启动一次会提示「已检测到一个实例正在运行，多开可能导致冲突异常」。点「否」。或者按第 6 节先 `wineserver -k` 再开。

**ConfigurationErrorsException。** 点配置一类对话框时，Wine 里的 .NET 配置系统会抛这个异常，窗口打不开或提示打开文件失败，「新建」不可用。这个没有修好。程序目录里的 `Downloader.config` 现在是 `SpeedMode=MidSpeed`、`StartDownMode=True`，那只是 XML 里的值，不代表图形配置对话框能用。

**选 dcf 的 NullReferenceException。** 在界面里选 `app.dcf` 会空引用。文件不能靠这次点击就算选上。不要点「开始」写片；Wine 这条烧录路径还不能当它能写进芯片。

## 6. 关掉 / 再开

关掉（只影响 `.wine-dl`）：

```sh
export WINEPREFIX=/home/yjx/rv1106b/ac658/.wine-dl
export WINEARCH=win32
wineserver -k
```

x11vnc 共享的窗口一起没了，客户端会断开。先停掉 x11vnc（`ss -lntp | grep 5900` 看 pid，再 `kill` 那个 pid），再按第 2 节启动，按第 4 节用新的窗口号把 x11vnc 拉起来。
