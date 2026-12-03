// SPDX-License-Identifier: GPL-2.0
/*
 * Sony IMX317 image sensor driver, 2-lane MIPI CSI-2, RAW10.
 *
 * Port to mainline Linux (subdev state API, no Rockchip camera-module
 * extensions) of the Rockchip BSP driver drivers/media/i2c/imx317.c,
 * develop-5.10 branch, Copyright (C) 2018 Fuzhou Rockchip Electronics Co., Ltd.
 * Register tables and control formulas are unchanged from that driver.
 *
 * Written for the Solaborate HELLO (RK3288 ISP, sensor on DPHY TX1RX1).
 */

#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_platform.h>
#include <linux/pinctrl/consumer.h>
#include <linux/pm_runtime.h>
#include <linux/regulator/consumer.h>
#include <linux/slab.h>
#include <media/media-entity.h>
#include <media/v4l2-async.h>
#include <media/v4l2-ctrls.h>
#include <media/v4l2-fwnode.h>
#include <media/v4l2-subdev.h>

#define IMX317_LINK_FREQ		360000000ULL	/* 720 Mbit/s per lane */
#define IMX317_LANES			2
#define IMX317_BPP			10
#define IMX317_PIXEL_RATE		(IMX317_LINK_FREQ * 2 * IMX317_LANES / IMX317_BPP)
#define IMX317_XVCLK_FREQ		24000000

#define IMX317_REG_CHIP_ID		0x0000
#define IMX317_REG_CTRL_MODE		0x3000
#define IMX317_MODE_SW_STANDBY		0x12
#define IMX317_MODE_STREAMING		0x00

#define IMX317_REG_EXPOSURE_H		0x300D
#define IMX317_REG_EXPOSURE_L		0x300C
#define IMX317_EXPOSURE_MIN		12
#define IMX317_EXPOSURE_STEP		1
#define IMX317_VTS_MAX			0x7fff

#define IMX317_REG_GAIN_H		0x300B
#define IMX317_REG_GAIN_L		0x300A
#define IMX317_GAIN_H_MASK		0x07
#define IMX317_GAIN_H_SHIFT		8
#define IMX317_GAIN_L_MASK		0xFF
#define IMX317_GAIN_MIN			0x80
#define IMX317_GAIN_MAX			(22U * IMX317_GAIN_MIN)
#define IMX317_GAIN_STEP		1
#define IMX317_GAIN_DEFAULT		(4U * IMX317_GAIN_MIN)

#define IMX317_REG_VTS_H		0x30FA
#define IMX317_REG_VTS_M		0x30F9
#define IMX317_REG_VTS_L		0x30F8

#define REG_NULL			0xFFFF
#define REG_DELAY			0xFFFE

struct regval {
	u16 addr;
	u8 val;
};

static const char * const imx317_supply_names[] = {
	"avdd",		/* analog */
	"dovdd",	/* digital I/O */
	"dvdd",		/* digital core */
};

#define IMX317_NUM_SUPPLIES ARRAY_SIZE(imx317_supply_names)

/* ---- register tables from the Rockchip BSP driver (2-lane) ---- */
/*
 * Xclk 24Mhz
 */
