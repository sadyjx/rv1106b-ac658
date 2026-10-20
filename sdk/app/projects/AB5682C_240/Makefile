# 复现 app.cbp + Output/bin/prebuild.bat + postbuild.bat。
# 工具链: ac658/tools/rv32-toolchain/RV32-V2 (gcc 10.2.0)，经 wine 运行。
# RV32-V2 的 lib/gcc/riscv32-elf 下没有 libgcc.a / libc.a，gcc 驱动链接会失败，
# 因此链接用 riscv32-elf-ld，库顺序与 app.cbp 的 Unit / Add library 一致。
# 在本目录执行 make，或在 ac658 根目录执行 make。

THIS := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
AC658 := $(abspath $(THIS)/../../../..)
export WINEPREFIX := $(AC658)/.wine
export WINEDEBUG := -all
export WINEDLLOVERRIDES := mscoree,mshtml=

TC := $(AC658)/tools/rv32-toolchain/RV32-V2/bin
WINE ?= wine
CC := $(WINE) $(TC)/riscv32-elf-gcc.exe
LD := $(WINE) $(TC)/riscv32-elf-ld.exe
OBJCOPY := $(WINE) $(TC)/riscv32-elf-objcopy.exe
XMAKER := $(WINE) $(TC)/riscv32-elf-xmaker.exe

CFLAGS := -Os -Wall -march=rv32imacxbs1 -ffunction-sections -msave-restore -mjump-tables-in-text
INCLUDES := -I. -Ifunctions -Iport -Ii18n -Iplugin -I../../platform/header -I../../platform/libs -I../../platform/bsp -I../../platform/bsp/bsp_app -I../../platform/bsp/bsp_app/ab_command -I../../platform/bsp/bsp_bt -I../../platform/bsp/bsp_ble -I../../platform/bsp/bsp_sensor -I../../platform/gui -I../../platform/gui/components -I../../platform/gui/tft -I../../platform/gui/ctp -I../../platform/bsp/bsp_sensor/internal_sensor -Ifunctions/common

BINDIR := Output/bin
OBJDIR := Output/obj
PREBUILD_STAMP := $(OBJDIR)/.prebuild.stamp

# 解析时写出 stamp。哈希、dirty、编译时间任一变化就更新文件，port_pt.o 必须重编。
# 编译时间每秒都变，所以每次 make 都会重编这一份，避免增量链接留下旧的 PT_FW_BUILD。
# dirty 只看已跟踪文件，未跟踪的 dcf / 文档不把固件标脏。
PT_FW_HASH := $(shell git -C $(AC658) rev-parse --short=8 HEAD 2>/dev/null)
PT_FW_DIRTY := $(shell git -C $(AC658) diff --quiet && git -C $(AC658) diff --cached --quiet && echo 0 || echo 1)
PT_BUILD_UNIX := $(shell date +%s)
ifeq ($(strip $(PT_FW_HASH)),)
PT_FW_HASH := 00000000
PT_FW_DIRTY := 1
endif
PT_FW_STAMP := $(OBJDIR)/pt_fw_build.stamp
$(shell mkdir -p $(OBJDIR); \
	printf '%s\n%s\n%s\n' '$(PT_FW_HASH)' '$(PT_FW_DIRTY)' '$(PT_BUILD_UNIX)' > $(PT_FW_STAMP).tmp; \
	if cmp -s $(PT_FW_STAMP).tmp $(PT_FW_STAMP); then rm -f $(PT_FW_STAMP).tmp; \
	else mv $(PT_FW_STAMP).tmp $(PT_FW_STAMP); fi)
$(PT_FW_STAMP):
	mkdir -p $(dir $@)
	printf '%s\n%s\n%s\n' '$(PT_FW_HASH)' '$(PT_FW_DIRTY)' '$(PT_BUILD_UNIX)' > $@

# 第二遍 -lplatform：关掉 HFP 后，libbtstack 里的 ota 引用要等协议栈库扫完才能从 libplatform 解开。
LIBS := \
	-L../../platform/libs \
	-lplatform \
	-lbtstack \
	-lplatform \
	-ldrivers \
	-lcodecs \
	-lgui \
	../../platform/bsp/bsp_sensor/hx3605/libhx3605.a \
	../../platform/bsp/bsp_sensor/hrs3300/libhrs3300.a \
	../../platform/bsp/bsp_sensor/hrs3300/libhrs3300_s.a \
	../../platform/bsp/bsp_sensor/hrs3300/libhrs3300_test.a \
	../../platform/bsp/bsp_sensor/sc7a20/libsc7a20.a \
	../../platform/libs/libapp.a

