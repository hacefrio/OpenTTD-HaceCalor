/* Trenes de carga por la superficie: del productor a la industria que lo pide, cada línea con su vía. */

/** Las mejores rutas de carga: [origen, destino, carga], la que más paga primero. */
function MetroRival::FreightPairs(kind)
{
	local near = kind == "rail" ? 28 : 14, far = kind == "rail" ? 110 : 55;
	local pairs = AIPriorityQueue();
	foreach (cargo, _ in AICargoList()) {
		if (!AICargo.IsFreight(cargo)) continue;
		local sources = AIIndustryList_CargoProducing(cargo);
		foreach (source, _ in sources) {
			local used = false;
			foreach (line in this.lines) if (this.IsFreight(line) && line.a == source && line.cargo == cargo) used = true;
			sources.SetValue(source, used ? 0 : AIIndustry.GetLastMonthProduction(source, cargo) * (100 - AIIndustry.GetLastMonthTransportedPercentage(source, cargo)) / 100);
		}
		sources.KeepAboveValue(kind == "rail" ? 60 : 25);
		sources.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
		sources.KeepTop(12);
		if (sources.IsEmpty()) continue;
		local targets = AIIndustryList_CargoAccepting(cargo);
		foreach (source, free in sources) {
			local place = AIIndustry.GetLocation(source);
			foreach (target, _ in targets) {
				if (target == source || this.IsBlocked(kind, source, target)) continue;
				local distance = AIIndustry.GetDistanceManhattanToTile(target, place);
				if (distance < near || distance > far) continue;
				local moved = kind == "rail" && free > 200 ? 200 : free;
				pairs.Insert([source, target, cargo], -moved * AICargo.GetCargoIncome(cargo, distance, distance) / 10);
			}
		}
	}
	return pairs;
}

function MetroRival::OpenFreightLine(kind)
{
	if (this.Budget() < (kind == "rail" ? 70000 : 40000)) return false;
	local pairs = this.FreightPairs(kind);
	for (local tries = 0; tries < 4 && !pairs.IsEmpty(); tries++) {
		local p = pairs.Pop();
		if (kind == "rail" ? this.OpenRail(p[0], p[1], p[2]) : this.OpenTrucks(p[0], p[1], p[2], 6 * AIIndustry.GetLastMonthProduction(p[0], p[2]))) return true;
	}
	return false;
}

/**
 * Lugares para una estación de carga: listas de casillas desde el fondo hasta la salida.
 * La primera es para el depósito, después va el andén y al final la salida.
 */
function MetroRival::RailSites(industry, cargo, load, toward)
{
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_TRAIN);
	local around = load ? AITileList_IndustryProducing(industry, radius) : AITileList_IndustryAccepting(industry, radius);
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, -1)];
	local sites = AIPriorityQueue(), length = this.PLATFORM;
	foreach (tile, _ in around) {
		local x = AIMap.GetTileX(tile), y = AIMap.GetTileY(tile);
		if (x < length + 4 || y < length + 4 || x > AIMap.GetMapSizeX() - length - 5 || y > AIMap.GetMapSizeY() - length - 5) continue;
		if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) continue;
		if (!load && AITile.GetCargoAcceptance(tile, cargo, 1, 1, radius) < 8) continue;
		local height = AITile.GetMinHeight(tile);
		foreach (step in steps) {
			local tiles = [], ok = true;
			for (local i = -2; ok && i <= length; i++) {
				local t = tile + step * i;
				ok = AITile.IsBuildable(t) && AITile.GetSlope(t) == AITile.SLOPE_FLAT && AITile.GetMinHeight(t) == height;
				tiles.append(t);
			}
			if (ok) sites.Insert(tiles, AIMap.DistanceManhattan(tiles[length + 2], toward));
		}
	}
	return sites;
}

