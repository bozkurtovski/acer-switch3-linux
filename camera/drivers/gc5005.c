// SPDX-License-Identifier: GPL-2.0
/*
 * GalaxyCore GC5005 MIPI camera sensor driver (ACPI / IPU4 variant).
 *
 * Register sequences adapted from the generic GC5005 Android sensor driver.
 */

#include <linux/acpi.h>
#include <linux/clk.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/types.h>

#include <media/media-entity.h>
#include <media/v4l2-common.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-device.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-mediabus.h>
#include <media/v4l2-subdev.h>

#define GC5005_NAME		"gc5005"
#define GC5005_CHIP_ID		0x5005
#define GC5005_LANES		2
#define GC5005_XVCLK_FREQ	24000000
/* Preview timing: 2416 x 992 lines at 30.04 fps = 72 MHz. */
#define GC5005_PIXEL_RATE	72000000
#define REG_NULL		0xffff

struct regval {
	u16 addr;
	u8 val;
};

struct gc5005_mode {
	u32 width;
	u32 height;
	u32 max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 gain_def;
	u32 code;
	const struct regval *regs;
};

struct gc5005 {
	struct v4l2_subdev sd;
	struct media_pad pad;
	struct mutex lock;

	struct clk *xclk;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *powerdown_gpio;

	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *link_freq_ctrl;
	struct v4l2_ctrl *pixel_rate_ctrl;
	struct v4l2_ctrl *exposure_ctrl;
	struct v4l2_ctrl *gain_ctrl;

	const struct gc5005_mode *mode;
	s64 link_freq_menu;
	u32 link_freq;
	u8 lanes;
	bool streaming;
	bool hflip;
	bool vflip;
};

/* One mode description is enough for now, the register arrays define it. */
#include "gc5005_regs.h"

static const struct gc5005_mode gc5005_modes[] = {
	{
		.width = 1296,
		.height = 972,
		.max_fps = 30,
		.hts_def = 2416,
		.vts_def = 992,
		.exp_def = 984,
		.gain_def = 0x40,
		.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		.regs = gc5005_preview_regs,
	},
};

static inline struct gc5005 *to_gc5005(struct v4l2_subdev *sd)
{
	return container_of(sd, struct gc5005, sd);
}

static int gc5005_write_reg(struct i2c_client *client, u8 reg, u8 val)
{
	struct i2c_msg msg = {
		.addr = client->addr,
		.flags = client->flags,
		.len = 2,
	};
	u8 buf[2] = { reg, val };
	int ret;

	msg.buf = buf;
	ret = i2c_transfer(client->adapter, &msg, 1);
	if (ret < 1)
		return ret < 0 ? ret : -EIO;
	return 0;
}

static int gc5005_read_reg(struct i2c_client *client, u8 reg, u8 *val)
{
	struct i2c_msg msg[2];
	u8 buf[1] = { reg };
	int ret;

	msg[0].addr = client->addr;
	msg[0].flags = client->flags;
	msg[0].len = 1;
	msg[0].buf = buf;

	msg[1].addr = client->addr;
	msg[1].flags = client->flags | I2C_M_RD;
	msg[1].len = 1;
	msg[1].buf = val;

	ret = i2c_transfer(client->adapter, msg, 2);
	if (ret < 2)
		return ret < 0 ? ret : -EIO;
	return 0;
}

static int gc5005_write_array(struct i2c_client *client,
			      const struct regval *regs)
{
	int ret = 0;
	unsigned int i;

	for (i = 0; regs[i].addr != REG_NULL; i++) {
		ret = gc5005_write_reg(client, regs[i].addr, regs[i].val);
		if (ret)
			return ret;
	}
	return 0;
}

static int gc5005_power_on(struct gc5005 *gc5005)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc5005->sd);
	u8 id;
	int ret;

	ret = clk_prepare_enable(gc5005->xclk);
	if (ret)
		return ret;

	gpiod_set_value_cansleep(gc5005->powerdown_gpio, 0);
	gpiod_set_value_cansleep(gc5005->reset_gpio, 0);
	usleep_range(20000, 25000);

	ret = gc5005_read_reg(client, 0xf0, &id);
	if (ret) {
		clk_disable_unprepare(gc5005->xclk);
		return ret;
	}
	return 0;
}

