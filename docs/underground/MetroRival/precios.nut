/*
 * Los precios de los pasajes. Cada línea parte con el precio del personaje. Cada tres meses lo revisa:
 * sube si espera mucha gente, baja si no viene nadie, y mira lo que cobran los demás en la misma ruta.
 */

/** Revisa el precio de las líneas de pasajeros que toca revisar. */
function MetroRival::ManageFares()
{
	local today = AIDate.GetCurrentDate();
	foreach (line in this.lines) {
		if (line.closing || this.IsFreight(line)) continue;
		if (!("priced" in line)) line.priced <- line.since;
		if (today - line.priced < 90) continue;
		local vehicles = AIVehicleList_Group(line.group);
		if (vehicles.Count() == 0) continue;
		line.priced = today;

		local vehicle = vehicles.Begin();
		local now = AIVehicle.GetLineFare(vehicle), wanted = this.WantedFare(line, vehicle, now);
		if (wanted == now || !AIVehicle.SetLineFare(vehicle, wanted)) continue;
		AILog.Info("Fares between " + this.LineName(line) + ": from " + now + " % to " + wanted + " %");
	}
}

/** El precio que le conviene a una línea. */
function MetroRival::WantedFare(line, vehicle, now)
{
	local waiting = AIStation.GetCargoWaiting(AIStation.GetStationID(line.ta), this.passengers) + AIStation.GetCargoWaiting(AIStation.GetStationID(line.tb), this.passengers);
	local room = AIVehicle.GetCapacity(vehicle, this.passengers);
	local wanted = now;
	if (waiting > 3 * room) wanted += 10;
	else if (waiting < room / 2) wanted -= 10;

	local rival = AIVehicle.GetRivalFare(vehicle);
	/* El Tiburón siempre cobra menos que el más barato; Buses Baratos no deja que le ganen. */
	if (rival > 0 && this.who == 6) wanted = rival - 10;
	else if (rival > 0 && this.who == 2 && wanted >= rival) wanted = rival - 5;
	/* A los demás no les importa ser algo más caros, pero no mucho. */
	else if (rival > 0 && wanted > rival + 30) wanted = now - 10;

	local low = this.who == 6 ? 60 : this.me.fare - 20, high = this.me.fare + 50;
	if (low < 60) low = 60;
	return wanted < low ? low : wanted > high ? high : wanted;
}