static const struct regval imx317_global_regs_2lane[] = {
	{0x3000, 0x1f},
	{0x303E, 0x02},
	{0x3120, 0xF0},
	{0x3121, 0x00},
	{0x3122, 0x02},
	{0x3123, 0x01},
	{0x3129, 0x9C},
	{0x312A, 0x02},
	{0x312D, 0x02},
	{0x3AC4, 0x01},
	{0x310B, 0x00},
	{0x30EE, 0x01},
	{0x3304, 0x32},
	{0x3306, 0x32},
	{0x3590, 0x32},
	{0x3686, 0x32},
	{0x3045, 0x32},
	{0x301A, 0x00},
	{0x304C, 0x00},
	{0x304D, 0x03},
	{0x331C, 0x1A},
	{0x3502, 0x02},
	{0x3529, 0x0E},
	{0x352A, 0x0E},
	{0x352B, 0x0E},
	{0x3538, 0x0E},
	{0x3539, 0x0E},
	{0x3553, 0x00},
	{0x357D, 0x05},
	{0x357F, 0x05},
	{0x3581, 0x04},
	{0x3583, 0x76},
	{0x3587, 0x01},
	{0x35BB, 0x0E},
	{0x35BC, 0x0E},
	{0x35BD, 0x0E},
	{0x35BE, 0x0E},
	{0x35BF, 0x0E},
	{0x366E, 0x00},
	{0x366F, 0x00},
	{0x3670, 0x00},
	{0x3671, 0x00},
	{0x3004, 0x01},
	{0x3005, 0x01},
	{0x3006, 0x00},
	{0x3007, 0x02},
	{0x300E, 0x00},
	{0x300F, 0x00},
	{0x3037, 0x00},
	{0x3038, 0x00},
	{0x3039, 0x00},
	{0x303A, 0x00},
	{0x303B, 0x00},
	{0x30DD, 0x00},
	{0x30DE, 0x00},
	{0x30DF, 0x00},
	{0x30E0, 0x00},
	{0x30E1, 0x00},
	{0x30E2, 0x01},
	{0x30F6, 0xE0},
	{0x30F7, 0x04},
	{0x30F8, 0xDA},
	{0x30F9, 0x16},
	{0x30FA, 0x00},
	{0x3130, 0x86},
	{0x3131, 0x08},
	{0x3132, 0x7E},
	{0x3133, 0x08},
	{0x3A54, 0x18},
	{0x3A55, 0x0F},
	{0x3342, 0x0A},
	{0x3343, 0x00},
	{0x3344, 0x16},
	{0x3345, 0x00},
	{0x3528, 0x0E},
	{0x3554, 0x1F},
	{0x3555, 0x01},
	{0x3556, 0x01},
	{0x3557, 0x01},
	{0x3558, 0x01},
	{0x3559, 0x00},
	{0x355A, 0x00},
	{0x35BA, 0x0E},
	{0x366A, 0x1B},
	{0x366B, 0x1A},
	{0x366C, 0x19},
	{0x366D, 0x17},
	{0x33A6, 0x01},
	{0x306B, 0x05},
	{0x3A41, 0x08},
	{0x3134, 0x77},
	{0x3135, 0x00},
	{0x3136, 0x67},
	{0x3137, 0x00},
	{0x3138, 0x37},
	{0x3139, 0x00},
	{0x313A, 0x37},
	{0x313B, 0x00},
	{0x313C, 0x37},
	{0x313D, 0x00},
	{0x313E, 0xDF},
	{0x313F, 0x00},
	{0x3140, 0x37},
	{0x3141, 0x00},
	{0x3142, 0x2F},
	{0x3143, 0x00},
	{0x3144, 0x0F},
	{0x3145, 0x00},
	{0x3A85, 0x03},
	{0x3A86, 0x47},
	{0x3A87, 0x00},
	{0x3A43, 0x01},
	{REG_DELAY, 0x10},
	{0x303E, 0x02},
	{REG_DELAY, 0x07},
	{0x30F4, 0x00},
	{0x3018, 0xA2},
	{0x300a, 0x9c},
	{0x300b, 0x02},
	{0x300c, 0x0c},
	{0x300d, 0x00},
	{0x312e, 0x01}, //CSI_LANE_MODE
	{0x3aa2, 0x01}, //PHYSICAL_LANE_NUM
	{0x3001, 0x10},

	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * max_framerate 30fps
 * mipi_datarate per lane 720Mbps
 * 2 lane
 */
static const struct regval imx317_1932x1094_regs_2lane[] = {
	{0x3000, 0x1f},
	{0x3004, 0x02},
	{0x3005, 0x21},
	{0x3006, 0x00},
	{0x3007, 0x11},
	/* crop and scale*/
	{0x3037, 0x01},
	{0x3038, 0x00},
	{0x3039, 0x00},
	{0x303A, 0x00},
	{0x303B, 0x0F},

	{0x30E2, 0x02},
	{0x30F6, 0x76},
	{0x30F7, 0x02},
	{0x30F8, 0x0a},
	{0x30F9, 0x0f},
	{0x30FA, 0x00},
	{0x3130, 0x4e},
	{0x3131, 0x04},
	{0x3132, 0x46},
	{0x3133, 0x04},
	{0x3a54, 0x8c},
	{0x3a55, 0x07},
	{0x3344, 0x1a},
	{0x3554, 0x00},
	{REG_NULL, 0x00},
};

/*
 * Xclk 24Mhz
 * max_framerate 30fps
 * mipi_datarate per lane 720Mbps
 * 2 lane
 */
static const struct regval imx317_3864x2174_regs_2lane[] = {
	{0x3000, 0x1f},
	{0x3004, 0x01},
	{0x3005, 0x01},
	{0x3006, 0x00},
	{0x3007, 0x02},
	/* crop and scale*/
	{0x3037, 0x00},
	{0x3038, 0x00},
	{0x3039, 0x00},
	{0x303A, 0x00},
	{0x303B, 0x0F},

	{0x30E2, 0x01},
	{0x30F6, 0xE0},
	{0x30F7, 0x04},
	{0x30F8, 0xDA},
	{0x30F9, 0x16},
	{0x30FA, 0x00},
	{0x3130, 0x86},
	{0x3131, 0x08},
	{0x3132, 0x7E},
	{0x3133, 0x08},
	{0x3A54, 0x18},
	{0x3A55, 0x0F},
	{0x3344, 0x16},
	{0x3554, 0x1F},
	{0x3A43, 0x01},
	{REG_NULL, 0x00},
};

/* ---- end of the Rockchip register tables ---- */

struct imx317_mode {
	u32 width;
	u32 height;
	struct v4l2_fract max_fps;
	u32 hts_def;
	u32 vts_def;
	u32 exp_def;
	const struct regval *reg_list;
};

/*
 * The 1080p mode reads out 1932x1094 and the 4K mode 3864x2174; like the BSP
 * driver, the sensor reports the active 1920x1080 and 3840x2160 windows.
 * HBLANK and VBLANK keep the BSP meaning (sensor register units), which is
 * what the exposure formula below expects.
 */
static const struct imx317_mode supported_modes[] = {
	{
		.width = 1920,
		.height = 1080,
		.max_fps = { .numerator = 10000, .denominator = 300000 },
		.exp_def = 0x000c,
		.hts_def = 0x0276,
		.vts_def = 0x0f0a,
		.reg_list = imx317_1932x1094_regs_2lane,
	},
	{
		.width = 3840,
		.height = 2160,
		.max_fps = { .numerator = 10000, .denominator = 100000 },
		.exp_def = 0x000c,
		.hts_def = 0x04e0,
		.vts_def = 0x16da,
		.reg_list = imx317_3864x2174_regs_2lane,
	},
};

static const s64 link_freq_menu_items[] = {
	IMX317_LINK_FREQ,
};

struct imx317 {
	struct i2c_client *client;
	struct clk *xvclk;
	struct gpio_desc *power_gpio;
	struct gpio_desc *reset_gpio;
	struct gpio_desc *pwdn_gpio;
	struct regulator_bulk_data supplies[IMX317_NUM_SUPPLIES];

	struct v4l2_subdev subdev;
	struct media_pad pad;
	struct v4l2_ctrl_handler ctrl_handler;
	struct v4l2_ctrl *exposure;
	struct v4l2_ctrl *anal_gain;
	struct v4l2_ctrl *hblank;
	struct v4l2_ctrl *vblank;

	/* serialises controls and streaming; also the subdev state lock */
	struct mutex mutex;
	bool streaming;
	const struct imx317_mode *cur_mode;
};

static inline struct imx317 *to_imx317(struct v4l2_subdev *sd)
{
	return container_of(sd, struct imx317, subdev);
}

static int imx317_write_reg(struct i2c_client *client, u16 reg, u8 val)
{
	u8 buf[3] = { reg >> 8, reg & 0xff, val };

	return i2c_master_send(client, buf, 3) == 3 ? 0 : -EIO;
}

static int imx317_write_array(struct i2c_client *client,
			      const struct regval *regs)
{
	int ret = 0;
	u32 i;

	for (i = 0; !ret && regs[i].addr != REG_NULL; i++) {
		if (regs[i].addr == REG_DELAY)
			usleep_range(regs[i].val, 2 * regs[i].val);
		else
			ret = imx317_write_reg(client, regs[i].addr, regs[i].val);
	}

	return ret;
}

static int imx317_read_reg(struct i2c_client *client, u16 reg, u8 *val)
{
	__be16 addr = cpu_to_be16(reg);
	struct i2c_msg msgs[2] = {
		{ .addr = client->addr, .flags = 0, .len = 2, .buf = (u8 *)&addr },
		{ .addr = client->addr, .flags = I2C_M_RD, .len = 1, .buf = val },
	};

	return i2c_transfer(client->adapter, msgs, 2) == 2 ? 0 : -EIO;
}

static u32 imx317_read_vts(struct imx317 *imx317, int *err)
{
	u8 h = 0, m = 0, l = 0;

	*err = imx317_read_reg(imx317->client, IMX317_REG_VTS_H, &h);
	*err |= imx317_read_reg(imx317->client, IMX317_REG_VTS_M, &m);
	*err |= imx317_read_reg(imx317->client, IMX317_REG_VTS_L, &l);

	return (h << 16) | (m << 8) | l;
}

static int imx317_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct imx317 *imx317 = container_of(ctrl->handler, struct imx317,
					     ctrl_handler);
	struct i2c_client *client = imx317->client;
	u32 val, vts;
	int ret = 0;

	if (ctrl->id == V4L2_CID_VBLANK) {
		s64 max = imx317->cur_mode->height + ctrl->val - 4;

		__v4l2_ctrl_modify_range(imx317->exposure,
					 imx317->exposure->minimum, max,
					 imx317->exposure->step,
					 min_t(s64, imx317->exposure->val, max));
	}

	if (!pm_runtime_get_if_in_use(&client->dev))
		return 0;

	switch (ctrl->id) {
	case V4L2_CID_EXPOSURE:
		/* the sensor takes the shutter start line, counted from the frame end */
		vts = imx317_read_vts(imx317, &ret);
		if (ret)
			break;
		val = vts + 1 - ctrl->val;
		ret = imx317_write_reg(client, IMX317_REG_EXPOSURE_H, (val >> 8) & 0xff);
		ret |= imx317_write_reg(client, IMX317_REG_EXPOSURE_L, val & 0xff);
		break;
	case V4L2_CID_ANALOGUE_GAIN:
		val = 2048 - (2048 * IMX317_GAIN_MIN) /
		      clamp_t(u32, ctrl->val, IMX317_GAIN_MIN, IMX317_GAIN_MAX);
		ret = imx317_write_reg(client, IMX317_REG_GAIN_H,
				       (val >> IMX317_GAIN_H_SHIFT) & IMX317_GAIN_H_MASK);
		ret |= imx317_write_reg(client, IMX317_REG_GAIN_L,
					val & IMX317_GAIN_L_MASK);
		break;
	case V4L2_CID_VBLANK:
		val = ctrl->val + imx317->cur_mode->height;
		ret = imx317_write_reg(client, IMX317_REG_VTS_H, (val >> 16) & 0x0f);
		ret |= imx317_write_reg(client, IMX317_REG_VTS_M, (val >> 8) & 0xff);
		ret |= imx317_write_reg(client, IMX317_REG_VTS_L, val & 0xff);
		break;
	default:
		ret = -EINVAL;
		break;
	}

	pm_runtime_put(&client->dev);

	return ret;
}