OBJS := \
	Output/obj/platform/bsp/bsp_app/ab_command/ab_common.o \
	Output/obj/platform/bsp/bsp_app/ab_command/app_data.o \
	Output/obj/platform/bsp/bsp_app/ab_command/data_storage.o \
	Output/obj/platform/bsp/bsp_app/ab_command/data_transmit.o \
	Output/obj/platform/bsp/bsp_app/ab_command/device_attr.o \
	Output/obj/platform/bsp/bsp_app/ab_command/health_data.o \
	Output/obj/platform/bsp/bsp_app/ab_command/msg_notification.o \
	Output/obj/platform/bsp/bsp_app/ab_command/personal_info.o \
	Output/obj/platform/bsp/bsp_app/ab_command/status_control.o \
	Output/obj/platform/bsp/bsp_app/app_ancs.o \
	Output/obj/platform/bsp/bsp_app/app_platform.o \
	Output/obj/platform/bsp/bsp_app/weak_symbol.o \
	Output/obj/platform/bsp/bsp_audio.o \
	Output/obj/platform/bsp/bsp_ble/adv0.o \
	Output/obj/platform/bsp/bsp_ble/app.o \
	Output/obj/platform/bsp/bsp_ble/app_ab_link.o \
	Output/obj/platform/bsp/bsp_ble/app_blue_fit.o \
	Output/obj/platform/bsp/bsp_ble/ble.o \
	Output/obj/platform/bsp/bsp_ble/bsp_ams.o \
	Output/obj/platform/bsp/bsp_ble/bsp_ancs.o \
	Output/obj/platform/bsp/bsp_ble/bt_fota.o \
	Output/obj/platform/bsp/bsp_ble/hid/ble_hid_event.o \
	Output/obj/platform/bsp/bsp_ble/hid/ble_hid_selfie.o \
	Output/obj/platform/bsp/bsp_ble/hid/ble_hid_service.o \
	Output/obj/platform/bsp/bsp_ble/hid/ble_hid_tiktok.o \
	Output/obj/platform/bsp/bsp_bt/a2dp.o \
	Output/obj/platform/bsp/bsp_bt/bsp_bt.o \
	Output/obj/platform/bsp/bsp_bt/bsp_bt_call.o \
	Output/obj/platform/bsp/bsp_bt/bsp_bt_ring.o \
	Output/obj/platform/bsp/bsp_bt/bt.o \
	Output/obj/platform/bsp/bsp_bt/bt_sco_app_dbg.o \
	Output/obj/platform/bsp/bsp_bt/bt_sco_nr_dbg.o \
	Output/obj/platform/bsp/bsp_bt/hfhs.o \
	Output/obj/platform/bsp/bsp_bt/hid.o \
	Output/obj/platform/bsp/bsp_bt/pbap.o \
	Output/obj/platform/bsp/bsp_bt/profile.o \
	Output/obj/platform/bsp/bsp_charge.o \
	Output/obj/platform/bsp/bsp_cm.o \
	Output/obj/platform/bsp/bsp_dac.o \
	Output/obj/platform/bsp/bsp_eq.o \
	Output/obj/platform/bsp/bsp_halt.o \
	Output/obj/platform/bsp/bsp_hw_timer.o \
	Output/obj/platform/bsp/bsp_i2c.o \
	Output/obj/platform/bsp/bsp_id3_tag.o \
	Output/obj/platform/bsp/bsp_key.o \
	Output/obj/platform/bsp/bsp_map.o \
	Output/obj/platform/bsp/bsp_mav.o \
	Output/obj/platform/bsp/bsp_music.o \
	Output/obj/platform/bsp/bsp_param.o \
	Output/obj/platform/bsp/bsp_piano.o \
	Output/obj/platform/bsp/bsp_port_int.o \
	Output/obj/platform/bsp/bsp_pwm.o \
	Output/obj/platform/bsp/bsp_qdec.o \
	Output/obj/platform/bsp/bsp_rtc.o \
	Output/obj/platform/bsp/bsp_saradc.o \
	Output/obj/platform/bsp/bsp_sensor/bsp_sensor.o \
	Output/obj/platform/bsp/bsp_sensor/hrs3300/fit_hrs3300.o \
	Output/obj/platform/bsp/bsp_sensor/hrs3300/hrs3300.o \
	Output/obj/platform/bsp/bsp_sensor/hx3605/fit_hx3605.o \
	Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605.o \
	Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_factory_test.o \
	Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_hrs_agc.o \
	Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_spo2_agc.o \
	Output/obj/platform/bsp/bsp_sensor/internal_sensor/bsp_internal_sensor.o \
	Output/obj/platform/bsp/bsp_sensor/msa310/msa310.o \
	Output/obj/platform/bsp/bsp_sensor/msa310/msa_app.o \
	Output/obj/platform/bsp/bsp_sensor/sc7a20/sc7a20.o \
	Output/obj/platform/bsp/bsp_sensor/sc7a20/sl_watch_application.o \
	Output/obj/platform/bsp/bsp_sleep.o \
	Output/obj/platform/bsp/bsp_spp.o \
	Output/obj/platform/bsp/bsp_sys.o \
	Output/obj/platform/bsp/bsp_uart.o \
	Output/obj/platform/bsp/bsp_uitool_phrase.o \
	Output/obj/platform/bsp/bsp_vbat.o \
	Output/obj/platform/bsp/bsp_vusb.o \
	Output/obj/platform/gui/components/compo_animation.o \
	Output/obj/platform/gui/components/compo_arc.o \
	Output/obj/platform/gui/components/compo_button.o \
	Output/obj/platform/gui/components/compo_cardbox.o \
	Output/obj/platform/gui/components/compo_chartbox.o \
	Output/obj/platform/gui/components/compo_datetime.o \
	Output/obj/platform/gui/components/compo_disklist.o \
	Output/obj/platform/gui/components/compo_form.o \
	Output/obj/platform/gui/components/compo_iconlist.o \
	Output/obj/platform/gui/components/compo_kaleidoscope.o \
	Output/obj/platform/gui/components/compo_label.o \
	Output/obj/platform/gui/components/compo_listbox.o \
	Output/obj/platform/gui/components/compo_move_ctr.o \
	Output/obj/platform/gui/components/compo_number.o \
	Output/obj/platform/gui/components/compo_picturebox.o \
	Output/obj/platform/gui/components/compo_qrcodebox.o \
	Output/obj/platform/gui/components/compo_rings.o \
	Output/obj/platform/gui/components/compo_rotary.o \
	Output/obj/platform/gui/components/compo_rowbox.o \
	Output/obj/platform/gui/components/compo_shape.o \
	Output/obj/platform/gui/components/compo_stacklist.o \
	Output/obj/platform/gui/components/compo_textbox.o \
	Output/obj/platform/gui/components/component_func.o \
	Output/obj/platform/gui/components/components.o \
	Output/obj/platform/gui/ctp/axs5106/axs5106.o \
	Output/obj/platform/gui/ctp/ctp.o \
	Output/obj/platform/gui/ctp/ctp_chsc6x.o \
	Output/obj/platform/gui/ctp/ctp_cst8x.o \
	Output/obj/platform/gui/gui.o \
	Output/obj/platform/gui/tft/oled_466_icna3310b.o \
	Output/obj/platform/gui/tft/tft.o \
	Output/obj/platform/gui/tft/tft_240_jd9853.o \
	Output/obj/platform/gui/tft/tft_240_st7789w3.o \
	Output/obj/platform/gui/tft/tft_320_st77916.o \
	Output/obj/platform/gui/tft/tft_360_gc9c01.o \
	Output/obj/platform/gui/tft/tft_spi.o \
	Output/obj/platform/gui/tft/tft_spi_driver.o \
	Output/obj/platform/libs/strong_symbol.o \
	Output/obj/projects/AB5682C_240/config.o \
	Output/obj/projects/AB5682C_240/functions/common/func_idle.o \
	Output/obj/projects/AB5682C_240/functions/common/func_lowpwr.o \
	Output/obj/projects/AB5682C_240/functions/common/func_manage.o \
	Output/obj/projects/AB5682C_240/functions/common/func_switching.o \
	Output/obj/projects/AB5682C_240/functions/common/listbox.o \
	Output/obj/projects/AB5682C_240/functions/common/msgbox.o \
	Output/obj/projects/AB5682C_240/functions/common/sfunc_bt_ota.o \
	Output/obj/projects/AB5682C_240/functions/func.o \
	Output/obj/projects/AB5682C_240/functions/func_activity.o \
	Output/obj/projects/AB5682C_240/functions/func_address_book.o \
	Output/obj/projects/AB5682C_240/functions/func_alarm_clock.o \
	Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_edit.o \
	Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_pop.o \
	Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_repeat.o \
	Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_set.o \
	Output/obj/projects/AB5682C_240/functions/func_alipay.o \
	Output/obj/projects/AB5682C_240/functions/func_altitude.o \
	Output/obj/projects/AB5682C_240/functions/func_blood_oxygen.o \
	Output/obj/projects/AB5682C_240/functions/func_blood_pressure.o \
	Output/obj/projects/AB5682C_240/functions/func_bloodsugar.o \
	Output/obj/projects/AB5682C_240/functions/func_breathe.o \
	Output/obj/projects/AB5682C_240/functions/func_bt.o \
	Output/obj/projects/AB5682C_240/functions/func_bt_call.o \
	Output/obj/projects/AB5682C_240/functions/func_bt_dut.o \
	Output/obj/projects/AB5682C_240/functions/func_bt_ring.o \
	Output/obj/projects/AB5682C_240/functions/func_calculator.o \
	Output/obj/projects/AB5682C_240/functions/func_calculator_alg.o \
	Output/obj/projects/AB5682C_240/functions/func_calendar.o \
	Output/obj/projects/AB5682C_240/functions/func_call.o \
	Output/obj/projects/AB5682C_240/functions/func_call_sub_dial.o \
	Output/obj/projects/AB5682C_240/functions/func_call_sub_record.o \
	Output/obj/projects/AB5682C_240/functions/func_camera.o \
	Output/obj/projects/AB5682C_240/functions/func_charge.o \
	Output/obj/projects/AB5682C_240/functions/func_clock.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_preview.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_card.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_dropdown.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_pullup.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_rotary.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_side.o \
	Output/obj/projects/AB5682C_240/functions/func_clock_sub_sidebar.o \
	Output/obj/projects/AB5682C_240/functions/func_compass.o \
	Output/obj/projects/AB5682C_240/functions/func_compo_select.o \
	Output/obj/projects/AB5682C_240/functions/func_compo_select_sub.o \
	Output/obj/projects/AB5682C_240/functions/func_cover.o \
	Output/obj/projects/AB5682C_240/functions/func_debug_info.o \
	Output/obj/projects/AB5682C_240/functions/func_disturd_config.o \
	Output/obj/projects/AB5682C_240/functions/func_findphone.o \
	Output/obj/projects/AB5682C_240/functions/func_flashlight.o \
	Output/obj/projects/AB5682C_240/functions/func_game.o \
	Output/obj/projects/AB5682C_240/functions/func_heartrate.o \
	Output/obj/projects/AB5682C_240/functions/func_light.o \
	Output/obj/projects/AB5682C_240/functions/func_map.o \
	Output/obj/projects/AB5682C_240/functions/func_menu.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_cum_sudoku.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_disk.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_grid.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_hexagon.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_honeycomb.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_kaleidoscope.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_list.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_ring.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_skyrer.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_sudoku.o \
	Output/obj/projects/AB5682C_240/functions/func_menu_sub_waterfall.o \
	Output/obj/projects/AB5682C_240/functions/func_message.o \
	Output/obj/projects/AB5682C_240/functions/func_mic_test.o \
	Output/obj/projects/AB5682C_240/functions/func_passwod_sub_disp.o \
	Output/obj/projects/AB5682C_240/functions/func_password_sub_select.o \
	Output/obj/projects/AB5682C_240/functions/func_scan.o \
	Output/obj/projects/AB5682C_240/functions/func_setting.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_about.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_disturd.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_dousing.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_language.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_off.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_password.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_restart.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_rstfy.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_sav.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_time.o \
	Output/obj/projects/AB5682C_240/functions/func_setting_sub_wrist.o \
	Output/obj/projects/AB5682C_240/functions/func_sleep.o \
	Output/obj/projects/AB5682C_240/functions/func_sport.o \
	Output/obj/projects/AB5682C_240/functions/func_sport_config.o \
	Output/obj/projects/AB5682C_240/functions/func_sport_sub_run.o \
	Output/obj/projects/AB5682C_240/functions/func_sport_switching.o \
	Output/obj/projects/AB5682C_240/functions/func_stopwatch.o \
	Output/obj/projects/AB5682C_240/functions/func_stopwatch_sub_record.o \
	Output/obj/projects/AB5682C_240/functions/func_style.o \
	Output/obj/projects/AB5682C_240/functions/func_time_sub_custom.o \
	Output/obj/projects/AB5682C_240/functions/func_timer.o \
	Output/obj/projects/AB5682C_240/functions/func_voice.o \
	Output/obj/projects/AB5682C_240/functions/func_volume.o \
	Output/obj/projects/AB5682C_240/functions/func_weather.o \
	Output/obj/projects/AB5682C_240/i18n/lang.o \
	Output/obj/projects/AB5682C_240/i18n/lang_en.o \
	Output/obj/projects/AB5682C_240/i18n/lang_zh.o \
	Output/obj/projects/AB5682C_240/main.o \
	Output/obj/projects/AB5682C_240/plugin/eq_table.o \
	Output/obj/projects/AB5682C_240/plugin/multi_lang.o \
	Output/obj/projects/AB5682C_240/plugin/plugin.o \
	Output/obj/projects/AB5682C_240/port/at_parser.o \
	Output/obj/projects/AB5682C_240/port/port_pt.o \
	Output/obj/projects/AB5682C_240/port/port_ctp.o \
	Output/obj/projects/AB5682C_240/port/port_key.o \
	Output/obj/projects/AB5682C_240/port/port_mute.o \
	Output/obj/projects/AB5682C_240/port/port_spi_master.o \
	Output/obj/projects/AB5682C_240/port/spi_proto.o \
	Output/obj/projects/AB5682C_240/port/port_spi_slave.o \
	Output/obj/projects/AB5682C_240/port/port_tft.o \
	Output/obj/projects/AB5682C_240/port/port_update.o \
	Output/obj/projects/AB5682C_240/port/port_uart1.o \
	Output/obj/projects/AB5682C_240/port/port_ws2812.o