function MetroRival::OpenRail(source, target, cargo)
{
	this.ChooseRail(cargo);
	local train_cost = this.TrainCost(cargo);
	if (train_cost == null) return false;
	local starts = this.RailSites(source, cargo, true, AIIndustry.GetLocation(target));
	local ends = this.RailSites(target, cargo, false, AIIndustry.GetLocation(source));
	if (starts.IsEmpty() || ends.IsEmpty()) {
		this.Block("rail", source, target, 10);
		return false;
	}
	this.Need(this.Budget() - 1);
	for (local tries = 0; tries < 2 && !starts.IsEmpty() && !ends.IsEmpty(); tries++) {
		local from = starts.Pop(), to = ends.Pop();
		local path = this.FindRail(from, to);
		if (path == null) continue;
		local cost;
		{
			local test = AITestMode();
			local account = AIAccounting();
			this.BuildFreightTrack(path);
			cost = account.GetCosts();
		}
		if (!this.Need(cost * 6 / 5 + train_cost)) {
			this.Block("rail", source, target, 1);
			return false;
		}
		if (!this.BuildFreightTrack(path)) {
			AILog.Info("Vía de carga no terminada: " + AIError.GetLastErrorString());
			this.ClearTrack(path);
			continue;
		}
		local line = this.AddLine("rail", source, target, path[1], path[path.len() - 1], [path[0]], AIVehicle.VT_RAIL, [path[1], path[path.len() - 1]], [path]);
		line.cargo = cargo;
		if (!this.AddVehicle(line, path[0])) {
			line.closing = true;
			return false;
		}
		AILog.Info("Tren de " + AICargo.GetCargoLabel(cargo) + " entre " + this.LineName(line) + ", " + path.len() + " casillas, costo " + cost);
		this.Announce(AICompany.LK_FREIGHT_TRAIN, line);
		return true;
	}
	AILog.Info("Sin trazado de carga entre " + AIIndustry.GetName(source) + " y " + AIIndustry.GetName(target));
	this.Block("rail", source, target, 5);
	return false;
}

/** Construye (o prueba) la vía: depósito, andén, camino con puentes y andén. Deja claro qué falló con false. */
function MetroRival::BuildFreightTrack(path)
{
	local n = path.len(), length = this.PLATFORM;
	if (!this.BuildPlatform(path[1], path[length], AIStation.STATION_NEW)) return false;
	if (!this.BuildPlatform(path[n - length], path[n - 1], AIStation.STATION_NEW)) return false;
	/* Primero los puentes. */
	for (local i = length + 1; i < n - length - 1; i++) {
		if (AIMap.DistanceManhattan(path[i], path[i + 1]) > 1 && !this.BuildRailBridge(path[i], path[i + 1])) return false;
	}
	for (local i = length + 1; i < n - length; i++) {
		if (AIMap.DistanceManhattan(path[i], path[i + 1]) > 1 || AIMap.DistanceManhattan(path[i - 1], path[i]) > 1) continue; // Las puntas de un puente.
		local ok = false;
		for (local tries = 0; tries < 8 && !ok; tries++) {
			ok = AIRail.BuildRail(path[i - 1], path[i], path[i + 1]);
			if (!ok && AIError.GetLastError() == AIError.ERR_VEHICLE_IN_THE_WAY) this.Sleep(15); else break;
		}
		if (!ok) return false;
	}
	return AIRail.BuildRailDepot(path[0], path[1]);
}

function MetroRival::BuildRailBridge(from, to)
{
	local bridges = AIBridgeList_Length(AIMap.DistanceManhattan(from, to) + 1);
	bridges.Valuate(AIBridge.GetMaxSpeed);
	bridges.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	bridges.RemoveBelowValue(60);
	foreach (bridge, _ in bridges) if (AIBridge.BuildBridge(AIVehicle.VT_RAIL, bridge, from, to)) return true;
	return false;
}

/**
 * Busca el camino de una vía entre dos estaciones (A*), por terreno libre, con puentes donde algo estorba.
 * Cada nodo es [casilla, dirección, último giro, costo, nodo anterior, viene de un puente].
 */
