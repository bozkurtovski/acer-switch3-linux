// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (C) 2013--2024 Intel Corporation
 *
 * IPU4 ISYS hardware: interrupt setup and the CSI-2 receivers, which
 * IPU4 drives directly instead of through a PHY.
 */

#include <linux/bits.h>
#include <linux/device.h>
#include <linux/dma-direction.h>
#include <linux/io.h>
#include <linux/slab.h>
#include <linux/types.h>

#include "ipu4-isys.h"
#include "ipu4-platform-isys-csi2-reg.h"
#include "ipu4-platform-regs.h"
#include "ipu6-bus.h"
#include "ipu6-buttress.h"
#include "ipu6-isys.h"
#include "ipu6-isys-csi2.h"

/* The IPU4 CSI-2 receiver has four virtual channels. */
#define IPU4_CSI2_NR_OF_VC	4

#define DIV_SHIFT	8
#define CSI2_ACCINV	8

/* IPU4 BXT / BXTP CSE IPC PHY write commands. */
#define CSE_IPC_CMDPHYWRITEL		35
#define CSE_IPC_CMDPHYWRITEH		36
#define CSE_IPC_CMDLEGACYPHYWRITEL	39
#define CSE_IPC_CMDLEGACYPHYWRITEH	40
#define NBR_BULK_MSGS			30

/* BXT P (B1/D0/E0) combo PHY electrical parameters. */
#define IPU4_EV_RCOMP_LEGACY		11
#define IPU4_EV_RCOMP_COMBO		11
#define IPU4_EV_CTLE			4
#define IPU4_EV_CRC			18
#define IPU4_EV_DRC			29
#define IPU4_EV_DRC_COMBINED		31
#define IPU4_EV_AUTO			0xff

static u32
ipu4_build_cse_ipc_cmds(struct ipu6_ipc_buttress_bulk_msg *target, u32 nbr_msgs,
			u32 opcodel, u32 reg, u32 data)
{
	struct ipu6_ipc_buttress_bulk_msg *msgs = &target[nbr_msgs];
	u32 opcodeh = (opcodel == CSE_IPC_CMDPHYWRITEL) ?
		CSE_IPC_CMDPHYWRITEH : CSE_IPC_CMDLEGACYPHYWRITEH;

	/* A 32-bit write is two 16-bit IPC commands, low half first. */
	msgs->cmd = opcodel | (reg << (8 - 2)) | ((data & 0xffff) << 16);
	msgs->expected_resp = opcodel;
	msgs->require_resp = true;
	msgs->cmd_size = 4;
	msgs++;

	msgs->cmd = opcodeh | (reg << (8 - 2)) | (data & 0xffff0000);
	msgs->expected_resp = opcodeh;
	msgs->require_resp = true;
	msgs->cmd_size = 4;

	return nbr_msgs + 2;
}