DEPS := $(OBJS:.o=.d)

.DELETE_ON_ERROR:
.PHONY: all clean check
all: $(BINDIR)/app.dcf

# 链接完成后查 ISR 是否叫进 Flash、Flash 函数是否自己关中断。失败则不打包 app.dcf。
define RUN_FLASH_CHECK
python3 $(AC658)/tools/check_flash_ram.py --elf $(BINDIR)/app.rv32 --map $(BINDIR)/map.txt --objdir $(OBJDIR) --src $(THIS)
endef

check: $(BINDIR)/app.rv32
	$(RUN_FLASH_CHECK)

$(BINDIR)/app.dcf: $(BINDIR)/app.bin $(BINDIR)/appxm.o
	$(RUN_FLASH_CHECK)
	cd $(BINDIR) && $(XMAKER) -b appxm.o
	test -s $(BINDIR)/app.dcf
	cd $(BINDIR) && $(XMAKER) -b download.xm
	mkdir -p $(OBJDIR)/projects/AB5682C_240/Output/bin
	printf '1 \r\n' > $(OBJDIR)/projects/AB5682C_240/ram.o
	printf '1 \r\n' > $(OBJDIR)/projects/AB5682C_240/Output/bin/app.o
	printf '1 \r\n' > $(OBJDIR)/projects/AB5682C_240/Output/bin/download.o
	printf '1 \r\n' > $(OBJDIR)/projects/AB5682C_240/Output/bin/res.o
	printf '1 \r\n' > $(OBJDIR)/projects/AB5682C_240/Output/bin/xcfg.o

