/*
 * Estaciones de intercambio. Los aeropuertos y estaciones de tren se abren a todas las empresas y se unen al resto:
 *  - con un pasillo, si hay cerca un paradero del pueblo o una estación abierta, en cualquier nivel;
 *  - si no, con paradas de bus en la misma estación y buses de acercamiento hasta el paradero del pueblo.
 * Las paradas las puede usar cualquiera, y los rivales mandan ahí sus propios buses.
 */

FOREVER <- 1 << 30;

function MetroRival::IsOwn(tile)
{
	return AIStation.IsValidStation(AIStation.GetStationID(tile));
}

/** Las estaciones de una línea que deberían ser de intercambio: [casilla, pueblo, casilla de la superficie cerca]. */
function MetroRival::HubPlaces(line)
{
	if (line.kind == "air") return [[line.ta, line.a, line.ta], [line.tb, line.b, line.tb]];
	if (line.kind == "metro") return line.stops.len() < 2 ? [] : [[line.ta, line.a, line.stops[0]], [line.tb, line.b, line.stops[1]]];
	local places = [];
	if (line.kind == "express") foreach (i, site in line.sites) places.append([this.Spot(site, 0, 0), line.towns[i], this.Spot(site, 0, 0)]);
	return places;
}

/** Abre una estación más a los demás, si alcanza la plata. */
function MetroRival::ManageHubs()
{
	if (this.saving) return;
	local today = AIDate.GetCurrentDate();
	/* Una estación puede ser de varias líneas. */
	local known = {};
	foreach (line in this.lines) if ("hubs" in line) foreach (key, until in line.hubs) if (!(key in known) || known[key] < until) known[key] <- until;
	foreach (line in this.lines) {
		if (line.closing) continue;
		foreach (place in this.HubPlaces(line)) {
			local key = "s" + place[0];
			if (key in known && known[key] > today) continue;
			if (!this.IsOwn(place[0])) continue;
			local station = AIStation.GetStationID(place[0]);
			if (!AIStation.IsCommonStation(station)) AIStation.SetCommonStation(station, true);
			/* Unirla con un pasillo es gratis; las paradas y los buses, no. */
			local done = this.JoinHub(line, station);
			if (!done && this.Budget() < 45000) continue;
			if (!done) done = this.BuildHub(line, station, place[1], place[2]);
			if (!("hubs" in line)) line.hubs <- {};
			line.hubs[key] <- done ? FOREVER : today + 2 * 365;
			if (done || this.broke) return;
		}
	}
	/* Después, más lugar donde los buses hacen fila. */
	if (this.Budget() < 30000) return;
	foreach (line in this.lines) {
		if (line.closing || (line.kind != "bus" && line.kind != "feeder")) continue;
		foreach (stop in [line.ta, line.tb]) {
			local station = AIStation.GetStationID(stop), key = "b" + station;
			if ((key in known && known[key] > today) || !AIStation.IsCommonStation(station)) continue;
			known[key] <- today + 365;
			local bays = AITileList_StationType(station, AIStation.STATION_BUS_STOP).Count();
			local buses = AIVehicleList_Station(station).Count() + AIStation.GetConnectingVehicleCount(station, AIVehicle.VT_ROAD, false);
			if (bays >= 6 || buses < 10 * bays) continue;
			if (!("hubs" in line)) line.hubs <- {};
			line.hubs[key] <- today + 365;
			if (!this.AddBay(station)) continue;
			AILog.Info("Otra parada en " + AIBaseStation.GetName(station) + ": " + buses + " buses para " + bays + " paradas");
			return;
		}
	}
}

/** Agrega una parada a una estación abierta: sobre la calle que sale de otra parada, o al lado. */
function MetroRival::AddBay(station)
{
	foreach (bay, _ in AITileList_StationType(station, AIStation.STATION_BUS_STOP)) {
		if (!AIRoad.IsDriveThroughRoadStationTile(bay)) continue;
		foreach (side in [AIRoad.GetRoadStationFrontTile(bay), AIRoad.GetDriveThroughBackTile(bay)]) {
			if (AIRoad.IsRoadStationTile(side) || !AIRoad.IsRoadTile(side) || AITile.GetSlope(side) != AITile.SLOPE_FLAT) continue;
			/* No en una esquina: cortaría la otra calle. */
			local beyond = side + (side - bay);
			if (AIRoad.GetNeighbourRoadCount(side) != 2 || !AIRoad.AreRoadTilesConnected(side, beyond) || !AIRoad.AreRoadTilesConnected(side, bay)) continue;
			if (AIRoad.BuildDriveThroughRoadStation(side, beyond, AIRoad.ROADVEHTYPE_BUS, station)) return true;
		}
	}
	return false;
}