static const struct v4l2_ctrl_ops imx317_ctrl_ops = {
	.s_ctrl = imx317_set_ctrl,
};

static void imx317_update_blanking(struct imx317 *imx317)
{
	const struct imx317_mode *mode = imx317->cur_mode;
	s64 vblank_def = mode->vts_def - mode->height;

	__v4l2_ctrl_modify_range(imx317->hblank, mode->hts_def, mode->hts_def,
				 1, mode->hts_def);
	__v4l2_ctrl_modify_range(imx317->vblank, vblank_def,
				 IMX317_VTS_MAX - mode->height, 1, vblank_def);
	__v4l2_ctrl_s_ctrl(imx317->vblank, vblank_def);
}

static void imx317_fill_fmt(const struct imx317_mode *mode,
			    struct v4l2_mbus_framefmt *fmt)
{
	fmt->width = mode->width;
	fmt->height = mode->height;
	fmt->code = MEDIA_BUS_FMT_SRGGB10_1X10;
	fmt->field = V4L2_FIELD_NONE;
	fmt->colorspace = V4L2_COLORSPACE_RAW;
	fmt->ycbcr_enc = V4L2_YCBCR_ENC_601;
	fmt->quantization = V4L2_QUANTIZATION_FULL_RANGE;
	fmt->xfer_func = V4L2_XFER_FUNC_NONE;
}