static void gc5005_power_off(struct gc5005 *gc5005)
{
	gpiod_set_value_cansleep(gc5005->reset_gpio, 1);
	gpiod_set_value_cansleep(gc5005->powerdown_gpio, 1);
	clk_disable_unprepare(gc5005->xclk);
}

static int gc5005_identify(struct gc5005 *gc5005)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc5005->sd);
	u8 id_h, id_l;
	int ret;

	ret = gc5005_read_reg(client, 0xf0, &id_h);
	if (ret)
		return ret;
	ret = gc5005_read_reg(client, 0xf1, &id_l);
	if (ret)
		return ret;
	if (((id_h << 8) | id_l) != GC5005_CHIP_ID) {
		dev_err(&client->dev, "unexpected chip id 0x%04x\n",
			(id_h << 8) | id_l);
		return -ENODEV;
	}
	dev_info(&client->dev, "detected GC5005 sensor\n");
	return 0;
}

static int gc5005_init_state(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;

	fmt = v4l2_subdev_state_get_format(state, 0);
	if (!fmt)
		return -EINVAL;
	fmt->width = gc5005_modes[0].width;
	fmt->height = gc5005_modes[0].height;
	fmt->code = gc5005_modes[0].code;
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	return 0;
}

static int gc5005_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = gc5005_modes[0].code;
	return 0;
}

static int gc5005_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	const struct gc5005_mode *mode;

	if (fse->index)
		return -EINVAL;
	mode = &gc5005_modes[0];
	if (fse->code != mode->code)
		return -EINVAL;
	fse->min_width = mode->width;
	fse->max_width = mode->width;
	fse->min_height = mode->height;
	fse->max_height = mode->height;
	return 0;
}

static int gc5005_set_pad_format(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_format *format)
{
	struct gc5005 *gc5005 = to_gc5005(sd);
	const struct gc5005_mode *mode;
	struct v4l2_mbus_framefmt *fmt;

	fmt = v4l2_subdev_state_get_format(state, format->pad);
	if (!fmt)
		return -EINVAL;

	/* Only the 1296x972 preview mode is validated on this board. */
	mode = &gc5005_modes[0];
	/*
	 * Report the Bayer order produced after the hardware mirror/flip
	 * controls. libcamera relies on the subdev format code to debayer the
	 * captured frame correctly.
	 */
	if (gc5005->hflip && gc5005->vflip)
		format->format.code = MEDIA_BUS_FMT_SRGGB10_1X10;
	else if (gc5005->hflip)
		format->format.code = MEDIA_BUS_FMT_SGBRG10_1X10;
	else if (gc5005->vflip)
		format->format.code = MEDIA_BUS_FMT_SGRBG10_1X10;
	else
		format->format.code = mode->code;
	format->format.width = mode->width;
	format->format.height = mode->height;
	format->format.field = V4L2_FIELD_NONE;
	format->format.colorspace = V4L2_COLORSPACE_RAW;

	*fmt = format->format;
	if (format->which == V4L2_SUBDEV_FORMAT_ACTIVE)
		gc5005->mode = mode;
	return 0;
}

static int gc5005_get_selection(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *state,
				struct v4l2_subdev_selection *sel)
{
	if (sel->target != V4L2_SEL_TGT_CROP &&
	    sel->target != V4L2_SEL_TGT_NATIVE_SIZE &&
	    sel->target != V4L2_SEL_TGT_CROP_DEFAULT &&
	    sel->target != V4L2_SEL_TGT_CROP_BOUNDS)
		return -EINVAL;

	sel->r.left = 0;
	sel->r.top = 0;
	sel->r.width = gc5005_modes[0].width;
	sel->r.height = gc5005_modes[0].height;
	return 0;
}

static int gc5005_write_flip(struct gc5005 *gc5005,
			     struct i2c_client *client);

