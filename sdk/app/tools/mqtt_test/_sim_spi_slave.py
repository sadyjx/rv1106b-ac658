# port_spi_slave.c 里"回包游标"的逐行转写 + 多帧时序模拟。
#
# 换成"回 4 个不同的字节"之后, 从机多了一个**状态**: 回包游标。老版本回恒定 0x55
# 时没有任何状态可错, 下面这些问题以前都不存在。要验的就是这个状态。
#
# 一条连续时间轴: 从机从 boot_at 开始一直 poll, 跨帧; 主机的每一帧按时钟表发字节。
# 主机第 i 个字节收到的值 = 该字节第一个时钟沿时, 从机 SPI1BUF 里躺着的值。
# 从机把新值写进 BUF 要 detect+exec 的时间, 这之前 BUF 里是旧值。
#
# 时序(ns): BYTE_NS = 100kHz 下 8 个时钟 = 80000。**这 80us 是字节内部的时间, 不是从机
# 的窗口**。从机的窗口是"上一字节走完"到"下一字节第一个时钟沿"之间那段空档 —— 纯主机
# CPU 开销(spi_xfer 返回、循环自增、再进 spi_xfer 写 BUF), 量级几百 ns, 就是 gap_ns。
# 关键: **gap 和 SCK 频率无关**。降 SCK 只把 80us 拉长, 那几百 ns 一点不变。

BYTE_NS = 80000
CS_LOW_NS = 10000                  # SPI_MASTER_CS_US = 10us
IDLE_NS = 1000000                  # SPI_MASTER_FRAME_MS = 1000ms, 这里缩到 1ms 够跑

TX = [0x9F, 0x00, 0x01, 0x00]      # 主机发  (port_spi_master.c: spi_tx_cmd)
REPLY = [0xA1, 0xB2, 0xC3, 0xD4]   # 从机回  (port_spi_slave.c: spi_slave_tx)
N = len(TX)
FRAME_PERIOD = CS_LOW_NS + BYTE_NS * N + CS_LOW_NS + IDLE_NS


def sim(n_frames, gap_ns=1000, poll_ns=100, detect_ns=30, exec_ns=150,
        cs_connected=True, boot_at=0, stall=None, force_desync=0):
    """返回每帧主机收到的字节列表。

    boot_at       从机开始 poll 的时刻(绝对时间)。用来模拟"从机开机和主机不同步"。
    stall         [(起, 止)] 从机在这段时间内一次 poll 都没发生(被别的事耽搁)。
    force_desync  人为让从机少消费 force_desync 次 pending(直接造出失步, 用来测 CS 复位)。
    """
    stall = stall or []

    # --- 从机状态(照抄 port_spi_slave.c) ---
    tx_idx = 0
    slot = 0
    cs_last = 0                        # spi_slave_init() 置 0
    buf = REPLY[0]                     # spi_slave_init(): SPI1BUF = spi_slave_tx[0]
    timings = []                       # (时刻, BUF 值) 变更点
    consumed = 0                       # 消费了几次 pending(用来实现 force_desync)

    # --- 主机的时钟表: 所有帧的所有字节 ---
    sched = []                         # (字节开始时刻, 字节结束时刻, 帧号, 字节号, tx值)
    cs_events = []                     # (时刻, 新的cs电平)
    for f in range(n_frames):
        f0 = f * FRAME_PERIOD
        if cs_connected:
            cs_events.append((f0, 0))
            cs_events.append((f0 + 2 * CS_LOW_NS + BYTE_NS * N, 1))
        for i in range(N):
            ts = f0 + CS_LOW_NS + i * (BYTE_NS + gap_ns)
            sched.append((ts, ts + BYTE_NS, f, i, TX[i]))

    def cs_at(t):
        lvl = 1
        for (tt, v) in cs_events:
            if tt <= t:
                lvl = v
        return lvl

    # --- 一条时间轴走下来 ---
    if not sched:
        return []
    t_end = sched[-1][1] + 2 * poll_ns + detect_ns + exec_ns
    si = 0                             # sched 游标
    pending = False
    pending_rx = 0

    def stalled(t):
        return any(a <= t < b for (a, b) in stall)

    tm = boot_at
    while tm <= t_end:
        # 硬件: 字节走完置 pending。**pending 是个标志不是计数器** —— 两次走完还是 1,
        # 这正是失步的来源(从机只消费一次, 主机却发了两个字节)。
        while si < len(sched) and sched[si][1] <= tm:
            pending = True
            pending_rx = sched[si][4]
            si += 1

        if not stalled(tm):
            if not pending:
                # 没收到字节这一支: 看 CS(现在代码就放在这个分支里)
                cs = cs_at(tm)
                if cs_last and not cs:
                    slot = 0
                    tx_idx = 0
                    buf = REPLY[0]
                    timings.append((tm, buf))
                cs_last = cs
            else:
                # 收到字节这一支: 最紧的一拍
                if consumed < force_desync:
                    consumed += 1          # 假装没消费, 游标落下一步
                    pending = False
                else:
                    pending = False
                    tx_idx = (tx_idx + 1) % N
                    timings.append((tm + detect_ns + exec_ns, REPLY[tx_idx]))
                    slot = 0 if slot + 1 >= N else slot + 1
        tm += poll_ns

    # --- 主机每个字节收到了什么 ---
    ev = sorted(timings, key=lambda x: x[0])
    out = [[] for _ in range(n_frames)]
    for (ts, te, f, i, val) in sched:
        v = REPLY[0]
        for (tt, vv) in ev:
            if tt <= ts:
                v = vv
        out[f].append(v)
    return out