/** ¿Queda unida con un pasillo a un paradero del pueblo, o un metro a cualquier otra estación? */
function MetroRival::JoinHub(line, station)
{
	local other = AIStation.GetWalkway(station);
	if (!AIBaseStation.IsValidBaseStation(other) && !AIStation.IsCommonStation(other)) {
		if (!AIStation.BuildWalkway(station)) return false;
		other = AIStation.GetWalkway(station);
		AILog.Info("Pasillo de transbordo en " + AIBaseStation.GetName(station));
	}
	return line.kind == "metro" || !AIStation.HasStationType(other, AIStation.STATION_AIRPORT) && !AIStation.HasStationType(other, AIStation.STATION_TRAIN);
}

/** Paradas en una estación, con camino al paradero del pueblo; y buses de acercamiento si no es un metro. */
function MetroRival::BuildHub(line, station, town, near)
{
	this.broke = false;
	local stop = this.StopTile(town, near), engine = this.BestBus();
	if (stop == null || engine == null || (line.kind != "metro" && this.RoadRoom() < 2)) return false;
	local join = line.kind == "metro" ? AIStation.STATION_NEW : station;

	/* Casillas alrededor de la estación, las más cercanas al paradero primero. */
	local sites = AITileList(), parts = line.kind == "metro" ? null : AITileList_StationType(station, line.kind == "air" ? AIStation.STATION_AIRPORT : AIStation.STATION_TRAIN);
	if (parts == null) {
		parts = AITileList();
		parts.AddTile(near);
	}
	foreach (tile, _ in parts) {
		local x = AIMap.GetTileX(tile), y = AIMap.GetTileY(tile);
		if (x < 6 || y < 6 || x > AIMap.GetMapSizeX() - 7 || y > AIMap.GetMapSizeY() - 7) continue;
		sites.AddRectangle(AIMap.GetTileIndex(x - 3, y - 3), AIMap.GetTileIndex(x + 3, y + 3));
	}
	sites.Valuate(AITile.IsBuildable);
	sites.KeepValue(1);
	sites.Valuate(AIMap.DistanceManhattan, stop);
	sites.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	local routes = 0;
	foreach (tile, _ in sites) foreach (step in [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1)]) {
		if (!this.FitsBays(tile, step)) continue;
		if (!AIRoad.BuildDriveThroughRoadStation(tile, tile + step, AIRoad.ROADVEHTYPE_BUS, join)) continue;
		local bays = AIStation.GetStationID(tile);
		if (!AIRoad.BuildDriveThroughRoadStation(tile + step, tile, AIRoad.ROADVEHTYPE_BUS, bays)
				|| !this.BuildRoadPiece(tile, tile - step) || !this.BuildRoadPiece(tile + step, tile + step * 2)) {
			this.RemoveBays(tile, step);
			continue;
		}
		local path = this.BuildRoadRoute(tile, stop, 2 * AIEngine.GetPrice(engine));
		if (path == null) {
			this.RemoveBays(tile, step);
			if (this.broke || ++routes >= 3) return false;
			continue;
		}
		if (!AIStation.IsCommonStation(bays)) AIStation.SetCommonStation(bays, true);
		if (line.kind == "metro") {
			/* Lo normal es que el juego ya las haya unido al construir. */
			if (!AIStation.IsValidStation(AIStation.GetWalkway(bays))) AIStation.BuildWalkway(bays);
			AILog.Info("Paradas abiertas a todos en " + AIBaseStation.GetName(station));
			return true;
		}
		local depot = this.BuildRoadDepotNear(path);
		if (depot == null) return true;
		local feeder = this.AddLine("feeder", town, town, tile, stop, [depot], AIVehicle.VT_ROAD, [tile, stop], []);
		for (local i = 0; i < 2; i++) {
			this.AddVehicle(feeder, depot);
			this.Sleep(37);
		}
		AILog.Info("Paradas abiertas a todos en " + AIBaseStation.GetName(station) + ", con buses al centro de " + AITown.GetName(town));
		return true;
	}
	return false;
}

