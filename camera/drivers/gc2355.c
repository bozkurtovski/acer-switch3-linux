// SPDX-License-Identifier: GPL-2.0
/*
 * GalaxyCore GC2355 MIPI camera sensor driver (ACPI / IPU4 variant).
 *
 * Register init sequence adapted from the Rockchip GC2355 driver.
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

#define GC2355_NAME		"gc2355"
#define GC2355_CHIP_ID		0x2355
#define GC2355_XVCLK_FREQ	24000000
#define REG_NULL		0xffff

#define GC2355_REG_EXPOSURE_H	0x03
#define GC2355_REG_EXPOSURE_L	0x04
#define GC2355_EXPOSURE_MIN	4
#define GC2355_EXPOSURE_STEP	1

#define GC2355_ANALOG_GAIN_REG	0xb6
#define GC2355_PREGAIN_H_REG	0xb1
#define GC2355_PREGAIN_L_REG	0xb2

#define GC2355_ANALOG_GAIN_1	64	/* 1.00x */
#define GC2355_ANALOG_GAIN_2	88	/* 1.375x */
#define GC2355_ANALOG_GAIN_3	122	/* 1.90x */
#define GC2355_ANALOG_GAIN_4	168	/* 2.625x */
#define GC2355_GAIN_MIN		0x40
#define GC2355_GAIN_MAX		0x200
#define GC2355_GAIN_STEP	1
#define GC2355_GAIN_DEFAULT	0x80

struct regval {
	u16 addr;
	u8 val;
};

struct gc2355_mode {
	u32 width;
	u32 height;
	u32 max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	u32 code;
};

struct gc2355 {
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

	const struct gc2355_mode *mode;
	s64 link_freq_menu;
	u32 link_freq;
	u8 lanes;
	bool streaming;
};

static const struct gc2355_mode gc2355_modes[] = {
	{
		.width = 1600,
		.height = 1200,
		.max_fps = 30,
		.hts_def = 0x08cc,
		.vts_def = 0x04d9,
		.exp_def = 0x04d0,
		.code = MEDIA_BUS_FMT_SRGGB10_1X10,
	},
};

#include "gc2355_regs.h"

static inline struct gc2355 *to_gc2355(struct v4l2_subdev *sd)
{
	return container_of(sd, struct gc2355, sd);
}

static int gc2355_write_reg(struct i2c_client *client, u8 reg, u8 val)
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

static int gc2355_read_reg(struct i2c_client *client, u8 reg, u8 *val)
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

static int gc2355_write_array(struct i2c_client *client,
			      const struct regval *regs)
{
	int ret = 0;
	unsigned int i;

	for (i = 0; regs[i].addr != REG_NULL; i++) {
		ret = gc2355_write_reg(client, regs[i].addr, regs[i].val);
		if (ret)
			return ret;
	}
	return 0;
}

static int gc2355_power_on(struct gc2355 *gc2355)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc2355->sd);
	u8 id;
	int ret;

	ret = clk_prepare_enable(gc2355->xclk);
	if (ret)
		return ret;

	gpiod_set_value_cansleep(gc2355->powerdown_gpio, 0);
	gpiod_set_value_cansleep(gc2355->reset_gpio, 0);
	usleep_range(20000, 25000);

	/* Make sure the sensor is responsive. */
	ret = gc2355_read_reg(client, 0xf0, &id);
	if (ret) {
		clk_disable_unprepare(gc2355->xclk);
		return ret;
	}
	return 0;
}

static void gc2355_power_off(struct gc2355 *gc2355)
{
	gpiod_set_value_cansleep(gc2355->reset_gpio, 1);
	gpiod_set_value_cansleep(gc2355->powerdown_gpio, 1);
	clk_disable_unprepare(gc2355->xclk);
}

static int gc2355_identify(struct gc2355 *gc2355)
{
	struct i2c_client *client = v4l2_get_subdevdata(&gc2355->sd);
	u8 id_h, id_l;
	int ret;

	ret = gc2355_read_reg(client, 0xf0, &id_h);
	if (ret)
		return ret;
	ret = gc2355_read_reg(client, 0xf1, &id_l);
	if (ret)
		return ret;

	if (((id_h << 8) | id_l) != GC2355_CHIP_ID) {
		dev_err(&client->dev, "unexpected chip id 0x%04x\n",
			(id_h << 8) | id_l);
		return -ENODEV;
	}
	dev_info(&client->dev, "detected GC2355 sensor\n");
	return 0;
}

