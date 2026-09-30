#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
ML307Y 4G 模块 MQTT 测试上位机 —— 单文件, 只用 Python 标准库, 不需要 pip install。

为什么不直接用 mosquitto / EMQX:
  这个阶段要看的不是"消息通没通", 而是"模块到底往网上发了什么"。
  自研 broker 能把 CONNECT 报文拆开打印 —— client id / 用户名 / 密码 /
  keepalive / MQTT 版本这些字段, AT 指令里写的和模块实际发出去的经常不一样,
  只有把报文摊开才看得见。顺便也不用装东西。

两种模式:
  broker  在本机起一个最小 MQTT 3.1.1 服务器, 4G 模块连它。
          打印每一条报文, 并把收到的 PUBLISH 转发给订阅了的客户端。
  sub     当客户端连到已有的 broker 订阅主题, 用来确认"设备发的数据真的到 broker 了"。
          地址/端口/用户名/密码/主题**默认从固件源码里读**(见下面"服务器参数"那一段),
          所以正常情况下 `sub` 一个参数都不用带, 订的就是设备正在用的那个主题。

用法(PowerShell / cmd):
  python mqtt_test_tool.py broker                     # 监听 0.0.0.0:1883
  python mqtt_test_tool.py broker -v -l broker.log    # 带原始十六进制 + 存日志
  python mqtt_test_tool.py sub                        # 订设备那个主题(参数从固件读)
  python mqtt_test_tool.py sub -H broker.emqx.io -t '#'   # 连别处就在命令行覆盖

网络可达性是关键:
  模块走 4G 上网时, 它在运营商网里, 连不到你电脑的 192.168.x.x。
  所以 broker 模式要求: 要么这台电脑有公网 IP 并做了端口映射(1883),
  要么模块改用 WiFi 连到跟电脑同一个局域网。
  两条都不满足时, 先用 sub 模式 + 公共 broker 把链路跑通。