/** Dos paradas seguidas y sus dos salidas, todo parejo. */
function MetroRival::FitsBays(tile, step)
{
	foreach (i in [0, 1]) if (!AITile.IsBuildable(tile + step * i) || AITile.GetSlope(tile + step * i) != AITile.SLOPE_FLAT) return false;
	foreach (side in [tile - step, tile + step * 2]) {
		if (!AIMap.IsValidTile(side) || AITile.GetSlope(side) != AITile.SLOPE_FLAT) return false;
		if (!AITile.IsBuildable(side) && (!AIRoad.IsRoadTile(side) || AIRoad.IsRoadStationTile(side))) return false;
	}
	return true;
}

function MetroRival::RemoveBays(tile, step)
{
	foreach (bay in [tile, tile + step]) if (AIRoad.IsRoadStationTile(bay)) AIRoad.RemoveRoadStation(bay);
}

/** Cierra las paradas de una estación, si nadie más las usa. */
function MetroRival::CloseHub(tile)
{
	local station = AIStation.GetStationID(tile);
	if (!AIStation.IsValidStation(station) || AIStation.GetConnectingVehicleCount(station, AIVehicle.VT_INVALID, false) > 0) return;
	foreach (line in this.lines) if (line.kind != "feeder" && (line.ta == tile || line.tb == tile)) return;
	foreach (bay, _ in AITileList_StationType(station, AIStation.STATION_BUS_STOP)) AIRoad.RemoveRoadStation(bay);
}

/** Una parada en una estación abierta de un pueblo, donde esta empresa todavía no llega con buses; o null. */
function MetroRival::HubTile(town)
{
	local best = null, best_score = 0;
	for (local i = 0; i < AITown.GetSharedStationCount(town); i++) {
		local station = AITown.GetSharedStation(town, i);
		if (!AIStation.HasStationType(station, AIStation.STATION_BUS_STOP) || !this.IsStopWorthIt(station)) continue;
		local tile = null;
		foreach (bay, _ in AITileList_StationType(station, AIStation.STATION_BUS_STOP)) if (tile == null && AIRoad.IsDriveThroughRoadStationTile(bay) && AIRoad.CanUseRoadStop(bay) && this.StopSides(bay).len() > 0) tile = bay;
		if (tile == null) continue;
		local used = false;
		foreach (line in this.lines) if (line.kind == "bus" && !line.closing && (AIStation.GetStationID(line.ta) == station || AIStation.GetStationID(line.tb) == station)) used = true;
		if (used) continue;
		local score = 1 + AIStation.GetConnectingVehicleCount(station, AIVehicle.VT_INVALID, false) + 3 * AIStation.GetConnectingVehicleCount(station, AIVehicle.VT_INVALID, true);
		if (score > best_score) {
			best = tile;
			best_score = score;
		}
	}
	return best;
}

/** El aeropuerto que otra empresa tiene abierto en un pueblo, si no está muy lleno; o null. */
function MetroRival::OpenAirportOf(town)
{
	for (local i = 0; i < AITown.GetSharedStationCount(town); i++) {
		local station = AITown.GetSharedStation(town, i);
		if (AIStation.IsValidStation(station) || !AIStation.HasStationType(station, AIStation.STATION_AIRPORT)) continue;
		if (AIStation.GetConnectingVehicleCount(station, AIVehicle.VT_AIR, false) >= 8 || !this.IsAirportWorthIt(station)) continue;
		foreach (tile, _ in AITileList_StationType(station, AIStation.STATION_AIRPORT)) {
			local type = AIAirport.GetAirportType(tile);
			if (type != AIAirport.AT_INVALID && AIAirport.GetNumHangars(tile) != 0 && !AIAirport.IsHangarTile(tile)) return tile;
		}
	}
	return null;
}

/** ¿Desapareció la estación de otra empresa, o el aeropuerto o tren al que acercaba? */
function MetroRival::LostItsStation(line)
{
	if (line.kind == "air") return !AIStation.HasStationType(AIStation.GetStationID(line.tb), AIStation.STATION_AIRPORT);
	if (line.kind == "bus") return !AIRoad.IsRoadStationTile(line.ta) || !AIRoad.IsRoadStationTile(line.tb);
	if (line.kind != "feeder") return false;
	local station = AIStation.GetStationID(line.ta);
	return !AIStation.HasStationType(station, AIStation.STATION_AIRPORT) && !AIStation.HasStationType(station, AIStation.STATION_TRAIN);
}
