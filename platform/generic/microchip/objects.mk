#
# SPDX-License-Identifier: BSD-2-Clause
#
# Copyright (c) 2026 Microchip Technology Inc.
#

carray-platform_override_modules-$(CONFIG_PLATFORM_MICROCHIP_P64H) += microchip_p64h
platform-objs-$(CONFIG_PLATFORM_MICROCHIP_P64H) += microchip/p64h.o
platform-objs-$(CONFIG_MICROCHIP_P64H_SBI) += microchip/p64h_sbi.o
platform-objs-$(CONFIG_MICROCHIP_P64H_BOOT_STAT) += microchip/p64h_boot_stat.o