static void ipu4_isys_csi2_ev_params(struct ipu6_isys_csi2 *csi2,
				     unsigned int lanes)
{
	struct ipu6_device *isp = csi2->isys->adev->isp;
	struct ipu6_ipc_buttress_bulk_msg *messages;
	bool conf_set0, conf_set1, conf_combined = false;
	u32 nbr_msgs = 0, val;
	int rval;

	/*
	 * BXT P_D0 (0x5a88 rev 0x0b): evsetmask0 = BIT(4), evsetmask1 = BIT(5),
	 * evlanecombine[4] = 2.
	 */
	conf_set0 = (csi2->port == 4);
	conf_set1 = (csi2->port == 5);
	if (csi2->port == 4)
		conf_combined = lanes > 2;

	messages = kcalloc(NBR_BULK_MSGS, sizeof(*messages), GFP_KERNEL);
	if (!messages)
		return;

	val = BIT(CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_ENABLE_PORT1_SHIFT) |
	      BIT(CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_ENABLE_PORT2_SHIFT) |
	      BIT(CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_ENABLE_PORT3_SHIFT) |
	      BIT(CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_ENABLE_PORT4_SHIFT) |
	      BIT(CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_ENABLE_SHIFT) |
	      (u32)IPU4_EV_RCOMP_LEGACY <<
	      CSI2_SB_CSI_RCOMP_CONTROL_LEGACY_OVR_CODE_SHIFT;
	nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
					   CSE_IPC_CMDLEGACYPHYWRITEL,
					   CSI2_SB_CSI_RCOMP_CONTROL_LEGACY,
					   val);

	val = 2 << CSI2_SB_CSI_RCOMP_UPDATE_MODE_SHIFT |
	      BIT(CSI2_SB_CSI_RCOMP_OVR_ENABLE_SHIFT) |
	      (u32)IPU4_EV_RCOMP_COMBO << CSI2_SB_CSI_RCOMP_OVR_CODE_SHIFT;
	nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
					   CSE_IPC_CMDPHYWRITEL,
					   CSI2_SB_CSI_RCOMP_CONTROL_COMBO, val);

	if (conf_set0) {
		val = 0x380078 | IPU4_EV_CTLE <<
			CSI2_SB_CPHY0_RX_CONTROL1_EQ_LANE0_SHIFT;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_CPHY0_RX_CONTROL1,
						   val);
		val = 0x10000 | IPU4_EV_CRC <<
			CSI2_SB_CPHY0_DLL_OVRD_CRCDC_FSM_DLANE0_SHIFT |
			CSI2_SB_CPHY0_DLL_OVRD_LDEN_CRCDC_FSM_DLANE0;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_CPHY0_DLL_OVRD,
						   val);
	}

	if (conf_set1) {
		val = 0x380078 | IPU4_EV_CTLE <<
			CSI2_SB_CPHY2_RX_CONTROL1_EQ_LANE1_SHIFT;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_CPHY2_RX_CONTROL1,
						   val);
		val = 0x10000 | IPU4_EV_CRC <<
			CSI2_SB_CPHY2_DLL_OVRD_CRCDC_FSM_DLANE1_SHIFT |
			CSI2_SB_CPHY2_DLL_OVRD_LDEN_CRCDC_FSM_DLANE1;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_CPHY2_DLL_OVRD,
						   val);
	}

	mutex_lock(&csi2->isys->mutex);
	val = csi2->isys->csi2_rx_ctrl_cached;
	if (conf_set0) {
		val &= ~CSI2_SB_DPHY0_RX_CNTRL_SKEWCAL_CR_SEL_DLANE01_MASK;
		val |= CSI2_SB_DPHY0_RX_CNTRL_SKEWCAL_CR_SEL_DLANE01_MASK;
	}
	if (conf_set1) {
		val &= ~CSI2_SB_DPHY0_RX_CNTRL_SKEWCAL_CR_SEL_DLANE23_MASK;
		val |= CSI2_SB_DPHY0_RX_CNTRL_SKEWCAL_CR_SEL_DLANE23_MASK;
	}
	csi2->isys->csi2_rx_ctrl_cached = val;
	mutex_unlock(&csi2->isys->mutex);

	nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
					   CSE_IPC_CMDPHYWRITEL,
					   CSI2_SB_DPHY0_RX_CNTRL, val);

	if (conf_set0) {
		val = (conf_combined ? IPU4_EV_DRC_COMBINED : IPU4_EV_DRC) <<
			CSI2_SB_DPHY0_DLL_OVRD_DRC_FSM_OVRD_SHIFT;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_DPHY0_DLL_OVRD,
						   val);
		val |= BIT(CSI2_SB_DPHY0_DLL_OVRD_LDEN_DRC_FSM_SHIFT);
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_DPHY0_DLL_OVRD,
						   val);
	}
	if (conf_set1) {
		val = (conf_combined ? IPU4_EV_DRC_COMBINED : IPU4_EV_DRC) <<
			CSI2_SB_DPHY1_DLL_OVRD_DRC_FSM_OVRD_SHIFT;
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_DPHY1_DLL_OVRD,
						   val);
		val |= BIT(CSI2_SB_DPHY1_DLL_OVRD_LDEN_DRC_FSM_SHIFT);
		nbr_msgs = ipu4_build_cse_ipc_cmds(messages, nbr_msgs,
						   CSE_IPC_CMDPHYWRITEL,
						   CSI2_SB_DPHY1_DLL_OVRD,
						   val);
	}

	rval = ipu6_buttress_ipc_send_bulk_msg(isp, messages, nbr_msgs);
	if (rval)
		dev_warn(&csi2->isys->adev->auxdev.dev,
			 "csi2-%u: CSE PHY override failed: %d\n",
			 csi2->port, rval);
	else
		dev_info(&csi2->isys->adev->auxdev.dev,
			 "csi2-%u: applied %u CSE PHY override cmds\n",
			 csi2->port, nbr_msgs);

	kfree(messages);
}

static u32 calc_timing(s32 a, s32 b, s64 link_freq, s32 accinv)
{
	return accinv * a + (accinv * b * (500000000 >> DIV_SHIFT)
			     / (s32)(link_freq >> DIV_SHIFT));
}

static int ipu4_isys_csi2_calc_timing(struct ipu6_isys_csi2 *csi2,
				      struct ipu6_isys_csi2_timing *timing)
{
	s64 link_freq;

	link_freq = ipu6_isys_csi2_get_link_freq(csi2);
	if (link_freq < 0)
		return link_freq;

