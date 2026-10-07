# 在仓库根目录构建 AB5682C_240。-j 通过 $(MAKE) 传给子目录。
.PHONY: all clean spi-proto-test check
all clean:
	$(MAKE) -C sdk/app/projects/AB5682C_240 $@

check:
	$(MAKE) -C sdk/app/projects/AB5682C_240 check

spi-proto-test:
	gcc -std=c11 -Wall -Wextra -Werror -O2 \
		-I sdk/app/projects/AB5682C_240/port \
		-o /tmp/spi_proto_test \
		tests/spi_proto_test.c \
		sdk/app/projects/AB5682C_240/port/spi_proto.c
	/tmp/spi_proto_test