中文乱码的话, 把下面 main() 里的 stdout.reconfigure 那两行注释掉。
"""

import argparse
import asyncio
import datetime
import os
import re
import socket
import struct
import sys
import time

# ---------------------------------------------------------------------------
# MQTT 3.1.1 报文基础
# ---------------------------------------------------------------------------

PKT_NAMES = {
    1: "CONNECT", 2: "CONNACK", 3: "PUBLISH", 4: "PUBACK",
    5: "PUBREC", 6: "PUBREL", 7: "PUBCOMP", 8: "SUBSCRIBE",
    9: "SUBACK", 10: "UNSUBSCRIBE", 11: "UNSUBACK",
    12: "PINGREQ", 13: "PINGRESP", 14: "DISCONNECT",
}

CONNACK_RC = {
    0: "0x00 连接已接受",
    1: "0x01 协议版本不被支持",
    2: "0x02 Client ID 被拒绝",
    3: "0x03 服务端不可用",
    4: "0x04 用户名或密码错误",
    5: "0x05 未授权",
}

SUBACK_RC = {0: "QoS0", 1: "QoS1", 2: "QoS2", 0x80: "失败"}

# 连上但还没发 CONNECT 时的宽限秒数。模块 TCP 一连上就会发 CONNECT,
# 给 30 秒是防"telnet 手动试了试就走了"这种半开连接一直占着连接数。
IDLE_BEFORE_CONNECT = 30


def ts():
    return datetime.datetime.now().strftime("%H:%M:%S")


def pkt_name(ptype):
    return PKT_NAMES.get(ptype, "RESERVED(%d)" % ptype)


def hexdump(data):
    return " ".join("%02x" % b for b in data)


def show_bytes(data, limit=512):
    """把 payload 显示成给人看的形式。

    设备发上来的多半是 JSON 文本, 但也可能是二进制传感器数据, 所以能当文本读
    就显示文本, 不能就显示十六进制 —— 不要假设一定是 UTF-8。
    """
    try:
        text = data.decode("utf-8")
        if all(ch.isprintable() or ch in "\r\n\t" for ch in text):
            return '"%s"  (%d 字节)' % (text, len(data))
    except UnicodeDecodeError:
        pass
    body = data[:limit]
    tail = " ...(还有 %d 字节)" % (len(data) - limit) if len(data) > limit else ""
    return "<二进制 %d 字节> %s%s" % (len(data), hexdump(body), tail)


def encode_remaining_length(n):
    """剩余长度是变长编码: 每字节低 7 位是数据, 最高位表示"后面还有"。"""
    out = bytearray()
    while True:
        b = n % 128
        n //= 128
        if n > 0:
            b |= 0x80
        out.append(b)
        if n == 0:
            return bytes(out)


def build_packet(ptype, flags, body):
    return bytes([(ptype << 4) | flags]) + encode_remaining_length(len(body)) + body


def read_u16(data, pos):
    if pos + 2 > len(data):
        raise ValueError("数据不够读 2 字节")
    return int.from_bytes(data[pos:pos + 2], "big"), pos + 2


def read_utf8(data, pos):
    n, pos = read_u16(data, pos)
    if pos + n > len(data):
        raise ValueError("数据不够读 %d 字节字符串" % n)
    return data[pos:pos + n].decode("utf-8", "replace"), pos + n


def utf8(s):
    b = s.encode("utf-8")
    return struct.pack(">H", len(b)) + b


def build_publish(topic, msg, qos=0, retain=False, packet_id=1):
    flags = (qos << 1) | (1 if retain else 0)
    body = utf8(topic)
    if qos > 0:
        body += struct.pack(">H", packet_id)
    return build_packet(3, flags, body + msg)


def topic_matches(sub_filter, topic):
    """订阅过滤器匹配。'+' 匹配一层(可以是空层), '#' 匹配剩下所有层。"""
    f = sub_filter.split("/")
    t = topic.split("/")
    i = 0
    while i < len(f):
        if f[i] == "#":                 # '#' 必须排在最后, 到了就直接算匹配
            return True
        if i >= len(t):
            return False
        if f[i] != "+" and f[i] != t[i]:
            return False
        i += 1
    return i == len(t)


# ---------------------------------------------------------------------------
# 报文解析
# ---------------------------------------------------------------------------

def parse_connect(payload):
    """拆 CONNECT 报文, 返回 (给人看的字段列表, 结构化信息)。

    这是整个工具存在的理由: 模块实际填进报文的 client id / 用户名 / 密码 /
    keepalive, 只能这样摊开才看得见。
    """
    lines = []
    pos = 0

    proto, pos = read_utf8(payload, pos)
    if pos + 2 > len(payload):
        raise ValueError("CONNECT 报文被截断(缺协议级别/连接标志)")
    level = payload[pos]; pos += 1
    cflags = payload[pos]; pos += 1
    keepalive, pos = read_u16(payload, pos)

    level_name = {3: "MQTT 3.1", 4: "MQTT 3.1.1", 5: "MQTT 5.0"}.get(level, "未知")
    clean = bool(cflags & 0x02)
    will = bool(cflags & 0x04)
    will_qos = (cflags >> 3) & 0x03
    will_retain = bool(cflags & 0x20)
    has_pass = bool(cflags & 0x40)
    has_user = bool(cflags & 0x80)

    lines.append(("协议", '%s  ("%s" level=%d)' % (level_name, proto, level)))
    lines.append(("连接标志", "0x%02x   CleanSession=%d  Will=%d  UserName=%d  Password=%d"
                  % (cflags, clean, will, has_user, has_pass)))
    lines.append(("KeepAlive", "%d 秒" % keepalive))

    client_id, pos = read_utf8(payload, pos)
    lines.append(("Client ID", '"%s"' % client_id))
    if not client_id and not clean:
        lines.append(("警告", "Client ID 为空且 CleanSession=0, 规范要求回 CONNACK 0x02"))

    if will:
        wt, pos = read_utf8(payload, pos)
        wm, pos = read_utf8(payload, pos)
        lines.append(("Will", 'topic="%s" qos=%d retain=%d payload=%s'
                      % (wt, will_qos, will_retain, show_bytes(wm))))

    if has_user:
        user, pos = read_utf8(payload, pos)
        lines.append(("用户名", '"%s"' % user))
    else:
        lines.append(("用户名", "<模块没设>"))

    if has_pass:
        pwd, pos = read_utf8(payload, pos)
        lines.append(("密码", '"%s"' % pwd))
    else:
        lines.append(("密码", "<模块没设>"))

    if pos != len(payload):
        lines.append(("警告", "报文尾部还剩 %d 字节没解析掉" % (len(payload) - pos)))

    info = {"client_id": client_id, "clean": clean, "keepalive": keepalive}
    return lines, info


def parse_publish(flags, payload):
    qos = (flags >> 1) & 0x03
    retain = flags & 0x01
    dup = (flags >> 3) & 0x01
    topic, pos = read_utf8(payload, 0)
    packet_id = None
    if qos > 0:
        packet_id, pos = read_u16(payload, pos)
    return topic, qos, retain, dup, packet_id, payload[pos:]


def parse_subscribe(payload):
    pos = 0
    packet_id, pos = read_u16(payload, pos)
    filters = []
    while pos < len(payload):
        f, pos = read_utf8(payload, pos)
        if pos >= len(payload):
            break
        filters.append((f, payload[pos]))
        pos += 1
    return packet_id, filters


# ---------------------------------------------------------------------------
# broker 模式
# ---------------------------------------------------------------------------

class Client:
    """一个连上来的模块(或别的 MQTT 客户端)。"""

    def __init__(self, reader, writer, addr, broker):
        self.reader = reader
        self.writer = writer
        self.addr = addr
        self.broker = broker
        self.client_id = None
        self.keepalive = None   # None = CONNECT 还没来
        self.subs = []          # [(topic_filter, qos), ...]

    # -- 打印 ---------------------------------------------------------------

    def line(self, head, details=None, raw=None):
        """一条报文的日志。先整段拼好再一次性 print ——
        asyncio 是单线程的, 只要中间不 await, 别的连接就插不进来,
        多个设备并发时日志才不会串行错乱。"""
        out = "[%s] %s %s  (%d 字节)" % (ts(), self.addr, head, len(raw) if raw else 0)
        if details:
            for k, v in details:
                out += "\n            %s: %s" % (k, v)
        if raw is not None and self.broker.verbose:
            out += "\n            [原始] %s" % hexdump(raw)
        self.broker.emit(out)

    # -- 收发 ---------------------------------------------------------------

    def write(self, data):
        try:
            self.writer.write(data)
            return True
        except Exception:
            return False

    async def _read_remaining_length(self):
        value = 0
        mult = 1
        for _ in range(4):
            b = (await self.reader.readexactly(1))[0]
            value += (b & 0x7F) * mult
            if not (b & 0x80):
                return value
            mult *= 128
        raise ValueError("剩余长度字段超过 4 字节, 报文格式不对")

    async def _read_packet(self):
        """收一个完整报文, 返回 (类型, flags, payload, 原始字节)。"""
        first = (await self.reader.readexactly(1))[0]
        rem = await self._read_remaining_length()
        payload = await self.reader.readexactly(rem) if rem else b""
        return (first >> 4, first & 0x0F, payload,
                bytes([first]) + encode_remaining_length(rem) + payload)

    async def run(self):
        while True:
            timeout = self._idle_timeout()
            try:
                # 超时套在整个报文上而不是只套首字节: 半死的 TCP 经常是
                # "发了个包头就再也不动了", 那种连接只在首字节计时的话会一直挂着。
                ptype, flags, payload, raw = await asyncio.wait_for(
                    self._read_packet(), timeout)
            except asyncio.TimeoutError:
                # 掉线判定。蜂窝网络断链时模块往往来不及发 DISCONNECT, TCP 就半死了,
                # 没有这一条这个连接会永远挂在连接数里, 后续再连上来就分不清哪个是活的。
                self.broker.emit("[%s] %s   超过 %.0f 秒没收到完整报文, 判定掉线并断开"
                                 % (ts(), self.addr, timeout))
                return
            await self._dispatch(ptype, flags, payload, raw)

    def _idle_timeout(self):
        """CONNECT 之前给固定宽限, 之后按模块自己报的 keepalive 算。

        MQTT 规范是 1.5 倍 keepalive 没动静就算掉线 —— 模块正常会在这之前发 PINGREQ。
        keepalive=0 表示模块声明不需要心跳, 那就别替它计时。
        """
        if self.keepalive is None:
            return IDLE_BEFORE_CONNECT
        return self.keepalive * 1.5 if self.keepalive > 0 else None

    async def _dispatch(self, ptype, flags, payload, raw):
        if ptype == 1:
            await self._on_connect(payload, raw)
        elif ptype == 3:
            await self._on_publish(flags, payload, raw)
        elif ptype == 8:
            self._on_subscribe(payload, raw)
        elif ptype == 10:
            self._on_unsubscribe(payload, raw)
        elif ptype == 12:
            self.line("收到 PINGREQ (心跳)", raw=raw)
            self.write(build_packet(13, 0, b""))
        elif ptype == 14:
            self.line("收到 DISCONNECT (模块主动断开)", raw=raw)
            raise asyncio.IncompleteReadError(b"", 1)     # 借这个异常走统一收尾
        else:
            self.line("收到 %s (本工具不处理, 只打印)" % pkt_name(ptype), raw=raw)

    async def _on_connect(self, payload, raw):
        try:
            details, info = parse_connect(payload)
        except ValueError as e:
            self.line("收到 CONNECT 但解析失败", [("错误", str(e))], raw)
            return

        self.client_id = info["client_id"]
        self.keepalive = info["keepalive"]
        self.line("收到 CONNECT", details, raw)

        self.write(build_packet(2, 0, struct.pack(">BB", 0, 0)))
        self.broker.emit("[%s] %s   发出 CONNACK: %s"
                         % (ts(), self.addr, CONNACK_RC[0]))
        if info["client_id"]:
            self.broker.emit("           ==> 模块已连上, Client ID = \"%s\""
                             % info["client_id"])

    async def _on_publish(self, flags, payload, raw):
        try:
            topic, qos, retain, dup, packet_id, msg = parse_publish(flags, payload)
        except ValueError as e:
            self.line("收到 PUBLISH 但解析失败", [("错误", str(e))], raw)
            return

        self.broker.msg_seq += 1
        self.line("收到 PUBLISH #%d" % self.broker.msg_seq, [
            ("Topic", '"%s"' % topic),
            ("QoS / Retain / Dup", "%d / %d / %d" % (qos, retain, dup)),
            ("Payload", show_bytes(msg)),
        ], raw)

        if self.broker.msg_log is not None:
            self.broker.msg_log.write("%s\t%s\t%s\t%s\n" % (
                datetime.datetime.now().isoformat(timespec="milliseconds"),
                self.client_id or self.addr, topic,
                msg.decode("utf-8", "replace").replace("\t", " ").replace("\n", " ")))
            self.broker.msg_log.flush()

        if qos == 1:
            self.write(build_packet(4, 0, struct.pack(">H", packet_id)))

        # 转发给订阅了匹配 topic 的客户端。统一降级成 QoS0 发出去 ——
        # 测试工具不需要重传语义, 而且 QoS1/2 转发要重新分配 packet id 并跟踪确认,
        # 那份复杂度对"看数据到没到"这件事没有帮助。
        self.broker.forward(self, topic, msg, retain)

    def _on_subscribe(self, payload, raw):
        try:
            packet_id, filters = parse_subscribe(payload)
        except ValueError as e:
            self.line("收到 SUBSCRIBE 但解析失败", [("错误", str(e))], raw)
            return

        details = [("Topic Filter %d" % (i + 1), '"%s"  请求 QoS=%s'
                    % (f, SUBACK_RC.get(q, "非法(%d)" % q)))
                   for i, (f, q) in enumerate(filters)]
        if (raw[0] & 0x0F) != 0x02:
            details.append(("警告", "SUBSCRIBE 的 flags 应为 0x02, 实际 0x%02x"
                            % (raw[0] & 0x0F)))
        self.line("收到 SUBSCRIBE", details, raw)

        self.subs.extend(filters)
        self.write(build_packet(9, 0,
                                struct.pack(">H", packet_id) + bytes(len(filters))))
        self.broker.emit("[%s] %s   发出 SUBACK (已授权 %d 个订阅, 都按 QoS0 给)"
                         % (ts(), self.addr, len(filters)))

    def _on_unsubscribe(self, payload, raw):
        try:
            packet_id, pos = read_u16(payload, 0)
            filters = []
            while pos < len(payload):
                f, pos = read_utf8(payload, pos)
                filters.append(f)
        except ValueError as e:
            self.line("收到 UNSUBSCRIBE 但解析失败", [("错误", str(e))], raw)
            return

        self.subs = [s for s in self.subs if s[0] not in filters]
        self.line("收到 UNSUBSCRIBE",
                  [("Topic Filter %d" % (i + 1), '"%s"' % f)
                   for i, f in enumerate(filters)], raw)
        self.write(build_packet(11, 0, struct.pack(">H", packet_id)))


class Broker:
    def __init__(self, host, port, verbose, log_path):
        self.host = host
        self.port = port
        self.verbose = verbose
        self.clients = set()
        self.msg_seq = 0
        self.msg_log = (open(log_path, "a", encoding="utf-8") if log_path else None)

    def emit(self, text):
        print(text, flush=True)

    def forward(self, src, topic, msg, retain):
        """把收到的消息发给所有订阅了匹配 topic 的客户端(包括发布者自己 ——
        规范就是这么要求的, 以后测下行时行为才对)。"""
        n = 0
        for c in list(self.clients):
            for f, _q in c.subs:
                if topic_matches(f, topic):
                    if c.write(build_publish(topic, msg, qos=0, retain=retain)):
                        n += 1
                    break
        if n:
            self.emit("[%s] %s   已转发给 %d 个订阅者"
                      % (ts(), src.addr, n))

    async def _on_client(self, reader, writer):
        peer = writer.get_extra_info("peername")
        addr = "%s:%d" % (peer[0], peer[1]) if peer else "?"
        c = Client(reader, writer, addr, self)
        self.clients.add(c)
        self.emit("[%s] 连接建立   %s   (当前 %d 个连接)"
                  % (ts(), addr, len(self.clients)))
        try:
            await c.run()
        except (asyncio.IncompleteReadError, ConnectionResetError):
            pass
        except Exception as e:
            self.emit("[%s] %s   出错: %s: %s" % (ts(), addr, type(e).__name__, e))
        finally:
            self.clients.discard(c)
            try:
                writer.close()
                await writer.wait_closed()
            except Exception:
                pass
            self.emit("[%s] 连接断开   %s   (剩余 %d 个连接)"
                      % (ts(), addr, len(self.clients)))

    async def serve(self):
        print_banner(self.host, self.port)
        server = await asyncio.start_server(self._on_client, self.host, self.port)
        print("broker 已就绪, 等模块连上来。Ctrl+C 退出。\n", flush=True)
        try:
            async with server:
                await server.serve_forever()
        finally:
            if self.msg_log is not None:
                self.msg_log.close()


def local_ips():
    ips = set()
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ips.add(info[4][0])
    except OSError:
        pass
    try:
        # 不发包, 只是让系统按路由表选一个出口地址
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ips.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    return sorted(ips)


def print_banner(host, port):
    bar = "=" * 68
    print(bar)
    print(" MQTT 测试 broker   监听 %s:%d" % (host, port))
    print(bar)
    ips = local_ips()
    if ips:
        print(" 这台电脑的 IPv4: %s" % ", ".join(ips))
        print(" (AT+MQTTCFG 里填上面这个地址 —— 仅当模块跟电脑在同一个局域网时有效;")
        print("  模块走 4G 出去的话, 需要电脑有公网 IP + 1883 端口映射)")
    print(" 看模块实际发出去的 client id / 用户名 / 密码 / keepalive: 下面日志里")
    print(bar)


def run_broker(args):
    broker = Broker(args.host, args.port, args.verbose, args.log)
    try:
        asyncio.run(broker.serve())
    except KeyboardInterrupt:
        pass
    finally:
        if broker.msg_log is not None and not broker.msg_log.closed:
            broker.msg_log.close()
    print("\nbroker 已停止" + ("  (日志在 %s)" % args.log if args.log else ""))


# ---------------------------------------------------------------------------
# sub 模式 —— 连到别人的 broker 当订阅端
# ---------------------------------------------------------------------------

def recv_exact(sock, n):
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("对端关闭了连接")
        buf += chunk
    return bytes(buf)


def recv_packet(sock):
    """收一个完整报文。sock 必须有超时, 否则 Ctrl+C 在这里卡住出不来。"""
    first = recv_exact(sock, 1)[0]
    ptype = first >> 4
    flags = first & 0x0F
    rem = 0
    mult = 1
    while True:
        b = recv_exact(sock, 1)[0]
        rem += (b & 0x7F) * mult
        if not (b & 0x80):
            break
        mult *= 128
    payload = recv_exact(sock, rem) if rem else b""
    return ptype, flags, payload


def run_sub(args):
    client_id = args.client_id or ("pc-sub-%d" % os.getpid())
    #先把"连哪儿、订什么、参数哪来的"摆出来。密码不打印(那是要贴日志的东西)。
    #**用户名列在这儿是有用的**: 固件里填错用户名的话, 这边和板上对不上, 一眼能看出来。
    print("参数来源: %s" % args.param_src)
    print("连接 %s:%d (Client ID %s, 用户 %s, 主题 %s) ..."
          % (args.host, args.port, client_id, args.username, args.topic))

    sock = socket.create_connection((args.host, args.port), timeout=10)
    body = utf8("MQTT") + bytes([4])                       # level 4 = MQTT 3.1.1
    cflags = 0x02                                          # CleanSession
    if args.username is not None:
        cflags |= 0x80
    if args.password is not None:
        cflags |= 0x40
    body += bytes([cflags]) + struct.pack(">H", args.keepalive) + utf8(client_id)
    if args.username is not None:
        body += utf8(args.username)
    if args.password is not None:
        body += utf8(args.password)
    sock.sendall(build_packet(1, 0, body))

    ptype, _flags, payload = recv_packet(sock)
    if ptype != 2:
        raise RuntimeError("期待 CONNACK, 收到 %s" % pkt_name(ptype))
    rc = payload[1] if len(payload) > 1 else 0xFF
    print("CONNACK: %s" % CONNACK_RC.get(rc, "未知 0x%02x" % rc))
    if rc != 0:
        sock.close()
        return

    sock.sendall(build_packet(8, 2, struct.pack(">H", 1) + utf8(args.topic)
                              + bytes([args.qos])))
    ptype, _flags, payload = recv_packet(sock)
    if ptype == 9:
        granted = payload[2] if len(payload) > 2 else 0xFF
        print("SUBACK: topic \"%s\" -> %s" % (args.topic, SUBACK_RC.get(granted, "?")))
        if granted == 0x80:
            print("订阅被拒绝, 检查这个 broker 的 ACL 或主题权限")
            sock.close()
            return
    print("在等消息 ... Ctrl+C 退出\n")

    sock.settimeout(1.0)
    ping_interval = max(5, args.keepalive // 2)
    last_io = time.monotonic()

    while True:
        try:
            ptype, flags, payload = recv_packet(sock)
        except TimeoutError:
            # 超时是正常的: 每秒醒一次, 既让 Ctrl+C 能生效, 也顺便数心跳
            if time.monotonic() - last_io >= ping_interval:
                sock.sendall(build_packet(12, 0, b""))
                last_io = time.monotonic()
                print("[%s] 发 PINGREQ" % ts())
            continue

        last_io = time.monotonic()

        if ptype == 3:
            topic, qos, retain, dup, packet_id, msg = parse_publish(flags, payload)
            print("[%s] PUBLISH  topic=\"%s\"  qos=%d  retain=%d  payload=%s"
                  % (ts(), topic, qos, retain, show_bytes(msg)))
            if qos == 1:
                sock.sendall(build_packet(4, 0, struct.pack(">H", packet_id)))
            elif qos == 2:
                print("        (QoS2 的 PUBREC/PUBCOMP 流程本工具不实现, "
                      "用 -q 1 或 -q 0 订阅即可)")
        elif ptype == 13:
            print("[%s] 收到 PINGRESP" % ts())
        else:
            print("[%s] 收到 %s" % (ts(), pkt_name(ptype)))


# ---------------------------------------------------------------------------
# 服务器参数: 从固件源码里读, 这个脚本不再抄一份
# ---------------------------------------------------------------------------
#
#为什么是"读"而不是"抄一份":
#    这些参数在固件那边的唯一出处是
#        projects/AB5682C_240/port/mqtt_client.h   HOST / PORT / USER / PASSWD
#        projects/AB5682C_240/port/mqtt_client.c   TOPIC
#    mqtt_client.h 开头记着以前踩过的坑: AT 串在两个文件里各写一份, 改服务器时
#    漏改的那一边**照样能连上** —— 连的是旧服务器, 现象是"板子日志说连上了、
#    新服务器上什么都没有"。抄进这个脚本是一模一样的坑, 而且更隐蔽: 板上发得好好的,
#    电脑上一条都收不到, 很容易怀疑到 SPI 或者 4G 上去。
#    所以这里直接读那两个文件 —— 换服务器只改固件一处, 脚本自己跟着变。
#
#读不到(脚本被单独拷到别处、或者文件改名了)就用命令行默认值, 并且**在连之前说一声**,
#不让它静悄悄连到别的地方去。

FW_DIR = os.path.normpath(os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "..",
    "projects", "AB5682C_240", "port"))

#(argparse 的键, 宏名, 匹配式)。HOST/PORT/USER/PASSWD 在 .h 里、TOPIC 在 .c 里,
#所以下面是按**宏名**找, 两个文件拼起来一起扫, 不关心它住在哪个文件。
#
#**MQTT_CLIENT_ID 故意不读**: 那是设备自己的 client id, 电脑这边要是用同一个,
#broker 会把其中一个踢下线(同一 client id 只允许一条连接)。所以下面 run_sub()
#一直是自己生成 pc-sub-<pid>, 不碰固件那个值。
FW_PARAMS = [
    ("host",     "MQTT_HOST",   r'#define\s+MQTT_HOST\s+"([^"]*)"'),
    ("port",     "MQTT_PORT",   r'#define\s+MQTT_PORT\s+(\d+)'),
    ("username", "MQTT_USER",   r'#define\s+MQTT_USER\s+"([^"]*)"'),
    ("password", "MQTT_PASSWD", r'#define\s+MQTT_PASSWD\s+"([^"]*)"'),
    ("topic",    "MQTT_TOPIC",  r'#define\s+MQTT_TOPIC\s+"([^"]*)"'),
]


def load_fw_params():
    """扫固件的 mqtt_client.h/.c, 返回 (参数字典, 读到的文件列表)。
    没找到的键不放进字典, 由调用方给默认值。"""
    text = ""
    used = []

    for name in ("mqtt_client.h", "mqtt_client.c"):
        try:
            with open(os.path.join(FW_DIR, name), "r",
                      encoding="utf-8", errors="replace") as f:
                text += f.read() + "\n"
            used.append(name)
        except OSError:
            pass

    fw = {}
    for key, macro, pat in FW_PARAMS:
        m = re.search(pat, text)
        if m is None:
            print("提示: 固件里没找到 %s, 这个参数改用命令行默认值" % macro)
            continue
        fw[key] = m.group(1)

    return fw, used


# ---------------------------------------------------------------------------
# 命令行
# ---------------------------------------------------------------------------

def parse_args():
    fw, fw_files = load_fw_params()

    ap = argparse.ArgumentParser(
        description="ML307Y 4G 模块 MQTT 测试上位机",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog="""例子:
  python mqtt_test_tool.py broker                 本机起 broker, 4G 模块连它
  python mqtt_test_tool.py broker -v              同时打印原始十六进制报文
  python mqtt_test_tool.py sub                    订固件里配的那台服务器 + 那个主题
  python mqtt_test_tool.py sub -H 你的服务器 -u u -P p -t 'ab5682c/#'
