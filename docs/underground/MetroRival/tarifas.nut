/*
 * Pagar por usar lo de otros, o construir lo propio. Antes de usar una estación o un aeropuerto ajeno mira si la
 * tarifa sale a cuenta, y cobra por los suyos: sube si los usan mucho y baja si no viene nadie.
 */

/** Lo que paga un bus casi lleno por un viaje normal. */
function MetroRival::UsualTrip()
{
	return AICargo.GetCargoIncome(this.passengers, 25, 12) * 25;
}

/** ¿La tarifa de esta estación deja ganar plata a un bus? */
function MetroRival::IsStopWorthIt(station)
{
	return AIStation.GetUseFee(station, AIVehicle.VT_ROAD) * 4 <= this.UsualTrip();
}

/** ¿Pagar dos años por parar en este aeropuerto sale más barato que construir uno? */
function MetroRival::IsAirportWorthIt(station)
{
	local fee = AIStation.GetUseFee(station, AIVehicle.VT_AIR);
	if (fee == 0) return true;
	/* Unos tres aviones, que paran cada diez días. */
	local rent = fee * 3 * 73;
	foreach (type in [AIAirport.AT_LARGE, AIAirport.AT_SMALL]) {
		if (!AIAirport.IsValidAirportType(type)) continue;
		local price = AIAirport.GetPrice(type) + 24 * AIAirport.GetMonthlyMaintenanceCost(type);
		AILog.Info("Airport of " + AIBaseStation.GetName(station) + ": using it for two years costs " + rent + ", building one " + price);
		return rent < price;
	}
	return true;
}

/** Cuánto rodeo vale un peaje, en costo de camino: el normal vale lo mismo que diez casillas. */
function MetroRival::TollDetour(tile)
{
	local toll = AIRoad.GetToll(tile);
	if (toll == 0) return 0;
	local normal = AIRoad.GetBuildCost(AIRoad.GetCurrentRoadType(), AIRoad.BT_ROAD) / 4;
	return 600 * toll / (normal > 0 ? normal : 1);
}

/** Revisa cada tres meses lo que cobra por sus estaciones abiertas. */
function MetroRival::ManageUseFees()
{
	local today = AIDate.GetCurrentDate();
	if (today < this.fees_date) return;
	this.fees_date = today + 90;
	local low = 50, high = this.who == 6 ? 200 : 150;
	foreach (station, _ in AIStationList(AIStation.STATION_ANY)) {
		if (!AIStation.IsCommonStation(station)) continue;
		local count = AIStation.GetUseCount(station), now = AIStation.GetUseFeePercent(station), wanted = now;
		local before = station in this.used ? this.used[station] : -1;
		this.used[station] <- count;
		if (now == 0) wanted = 100;
		else if (before >= 0 && count > before + 40) wanted = min(high, now + 10);
		else if (before >= 0 && count == before) wanted = max(low, now - 10);
		if (wanted == now || !AIStation.SetUseFeePercent(station, wanted)) continue;
		if (count > 0) AILog.Info("Using " + AIBaseStation.GetName(station) + ": from " + now + " % to " + wanted + " %");
	}
}
