/* SPDX-License-Identifier: GPL-2.0-only */
static int minpocket_rk817_snapshot(struct regmap *regmap, char *buf)
{
	u8 data[RK817_GAS_GAUGE_BAT_CUR_L - RK817_GAS_GAUGE_PWRON_VOL_H + 1];
	unsigned int chrg_term;
	int ret;

	ret = regmap_bulk_read(regmap, RK817_GAS_GAUGE_PWRON_VOL_H,
			       data, sizeof(data));
	if (ret)
		return ret;

	ret = regmap_read(regmap, RK817_PMIC_CHRG_TERM, &chrg_term);
	if (ret)
		return ret;

	return sysfs_emit(buf,
		"off_ticks=%u q_init=%08x q_pres=%08x poweron_vol=%04x poweron_cur=%04x bat_vol=%04x bat_cur=%04x chrg_term=%02x sys_can_sd=%u\n",
		data[4], get_unaligned_be32(data + 5), get_unaligned_be32(data + 9),
		get_unaligned_be16(data), get_unaligned_be16(data + 2),
		get_unaligned_be16(data + 13), get_unaligned_be16(data + 15),
		chrg_term, !!(chrg_term & BIT(7)));
}

static ssize_t minpocket_rk817_raw_show(struct device *dev,
				      struct device_attribute *attr, char *buf)
{
	return minpocket_rk817_snapshot(dev_get_regmap(dev, NULL), buf);
}
static DEVICE_ATTR_RO(minpocket_rk817_raw);
static struct attribute *minpocket_rk817_attrs[] = {
	&dev_attr_minpocket_rk817_raw.attr,
	NULL,
};
static const struct attribute_group minpocket_rk817_group = {
	.attrs = minpocket_rk817_attrs,
};