""")
    sub = ap.add_subparsers(dest="mode", required=True)

    pb = sub.add_parser("broker", help="在本机起一个最小 MQTT broker")
    pb.add_argument("-H", "--host", default="0.0.0.0",
                    help="监听地址, 默认 0.0.0.0(所有网卡)")
    pb.add_argument("-p", "--port", type=int, default=1883, help="监听端口, 默认 1883")
    pb.add_argument("-v", "--verbose", action="store_true", help="打印每条报文的原始十六进制")
    pb.add_argument("-l", "--log", default=None,
                    help="把收到的 PUBLISH 追加写到这个文件(TSV: 时间/来源/topic/payload)")

    ps = sub.add_parser("sub", help="当客户端连到已有 broker 订阅主题")
    #下面这几项的默认值全部来自固件源码(load_fw_params() 上面那段讲了为什么)。
    #每一项都还能在命令行覆盖 —— 想去连别的地方(比如公共测试服)照旧 -H/-p/... 写就是了。
    ps.add_argument("-H", "--host", default=fw.get("host", "broker.emqx.io"),
                    help="broker 地址, 默认取固件的 MQTT_HOST(读不到才用 broker.emqx.io)")
    ps.add_argument("-p", "--port", type=int, default=int(fw.get("port", 1883)),
                    help="端口, 默认取固件的 MQTT_PORT(读不到才用 1883)")
    ps.add_argument("-t", "--topic", default=fw.get("topic", "#"),
                    help="要订阅的 topic, 默认取固件的 MQTT_TOPIC(设备发的那个主题)")
    ps.add_argument("-q", "--qos", type=int, default=0, choices=[0, 1],
                    help="订阅 QoS, 默认 0")
    ps.add_argument("-i", "--client-id", default=None, help="Client ID, 默认自动生成")
    ps.add_argument("-u", "--username", default=fw.get("username"),
                    help="用户名, 默认取固件的 MQTT_USER")
    ps.add_argument("-P", "--password", default=fw.get("password"),
                    help="密码, 默认取固件的 MQTT_PASSWD")
    ps.add_argument("-k", "--keepalive", type=int, default=60, help="心跳间隔秒数, 默认 60")

    args = ap.parse_args()
    #连之前交代一句参数是哪来的。**读固件失败时这句是唯一的线索** —— 不打印的话
    #会静悄悄退回公共测试服, 然后"怎么一条都收不到"要查半天。
    if fw_files:
        args.param_src = "固件 %s (%s)" % (FW_DIR, " + ".join(fw_files))
    else:
        args.param_src = "命令行默认值 —— 没读到固件源码, 确认路径: %s" % FW_DIR
    return args


def main():
    # Windows 控制台默认不是 UTF-8, 不转一下中文和特殊符号会报错或乱码。
    # line_buffering 是给"输出被重定向到文件 / 管道"准备的 —— 那种情况下
    # stdout 默认是块缓冲, 日志要等进程退出才落盘, 看起来就像什么都没收到。
    try:
        sys.stdout.reconfigure(encoding="utf-8", line_buffering=True)
    except Exception:
        pass

    args = parse_args()
    try:
        if args.mode == "broker":
            run_broker(args)
        else:
            run_sub(args)
    except KeyboardInterrupt:
        print("\n已退出")
    except Exception as e:
        print("出错: %s: %s" % (type(e).__name__, e))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