static int imx317_enum_mbus_code(struct v4l2_subdev *sd,
				 struct v4l2_subdev_state *state,
				 struct v4l2_subdev_mbus_code_enum *code)
{
	if (code->index)
		return -EINVAL;
	code->code = MEDIA_BUS_FMT_SRGGB10_1X10;

	return 0;
}

static int imx317_enum_frame_size(struct v4l2_subdev *sd,
				  struct v4l2_subdev_state *state,
				  struct v4l2_subdev_frame_size_enum *fse)
{
	if (fse->index >= ARRAY_SIZE(supported_modes) ||
	    fse->code != MEDIA_BUS_FMT_SRGGB10_1X10)
		return -EINVAL;

	fse->min_width = supported_modes[fse->index].width;
	fse->max_width = fse->min_width;
	fse->min_height = supported_modes[fse->index].height;
	fse->max_height = fse->min_height;

	return 0;
}

static int imx317_set_fmt(struct v4l2_subdev *sd,
			  struct v4l2_subdev_state *state,
			  struct v4l2_subdev_format *fmt)
{
	struct imx317 *imx317 = to_imx317(sd);
	const struct imx317_mode *mode;

	mode = v4l2_find_nearest_size(supported_modes, ARRAY_SIZE(supported_modes),
				      width, height, fmt->format.width,
				      fmt->format.height);
	imx317_fill_fmt(mode, &fmt->format);
	*v4l2_subdev_state_get_format(state, 0) = fmt->format;

