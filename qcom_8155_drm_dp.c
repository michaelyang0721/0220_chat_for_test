// SPDX-License-Identifier: GPL-2.0
/*
 * qcom_8155_drm_dp.c - Qualcomm SA8155/SM8155 Android DRM DisplayPort driver (skeleton)
 *
 * This is a reference-oriented DRM bridge style DP driver skeleton for
 * Qualcomm 8155-class SoCs in single-Android deployments.
 *
 * It focuses on:
 *  - platform probe/remove and runtime PM
 *  - DRM bridge registration
 *  - HPD IRQ threading and link-state updates
 *  - AUX transfer callback skeleton
 *  - clear extension points for PHY/clocks/link training/audio/HDCP
 */

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/reset.h>

#include <drm/display/drm_dp_helper.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_bridge.h>
#include <drm/drm_connector.h>
#include <drm/drm_drv.h>
#include <drm/drm_edid.h>
#include <drm/drm_modes.h>

#define DRIVER_NAME "qcom-8155-drm-dp"

struct q8155_dp {
	struct device *dev;
	void __iomem *mmio;
	int irq_hpd;

	struct mutex lock;
	bool powered;
	bool hpd;

	struct clk_bulk_data *clks;
	int num_clks;
	struct reset_control *rst;

	struct drm_bridge bridge;
	struct drm_dp_aux aux;
	struct drm_bridge *next_bridge;

	u8 dpcd[DP_RECEIVER_CAP_SIZE];
};

static inline struct q8155_dp *bridge_to_q8155_dp(struct drm_bridge *bridge)
{
	return container_of(bridge, struct q8155_dp, bridge);
}

static inline struct q8155_dp *aux_to_q8155_dp(struct drm_dp_aux *aux)
{
	return container_of(aux, struct q8155_dp, aux);
}

static int q8155_dp_power_on(struct q8155_dp *dp)
{
	int ret;

	if (dp->powered)
		return 0;

	ret = clk_bulk_prepare_enable(dp->num_clks, dp->clks);
	if (ret)
		return ret;

	ret = reset_control_deassert(dp->rst);
	if (ret) {
		clk_bulk_disable_unprepare(dp->num_clks, dp->clks);
		return ret;
	}

	/* TODO: program DP controller/PHY registers here. */
	dp->powered = true;
	return 0;
}

static void q8155_dp_power_off(struct q8155_dp *dp)
{
	if (!dp->powered)
		return;

	/* TODO: stop streams, disable lanes, gate controller clocks. */
	reset_control_assert(dp->rst);
	clk_bulk_disable_unprepare(dp->num_clks, dp->clks);
	dp->powered = false;
}

static ssize_t q8155_dp_aux_transfer(struct drm_dp_aux *aux,
				     struct drm_dp_aux_msg *msg)
{
	struct q8155_dp *dp = aux_to_q8155_dp(aux);
	ssize_t ret;

	mutex_lock(&dp->lock);
	if (!dp->powered) {
		ret = -EIO;
		goto out_unlock;
	}

	/*
	 * TODO:
	 *  - map msg->request to controller HW transaction type
	 *  - poll completion
	 *  - fill msg->reply and msg->buffer
	 */
	ret = -EOPNOTSUPP;

out_unlock:
	mutex_unlock(&dp->lock);
	return ret;
}

static enum drm_connector_status
q8155_dp_bridge_detect(struct drm_bridge *bridge)
{
	struct q8155_dp *dp = bridge_to_q8155_dp(bridge);
	enum drm_connector_status status;

	mutex_lock(&dp->lock);
	status = dp->hpd ? connector_status_connected :
			     connector_status_disconnected;
	mutex_unlock(&dp->lock);

	return status;
}

static int q8155_dp_bridge_attach(struct drm_bridge *bridge,
				  enum drm_bridge_attach_flags flags)
{
	struct q8155_dp *dp = bridge_to_q8155_dp(bridge);
	int ret;

	if (!(flags & DRM_BRIDGE_ATTACH_NO_CONNECTOR))
		return -EINVAL;

	ret = drm_bridge_attach(bridge->encoder, dp->next_bridge, bridge,
				flags);
	if (ret)
		dev_err(dp->dev, "failed to attach next bridge: %d\n", ret);

	return ret;
}

static void q8155_dp_bridge_atomic_enable(struct drm_bridge *bridge,
					  struct drm_bridge_state *old_bridge_state)
{
	struct q8155_dp *dp = bridge_to_q8155_dp(bridge);
	int ret;

	mutex_lock(&dp->lock);
	ret = q8155_dp_power_on(dp);
	if (ret)
		dev_err(dp->dev, "power on failed: %d\n", ret);
	else
		/* TODO: run link training, configure main stream attributes */;
	mutex_unlock(&dp->lock);
}

static void q8155_dp_bridge_atomic_disable(struct drm_bridge *bridge,
					   struct drm_bridge_state *old_bridge_state)
{
	struct q8155_dp *dp = bridge_to_q8155_dp(bridge);

	mutex_lock(&dp->lock);
	q8155_dp_power_off(dp);
	mutex_unlock(&dp->lock);
}

static const struct drm_bridge_funcs q8155_dp_bridge_funcs = {
	.attach = q8155_dp_bridge_attach,
	.detect = q8155_dp_bridge_detect,
	.atomic_enable = q8155_dp_bridge_atomic_enable,
	.atomic_disable = q8155_dp_bridge_atomic_disable,
};

