// SPDX-License-Identifier: GPL-2.0-only
/*
 * IPU4 (Apollo Lake / Broxton) sensor MCLK generator.
 *
 * Ported from intel-camera-drivers' intel-ipu4-buttress.c.  The IPU4 has
 * three OSC_CLK_OUT pins driven from three small PLLs.  Sensor drivers get
 * these clocks via clkdev, either by the generic ipu4_cam_clkN names or by
 * an alias matching the ACPI I2C client name.
 */

#include <linux/clk.h>
#include <linux/clk-provider.h>
#include <linux/clkdev.h>
#include <linux/device.h>
#include <linux/module.h>
#include <linux/pm_runtime.h>
#include <linux/slab.h>

#include "ipu4-clk.h"
#include "ipu4-platform-buttress-regs.h"
#include "ipu6.h"
#include "ipu6-bus.h"
#include "ipu6-buttress.h"

#define IPU4_NUM_SENSOR_CLKS	3

struct ipu4_sensor_clk {
	struct ipu6_device *isp;
	struct clk_hw hw;
	struct clk *clk;
	struct clk_init_data init;
	const struct clk_hw *parent;
	char name[32];
	unsigned int id;
	unsigned long rate;
};

static struct ipu4_sensor_clk *ipu4_sensor_pll[IPU4_NUM_SENSOR_CLKS];
static struct ipu4_sensor_clk *ipu4_sensor_clk[IPU4_NUM_SENSOR_CLKS];
static struct clk_lookup *ipu4_sensor_lookups[IPU4_NUM_SENSOR_CLKS * 2];
static int ipu4_sensor_lookup_count;

static const struct {
	unsigned long rate;
	u32 val;
} ipu4_sensor_clk_freqs[] = {
	{ 6750000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_6P75MHZ },
	{ 8000000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_8MHZ },
	{ 9600000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_9P6MHZ },
	{ 12000000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_12MHZ },
	{ 13600000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_13P6MHZ },
	{ 14400000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_14P4MHZ },
	{ 15800000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_15P8MHZ },
	{ 16200000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_16P2MHZ },
	{ 17300000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_17P3MHZ },
	{ 18600000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_18P6MHZ },
	{ 19200000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_19P2MHZ },
	{ 24000000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_24MHZ },
	{ 26000000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_26MHZ },
	{ 27000000, IPU4_BUTTRESS_SENSOR_CLK_FREQ_27MHZ },
};

static inline struct ipu4_sensor_clk *to_ipu4_sensor_clk(struct clk_hw *hw)
{
	return container_of(hw, struct ipu4_sensor_clk, hw);
}

static int ipu4_clk_pll_prepare(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);
	struct device *dev;

	if (!ck->isp->isys)
		return 0;
	dev = &ck->isp->isys->auxdev.dev;
	if (pm_runtime_get_sync(dev) < 0) {
		pm_runtime_put_noidle(dev);
		return -EIO;
	}
	return 0;
}

static void ipu4_clk_pll_unprepare(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);

	if (ck->isp->isys)
		pm_runtime_put(&ck->isp->isys->auxdev.dev);
}

static int ipu4_clk_pll_enable(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);
	void __iomem *base = ck->isp->base;
	u32 val;
	unsigned int i;

	val = readl(base + IPU4_BUTTRESS_REG_SENSOR_FREQ_CTL);
	val |= BIT(IPU4_BUTTRESS_FREQ_CTL_START_SHIFT);
	val &= ~IPU4_BUTTRESS_SENSOR_FREQ_CTL_OSC_OUT_FREQ_MASK_B0(ck->id);

	for (i = 0; i < ARRAY_SIZE(ipu4_sensor_clk_freqs); i++) {
		if (ipu4_sensor_clk_freqs[i].rate == ck->rate)
			break;
	}
	if (i < ARRAY_SIZE(ipu4_sensor_clk_freqs))
		val |= ipu4_sensor_clk_freqs[i].val <<
			IPU4_BUTTRESS_SENSOR_FREQ_CTL_OSC_OUT_FREQ_SHIFT_B0(ck->id);
	else
		val |= IPU4_BUTTRESS_SENSOR_FREQ_CTL_OSC_OUT_FREQ_DEFAULT_B0(ck->id);

	writel(val, base + IPU4_BUTTRESS_REG_SENSOR_FREQ_CTL);
	return 0;
}