	timing->ctermen = calc_timing(CSI2_CSI_RX_DLY_CNT_TERMEN_CLANE_A,
				      CSI2_CSI_RX_DLY_CNT_TERMEN_CLANE_B,
				      link_freq, CSI2_ACCINV);
	timing->csettle = calc_timing(CSI2_CSI_RX_DLY_CNT_SETTLE_CLANE_A,
				      CSI2_CSI_RX_DLY_CNT_SETTLE_CLANE_B,
				      link_freq, CSI2_ACCINV);
	timing->dtermen = calc_timing(CSI2_CSI_RX_DLY_CNT_TERMEN_DLANE_A,
				      CSI2_CSI_RX_DLY_CNT_TERMEN_DLANE_B,
				      link_freq, CSI2_ACCINV);
	timing->dsettle = calc_timing(CSI2_CSI_RX_DLY_CNT_SETTLE_DLANE_A,
				      CSI2_CSI_RX_DLY_CNT_SETTLE_DLANE_B,
				      link_freq, CSI2_ACCINV);

	return 0;
}

void ipu4_isys_register_errors(struct ipu6_isys_csi2 *csi2)
{
	u32 status = readl(csi2->base + CSI2_REG_CSIRX_IRQ_STATUS);

	writel(status, csi2->base + CSI2_REG_CSIRX_IRQ_CLEAR);
	csi2->receiver_errors |= status;
}

void ipu4_isys_csi2_error(struct ipu6_isys_csi2 *csi2)
{
	struct device *dev = &csi2->isys->adev->auxdev.dev;
	/*
	 * Strings corresponding to CSI-2 receiver errors are here.
	 * Corresponding macros are defined in the header file.
	 */
	static const struct ipu_isys_csi2_error {
		const char *error_string;
		bool is_info_only;
	} errors[] = {
		{"Single packet header error corrected", true},
		{"Multiple packet header errors detected", true},
		{"Payload checksum (CRC) error", true},
		{"FIFO overflow", false},
		{"Reserved short packet data type detected", true},
		{"Reserved long packet data type detected", true},
		{"Incomplete long packet detected", false},
		{"Frame sync error", false},
		{"Line sync error", false},
		{"DPHY recoverable synchronization error", true},
		{"DPHY non-recoverable synchronization error", false},
		{"Escape mode error", true},
		{"Escape mode trigger event", true},
		{"Escape mode ultra-low power state for data lane(s)", true},
		{"Escape mode ultra-low power state exit for clock lane", true},
		{"Inter-frame short packet discarded", true},
		{"Inter-frame long packet discarded", true},
	};
	u32 status;
	unsigned int i;

	/* Register errors once more in case of error interrupts are disabled */
	ipu4_isys_register_errors(csi2);
	status = csi2->receiver_errors;
	csi2->receiver_errors = 0;

	for (i = 0; i < ARRAY_SIZE(errors); i++) {
		if (!(status & BIT(i)))
			continue;

		if (errors[i].is_info_only)
			dev_dbg(dev,
				"csi2-%i info: %s\n",
				csi2->port, errors[i].error_string);
		else
			dev_err_ratelimited(dev,
					    "csi2-%i error: %s\n",
					    csi2->port,
					    errors[i].error_string);
	}
}

void ipu4_isys_csi2_stream_disable(struct ipu6_isys_csi2 *csi2)
{
	u32 val;

	ipu4_isys_csi2_error(csi2);

	val = readl(csi2->base + CSI2_REG_CSI_RX_CONFIG);
	val &= ~(CSI2_CSI_RX_CONFIG_DISABLE_BYTE_CLK_GATING |
		 CSI2_CSI_RX_CONFIG_RELEASE_LP11);
	writel(val, csi2->base + CSI2_REG_CSI_RX_CONFIG);

	writel(0, csi2->base + CSI2_REG_CSI_RX_ENABLE);

	/* Disable interrupts */
	writel(0, csi2->base + CSI2_REG_CSI2S2M_IRQ_MASK);
	writel(0, csi2->base + CSI2_REG_CSI2S2M_IRQ_ENABLE);
	writel(0, csi2->base + CSI2_REG_CSI2PART_IRQ_MASK);
	writel(0, csi2->base + CSI2_REG_CSI2PART_IRQ_ENABLE);
}