$(BINDIR)/app.bin: $(BINDIR)/app.rv32
	cd $(BINDIR) && $(OBJCOPY) -O binary app.rv32 app.bin

# GUI_EN=0 时把库里的 gui_frame_draw 指到空函数，避免它写 .disp.graphic。
GUI_WRAP := $(if $(shell grep -E '^\#define[[:space:]]+GUI_EN[[:space:]]+0' config.h),--wrap=gui_frame_draw,)

$(BINDIR)/app.rv32: $(OBJS) $(OBJDIR)/ram.o
	$(LD) -T $(OBJDIR)/ram.o --gc-sections $(GUI_WRAP) -Map $(BINDIR)/map.txt $(OBJS) $(LIBS) -o $@

# ram.ld、app.xm 都 #include "config.h"。用 -MMD 记下头文件，改配置后重新预处理，
# 免得留着旧的链接脚本。
$(OBJDIR)/ram.o: ram.ld | $(PREBUILD_STAMP)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -MT $@ -E -P -x c -c $< -o $@

$(BINDIR)/appxm.o: $(BINDIR)/app.xm | $(PREBUILD_STAMP)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -MT $@ -E -P -x c -c $< -o $@

# ui.xm、ui_external.xm 也引用 config.h。git 不存空目录，loadresdir(ui_external) 要它存在。
$(PREBUILD_STAMP): $(BINDIR)/ui.xm $(BINDIR)/ui_external.xm $(BINDIR)/res.xm $(BINDIR)/xcfg.xm config.h
	mkdir -p $(OBJDIR) $(BINDIR)/ui_external
	cd $(BINDIR) && $(XMAKER) -b ui.xm
	cd $(BINDIR) && $(XMAKER) -b ui_external.xm
	cd $(BINDIR) && $(XMAKER) -b res.xm
	cd $(BINDIR) && $(XMAKER) -b xcfg.xm
	if [ -f $(BINDIR)/ui_external.bin ]; then mv -f $(BINDIR)/ui_external.bin $(BINDIR)/app.xbf; fi
	touch $@