static int gc5005_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc5005 *gc5005 = container_of(ctrl->handler,
					     struct gc5005, ctrl_handler);
	struct i2c_client *client = v4l2_get_subdevdata(&gc5005->sd);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE: {
		/* Two shutter register units per line at the 72 MHz pixel rate. */
		u32 val = ctrl->val * 2;

		ret = gc5005_write_reg(client, 0xfe, 0x00);
		if (!ret)
			ret = gc5005_write_reg(client, 0x03,
					       (val >> 8) & 0x3f);
		if (!ret)
			ret = gc5005_write_reg(client, 0x04, val & 0xff);
		break;
	}
	case V4L2_CID_ANALOGUE_GAIN: {
		static const u16 gains[] = { 64, 96, 138, 198, 282, 395, 548, 757 };
		unsigned int lvl = 0, i;
		u16 temp;

		for (i = 0; i < ARRAY_SIZE(gains); i++)
			if (ctrl->val >= gains[i])
				lvl = i;
		temp = 64 * ctrl->val / gains[lvl];
		ret = gc5005_write_reg(client, 0xfe, 0x00);
		if (!ret)
			ret = gc5005_write_reg(client, 0x21, 0x16);
		if (!ret)
			ret = gc5005_write_reg(client, 0xd8, 0x12);
		if (!ret)
			ret = gc5005_write_reg(client, 0xb6, lvl);
		if (!ret)
			ret = gc5005_write_reg(client, 0xb1, temp >> 6);
		if (!ret)
			ret = gc5005_write_reg(client, 0xb2, (temp << 2) & 0xfc);
		break;
	}
	case V4L2_CID_HFLIP:
		gc5005->hflip = ctrl->val;
		if (gc5005->streaming)
			ret = gc5005_write_flip(gc5005, client);
		break;
	case V4L2_CID_VFLIP:
		gc5005->vflip = ctrl->val;
		if (gc5005->streaming)
			ret = gc5005_write_flip(gc5005, client);
		break;
	default:
		break;
	}
	return ret;
}

static int gc5005_write_flip(struct gc5005 *gc5005,
			     struct i2c_client *client)
{
	/* 0x17 bit0 mirrors horizontally, bit1 vertically; 0x56 is the
	 * power-on mode sequence setting. */
	u8 val = 0x56 ^ (gc5005->hflip ? 0x01 : 0x00) ^
		 (gc5005->vflip ? 0x02 : 0x00);
	int ret;

	ret = gc5005_write_reg(client, 0xfe, 0x00);
	if (!ret)
		ret = gc5005_write_reg(client, 0x17, val);
	return ret;
}

static const struct v4l2_ctrl_ops gc5005_ctrl_ops = {
	.s_ctrl = gc5005_set_ctrl,
};

static int gc5005_s_stream(struct v4l2_subdev *sd, int enable)
{
	struct gc5005 *gc5005 = to_gc5005(sd);
	struct i2c_client *client = v4l2_get_subdevdata(sd);
	int ret = 0;

	mutex_lock(&gc5005->lock);
	enable = !!enable;
	if (enable == gc5005->streaming)
		goto out;

	if (enable) {
		ret = gc5005_write_array(client, gc5005_init_regs);
		if (!ret)
			ret = gc5005_write_array(client, gc5005->mode->regs);
		if (!ret)
			ret = v4l2_ctrl_handler_setup(&gc5005->ctrl_handler);
		if (!ret)
			ret = gc5005_write_flip(gc5005, client);
		if (!ret)
			ret = gc5005_write_reg(client, 0xfe, 0x03);
		if (!ret)
			ret = gc5005_write_reg(client, 0x10, 0x91);
		if (!ret)
			ret = gc5005_write_reg(client, 0xfe, 0x00);
	} else {
		ret = gc5005_write_reg(client, 0xfe, 0x03);
		if (!ret)
			ret = gc5005_write_reg(client, 0x10, 0x00);
		if (!ret)
			ret = gc5005_write_reg(client, 0xfe, 0x00);
	}
	if (!ret)
		gc5005->streaming = enable;
out:
	mutex_unlock(&gc5005->lock);
	return ret;
}

static const struct v4l2_subdev_video_ops gc5005_video_ops = {
	.s_stream = gc5005_s_stream,
};

static const struct v4l2_subdev_pad_ops gc5005_pad_ops = {
	.enum_mbus_code = gc5005_enum_mbus_code,
	.enum_frame_size = gc5005_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = gc5005_set_pad_format,
	.get_selection = gc5005_get_selection,
};

static const struct v4l2_subdev_ops gc5005_subdev_ops = {
	.video = &gc5005_video_ops,
	.pad = &gc5005_pad_ops,
};

static const struct v4l2_subdev_internal_ops gc5005_internal_ops = {
	.init_state = gc5005_init_state,
};