int ipu4_isys_csi2_stream_enable(struct ipu6_isys_csi2 *csi2)
{
	struct ipu6_isys_csi2_timing timing = { };
	unsigned int nlanes = csi2->nlanes;
	u32 csi2part = 0;
	u32 csi2csirx;
	unsigned int i;
	u32 val;
	int ret;

	ret = ipu4_isys_csi2_calc_timing(csi2, &timing);
	if (ret)
		return ret;

	ipu4_isys_csi2_ev_params(csi2, nlanes);

	writel(timing.ctermen,
	       csi2->base + CSI2_REG_CSI_RX_DLY_CNT_TERMEN_CLANE);
	writel(timing.csettle,
	       csi2->base + CSI2_REG_CSI_RX_DLY_CNT_SETTLE_CLANE);

	for (i = 0; i < nlanes; i++) {
		writel(timing.dtermen,
		       csi2->base +
		       CSI2_REG_CSI_RX_DLY_CNT_TERMEN_DLANE(i));
		writel(timing.dsettle,
		       csi2->base +
		       CSI2_REG_CSI_RX_DLY_CNT_SETTLE_DLANE(i));
	}

	val = readl(csi2->base + CSI2_REG_CSI_RX_CONFIG);
	val |= CSI2_CSI_RX_CONFIG_DISABLE_BYTE_CLK_GATING |
	    CSI2_CSI_RX_CONFIG_RELEASE_LP11;
	writel(val, csi2->base + CSI2_REG_CSI_RX_CONFIG);

	writel(nlanes, csi2->base + CSI2_REG_CSI_RX_NOF_ENABLED_LANES);
	writel(CSI2_CSI_RX_ENABLE_ENABLE,
	       csi2->base + CSI2_REG_CSI_RX_ENABLE);

	/* SOF/EOF of VC0-VC3 enabled from CSI2PART register in B0 */
	for (i = 0; i < IPU4_CSI2_NR_OF_VC; i++)
		csi2part |= IPU4_CSI_RX_IRQ_FS_VC(i) | IPU4_CSI_RX_IRQ_FE_VC(i);

	/* Enable csi2 receiver error interrupts */
	csi2csirx = BIT(CSI2_CSIRX_NUM_ERRORS) - 1;
	writel(csi2csirx, csi2->base + CSI2_REG_CSIRX_IRQ_EDGE);
	writel(0, csi2->base + CSI2_REG_CSIRX_IRQ_LEVEL_NOT_PULSE);
	writel(csi2csirx, csi2->base + CSI2_REG_CSIRX_IRQ_CLEAR);
	writel(csi2csirx, csi2->base + CSI2_REG_CSIRX_IRQ_MASK);
	writel(csi2csirx, csi2->base + CSI2_REG_CSIRX_IRQ_ENABLE);

	/* Enable csi2 error and SOF-related irqs */
	writel(csi2part, csi2->base + CSI2_REG_CSI2PART_IRQ_EDGE);
	writel(0, csi2->base + CSI2_REG_CSI2PART_IRQ_LEVEL_NOT_PULSE);
	writel(csi2part, csi2->base + CSI2_REG_CSI2PART_IRQ_CLEAR);
	writel(csi2part, csi2->base + CSI2_REG_CSI2PART_IRQ_MASK);
	writel(csi2part, csi2->base + CSI2_REG_CSI2PART_IRQ_ENABLE);

	return 0;
}

void ipu4_isys_setup_hw(struct ipu6_isys *isys)
{
	void __iomem *base = isys->pdata->base;
	const u8 *thd = isys->pdata->ipdata->hw_variant.cdc_fifo_threshold;
	unsigned int i;
	u32 irqs;

	/* Enable irqs for all MIPI ports */
	irqs = IPU4_ISYS_UNISPART_IRQ_CSI2(0) |
	    IPU4_ISYS_UNISPART_IRQ_CSI2(1) |
	    IPU4_ISYS_UNISPART_IRQ_CSI2(2) |
	    IPU4_ISYS_UNISPART_IRQ_CSI2(3) |
	    IPU4_ISYS_UNISPART_IRQ_CSI2(4) | IPU4_ISYS_UNISPART_IRQ_CSI2(5);

	irqs |= IPU4_ISYS_UNISPART_IRQ_SW;

	writel(irqs, base + IPU4_REG_ISYS_UNISPART_IRQ_EDGE);
	writel(irqs, base + IPU4_REG_ISYS_UNISPART_IRQ_LEVEL_NOT_PULSE);
	writel(irqs, base + IPU4_REG_ISYS_UNISPART_IRQ_CLEAR);
	writel(irqs, base + IPU4_REG_ISYS_UNISPART_IRQ_MASK);
	writel(irqs, base + IPU4_REG_ISYS_UNISPART_IRQ_ENABLE);

	writel(0, base + IPU4_REG_ISYS_UNISPART_SW_IRQ_REG);
	writel(0, base + IPU4_REG_ISYS_UNISPART_SW_IRQ_MUX_REG);

	/* Write CDC FIFO threshold values for isys */
	for (i = 0; i < isys->pdata->ipdata->hw_variant.cdc_fifos; i++)
		writel(thd[i], base + IPU4_REG_ISYS_CDC_THRESHOLD(i));
}