	if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
		if (imx317->streaming)
			return -EBUSY;
		imx317->cur_mode = mode;
		imx317_update_blanking(imx317);
	}

	return 0;
}

static int imx317_get_frame_interval(struct v4l2_subdev *sd,
				     struct v4l2_subdev_state *state,
				     struct v4l2_subdev_frame_interval *fi)
{
	struct imx317 *imx317 = to_imx317(sd);

	if (fi->which != V4L2_SUBDEV_FORMAT_ACTIVE)
		return -EINVAL;
	fi->interval = imx317->cur_mode->max_fps;

	return 0;
}

static int imx317_start_stream(struct imx317 *imx317)
{
	struct i2c_client *client = imx317->client;
	int ret;

	ret = imx317_write_array(client, imx317_global_regs_2lane);
	if (!ret)
		ret = imx317_write_array(client, imx317->cur_mode->reg_list);
	if (!ret)
		ret = __v4l2_ctrl_handler_setup(&imx317->ctrl_handler);
	if (!ret)
		ret = imx317_write_reg(client, IMX317_REG_CTRL_MODE,
				       IMX317_MODE_STREAMING);

	return ret;
}

static int imx317_s_stream(struct v4l2_subdev *sd, int on)
{
	struct imx317 *imx317 = to_imx317(sd);
	struct device *dev = &imx317->client->dev;
	struct v4l2_subdev_state *state;
	int ret = 0;

	state = v4l2_subdev_lock_and_get_active_state(sd);

	if (!!on == imx317->streaming)
		goto unlock;

	if (on) {
		ret = pm_runtime_resume_and_get(dev);
		if (ret < 0)
			goto unlock;
		ret = imx317_start_stream(imx317);
		if (ret) {
			dev_err(dev, "failed to start streaming: %d\n", ret);
			pm_runtime_put(dev);
			goto unlock;
		}
	} else {
		imx317_write_reg(imx317->client, IMX317_REG_CTRL_MODE,
				 IMX317_MODE_SW_STANDBY);
		pm_runtime_put(dev);
	}
	imx317->streaming = !!on;

unlock:
	v4l2_subdev_unlock_state(state);

	return ret;
}

static int imx317_init_state(struct v4l2_subdev *sd,
			     struct v4l2_subdev_state *state)
{
	imx317_fill_fmt(&supported_modes[0], v4l2_subdev_state_get_format(state, 0));

	return 0;
}

static const struct v4l2_subdev_video_ops imx317_video_ops = {
	.s_stream = imx317_s_stream,
};

static const struct v4l2_subdev_pad_ops imx317_pad_ops = {
	.enum_mbus_code = imx317_enum_mbus_code,
	.enum_frame_size = imx317_enum_frame_size,
	.get_fmt = v4l2_subdev_get_fmt,
	.set_fmt = imx317_set_fmt,
	.get_frame_interval = imx317_get_frame_interval,
};