static int gc2355_init_state(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *state)
{
	struct v4l2_mbus_framefmt *fmt;

	fmt = v4l2_subdev_state_get_format(state, 0);
	if (!fmt)
		return -EINVAL;
	fmt->width = gc2355_modes[0].width;
	fmt->height = gc2355_modes[0].height;
	fmt->code = gc2355_modes[0].code;
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	return 0;
}

static int gc2355_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = gc2355_modes[0].code;
	return 0;
}

static int gc2355_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(gc2355_modes))
		return -EINVAL;
	if (fse->code != gc2355_modes[0].code)
		return -EINVAL;
	fse->min_width = gc2355_modes[0].width;
	fse->max_width = gc2355_modes[0].width;
	fse->min_height = gc2355_modes[0].height;
	fse->max_height = gc2355_modes[0].height;
	return 0;
}

static int gc2355_set_pad_format(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_format *format)
{
	struct gc2355 *gc2355 = to_gc2355(sd);
	struct v4l2_mbus_framefmt *fmt;

	fmt = v4l2_subdev_state_get_format(state, format->pad);
	if (!fmt)
		return -EINVAL;

	format->format.code = gc2355_modes[0].code;
	format->format.width = gc2355_modes[0].width;
	format->format.height = gc2355_modes[0].height;
	format->format.field = V4L2_FIELD_NONE;
	format->format.colorspace = V4L2_COLORSPACE_RAW;

	*fmt = format->format;
	if (format->which == V4L2_SUBDEV_FORMAT_ACTIVE)
		gc2355->mode = &gc2355_modes[0];
	return 0;
}

static int gc2355_get_selection(struct v4l2_subdev *sd,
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
	sel->r.width = gc2355_modes[0].width;
	sel->r.height = gc2355_modes[0].height;
	return 0;
}

static int gc2355_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct gc2355 *gc2355 = container_of(ctrl->handler,
					     struct gc2355, ctrl_handler);
	struct i2c_client *client = v4l2_get_subdevdata(&gc2355->sd);
	int ret = 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		/* 4 least significant bits of exposure are fractional */
		ret = gc2355_write_reg(client, 0xfe, 0x00);
		if (!ret)
			ret = gc2355_write_reg(client, GC2355_REG_EXPOSURE_H,
					       (ctrl->val >> 8) & 0x3f);
		if (!ret)
			ret = gc2355_write_reg(client, GC2355_REG_EXPOSURE_L,
					       ctrl->val & 0xff);
		break;
	case V4L2_CID_ANALOGUE_GAIN: {
		s32 usGain, temp;
		u8 lvl;

		usGain = ctrl->val;
		if (usGain < GC2355_ANALOG_GAIN_2) {
			lvl = 0x00;
			temp = usGain;
		} else if (usGain < GC2355_ANALOG_GAIN_3) {
			lvl = 0x01;
			temp = 64 * usGain / GC2355_ANALOG_GAIN_2;
		} else if (usGain < GC2355_ANALOG_GAIN_4) {
			lvl = 0x02;
			temp = 64 * usGain / GC2355_ANALOG_GAIN_3;
		} else {
			lvl = 0x03;
			temp = 64 * usGain / GC2355_ANALOG_GAIN_4;
		}

		ret = gc2355_write_reg(client, 0xfe, 0x00);
		if (!ret)
			ret = gc2355_write_reg(client, GC2355_ANALOG_GAIN_REG,
					       lvl);
		if (!ret)
			ret = gc2355_write_reg(client, GC2355_PREGAIN_H_REG,
					       (temp >> 6) & 0xff);
		if (!ret)
			ret = gc2355_write_reg(client, GC2355_PREGAIN_L_REG,
					       (temp << 2) & 0xfc);
		break;
	}
	default:
		break;
	}
	return ret;
}

static const struct v4l2_ctrl_ops gc2355_ctrl_ops = {
	.s_ctrl = gc2355_set_ctrl,
};

static int gc2355_s_stream(struct v4l2_subdev *sd, int enable)
{
	struct gc2355 *gc2355 = to_gc2355(sd);
	struct i2c_client *client = v4l2_get_subdevdata(sd);
	int ret = 0;

	mutex_lock(&gc2355->lock);
	enable = !!enable;
	if (enable == gc2355->streaming)
		goto out;

	if (enable) {
		u8 p3_01 = gc2355->lanes == 1 ? 0x83 : 0x87;

		ret = gc2355_write_array(client, gc2355_init_regs);
		if (ret)
			goto out;
		/* Init array restored defaults; re-apply user controls. */
		ret = v4l2_ctrl_handler_setup(&gc2355->ctrl_handler);
		if (ret)
			goto out;
		ret = gc2355_write_reg(client, 0xfe, 0x03);
		if (!ret)
			ret = gc2355_write_reg(client, 0x01, p3_01);
		if (!ret)
			ret = gc2355_write_reg(client, 0x10, 0x90);
		if (!ret)
			ret = gc2355_write_reg(client, 0xfe, 0x00);
		if (!ret)
			dev_info(&client->dev,
				 "stream on: %u lanes, page3 0x01=0x%02x\n",
				 gc2355->lanes, p3_01);
	} else {
		ret = gc2355_write_reg(client, 0xfe, 0x03);
		if (!ret)
			ret = gc2355_write_reg(client, 0x10, 0x00);
		if (!ret)
			ret = gc2355_write_reg(client, 0xfe, 0x00);
	}
	if (!ret)
		gc2355->streaming = enable;
out:
	mutex_unlock(&gc2355->lock);
	return ret;
}

