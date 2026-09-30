# 在仓库根目录构建 AB5682C_240。-j 通过 $(MAKE) 传给子目录。
.PHONY: all clean
all clean:
	$(MAKE) -C sdk/app/projects/AB5682C_240 $@