static const struct v4l2_subdev_ops imx317_subdev_ops = {
	.video = &imx317_video_ops,
	.pad = &imx317_pad_ops,
};

static const struct v4l2_subdev_internal_ops imx317_internal_ops = {
	.init_state = imx317_init_state,
};

static int imx317_power_on(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct imx317 *imx317 = to_imx317(sd);
	int ret;

	gpiod_set_value_cansleep(imx317->power_gpio, 1);
	/* the HELLO's camera board regulators need time to settle after power enable */
	usleep_range(20000, 25000);

	ret = clk_prepare_enable(imx317->xvclk);
	if (ret) {
		dev_err(dev, "failed to enable xvclk\n");
		goto err_power;
	}

	gpiod_set_value_cansleep(imx317->reset_gpio, 1);

	ret = regulator_bulk_enable(IMX317_NUM_SUPPLIES, imx317->supplies);
	if (ret) {
		dev_err(dev, "failed to enable regulators\n");
		goto err_clk;
	}

	gpiod_set_value_cansleep(imx317->reset_gpio, 0);
	usleep_range(500, 1000);
	gpiod_set_value_cansleep(imx317->pwdn_gpio, 0);

	/* at least 8192 xvclk cycles (342 us) before the first I2C transaction */
	usleep_range(10000, 12000);

	return 0;

err_clk:
	clk_disable_unprepare(imx317->xvclk);
err_power:
	gpiod_set_value_cansleep(imx317->power_gpio, 0);
	return ret;
}

static int imx317_power_off(struct device *dev)
{
	struct v4l2_subdev *sd = dev_get_drvdata(dev);
	struct imx317 *imx317 = to_imx317(sd);

	gpiod_set_value_cansleep(imx317->pwdn_gpio, 1);
	clk_disable_unprepare(imx317->xvclk);
	gpiod_set_value_cansleep(imx317->reset_gpio, 1);
	regulator_bulk_disable(IMX317_NUM_SUPPLIES, imx317->supplies);
	gpiod_set_value_cansleep(imx317->power_gpio, 0);

	return 0;
}

static int imx317_init_controls(struct imx317 *imx317)
{
	const struct imx317_mode *mode = imx317->cur_mode;
	struct v4l2_ctrl_handler *handler = &imx317->ctrl_handler;
	struct v4l2_fwnode_device_properties props;
	struct v4l2_ctrl *ctrl;
	s64 vblank_def = mode->vts_def - mode->height;
	int ret;

	ret = v4l2_ctrl_handler_init(handler, 9);
	if (ret)
		return ret;
	handler->lock = &imx317->mutex;

	ctrl = v4l2_ctrl_new_int_menu(handler, NULL, V4L2_CID_LINK_FREQ, 0, 0,
				      link_freq_menu_items);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	v4l2_ctrl_new_std(handler, NULL, V4L2_CID_PIXEL_RATE, IMX317_PIXEL_RATE,
			  IMX317_PIXEL_RATE, 1, IMX317_PIXEL_RATE);

	imx317->hblank = v4l2_ctrl_new_std(handler, NULL, V4L2_CID_HBLANK,
					   mode->hts_def, mode->hts_def, 1,
					   mode->hts_def);
	if (imx317->hblank)
		imx317->hblank->flags |= V4L2_CTRL_FLAG_READ_ONLY;

	imx317->vblank = v4l2_ctrl_new_std(handler, &imx317_ctrl_ops,
					   V4L2_CID_VBLANK, vblank_def,
					   IMX317_VTS_MAX - mode->height, 1,
					   vblank_def);

	imx317->exposure = v4l2_ctrl_new_std(handler, &imx317_ctrl_ops,
					     V4L2_CID_EXPOSURE, IMX317_EXPOSURE_MIN,
					     mode->vts_def - 4, IMX317_EXPOSURE_STEP,
					     mode->vts_def / 2);

	imx317->anal_gain = v4l2_ctrl_new_std(handler, &imx317_ctrl_ops,
					      V4L2_CID_ANALOGUE_GAIN,
					      IMX317_GAIN_MIN, IMX317_GAIN_MAX,
					      IMX317_GAIN_STEP, IMX317_GAIN_DEFAULT);

	ret = v4l2_fwnode_device_parse(&imx317->client->dev, &props);
	if (!ret)
		v4l2_ctrl_new_fwnode_properties(handler, &imx317_ctrl_ops, &props);

	if (handler->error) {
		ret = handler->error;
		v4l2_ctrl_handler_free(handler);
		return ret;
	}

	imx317->subdev.ctrl_handler = handler;

	return 0;
}

