// SPDX-License-Identifier: GPL-2.0
/*
 * Sensor fwnode graph bridge for Acer Switch 3 (Apollo Lake, IPU4).
 *
 * The firmware describes the two GalaxyCore sensors as ACPI I2C devices
 * (GCSN2355 / GCSN5005) with an SSDB method, but no fwnode graph linking
 * them to the IPU4 CSI-2 ports.  Create that graph with software nodes so
 * ipu6_isys can find the sensors and the sensor drivers can parse their
 * endpoints.
 */

#include <linux/acpi.h>
#include <acpi/acpi_bus.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/pci.h>
#include <linux/property.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <media/v4l2-fwnode.h>

#include "ambu-ipu-bridge.h"
#include "ipu4-compat.h"

static struct ipu_bridge *static_bridge;

struct acer_sensor_config {
	const char *hid;
	u8 port;
	u8 lanes;
	u64 link_freq;
	u32 clock_freq;
};

static const struct acer_sensor_config acer_sensor_configs[] = {
	{
		.hid = "GCSN2355",
		/*
		 * SSDB link is 6; the old Intel IPU4 ACPI glue maps combo
		 * ports >= 6 to port - 2.
		 *
		 * The board SSDB advertises 2 lanes, but the GC2355 on this
		 * Acer only works as a single-lane sensor (the reference
		 * GC2355 configuration is 1 lane @ 420 MHz).  With 2 lanes
		 * the sensor signals SOF and then stalls the CSI-2 receiver
		 * with FIFO/DPHY sync errors.
		 */
		.port = 4,
		.lanes = 1,
		.link_freq = 420000000,
		.clock_freq = 24000000,
	},
	{
		.hid = "GCSN5005",
		.port = 0,
		.lanes = 2,
		.link_freq = 432000000,
		.clock_freq = 24000000,
	},
};

static const struct ipu_property_names prop_names = {
	.clock_frequency = "clock-frequency",
	.bus_type = "bus-type",
	.data_lanes = "data-lanes",
	.remote_endpoint = "remote-endpoint",
	.link_frequencies = "link-frequencies",
};

static void ipu_bridge_create_fwnode_properties(struct ipu_sensor *sensor,
						struct ipu_bridge *bridge,
						u64 link_freq,
						u32 clock_freq)
{
	sensor->prop_names = prop_names;

	sensor->local_ref[0] =
		SOFTWARE_NODE_REFERENCE(&sensor->swnodes[SWNODE_IPU_ENDPOINT]);

	sensor->remote_ref[0] =
		SOFTWARE_NODE_REFERENCE(&sensor->swnodes[SWNODE_SENSOR_ENDPOINT]);

	sensor->dev_properties[0] =
		PROPERTY_ENTRY_U32(sensor->prop_names.clock_frequency,
				   clock_freq);

	sensor->ep_properties[0] =
		PROPERTY_ENTRY_U32(sensor->prop_names.bus_type,
				   V4L2_FWNODE_BUS_TYPE_CSI2_DPHY);
	sensor->ep_properties[1] =
		PROPERTY_ENTRY_U32_ARRAY_LEN(sensor->prop_names.data_lanes,
					     bridge->data_lanes,
					     sensor->lanes);
	sensor->ep_properties[2] =
		PROPERTY_ENTRY_REF_ARRAY(sensor->prop_names.remote_endpoint,
					 sensor->local_ref);
	sensor->ep_properties[3] =
		PROPERTY_ENTRY_U64_ARRAY_LEN(sensor->prop_names.link_frequencies,
					     &sensor->link_freq, 1);

	sensor->ipu_properties[0] =
		PROPERTY_ENTRY_U32_ARRAY_LEN(sensor->prop_names.data_lanes,
					     bridge->data_lanes,
					     sensor->lanes);
	sensor->ipu_properties[1] =
		PROPERTY_ENTRY_REF_ARRAY(sensor->prop_names.remote_endpoint,
					 sensor->remote_ref);

	sensor->link_freq = link_freq;
}