$(OBJS): | $(PREBUILD_STAMP)

Output/obj/platform/bsp/bsp_app/ab_command/ab_common.o: ../../platform/bsp/bsp_app/ab_command/ab_common.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/app_data.o: ../../platform/bsp/bsp_app/ab_command/app_data.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/data_storage.o: ../../platform/bsp/bsp_app/ab_command/data_storage.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/data_transmit.o: ../../platform/bsp/bsp_app/ab_command/data_transmit.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/device_attr.o: ../../platform/bsp/bsp_app/ab_command/device_attr.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/health_data.o: ../../platform/bsp/bsp_app/ab_command/health_data.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/msg_notification.o: ../../platform/bsp/bsp_app/ab_command/msg_notification.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/personal_info.o: ../../platform/bsp/bsp_app/ab_command/personal_info.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/ab_command/status_control.o: ../../platform/bsp/bsp_app/ab_command/status_control.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/app_ancs.o: ../../platform/bsp/bsp_app/app_ancs.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/app_platform.o: ../../platform/bsp/bsp_app/app_platform.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_app/weak_symbol.o: ../../platform/bsp/bsp_app/weak_symbol.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_audio.o: ../../platform/bsp/bsp_audio.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/adv0.o: ../../platform/bsp/bsp_ble/adv0.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/app.o: ../../platform/bsp/bsp_ble/app.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/app_ab_link.o: ../../platform/bsp/bsp_ble/app_ab_link.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/app_blue_fit.o: ../../platform/bsp/bsp_ble/app_blue_fit.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/ble.o: ../../platform/bsp/bsp_ble/ble.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/bsp_ams.o: ../../platform/bsp/bsp_ble/bsp_ams.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/bsp_ancs.o: ../../platform/bsp/bsp_ble/bsp_ancs.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/bt_fota.o: ../../platform/bsp/bsp_ble/bt_fota.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/hid/ble_hid_event.o: ../../platform/bsp/bsp_ble/hid/ble_hid_event.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/hid/ble_hid_selfie.o: ../../platform/bsp/bsp_ble/hid/ble_hid_selfie.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/hid/ble_hid_service.o: ../../platform/bsp/bsp_ble/hid/ble_hid_service.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_ble/hid/ble_hid_tiktok.o: ../../platform/bsp/bsp_ble/hid/ble_hid_tiktok.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/a2dp.o: ../../platform/bsp/bsp_bt/a2dp.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bsp_bt.o: ../../platform/bsp/bsp_bt/bsp_bt.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bsp_bt_call.o: ../../platform/bsp/bsp_bt/bsp_bt_call.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bsp_bt_ring.o: ../../platform/bsp/bsp_bt/bsp_bt_ring.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bt.o: ../../platform/bsp/bsp_bt/bt.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bt_sco_app_dbg.o: ../../platform/bsp/bsp_bt/bt_sco_app_dbg.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/bt_sco_nr_dbg.o: ../../platform/bsp/bsp_bt/bt_sco_nr_dbg.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/hfhs.o: ../../platform/bsp/bsp_bt/hfhs.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/hid.o: ../../platform/bsp/bsp_bt/hid.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/pbap.o: ../../platform/bsp/bsp_bt/pbap.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_bt/profile.o: ../../platform/bsp/bsp_bt/profile.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_charge.o: ../../platform/bsp/bsp_charge.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_cm.o: ../../platform/bsp/bsp_cm.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_dac.o: ../../platform/bsp/bsp_dac.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_eq.o: ../../platform/bsp/bsp_eq.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_halt.o: ../../platform/bsp/bsp_halt.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_hw_timer.o: ../../platform/bsp/bsp_hw_timer.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_i2c.o: ../../platform/bsp/bsp_i2c.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_id3_tag.o: ../../platform/bsp/bsp_id3_tag.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_key.o: ../../platform/bsp/bsp_key.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_map.o: ../../platform/bsp/bsp_map.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_mav.o: ../../platform/bsp/bsp_mav.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_music.o: ../../platform/bsp/bsp_music.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_param.o: ../../platform/bsp/bsp_param.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_piano.o: ../../platform/bsp/bsp_piano.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_port_int.o: ../../platform/bsp/bsp_port_int.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_pwm.o: ../../platform/bsp/bsp_pwm.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_qdec.o: ../../platform/bsp/bsp_qdec.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_rtc.o: ../../platform/bsp/bsp_rtc.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_saradc.o: ../../platform/bsp/bsp_saradc.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/bsp_sensor.o: ../../platform/bsp/bsp_sensor/bsp_sensor.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hrs3300/fit_hrs3300.o: ../../platform/bsp/bsp_sensor/hrs3300/fit_hrs3300.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hrs3300/hrs3300.o: ../../platform/bsp/bsp_sensor/hrs3300/hrs3300.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hx3605/fit_hx3605.o: ../../platform/bsp/bsp_sensor/hx3605/fit_hx3605.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605.o: ../../platform/bsp/bsp_sensor/hx3605/hx3605.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_factory_test.o: ../../platform/bsp/bsp_sensor/hx3605/hx3605_factory_test.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_hrs_agc.o: ../../platform/bsp/bsp_sensor/hx3605/hx3605_hrs_agc.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/hx3605/hx3605_spo2_agc.o: ../../platform/bsp/bsp_sensor/hx3605/hx3605_spo2_agc.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/internal_sensor/bsp_internal_sensor.o: ../../platform/bsp/bsp_sensor/internal_sensor/bsp_internal_sensor.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/msa310/msa310.o: ../../platform/bsp/bsp_sensor/msa310/msa310.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/msa310/msa_app.o: ../../platform/bsp/bsp_sensor/msa310/msa_app.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/sc7a20/sc7a20.o: ../../platform/bsp/bsp_sensor/sc7a20/sc7a20.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sensor/sc7a20/sl_watch_application.o: ../../platform/bsp/bsp_sensor/sc7a20/sl_watch_application.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sleep.o: ../../platform/bsp/bsp_sleep.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_spp.o: ../../platform/bsp/bsp_spp.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_sys.o: ../../platform/bsp/bsp_sys.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_uart.o: ../../platform/bsp/bsp_uart.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_uitool_phrase.o: ../../platform/bsp/bsp_uitool_phrase.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_vbat.o: ../../platform/bsp/bsp_vbat.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/bsp/bsp_vusb.o: ../../platform/bsp/bsp_vusb.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_animation.o: ../../platform/gui/components/compo_animation.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_arc.o: ../../platform/gui/components/compo_arc.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_button.o: ../../platform/gui/components/compo_button.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_cardbox.o: ../../platform/gui/components/compo_cardbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_chartbox.o: ../../platform/gui/components/compo_chartbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_datetime.o: ../../platform/gui/components/compo_datetime.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_disklist.o: ../../platform/gui/components/compo_disklist.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_form.o: ../../platform/gui/components/compo_form.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_iconlist.o: ../../platform/gui/components/compo_iconlist.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_kaleidoscope.o: ../../platform/gui/components/compo_kaleidoscope.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_label.o: ../../platform/gui/components/compo_label.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_listbox.o: ../../platform/gui/components/compo_listbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_move_ctr.o: ../../platform/gui/components/compo_move_ctr.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_number.o: ../../platform/gui/components/compo_number.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_picturebox.o: ../../platform/gui/components/compo_picturebox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_qrcodebox.o: ../../platform/gui/components/compo_qrcodebox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_rings.o: ../../platform/gui/components/compo_rings.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_rotary.o: ../../platform/gui/components/compo_rotary.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_rowbox.o: ../../platform/gui/components/compo_rowbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_shape.o: ../../platform/gui/components/compo_shape.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_stacklist.o: ../../platform/gui/components/compo_stacklist.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/compo_textbox.o: ../../platform/gui/components/compo_textbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/component_func.o: ../../platform/gui/components/component_func.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/components/components.o: ../../platform/gui/components/components.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/ctp/axs5106/axs5106.o: ../../platform/gui/ctp/axs5106/axs5106.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/ctp/ctp.o: ../../platform/gui/ctp/ctp.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/ctp/ctp_chsc6x.o: ../../platform/gui/ctp/ctp_chsc6x.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/ctp/ctp_cst8x.o: ../../platform/gui/ctp/ctp_cst8x.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/gui.o: ../../platform/gui/gui.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/oled_466_icna3310b.o: ../../platform/gui/tft/oled_466_icna3310b.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft.o: ../../platform/gui/tft/tft.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_240_jd9853.o: ../../platform/gui/tft/tft_240_jd9853.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_240_st7789w3.o: ../../platform/gui/tft/tft_240_st7789w3.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_320_st77916.o: ../../platform/gui/tft/tft_320_st77916.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_360_gc9c01.o: ../../platform/gui/tft/tft_360_gc9c01.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_spi.o: ../../platform/gui/tft/tft_spi.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/gui/tft/tft_spi_driver.o: ../../platform/gui/tft/tft_spi_driver.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/platform/libs/strong_symbol.o: ../../platform/libs/strong_symbol.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/config.o: config.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/func_idle.o: functions/common/func_idle.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/func_lowpwr.o: functions/common/func_lowpwr.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/func_manage.o: functions/common/func_manage.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/func_switching.o: functions/common/func_switching.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/listbox.o: functions/common/listbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/msgbox.o: functions/common/msgbox.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/common/sfunc_bt_ota.o: functions/common/sfunc_bt_ota.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func.o: functions/func.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_activity.o: functions/func_activity.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_address_book.o: functions/func_address_book.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alarm_clock.o: functions/func_alarm_clock.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_edit.o: functions/func_alarm_clock_sub_edit.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_pop.o: functions/func_alarm_clock_sub_pop.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_repeat.o: functions/func_alarm_clock_sub_repeat.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alarm_clock_sub_set.o: functions/func_alarm_clock_sub_set.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_alipay.o: functions/func_alipay.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_altitude.o: functions/func_altitude.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_blood_oxygen.o: functions/func_blood_oxygen.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_blood_pressure.o: functions/func_blood_pressure.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_bloodsugar.o: functions/func_bloodsugar.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_breathe.o: functions/func_breathe.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_bt.o: functions/func_bt.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_bt_call.o: functions/func_bt_call.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_bt_dut.o: functions/func_bt_dut.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_bt_ring.o: functions/func_bt_ring.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_calculator.o: functions/func_calculator.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_calculator_alg.o: functions/func_calculator_alg.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_calendar.o: functions/func_calendar.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_call.o: functions/func_call.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_call_sub_dial.o: functions/func_call_sub_dial.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_call_sub_record.o: functions/func_call_sub_record.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_camera.o: functions/func_camera.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_charge.o: functions/func_charge.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock.o: functions/func_clock.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_preview.o: functions/func_clock_preview.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_card.o: functions/func_clock_sub_card.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_dropdown.o: functions/func_clock_sub_dropdown.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_pullup.o: functions/func_clock_sub_pullup.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_rotary.o: functions/func_clock_sub_rotary.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_side.o: functions/func_clock_sub_side.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_clock_sub_sidebar.o: functions/func_clock_sub_sidebar.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_compass.o: functions/func_compass.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_compo_select.o: functions/func_compo_select.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_compo_select_sub.o: functions/func_compo_select_sub.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_cover.o: functions/func_cover.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_debug_info.o: functions/func_debug_info.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_disturd_config.o: functions/func_disturd_config.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_findphone.o: functions/func_findphone.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_flashlight.o: functions/func_flashlight.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_game.o: functions/func_game.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_heartrate.o: functions/func_heartrate.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_light.o: functions/func_light.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_map.o: functions/func_map.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu.o: functions/func_menu.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_cum_sudoku.o: functions/func_menu_sub_cum_sudoku.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_disk.o: functions/func_menu_sub_disk.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_grid.o: functions/func_menu_sub_grid.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_hexagon.o: functions/func_menu_sub_hexagon.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_honeycomb.o: functions/func_menu_sub_honeycomb.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_kaleidoscope.o: functions/func_menu_sub_kaleidoscope.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_list.o: functions/func_menu_sub_list.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_ring.o: functions/func_menu_sub_ring.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_skyrer.o: functions/func_menu_sub_skyrer.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_sudoku.o: functions/func_menu_sub_sudoku.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_menu_sub_waterfall.o: functions/func_menu_sub_waterfall.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_message.o: functions/func_message.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_mic_test.o: functions/func_mic_test.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_passwod_sub_disp.o: functions/func_passwod_sub_disp.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_password_sub_select.o: functions/func_password_sub_select.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_scan.o: functions/func_scan.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting.o: functions/func_setting.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_about.o: functions/func_setting_sub_about.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_disturd.o: functions/func_setting_sub_disturd.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_dousing.o: functions/func_setting_sub_dousing.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_language.o: functions/func_setting_sub_language.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_off.o: functions/func_setting_sub_off.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_password.o: functions/func_setting_sub_password.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_restart.o: functions/func_setting_sub_restart.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_rstfy.o: functions/func_setting_sub_rstfy.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_sav.o: functions/func_setting_sub_sav.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_time.o: functions/func_setting_sub_time.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_setting_sub_wrist.o: functions/func_setting_sub_wrist.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_sleep.o: functions/func_sleep.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_sport.o: functions/func_sport.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_sport_config.o: functions/func_sport_config.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_sport_sub_run.o: functions/func_sport_sub_run.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_sport_switching.o: functions/func_sport_switching.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_stopwatch.o: functions/func_stopwatch.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_stopwatch_sub_record.o: functions/func_stopwatch_sub_record.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_style.o: functions/func_style.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_time_sub_custom.o: functions/func_time_sub_custom.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_timer.o: functions/func_timer.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_voice.o: functions/func_voice.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_volume.o: functions/func_volume.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/functions/func_weather.o: functions/func_weather.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/i18n/lang.o: i18n/lang.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/i18n/lang_en.o: i18n/lang_en.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/i18n/lang_zh.o: i18n/lang_zh.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/main.o: main.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/plugin/eq_table.o: plugin/eq_table.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/plugin/multi_lang.o: plugin/multi_lang.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/plugin/plugin.o: plugin/plugin.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/at_parser.o: port/at_parser.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_pt.o: port/port_pt.c $(PT_FW_STAMP)
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -DPT_FW_BUILD=0x$(PT_FW_HASH) -DPT_FW_DIRTY=$(PT_FW_DIRTY) -DPT_BUILD_UNIX=$(PT_BUILD_UNIX) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_ctp.o: port/port_ctp.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_key.o: port/port_key.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_mute.o: port/port_mute.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_spi_master.o: port/port_spi_master.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/spi_proto.o: port/spi_proto.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_spi_slave.o: port/port_spi_slave.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_tft.o: port/port_tft.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_update.o: port/port_update.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_uart1.o: port/port_uart1.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

Output/obj/projects/AB5682C_240/port/port_ws2812.o: port/port_ws2812.c
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(INCLUDES) -MMD -MP -MF $(@:.o=.d) -c $< -o $@

-include $(DEPS) $(OBJDIR)/ram.d $(BINDIR)/appxm.d

clean:
	rm -rf $(OBJDIR)
	rm -f $(BINDIR)/app.rv32 $(BINDIR)/app.bin $(BINDIR)/app.dcf $(BINDIR)/map.txt \
		$(BINDIR)/appxm.o $(BINDIR)/appxm.d $(BINDIR)/res.bin $(BINDIR)/ui.bin $(BINDIR)/xcfg.bin \
		$(BINDIR)/ui_external.bin $(BINDIR)/app.xbf $(BINDIR)/res.h $(BINDIR)/ui.h \
		$(BINDIR)/ui_external.h $(BINDIR)/xcfg.h