static int gc5005_check_hwcfg(struct gc5005 *gc5005, struct device *dev)
{
	struct v4l2_fwnode_endpoint ep = {
		.bus_type = V4L2_MBUS_CSI2_DPHY,
	};
	struct fwnode_handle *endpoint;
	int ret;

	endpoint = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!endpoint)
		return dev_err_probe(dev, -EPROBE_DEFER,
				     "waiting for sensor endpoint\n");

	ret = v4l2_fwnode_endpoint_alloc_parse(endpoint, &ep);
	fwnode_handle_put(endpoint);
	if (ret)
		return dev_err_probe(dev, ret, "failed to parse endpoint\n");

	if (ep.bus.mipi_csi2.num_data_lanes != GC5005_LANES) {
		ret = dev_err_probe(dev, -EINVAL,
				    "expected %u lanes, got %u\n",
				    GC5005_LANES,
				    ep.bus.mipi_csi2.num_data_lanes);
		goto out;
	}
	if (!ep.nr_of_link_frequencies) {
		ret = dev_err_probe(dev, -EINVAL,
				    "no link-frequency in endpoint\n");
		goto out;
	}
	gc5005->link_freq = ep.link_frequencies[0];
	gc5005->lanes = GC5005_LANES;
	dev_info(dev, "endpoint: %u lanes, link freq %u Hz\n",
		 gc5005->lanes, gc5005->link_freq);
	ret = 0;
out:
	v4l2_fwnode_endpoint_free(&ep);
	return ret;
}

static int gc5005_init_controls(struct gc5005 *gc5005)
{
	struct v4l2_ctrl_handler *hdl = &gc5005->ctrl_handler;
	struct v4l2_ctrl *ctrl;
	s64 pixel_rate = GC5005_PIXEL_RATE;
	int ret;

	s32 hblank = gc5005_modes[0].hts_def - gc5005_modes[0].width;
	s32 vblank = gc5005_modes[0].vts_def - gc5005_modes[0].height;

	ret = v4l2_ctrl_handler_init(hdl, 11);
	if (ret)
		return ret;

	gc5005->link_freq_menu = gc5005->link_freq;
	gc5005->link_freq_ctrl = v4l2_ctrl_new_int_menu(hdl, NULL,
						       V4L2_CID_LINK_FREQ,
						       0, 0,
						       &gc5005->link_freq_menu);
	if (gc5005->link_freq_ctrl)
		gc5005->link_freq_ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	gc5005->pixel_rate_ctrl = v4l2_ctrl_new_std(hdl, NULL,
						   V4L2_CID_PIXEL_RATE,
						   0, pixel_rate, 1, pixel_rate);
	gc5005->exposure_ctrl = v4l2_ctrl_new_std(hdl, &gc5005_ctrl_ops,
						 V4L2_CID_EXPOSURE,
						 1, gc5005_modes[0].vts_def - 4,
						 1, gc5005_modes[0].exp_def);
	gc5005->gain_ctrl = v4l2_ctrl_new_std(hdl, &gc5005_ctrl_ops,
					     V4L2_CID_ANALOGUE_GAIN,
					     64, 1024, 1,
					     gc5005_modes[0].gain_def);
	/* Mandatory controls for libcamera's CameraSensor. */
	ctrl = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_HBLANK,
				 hblank, hblank, 1, hblank);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ctrl = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_VBLANK,
				 vblank, vblank, 1, vblank);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ctrl = v4l2_ctrl_new_std_menu(hdl, NULL, V4L2_CID_CAMERA_ORIENTATION,
				      V4L2_CAMERA_ORIENTATION_EXTERNAL, 0,
				      V4L2_CAMERA_ORIENTATION_BACK);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ctrl = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_CAMERA_SENSOR_ROTATION,
				 0, 359, 1, 180);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ctrl = v4l2_ctrl_new_std(hdl, &gc5005_ctrl_ops, V4L2_CID_HFLIP,
				 0, 1, 1, 0);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_MODIFY_LAYOUT;
	ctrl = v4l2_ctrl_new_std(hdl, &gc5005_ctrl_ops, V4L2_CID_VFLIP,
				 0, 1, 1, 0);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_MODIFY_LAYOUT;
	if (hdl->error) {
		ret = hdl->error;
		v4l2_ctrl_handler_free(hdl);
		return ret;
	}
	gc5005->sd.ctrl_handler = hdl;
	return 0;
}