static void ipu4_clk_pll_disable(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);
	u32 val;

	val = readl(ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_FREQ_CTL);
	val &= ~BIT(IPU4_BUTTRESS_FREQ_CTL_START_SHIFT);
	writel(val, ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_FREQ_CTL);
}

static int ipu4_clk_determine_rate(struct clk_hw *hw,
				   struct clk_rate_request *req)
{
	unsigned long best = ULONG_MAX, best_rate = 0;
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(ipu4_sensor_clk_freqs); i++) {
		unsigned long diff = abs_diff(req->rate,
					      ipu4_sensor_clk_freqs[i].rate);

		if (!diff) {
			req->rate = req->rate;
			return 0;
		}
		if (diff < best) {
			best = diff;
			best_rate = ipu4_sensor_clk_freqs[i].rate;
		}
	}
	req->rate = best_rate;
	return 0;
}

static unsigned long ipu4_clk_recalc_rate(struct clk_hw *hw,
					  unsigned long parent_rate)
{
	return to_ipu4_sensor_clk(hw)->rate;
}

static int ipu4_clk_set_rate(struct clk_hw *hw, unsigned long rate,
			     unsigned long parent_rate)
{
	to_ipu4_sensor_clk(hw)->rate = rate;
	return 0;
}

static int ipu4_clk_enable(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);
	u32 val;

	val = readl(ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_CLK_CTL);
	val |= BIT(IPU4_BUTTRESS_SENSOR_CLK_CTL_OSC_CLK_OUT_EN_SHIFT(ck->id));
	val |= BIT(IPU4_BUTTRESS_SENSOR_CLK_CTL_OSC_CLK_OUT_SEL_SHIFT(ck->id));
	writel(val, ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_CLK_CTL);
	return 0;
}

static void ipu4_clk_disable(struct clk_hw *hw)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);
	u32 val;

	val = readl(ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_CLK_CTL);
	val &= ~BIT(IPU4_BUTTRESS_SENSOR_CLK_CTL_OSC_CLK_OUT_EN_SHIFT(ck->id));
	writel(val, ck->isp->base + IPU4_BUTTRESS_REG_SENSOR_CLK_CTL);
}

static const struct clk_ops ipu4_clk_pll_ops = {
	.prepare = ipu4_clk_pll_prepare,
	.unprepare = ipu4_clk_pll_unprepare,
	.enable = ipu4_clk_pll_enable,
	.disable = ipu4_clk_pll_disable,
	.determine_rate = ipu4_clk_determine_rate,
	.recalc_rate = ipu4_clk_recalc_rate,
	.set_rate = ipu4_clk_set_rate,
};

static unsigned long ipu4_clk_out_recalc_rate(struct clk_hw *hw,
					      unsigned long parent_rate)
{
	return to_ipu4_sensor_clk(hw)->rate;
}

static int ipu4_clk_out_set_rate(struct clk_hw *hw, unsigned long rate,
				 unsigned long parent_rate)
{
	struct ipu4_sensor_clk *ck = to_ipu4_sensor_clk(hw);

	ck->rate = rate;
	return ipu4_clk_set_rate(&ck->hw, rate, parent_rate);
}

static const struct clk_ops ipu4_clk_out_ops = {
	.enable = ipu4_clk_enable,
	.disable = ipu4_clk_disable,
	.determine_rate = ipu4_clk_determine_rate,
	.recalc_rate = ipu4_clk_out_recalc_rate,
	.set_rate = ipu4_clk_out_set_rate,
};