static void ipu_bridge_init_swnode_names(struct ipu_sensor *sensor)
{
	snprintf(sensor->node_names.remote_port,
		 sizeof(sensor->node_names.remote_port),
		 SWNODE_GRAPH_PORT_NAME_FMT, sensor->link);
	snprintf(sensor->node_names.port,
		 sizeof(sensor->node_names.port),
		 SWNODE_GRAPH_PORT_NAME_FMT, 0);
	snprintf(sensor->node_names.endpoint,
		 sizeof(sensor->node_names.endpoint),
		 SWNODE_GRAPH_ENDPOINT_NAME_FMT, 0);
}

static void ipu_bridge_init_swnode_group(struct ipu_sensor *sensor)
{
	struct software_node *nodes = sensor->swnodes;

	sensor->group[SWNODE_SENSOR_HID] = &nodes[SWNODE_SENSOR_HID];
	sensor->group[SWNODE_SENSOR_PORT] = &nodes[SWNODE_SENSOR_PORT];
	sensor->group[SWNODE_SENSOR_ENDPOINT] =
		&nodes[SWNODE_SENSOR_ENDPOINT];
	sensor->group[SWNODE_IPU_PORT] = &nodes[SWNODE_IPU_PORT];
	sensor->group[SWNODE_IPU_ENDPOINT] = &nodes[SWNODE_IPU_ENDPOINT];
}

static void ipu_bridge_create_connection_swnodes(struct ipu_bridge *bridge,
						 struct ipu_sensor *sensor)
{
	struct software_node *nodes = sensor->swnodes;

	ipu_bridge_init_swnode_names(sensor);

	nodes[SWNODE_SENSOR_HID] = NODE_SENSOR(sensor->name,
					       sensor->dev_properties);
	nodes[SWNODE_SENSOR_PORT] = NODE_PORT(sensor->node_names.port,
					      &nodes[SWNODE_SENSOR_HID]);
	nodes[SWNODE_SENSOR_ENDPOINT] =
		NODE_ENDPOINT(sensor->node_names.endpoint,
			      &nodes[SWNODE_SENSOR_PORT],
			      sensor->ep_properties);
	nodes[SWNODE_IPU_PORT] = NODE_PORT(sensor->node_names.remote_port,
					   &bridge->ipu_hid_node);
	nodes[SWNODE_IPU_ENDPOINT] = NODE_ENDPOINT(sensor->node_names.endpoint,
						   &nodes[SWNODE_IPU_PORT],
						   sensor->ipu_properties);

	ipu_bridge_init_swnode_group(sensor);
}

static void ipu_bridge_unregister_sensors(struct ipu_bridge *bridge)
{
	struct ipu_sensor *sensor;
	unsigned int i;

	for (i = 0; i < bridge->n_sensors; i++) {
		sensor = &bridge->sensors[i];
		if (sensor->adev) {
			struct fwnode_handle *primary =
				acpi_fwnode_handle(sensor->adev);

			if (primary->secondary ==
			    software_node_fwnode(&sensor->swnodes[SWNODE_SENSOR_HID]))
				primary->secondary = NULL;
			acpi_dev_put(sensor->adev);
			sensor->adev = NULL;
		}
		software_node_unregister_node_group(sensor->group);
	}
}

static int ipu_bridge_setup_sensor(const struct acer_sensor_config *cfg,
				   struct ipu_bridge *bridge,
				   struct device *dev)
{
	struct acpi_device *adev;
	struct ipu_sensor *sensor;
	struct fwnode_handle *fwnode, *primary;
	u64 link_freq;
	int ret;

	if (bridge->n_sensors >= IPU_MAX_PORTS) {
		dev_err(dev, "Exceeded available IPU ports\n");
		return -EINVAL;
	}

	adev = acpi_dev_get_first_match_dev(cfg->hid, NULL, -1);
	if (!adev)
		return 0;

	link_freq = cfg->link_freq;

	sensor = &bridge->sensors[bridge->n_sensors];
	sensor->lanes = cfg->lanes;
	sensor->link = cfg->port;
	snprintf(sensor->name, sizeof(sensor->name), "%s-%u",
		 cfg->hid, sensor->link);

	ipu_bridge_create_fwnode_properties(sensor, bridge, link_freq,
					    cfg->clock_freq);
	ipu_bridge_create_connection_swnodes(bridge, sensor);

	ret = software_node_register_node_group(sensor->group);
	if (ret) {
		acpi_dev_put(adev);
		return ret;
	}