def show(frames):
    return " | ".join(" ".join("%02X" % v for v in fr) for fr in frames)


def judge(frames):
    return " ".join("帧%d:%s" % (i, "对" if fr == REPLY else "错")
                    for i, fr in enumerate(frames))


print("reply = " + " ".join("%02X" % v for v in REPLY)
      + "   主机发 = " + " ".join("%02X" % v for v in TX))
print("从机 poll 周期 100ns, 检测 30ns + 执行 150ns  =>  poll 到之后 180ns 才换上")
print()

print("== 1) 空档多大才跟得上 (从机开机和主机对齐, 1 帧) ==")
print("   gap(ns)   主机收到         判定")
for gap in (100, 150, 180, 200, 250, 500, 1000):
    got = sim(1, gap_ns=gap)[0]
    print("   %-8d  %-15s %s" % (gap, " ".join("%02X" % v for v in got),
                                 "OK" if got == REPLY else "<<< 慢一拍, 回的是旧值"))
print("   失败长这样: A1 A1 B2 C3 —— **某个值重复了一次**(从机滞后一拍), 不是 4 个一样。")
print()

print("== 2) 从机开机时刻和主机不同步(一定会发生: 两块板各自上电) ==")
boot = 2 * (BYTE_NS + 1000)         # 从机在主机第 0 帧发到一半时才起来
print("   设从机在主机第 0 帧发到一半时才开机, 看后面几帧:")
f_cs = sim(4, boot_at=boot, cs_connected=True)
print("   接 CS: " + show(f_cs))
print("          " + judge(f_cs))
f_nc = sim(4, boot_at=boot, cs_connected=False)
print("   不接:  " + show(f_nc))
print("          " + judge(f_nc))
print("   -> **这一种不接 CS 也能自己好**: 开机时前面漏掉的那些字节, 硬件 pending 标志")
print("      还挂着, 从机起来后逐个补消费, 一步不少。所以开机错开的只是「相位」,")
print("      不是「计数」, 转一圈刚好回到 0。")
print()

print("== 3) 计数真的丢了之后(人为少消费一次 pending) ==")
print("   计数怎么会丢: 从机 >80us 没 poll 到(两个字节都走完了才轮到它), 那时 pending")
print("   只有 1 个标志, 却对应 2 个字节 —— 消费一次, 计数少 1。之后靠绕圈回不来了。")
f1 = sim(4, force_desync=1, cs_connected=True)
print("   接 CS: " + show(f1))
print("          " + judge(f1))
f2 = sim(4, force_desync=1, cs_connected=False)
print("   不接:  " + show(f2))
print("          " + judge(f2))
print("   -> **这才是 CS 复位真正救的情况**: 不接就一直错下去, 接上第 1 帧就回来。")
print()

print("== 4) CS 不接 + 一切正常(不漏拍、不丢计数) ==")
f3 = sim(4, cs_connected=False)
print("   " + show(f3))
print("   " + judge(f3))
print("   -> 全对。**所以收包正常不能反推 CS 接好了** —— 得看日志里 cs= 那一栏。")
print()

print("====== 结论 ======")
print(" 1) 从机跟不上时是**值重复一拍**(A1 A1 B2 C3), 不是 4 个一样。看到它就是时间不够。")
print(" 2) 够不够取决于主机字节间空档(几百 ns), **和 SCK 频率无关** —— 降时钟没用。")
print(" 3) 游标失步的前提是「从机超过一个字节的时间没轮到 poll」(丢计数)。收紧内层循环")
print("    正是为了不让这件事发生: 现在一次 burst 约 20~30us, 离 80us 有 3 倍余量。")
print(" 4) CS 复位是**第二道保险**: 万一还是丢了计数, 它保证下一帧重新对齐, 不跨帧累积。")
print("    代价是 CS 从此必须接 —— 但注意第 2/4 组: 不接 CS 时收包照样是对的,")
print("    所以**不能拿收包正常来判断 CS 接好了**, 得看日志里 cs= 那一栏。")