static const struct v4l2_subdev_video_ops gc2355_video_ops = {
	.s_stream = gc2355_s_stream,
};

static const struct v4l2_subdev_pad_ops gc2355_pad_ops = {
	.enum_mbus_code = gc2355_enum_mbus_code,
	.enum_frame_size = gc2355_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = gc2355_set_pad_format,
	.get_selection = gc2355_get_selection,
};

static const struct v4l2_subdev_ops gc2355_subdev_ops = {
	.video = &gc2355_video_ops,
	.pad = &gc2355_pad_ops,
};

static const struct v4l2_subdev_internal_ops gc2355_internal_ops = {
	.init_state = gc2355_init_state,
};

static int gc2355_check_hwcfg(struct gc2355 *gc2355, struct device *dev)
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

	if (ep.bus.mipi_csi2.num_data_lanes < 1 ||
	    ep.bus.mipi_csi2.num_data_lanes > 2) {
		ret = dev_err_probe(dev, -EINVAL,
				    "unsupported lane count %u\n",
				    ep.bus.mipi_csi2.num_data_lanes);
		goto out;
	}
	if (!ep.nr_of_link_frequencies) {
		ret = dev_err_probe(dev, -EINVAL,
				    "no link-frequency in endpoint\n");
		goto out;
	}
	gc2355->link_freq = ep.link_frequencies[0];
	gc2355->lanes = ep.bus.mipi_csi2.num_data_lanes;
	dev_info(dev, "endpoint: %u lanes, link freq %u Hz\n",
		 gc2355->lanes, gc2355->link_freq);
	ret = 0;
out:
	v4l2_fwnode_endpoint_free(&ep);
	return ret;
}

static int gc2355_init_controls(struct gc2355 *gc2355)
{
	struct v4l2_ctrl_handler *hdl = &gc2355->ctrl_handler;
	struct v4l2_ctrl *ctrl;
	s64 pixel_rate = (s64)gc2355->link_freq * 2 * gc2355->lanes / 10;
	int ret;

	s32 hblank = gc2355_modes[0].hts_def - gc2355_modes[0].width;
	s32 vblank = gc2355_modes[0].vts_def - gc2355_modes[0].height;

	ret = v4l2_ctrl_handler_init(hdl, 8);
	if (ret)
		return ret;

	gc2355->link_freq_menu = gc2355->link_freq;
	gc2355->link_freq_ctrl = v4l2_ctrl_new_int_menu(hdl, NULL,
						       V4L2_CID_LINK_FREQ,
						       0, 0,
						       &gc2355->link_freq_menu);
	if (gc2355->link_freq_ctrl)
		gc2355->link_freq_ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	gc2355->pixel_rate_ctrl = v4l2_ctrl_new_std(hdl, NULL,
						   V4L2_CID_PIXEL_RATE,
						   0, pixel_rate, 1, pixel_rate);
	gc2355->exposure_ctrl = v4l2_ctrl_new_std(hdl, &gc2355_ctrl_ops,
						 V4L2_CID_EXPOSURE,
						 GC2355_EXPOSURE_MIN,
						 gc2355_modes[0].vts_def - 4,
						 GC2355_EXPOSURE_STEP,
						 gc2355_modes[0].exp_def);
	gc2355->gain_ctrl = v4l2_ctrl_new_std(hdl, &gc2355_ctrl_ops,
					     V4L2_CID_ANALOGUE_GAIN,
					     GC2355_GAIN_MIN, GC2355_GAIN_MAX,
					     GC2355_GAIN_STEP,
					     GC2355_GAIN_DEFAULT);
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
				      V4L2_CAMERA_ORIENTATION_FRONT);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	ctrl = v4l2_ctrl_new_std(hdl, NULL, V4L2_CID_CAMERA_SENSOR_ROTATION,
				 0, 359, 1, 0);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;
	if (hdl->error) {
		ret = hdl->error;
		v4l2_ctrl_handler_free(hdl);
		return ret;
	}
	gc2355->sd.ctrl_handler = hdl;
	return 0;
}