function MetroRival::FindRail(from, to, avoid = null)
{
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, -1)];
	local length = this.PLATFORM;
	local start = from[length + 1], before_start = from[length];
	local goal = to[length + 1], after_goal = to[length];
	local taken = {};
	for (local i = 0; i <= length; i++) {
		taken[from[i]] <- true;
		taken[to[i]] <- true;
	}
	if (avoid != null) taken = avoid;
	if (start in taken || goal in taken) return null;
	local dir = 0;
	foreach (i, step in steps) if (start - before_start == step) dir = i;

	/* En las líneas largas importa más encontrar un camino que el más corto. */
	local guess = avoid == null ? 100 : 140;
	local open = AIPriorityQueue(), closed = {};
	open.Insert([start, dir, 0, 0, null, false], AIMap.DistanceManhattan(start, goal) * guess);
	local test = AITestMode();
	local count = 0;
	while (!open.IsEmpty()) {
		if (count++ > (avoid == null ? 9000 : 16000)) return null;
		local node = open.Pop();
		local tile = node[0], d = node[1], turned = node[2];
		local key = tile * 12 + d * 3 + turned + 1;
		if (key in closed) continue;
		closed[key] <- true;
		local before = tile - steps[d];
		if (tile == goal) {
			if (!node[5] && !AIRail.BuildRail(before, goal, after_goal)) continue;
			/* No se puede doblar en ángulo recto hacia el andén. */
			local turn = 0;
			for (local t = -1; t <= 1; t++) if (goal + steps[(d + t + 4) % 4] == after_goal) turn = t; 
			if ((node[5] && goal + steps[d] != after_goal) || (turn != 0 && turn == turned) || goal - steps[d] == after_goal) continue;
			local path = [];
			for (local n = node; n != null; n = n[4]) path.append(n[0]);
			path.reverse();
			local whole = [];
			for (local i = 0; i <= length; i++) whole.append(from[i]);
			whole.extend(path);
			for (local i = length; i >= 1; i--) whole.append(to[i]);
			return whole;
		}
		for (local turn = -1; turn <= 1; turn++) {
			if (turn != 0 && (turn == turned || node[5])) continue; // Un giro de 90 grados, o al salir de un puente.
			local nd = (d + turn + 4) % 4, next = tile + steps[nd];
			if (!AIMap.IsValidTile(next) || AIMap.DistanceManhattan(tile, next) != 1 || next in taken) continue;
			local x = AIMap.GetTileX(next), y = AIMap.GetTileY(next);
			if (x < 3 || y < 3 || x > AIMap.GetMapSizeX() - 4 || y > AIMap.GetMapSizeY() - 4) continue;
			if (AITile.IsBuildable(next) || (AIRoad.IsRoadTile(next) && !AIRoad.IsRoadStationTile(next) && AITile.GetSlope(next) == AITile.SLOPE_FLAT)) {
				/* Una calle solo se cruza derecho; lo comprueba la prueba de la casilla siguiente. */
				if (!node[5] && !AIRail.BuildRail(before, tile, next) && AIError.GetLastError() != AIError.ERR_VEHICLE_IN_THE_WAY && AIError.GetLastError() != AIError.ERR_NOT_ENOUGH_CASH) continue;
				local cost = 100 + (turn != 0 ? 40 : 0) + (AITile.GetSlope(next) != AITile.SLOPE_FLAT ? 90 : 0) + (AIRoad.IsRoadTile(next) ? 150 : 0);
				local total = node[3] + cost;
				open.Insert([next, nd, turn, total, node, false], total + AIMap.DistanceManhattan(next, goal) * guess);
			} else if (turn == 0 && !node[5] && node[4] != null && AITile.IsBuildable(tile)) {
				/* Agua, otra vía o algo así: por encima. */
				for (local size = 2; size <= 12; size++) {
					local end = tile + steps[d] * size, beyond = end + steps[d];
					if (!AIMap.IsValidTile(beyond) || AIMap.DistanceManhattan(tile, beyond) != size + 1) break;
					if (end in taken || end == goal || !AITile.IsBuildable(end) || !AITile.IsBuildable(beyond) || !this.BuildRailBridge(tile, end)) continue;
					local total = node[3] + 100 * size + 700;
					open.Insert([end, d, 0, total, node, true], total + AIMap.DistanceManhattan(end, goal) * guess);
					break;
				}
			}
		}
	}
	return null;
}
