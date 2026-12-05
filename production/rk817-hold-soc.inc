/*
 * A short off interval can lower the counter before Linux sees it. Keep
 * the saved estimate when voltage is consistent with this small drop.
 * Leave gains, a connected charger, and low battery to the normal path.
 */
static bool minpocket_rk817_hold_saved_soc(int off_ticks, bool unplugged,
					 int saved, int gauge, int voltage_soc)
{
	int drop = saved - gauge;

	return unplugged && off_ticks >= 1 && off_ticks <= 4 &&
	       saved >= 15000 && gauge >= 10000 &&
	       drop >= 1000 && drop <= 6000 &&
	       voltage_soc >= saved - 20000 && voltage_soc <= saved + 2000;
}