static irqreturn_t q8155_dp_hpd_irq_thread(int irq, void *data)
{
	struct q8155_dp *dp = data;
	bool hpd_now;

	/* TODO: read HPD status bit from controller register. */
	hpd_now = true;

	mutex_lock(&dp->lock);
	if (dp->hpd != hpd_now) {
		dp->hpd = hpd_now;
		if (dp->bridge.dev)
			drm_bridge_hpd_notify(&dp->bridge, hpd_now ?
				connector_status_connected :
				connector_status_disconnected);
	}
	mutex_unlock(&dp->lock);

	return IRQ_HANDLED;
}

static int q8155_dp_bind(struct device *dev, struct device *master, void *data)
{
	struct q8155_dp *dp = dev_get_drvdata(dev);
	int ret;

	dp->aux.name = "q8155-dp-aux";
	dp->aux.dev = dev;
	dp->aux.transfer = q8155_dp_aux_transfer;

	ret = drm_dp_aux_register(&dp->aux);
	if (ret)
		return ret;

	dp->bridge.funcs = &q8155_dp_bridge_funcs;
	dp->bridge.of_node = dev->of_node;
	dp->bridge.ops = DRM_BRIDGE_OP_DETECT;
	dp->bridge.type = DRM_MODE_CONNECTOR_DisplayPort;
	dp->bridge.interlace_allowed = true;
	dp->bridge.ycbcr_420_allowed = true;

	ret = drm_bridge_add(&dp->bridge);
	if (ret) {
		drm_dp_aux_unregister(&dp->aux);
		return ret;
	}

	dev_info(dev, "Qualcomm 8155 DP bridge bound\n");
	return 0;
}

static void q8155_dp_unbind(struct device *dev, struct device *master, void *data)
{
	struct q8155_dp *dp = dev_get_drvdata(dev);

	drm_bridge_remove(&dp->bridge);
	drm_dp_aux_unregister(&dp->aux);
}

static const struct component_ops q8155_dp_component_ops = {
	.bind = q8155_dp_bind,
	.unbind = q8155_dp_unbind,
};

static int q8155_dp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct q8155_dp *dp;
	int ret;

	dp = devm_kzalloc(dev, sizeof(*dp), GFP_KERNEL);
	if (!dp)
		return -ENOMEM;

	dp->dev = dev;
	mutex_init(&dp->lock);

	dp->mmio = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(dp->mmio))
		return PTR_ERR(dp->mmio);

	dp->rst = devm_reset_control_get_exclusive(dev, NULL);
	if (IS_ERR(dp->rst))
		return dev_err_probe(dev, PTR_ERR(dp->rst), "failed to get reset\n");

	dp->num_clks = devm_clk_bulk_get_all(dev, &dp->clks);
	if (dp->num_clks < 0)
		return dev_err_probe(dev, dp->num_clks, "failed to get clocks\n");

	dp->irq_hpd = platform_get_irq_byname_optional(pdev, "hpd");
	if (dp->irq_hpd > 0) {
		ret = devm_request_threaded_irq(dev, dp->irq_hpd, NULL,
						q8155_dp_hpd_irq_thread,
						IRQF_ONESHOT | IRQF_TRIGGER_RISING |
						IRQF_TRIGGER_FALLING,
						"q8155-dp-hpd", dp);
		if (ret)
			return dev_err_probe(dev, ret, "failed to request HPD irq\n");
	}

	platform_set_drvdata(pdev, dp);

	pm_runtime_enable(dev);
	ret = component_add(dev, &q8155_dp_component_ops);
	if (ret) {
		pm_runtime_disable(dev);
		return ret;
	}

	return 0;
}

static int q8155_dp_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct q8155_dp *dp = platform_get_drvdata(pdev);

	component_del(dev, &q8155_dp_component_ops);

	mutex_lock(&dp->lock);
	q8155_dp_power_off(dp);
	mutex_unlock(&dp->lock);

	pm_runtime_disable(dev);
	return 0;
}

static int __maybe_unused q8155_dp_runtime_suspend(struct device *dev)
{
	struct q8155_dp *dp = dev_get_drvdata(dev);

	mutex_lock(&dp->lock);
	q8155_dp_power_off(dp);
	mutex_unlock(&dp->lock);

	return 0;
}

static int __maybe_unused q8155_dp_runtime_resume(struct device *dev)
{
	struct q8155_dp *dp = dev_get_drvdata(dev);
	int ret;

	mutex_lock(&dp->lock);
	ret = q8155_dp_power_on(dp);
	mutex_unlock(&dp->lock);

	return ret;
}

static const struct dev_pm_ops q8155_dp_pm_ops = {
	SET_RUNTIME_PM_OPS(q8155_dp_runtime_suspend,
			   q8155_dp_runtime_resume,
			   NULL)
};

static const struct of_device_id q8155_dp_of_match[] = {
	{ .compatible = "qcom,sa8155-dp" },
	{ .compatible = "qcom,sm8150-dp" },
	{}
};
MODULE_DEVICE_TABLE(of, q8155_dp_of_match);

static struct platform_driver q8155_dp_platform_driver = {
	.probe = q8155_dp_probe,
	.remove = q8155_dp_remove,
	.driver = {
		.name = DRIVER_NAME,
		.of_match_table = q8155_dp_of_match,
		.pm = &q8155_dp_pm_ops,
	},
};
module_platform_driver(q8155_dp_platform_driver);

MODULE_DESCRIPTION("Qualcomm 8155 DRM DP bridge driver skeleton");
MODULE_LICENSE("GPL");