static int imx317_check_endpoint(struct device *dev)
{
	struct v4l2_fwnode_endpoint ep = { .bus_type = V4L2_MBUS_CSI2_DPHY };
	struct fwnode_handle *fwnode;
	unsigned int i;
	int ret;

	fwnode = fwnode_graph_get_next_endpoint(dev_fwnode(dev), NULL);
	if (!fwnode)
		return dev_err_probe(dev, -EINVAL, "no endpoint\n");

	ret = v4l2_fwnode_endpoint_alloc_parse(fwnode, &ep);
	fwnode_handle_put(fwnode);
	if (ret)
		return dev_err_probe(dev, ret, "cannot parse the endpoint\n");

	if (ep.bus.mipi_csi2.num_data_lanes != IMX317_LANES) {
		ret = dev_err_probe(dev, -EINVAL, "only %d data lanes are supported\n",
				    IMX317_LANES);
		goto out;
	}

	for (i = 0; i < ep.nr_of_link_frequencies; i++)
		if (ep.link_frequencies[i] == IMX317_LINK_FREQ)
			break;
	if (ep.nr_of_link_frequencies && i == ep.nr_of_link_frequencies)
		ret = dev_err_probe(dev, -EINVAL, "link frequency %llu not listed\n",
				    IMX317_LINK_FREQ);
out:
	v4l2_fwnode_endpoint_free(&ep);
	return ret;
}

/*
 * The sensor's I2C and clock pins are in an I/O voltage domain that comes out of reset in 3.3 V
 * mode. On the HELLO it is a 1.8 V domain, and the sensor does not answer until the Rockchip
 * io-domain driver has switched the mode (which it does when it binds). Nothing orders that driver
 * before this one, so wait for it when the board names it with "io-domains".
 */
static int imx317_wait_io_domains(struct device *dev)
{
	struct platform_device *iod;
	struct device_node *np;
	bool bound;

	np = of_parse_phandle(dev->of_node, "io-domains", 0);
	if (!np)
		return 0;
	iod = of_find_device_by_node(np);
	of_node_put(np);
	if (!iod)
		return dev_err_probe(dev, -EPROBE_DEFER, "I/O voltage domains not created yet\n");
	bound = device_is_bound(&iod->dev);
	put_device(&iod->dev);
	if (!bound)
		return dev_err_probe(dev, -EPROBE_DEFER, "waiting for the I/O voltage domains\n");
	return 0;
}