static int gc5005_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct gc5005 *gc5005;
	unsigned int xclk_freq;
	int ret;

	gc5005 = devm_kzalloc(dev, sizeof(*gc5005), GFP_KERNEL);
	if (!gc5005)
		return -ENOMEM;

	mutex_init(&gc5005->lock);
	v4l2_i2c_subdev_init(&gc5005->sd, client, &gc5005_subdev_ops);
	gc5005->sd.internal_ops = &gc5005_internal_ops;

	ret = gc5005_check_hwcfg(gc5005, dev);
	if (ret)
		return ret;

	gc5005->xclk = devm_v4l2_sensor_clk_get(dev, NULL);
	if (IS_ERR(gc5005->xclk))
		return dev_err_probe(dev, PTR_ERR(gc5005->xclk),
				     "failed to get xclk\n");

	ret = clk_set_rate(gc5005->xclk, GC5005_XVCLK_FREQ);
	if (ret)
		dev_warn(dev, "failed to set xclk rate: %d\n", ret);
	xclk_freq = clk_get_rate(gc5005->xclk);
	if (xclk_freq != GC5005_XVCLK_FREQ)
		dev_warn(dev, "xclk is %u Hz, expected %u Hz\n",
			 xclk_freq, GC5005_XVCLK_FREQ);

	gc5005->reset_gpio = devm_gpiod_get_optional(dev, "reset",
						     GPIOD_OUT_HIGH);
	if (IS_ERR(gc5005->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(gc5005->reset_gpio),
				     "failed to get reset gpio\n");

	gc5005->powerdown_gpio = devm_gpiod_get_optional(dev, "powerdown",
							 GPIOD_OUT_HIGH);
	if (IS_ERR(gc5005->powerdown_gpio))
		return dev_err_probe(dev, PTR_ERR(gc5005->powerdown_gpio),
				     "failed to get powerdown gpio\n");

	dev_info(dev, "GPIOs: reset=%s powerdown=%s\n",
		 gc5005->reset_gpio ? "yes" : "no",
		 gc5005->powerdown_gpio ? "yes" : "no");

	ret = gc5005_power_on(gc5005);
	if (ret)
		return dev_err_probe(dev, ret, "failed to power on\n");

	ret = gc5005_identify(gc5005);
	if (ret) {
		gc5005_power_off(gc5005);
		return dev_err_probe(dev, ret, "failed to identify sensor\n");
	}

	gc5005->mode = &gc5005_modes[0];
	ret = gc5005_init_controls(gc5005);
	if (ret)
		goto err_power_off;

	gc5005->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	gc5005->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	gc5005->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&gc5005->sd.entity, 1, &gc5005->pad);
	if (ret)
		goto err_free_ctrl;

	ret = v4l2_subdev_init_finalize(&gc5005->sd);
	if (ret)
		goto err_media;

	ret = v4l2_async_register_subdev_sensor(&gc5005->sd);
	if (ret)
		goto err_subdev;

	dev_info(dev, "GC5005 subdev registered\n");
	return 0;

err_subdev:
	v4l2_subdev_cleanup(&gc5005->sd);
err_media:
	media_entity_cleanup(&gc5005->sd.entity);
err_free_ctrl:
	v4l2_ctrl_handler_free(&gc5005->ctrl_handler);
err_power_off:
	gc5005_power_off(gc5005);
	return ret;
}

static void gc5005_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc5005 *gc5005 = to_gc5005(sd);

	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc5005->ctrl_handler);
	gc5005_power_off(gc5005);
}

static const struct acpi_device_id gc5005_acpi_ids[] = {
	{ "GCSN5005", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, gc5005_acpi_ids);

static const struct i2c_device_id gc5005_ids[] = {
	{ "gc5005", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, gc5005_ids);

static struct i2c_driver gc5005_driver = {
	.driver = {
		.name = "gc5005",
		.acpi_match_table = gc5005_acpi_ids,
	},
	.probe = gc5005_probe,
	.remove = gc5005_remove,
	.id_table = gc5005_ids,
};
module_i2c_driver(gc5005_driver);

MODULE_DESCRIPTION("GalaxyCore GC5005 camera sensor driver");
MODULE_LICENSE("GPL");