static int gc2355_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct gc2355 *gc2355;
	unsigned int xclk_freq;
	int ret;

	gc2355 = devm_kzalloc(dev, sizeof(*gc2355), GFP_KERNEL);
	if (!gc2355)
		return -ENOMEM;

	mutex_init(&gc2355->lock);
	v4l2_i2c_subdev_init(&gc2355->sd, client, &gc2355_subdev_ops);
	gc2355->sd.internal_ops = &gc2355_internal_ops;

	ret = gc2355_check_hwcfg(gc2355, dev);
	if (ret)
		return ret;

	gc2355->xclk = devm_v4l2_sensor_clk_get(dev, NULL);
	if (IS_ERR(gc2355->xclk))
		return dev_err_probe(dev, PTR_ERR(gc2355->xclk),
				     "failed to get xclk\n");

	ret = clk_set_rate(gc2355->xclk, GC2355_XVCLK_FREQ);
	if (ret)
		dev_warn(dev, "failed to set xclk rate: %d\n", ret);
	xclk_freq = clk_get_rate(gc2355->xclk);
	if (xclk_freq != GC2355_XVCLK_FREQ)
		dev_warn(dev, "xclk is %u Hz, expected %u Hz\n",
			 xclk_freq, GC2355_XVCLK_FREQ);

	gc2355->reset_gpio = devm_gpiod_get_optional(dev, "reset",
						     GPIOD_OUT_HIGH);
	if (IS_ERR(gc2355->reset_gpio))
		return dev_err_probe(dev, PTR_ERR(gc2355->reset_gpio),
				     "failed to get reset gpio\n");

	gc2355->powerdown_gpio = devm_gpiod_get_optional(dev, "powerdown",
							 GPIOD_OUT_HIGH);
	if (IS_ERR(gc2355->powerdown_gpio))
		return dev_err_probe(dev, PTR_ERR(gc2355->powerdown_gpio),
				     "failed to get powerdown gpio\n");

	dev_info(dev, "GPIOs: reset=%s powerdown=%s\n",
		 gc2355->reset_gpio ? "yes" : "no",
		 gc2355->powerdown_gpio ? "yes" : "no");

	ret = gc2355_power_on(gc2355);
	if (ret)
		return dev_err_probe(dev, ret, "failed to power on\n");

	ret = gc2355_identify(gc2355);
	if (ret) {
		gc2355_power_off(gc2355);
		return dev_err_probe(dev, ret, "failed to identify sensor\n");
	}

	gc2355->mode = &gc2355_modes[0];
	ret = gc2355_init_controls(gc2355);
	if (ret)
		goto err_power_off;

	gc2355->sd.flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	gc2355->sd.entity.function = MEDIA_ENT_F_CAM_SENSOR;
	gc2355->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&gc2355->sd.entity, 1, &gc2355->pad);
	if (ret)
		goto err_free_ctrl;

	ret = v4l2_subdev_init_finalize(&gc2355->sd);
	if (ret)
		goto err_media;

	ret = v4l2_async_register_subdev_sensor(&gc2355->sd);
	if (ret)
		goto err_subdev;

	dev_info(dev, "GC2355 subdev registered\n");
	return 0;

err_subdev:
	v4l2_subdev_cleanup(&gc2355->sd);
err_media:
	media_entity_cleanup(&gc2355->sd.entity);
err_free_ctrl:
	v4l2_ctrl_handler_free(&gc2355->ctrl_handler);
err_power_off:
	gc2355_power_off(gc2355);
	return ret;
}

static void gc2355_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct gc2355 *gc2355 = to_gc2355(sd);

	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&gc2355->ctrl_handler);
	gc2355_power_off(gc2355);
}

static const struct acpi_device_id gc2355_acpi_ids[] = {
	{ "GCSN2355", 0 },
	{ }
};
MODULE_DEVICE_TABLE(acpi, gc2355_acpi_ids);

static const struct i2c_device_id gc2355_ids[] = {
	{ "gc2355", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, gc2355_ids);

static struct i2c_driver gc2355_driver = {
	.driver = {
		.name = "gc2355",
		.acpi_match_table = gc2355_acpi_ids,
	},
	.probe = gc2355_probe,
	.remove = gc2355_remove,
	.id_table = gc2355_ids,
};
module_i2c_driver(gc2355_driver);

MODULE_DESCRIPTION("GalaxyCore GC2355 camera sensor driver");
MODULE_LICENSE("GPL");
