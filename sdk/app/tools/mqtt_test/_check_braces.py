# 逐字符状态机数括号：比正则可靠（正则会被 '\0' 这类字符字面量、
# 以及注释里出现的引号骗到）。顺带报出第一个深度变负的行号。
import sys

PORT = r"d:\optimus\4g\sdk_568x_013\app\projects\AB5682C_240\port\mqtt_client.c"

src = open(PORT, encoding="utf-8").read()

depth_b = 0
depth_p = 0
line = 1
min_b = 0
min_b_line = 0
i = 0
n = len(src)
state = "code"          # code | line_comment | block_comment | str | chr

while i < n:
    c = src[i]
    nxt = src[i + 1] if i + 1 < n else ""

    if c == "\n":
        line += 1
        if state == "line_comment":
            state = "code"
        i += 1
        continue

    if state == "code":
        if c == "/" and nxt == "/":
            state = "line_comment"
            i += 2
            continue
        if c == "/" and nxt == "*":
            state = "block_comment"
            i += 2
            continue
        if c == '"':
            state = "str"
            i += 1
            continue
        if c == "'":
            state = "chr"
            i += 1
            continue
        if c == "{":
            depth_b += 1
        elif c == "}":
            depth_b -= 1
            if depth_b < min_b:
                min_b = depth_b
                min_b_line = line
        elif c == "(":
            depth_p += 1
        elif c == ")":
            depth_p -= 1
        i += 1
        continue

    if state == "line_comment":
        i += 1
        continue

    if state == "block_comment":
        if c == "*" and nxt == "/":
            state = "code"
            i += 2
            continue
        i += 1
        continue

    if state in ("str", "chr"):
        if c == "\\":                   # 转义：连吃两个字符（\r、\\、\" 都算）
            i += 2
            continue
        if state == "str" and c == '"':
            state = "code"
        elif state == "chr" and c == "'":
            state = "code"
        i += 1
        continue

print("final state:", state)
print("braces:", depth_b, " parens:", depth_p)
print("min brace depth:", min_b, "at line", min_b_line)
print("RESULT:", "OK" if (depth_b == 0 and depth_p == 0 and state == "code" and min_b == 0) else "FAIL")
sys.exit(0 if (depth_b == 0 and depth_p == 0 and state == "code" and min_b == 0) else 1)