static int imx317_probe(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct pinctrl *pinctrl;
	struct imx317 *imx317;
	struct v4l2_subdev *sd;
	unsigned int i;
	u8 id;
	int ret;

	ret = imx317_wait_io_domains(dev);
	if (ret)
		return ret;

	imx317 = devm_kzalloc(dev, sizeof(*imx317), GFP_KERNEL);
	if (!imx317)
		return -ENOMEM;
	imx317->client = client;
	imx317->cur_mode = &supported_modes[0];

	ret = imx317_check_endpoint(dev);
	if (ret)
		return ret;

	imx317->xvclk = devm_clk_get(dev, "xvclk");
	if (IS_ERR(imx317->xvclk))
		return dev_err_probe(dev, PTR_ERR(imx317->xvclk), "no xvclk\n");
	ret = clk_set_rate(imx317->xvclk, IMX317_XVCLK_FREQ);
	if (ret || clk_get_rate(imx317->xvclk) != IMX317_XVCLK_FREQ)
		dev_warn(dev, "xvclk is not 24 MHz; the modes assume it is\n");

	imx317->power_gpio = devm_gpiod_get_optional(dev, "power", GPIOD_OUT_LOW);
	if (IS_ERR(imx317->power_gpio))
		return PTR_ERR(imx317->power_gpio);
	imx317->reset_gpio = devm_gpiod_get_optional(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(imx317->reset_gpio))
		return PTR_ERR(imx317->reset_gpio);
	imx317->pwdn_gpio = devm_gpiod_get_optional(dev, "pwdn", GPIOD_OUT_HIGH);
	if (IS_ERR(imx317->pwdn_gpio))
		return PTR_ERR(imx317->pwdn_gpio);

	/* the clock output pin, if the board describes it */
	pinctrl = devm_pinctrl_get_select_default(dev);
	if (IS_ERR(pinctrl) && PTR_ERR(pinctrl) != -ENODEV)
		return PTR_ERR(pinctrl);

	for (i = 0; i < IMX317_NUM_SUPPLIES; i++)
		imx317->supplies[i].supply = imx317_supply_names[i];
	ret = devm_regulator_bulk_get(dev, IMX317_NUM_SUPPLIES, imx317->supplies);
	if (ret)
		return dev_err_probe(dev, ret, "cannot get supplies\n");

	mutex_init(&imx317->mutex);

	sd = &imx317->subdev;
	v4l2_i2c_subdev_init(sd, client, &imx317_subdev_ops);
	sd->internal_ops = &imx317_internal_ops;
	sd->flags |= V4L2_SUBDEV_FL_HAS_DEVNODE;
	sd->entity.function = MEDIA_ENT_F_CAM_SENSOR;

	ret = imx317_init_controls(imx317);
	if (ret)
		goto err_mutex;

	/*
	 * The sensor sometimes does not answer right after a warm restart. Power it off fully and
	 * try again a few times before giving up.
	 */
	for (i = 0; i < 3; i++) {
		ret = imx317_power_on(dev);
		if (ret)
			goto err_ctrls;
		ret = imx317_read_reg(client, IMX317_REG_CHIP_ID, &id);
		if (!ret)
			break;
		imx317_power_off(dev);
		msleep(100);
	}
	if (ret) {
		dev_err_probe(dev, ret, "no answer from the sensor at 0x%02x\n",
			      client->addr);
		goto err_ctrls;
	}
	dev_info(dev, "IMX317 answered (register 0x0000 = 0x%02x, attempt %u)\n", id, i + 1);

	imx317->pad.flags = MEDIA_PAD_FL_SOURCE;
	ret = media_entity_pads_init(&sd->entity, 1, &imx317->pad);
	if (ret)
		goto err_power;

	sd->state_lock = &imx317->mutex;
	ret = v4l2_subdev_init_finalize(sd);
	if (ret)
		goto err_entity;

	pm_runtime_set_active(dev);
	pm_runtime_enable(dev);

	ret = v4l2_async_register_subdev_sensor(sd);
	if (ret) {
		dev_err(dev, "failed to register the subdevice: %d\n", ret);
		goto err_pm;
	}

	pm_runtime_idle(dev);

	return 0;

err_pm:
	pm_runtime_disable(dev);
	pm_runtime_set_suspended(dev);
	v4l2_subdev_cleanup(sd);
err_entity:
	media_entity_cleanup(&sd->entity);
err_power:
	imx317_power_off(dev);
err_ctrls:
	v4l2_ctrl_handler_free(&imx317->ctrl_handler);
err_mutex:
	mutex_destroy(&imx317->mutex);

	return ret;
}

static void imx317_remove(struct i2c_client *client)
{
	struct v4l2_subdev *sd = i2c_get_clientdata(client);
	struct imx317 *imx317 = to_imx317(sd);

	v4l2_async_unregister_subdev(sd);
	v4l2_subdev_cleanup(sd);
	media_entity_cleanup(&sd->entity);
	v4l2_ctrl_handler_free(&imx317->ctrl_handler);

	pm_runtime_disable(&client->dev);
	if (!pm_runtime_status_suspended(&client->dev))
		imx317_power_off(&client->dev);
	pm_runtime_set_suspended(&client->dev);
	mutex_destroy(&imx317->mutex);
}

static DEFINE_RUNTIME_DEV_PM_OPS(imx317_pm_ops, imx317_power_off,
				 imx317_power_on, NULL);

static const struct of_device_id imx317_of_match[] = {
	{ .compatible = "sony,imx317" },
	{}
};
MODULE_DEVICE_TABLE(of, imx317_of_match);

static struct i2c_driver imx317_i2c_driver = {
	.driver = {
		.name = "imx317",
		.pm = pm_ptr(&imx317_pm_ops),
		.of_match_table = imx317_of_match,
	},
	.probe = imx317_probe,
	.remove = imx317_remove,
};
module_i2c_driver(imx317_i2c_driver);

MODULE_DESCRIPTION("Sony IMX317 image sensor driver");
MODULE_LICENSE("GPL");
