/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef IPU4_CLK_H
#define IPU4_CLK_H

struct ipu6_device;

int ipu4_buttress_clk_init(struct ipu6_device *isp);
void ipu4_buttress_clk_exit(struct ipu6_device *isp);

#endif