	fwnode = software_node_fwnode(&sensor->swnodes[SWNODE_SENSOR_HID]);
	if (!fwnode) {
		ret = -ENODEV;
		goto err_unregister;
	}

	sensor->adev = adev;
	primary = acpi_fwnode_handle(adev);
	primary->secondary = fwnode;

	dev_info(dev, "Connected %s at CSI-2 port %u (%u lanes, link %llu Hz)\n",
		 acpi_dev_name(adev), sensor->link, sensor->lanes, link_freq);
	bridge->n_sensors++;

	return 0;

err_unregister:
	software_node_unregister_node_group(sensor->group);
	acpi_dev_put(adev);
	return ret;
}

static int ipu_bridge_setup_sensors(struct ipu_bridge *bridge,
				    struct device *dev)
{
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(acer_sensor_configs); i++) {
		ret = ipu_bridge_setup_sensor(&acer_sensor_configs[i],
					      bridge, dev);
		if (ret)
			goto err_unregister_sensors;
	}

	return 0;

err_unregister_sensors:
	ipu_bridge_unregister_sensors(bridge);
	return ret;
}

static int ambu_ipu_bridge_init(struct device *dev)
{
	struct fwnode_handle *fwnode;
	struct ipu_bridge *bridge;
	unsigned int i;
	int ret;

	static_bridge = kzalloc(sizeof(*bridge), GFP_KERNEL);
	if (!static_bridge)
		return -ENOMEM;
	bridge = static_bridge;

	strscpy(bridge->ipu_node_name, IPU_HID,
		sizeof(bridge->ipu_node_name));
	bridge->ipu_hid_node.name = bridge->ipu_node_name;

	ret = software_node_register(&bridge->ipu_hid_node);
	if (ret < 0) {
		dev_err(dev, "Failed to register the IPU HID node\n");
		goto err_free_bridge;
	}

	for (i = 0; i < IPU_MAX_LANES; i++)
		bridge->data_lanes[i] = i + 1;

	ret = ipu_bridge_setup_sensors(bridge, dev);
	if (ret || bridge->n_sensors == 0)
		goto err_unregister_ipu;

	dev_info(dev, "Connected %d cameras\n", bridge->n_sensors);

	fwnode = software_node_fwnode(&bridge->ipu_hid_node);
	if (!fwnode) {
		dev_err(dev, "Error getting fwnode from ipu software_node\n");
		ret = -ENODEV;
		goto err_unregister_sensors;
	}

	set_secondary_fwnode(dev, fwnode);
	return 0;

err_unregister_sensors:
	ipu_bridge_unregister_sensors(bridge);
err_unregister_ipu:
	software_node_unregister(&bridge->ipu_hid_node);
err_free_bridge:
	kfree(bridge);
	static_bridge = NULL;
	return ret ?: -ENODEV;
}

static void ambu_ipu_bridge_uninit(struct device *dev)
{
	if (!static_bridge)
		return;
	set_secondary_fwnode(dev, NULL);
	ipu_bridge_unregister_sensors(static_bridge);
	software_node_unregister(&static_bridge->ipu_hid_node);
	kfree(static_bridge);
	static_bridge = NULL;
}

static struct pci_dev *ambu_ipu;

static int __init ambu_ipu_bridge_module_init(void)
{
	int ret;

	ambu_ipu = pci_get_device(PCI_VENDOR_ID_INTEL, 0x5a88, NULL);
	if (!ambu_ipu)
		return -ENODEV;

	ret = ambu_ipu_bridge_init(&ambu_ipu->dev);
	if (ret) {
		pci_dev_put(ambu_ipu);
		ambu_ipu = NULL;
		return ret;
	}
	return 0;
}
module_init(ambu_ipu_bridge_module_init);

static void __exit ambu_ipu_bridge_module_exit(void)
{
	if (!ambu_ipu)
		return;
	ambu_ipu_bridge_uninit(&ambu_ipu->dev);
	pci_dev_put(ambu_ipu);
	ambu_ipu = NULL;
}
module_exit(ambu_ipu_bridge_module_exit);

MODULE_DESCRIPTION("Acer Switch 3 sensor graph bridge for IPU4");
MODULE_LICENSE("GPL v2");