int ipu4_buttress_clk_init(struct ipu6_device *isp)
{
	static const char * const sensor_devs[IPU4_NUM_SENSOR_CLKS] = {
		"i2c-GCSN2355:00",
		"i2c-GCSN5005:00",
		NULL,
	};
	int i, ret;

	ipu4_sensor_lookup_count = 0;

	for (i = 0; i < IPU4_NUM_SENSOR_CLKS; i++) {
		struct ipu4_sensor_clk *ck;
		char *con_id;

		ck = kzalloc(sizeof(*ck), GFP_KERNEL);
		if (!ck) {
			ret = -ENOMEM;
			goto err;
		}
		ck->isp = isp;
		ck->id = i;
		ck->rate = 24000000;
		snprintf(ck->name, sizeof(ck->name), "ipu4_sensor_pll%d", i);
		ck->init.name = ck->name;
		ck->init.ops = &ipu4_clk_pll_ops;
		ck->hw.init = &ck->init;
		ck->clk = clk_register(NULL, &ck->hw);
		if (IS_ERR(ck->clk)) {
			ret = PTR_ERR(ck->clk);
			kfree(ck);
			goto err;
		}
		ipu4_sensor_pll[i] = ck;

		ck = kzalloc(sizeof(*ck), GFP_KERNEL);
		if (!ck) {
			ret = -ENOMEM;
			goto err;
		}
		ck->isp = isp;
		ck->id = i;
		ck->rate = 24000000;
		snprintf(ck->name, sizeof(ck->name), "OSC_CLK_OUT%d", i);
		ck->init.name = ck->name;
		ck->init.ops = &ipu4_clk_out_ops;
		ck->init.flags = CLK_SET_RATE_PARENT;
		ck->parent = &ipu4_sensor_pll[i]->hw;
		ck->init.parent_hws = &ck->parent;
		ck->init.num_parents = 1;
		ck->hw.init = &ck->init;
		ck->clk = clk_register(NULL, &ck->hw);
		if (IS_ERR(ck->clk)) {
			ret = PTR_ERR(ck->clk);
			kfree(ck);
			goto err;
		}
		ipu4_sensor_clk[i] = ck;

		con_id = kasprintf(GFP_KERNEL, "ipu4_cam_clk%d", i);
		if (!con_id) {
			ret = -ENOMEM;
			goto err;
		}
		ret = clk_register_clkdev(ck->clk, con_id, NULL);
		if (ret)
			dev_err(&isp->pdev->dev,
				"clk_register_clkdev(%s) failed: %d\n",
				con_id, ret);
		kfree(con_id);
		if (ret)
			goto err;

		if (sensor_devs[i]) {
			struct clk_lookup *cl;

			cl = clkdev_create(ck->clk, NULL, "%s", sensor_devs[i]);
			if (!cl) {
				ret = -ENOMEM;
				goto err;
			}
			ipu4_sensor_lookups[ipu4_sensor_lookup_count++] = cl;
		}
	}

	return 0;

err:
	ipu4_buttress_clk_exit(isp);
	dev_err(&isp->pdev->dev, "Failed to register sensor clocks: %d\n",
		ret);
	return ret;
}

void ipu4_buttress_clk_exit(struct ipu6_device *isp)
{
	int i;

	for (i = 0; i < ipu4_sensor_lookup_count; i++) {
		if (ipu4_sensor_lookups[i])
			clkdev_drop(ipu4_sensor_lookups[i]);
		ipu4_sensor_lookups[i] = NULL;
	}
	ipu4_sensor_lookup_count = 0;

	for (i = IPU4_NUM_SENSOR_CLKS - 1; i >= 0; i--) {
		if (ipu4_sensor_clk[i]) {
			clk_unregister(ipu4_sensor_clk[i]->clk);
			kfree(ipu4_sensor_clk[i]);
			ipu4_sensor_clk[i] = NULL;
		}
		if (ipu4_sensor_pll[i]) {
			clk_unregister(ipu4_sensor_pll[i]->clk);
			kfree(ipu4_sensor_pll[i]);
			ipu4_sensor_pll[i] = NULL;
		}
	}
}
