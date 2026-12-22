/*
 * MetroRival: un rival que juega con las reglas del mod subterráneo.
 *  - Buses entre los paraderos comunes de dos pueblos, por las calles que ya hay o construyendo las que faltan.
 *  - Metros debajo de los paraderos comunes; el juego los une solo con un pasillo de transbordo.
 *  - Agrega vehículos (o una segunda vía de metro) donde espera mucha gente, renueva los viejos
 *    y cierra las líneas que pierden plata.
 *
 * Una línea es una tabla: { kind, a, b (pueblos), ta, tb (casillas de las estaciones), depots, group, since, added, closing, stops, paths }
 * stops son los dos paraderos comunes; paths, las casillas de cada vía de metro, desde su depósito
 */
class MetroRival extends AIController {
	lines = null;      // Las líneas que tiene.
	blocked = null;    // Pares de pueblos que no resultaron: clave -> año en que se puede volver a probar.
	passengers = null; // La carga de pasajeros.
	loaded = false;

	static PLATFORM = 4;   // Largo de los andenes del metro, en casillas.
	static MAX_TRACKS = 3; // Vías por línea de metro.
	static MAX_BUSES = 12; // Buses por línea.

	constructor()
	{
		this.lines = [];
		this.blocked = {};
	}
}

function MetroRival::Save()
{
	return { lines = this.lines, blocked = this.blocked };
}

function MetroRival::Load(version, data)
{
	if ("lines" in data) this.lines = data.lines;
	if ("blocked" in data) this.blocked = data.blocked;
	this.loaded = true;
}

function MetroRival::Start()
{
	if (!this.loaded) {
		if (!AICompany.SetName("Metro Rival")) {
			local n = 2;
			while (n < 20 && !AICompany.SetName("Metro Rival " + n)) n++;
		}
	}
	foreach (cargo, _ in AICargoList()) {
		if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS) && (this.passengers == null || AICargo.GetTownEffect(cargo) == AICargo.TE_PASSENGERS)) this.passengers = cargo;
	}
	AIRail.SetCurrentRailType(AIRailTypeList().Begin());
	AIRoad.SetCurrentRoadType(AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD).Begin());

	local round = 0;
	while (true) {
		while (AIEventController.IsEventWaiting()) AIEventController.GetNextEvent();
		this.ManageLines();
		if (round % 3 == 0) this.Expand();
		this.PayLoan();
		round++;
		this.Sleep(74 * 5);
	}
}

/* ---- Plata ---- */

/** Lo que puede gastar, contando lo que le presta el banco. */
function MetroRival::Budget()
{
	return AICompany.GetBankBalance(AICompany.COMPANY_SELF) + AICompany.GetMaxLoanAmount() - AICompany.GetLoanAmount() - 10000;
}

/** Pide prestado lo que falte para tener esta cantidad. */
function MetroRival::Need(amount)
{
	if (amount > this.Budget()) return false;
	local missing = amount + 10000 - AICompany.GetBankBalance(AICompany.COMPANY_SELF);
	if (missing > 0) AICompany.SetMinimumLoanAmount(AICompany.GetLoanAmount() + missing);
	return true;
}

function MetroRival::PayLoan()
{
	local spare = AICompany.GetBankBalance(AICompany.COMPANY_SELF) - 40000;
	local step = AICompany.GetLoanInterval();
	if (spare < step || AICompany.GetLoanAmount() == 0) return;
	local rest = AICompany.GetLoanAmount() - spare / step * step;
	AICompany.SetLoanAmount(rest > 0 ? rest : 0);
}

/* ---- Buscar dónde crecer ---- */

function MetroRival::Key(kind, a, b)
{
	return kind + "-" + (a < b ? a : b) + "-" + (a < b ? b : a);
}

function MetroRival::IsBlocked(kind, a, b)
{
	foreach (line in this.lines) if (line.kind == kind && this.Key(kind, line.a, line.b) == this.Key(kind, a, b)) return true;
	local key = this.Key(kind, a, b);
	return key in this.blocked && this.blocked[key] > AIDate.GetYear(AIDate.GetCurrentDate());
}

function MetroRival::Block(kind, a, b, years)
{
	this.blocked[this.Key(kind, a, b)] <- AIDate.GetYear(AIDate.GetCurrentDate()) + years;
}

function MetroRival::CountLines(kind, town)
{
	local n = 0;
	foreach (line in this.lines) if (line.kind == kind && (town == null || line.a == town || line.b == town)) n++;
	return n;
}

/** Abre una línea nueva: un metro si alcanza la plata y ya hay buses, o buses. */
function MetroRival::Expand()
{
	if (this.lines.len() >= this.GetSetting("max_lines")) return;
	local buses = this.CountLines("bus", null), metros = this.CountLines("metro", null);
	if (buses >= 1 && metros <= buses / 2 && this.OpenLine("metro")) return;
	if (this.OpenLine("bus")) return;
	if (metros > buses / 2 || buses == 0) this.OpenLine("metro");
}

/** Prueba los mejores pares de pueblos para una línea. */
function MetroRival::OpenLine(kind)
{
	local budget = this.Budget();
	if (budget < (kind == "metro" ? 60000 : 25000)) return false;

	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(kind == "metro" ? 500 : 300);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	local others = AIList();
	others.AddList(towns);
	towns.KeepTop(40);

	local pairs = AIPriorityQueue(), seen = {};
	local near = kind == "metro" ? 14 : 16, far = kind == "metro" ? 80 : 65;
	foreach (a, pop_a in towns) {
		if (AITown.GetCommonStopCount(a) <= 0 || this.CountLines(kind, a) >= 3) continue;
		/* Los pueblos grandes suelen estar lejos entre sí: se buscan vecinos entre todos. */
		local around = AIList();
		around.AddList(others);
		around.Valuate(AITown.GetDistanceManhattanToTile, AITown.GetLocation(a));
		around.KeepBetweenValue(near - 1, far + 1);
		foreach (b, distance in around) {
			local key = this.Key(kind, a, b);
			if (key in seen || this.IsBlocked(kind, a, b) || AITown.GetCommonStopCount(b) <= 0 || this.CountLines(kind, b) >= 3) continue;
			seen[key] <- true;
			local pop_b = AITown.GetPopulation(b);
			local people = pop_a < pop_b ? pop_a : pop_b;
			pairs.Insert([a, b], -(people + (pop_a + pop_b) / 4) * (distance + 20));
		}
	}
	for (local tries = 0; tries < 6 && !pairs.IsEmpty(); tries++) {
		local pair = pairs.Pop();
		local done = kind == "metro" ? this.OpenMetro(pair[0], pair[1]) : this.OpenBus(pair[0], pair[1]);
		if (done) return true;
	}
	return false;
}

/** Paradero común de un pueblo que queda más cerca de una casilla. */
function MetroRival::StopTile(town, to)
{
	local best = null, best_distance = 0;
	for (local i = 0; i < AITown.GetCommonStopCount(town); i++) {
		local tile = AIBaseStation.GetLocation(AITown.GetCommonStop(town, i));
		if (!AIRoad.IsDriveThroughRoadStationTile(tile)) continue;
		local distance = AIMap.DistanceManhattan(tile, to);
		/* En pueblos grandes conviene el centro, no el borde. */
		distance += AIMap.DistanceManhattan(tile, AITown.GetLocation(town)) * 3;
		if (best == null || distance < best_distance) {
			best = tile;
			best_distance = distance;
		}
	}
	return best;
}

function MetroRival::AddLine(kind, a, b, ta, tb, depots, vehicle_type, stops, paths)
{
	local line = {
		kind = kind, a = a, b = b, ta = ta, tb = tb, depots = depots,
		group = AIGroup.CreateGroup(vehicle_type, AIGroup.GROUP_INVALID),
		since = AIDate.GetCurrentDate(), added = AIDate.GetCurrentDate(), closing = false, stops = stops, paths = paths
	};
	this.lines.append(line);
	return line;
}

/* ---- Buses ---- */

function MetroRival::OpenBus(a, b)
{
	local ta = this.StopTile(a, AITown.GetLocation(b)), tb = this.StopTile(b, AITown.GetLocation(a));
	if (ta == null || tb == null) {
		AILog.Info("Falta un paradero en " + AITown.GetName(ta == null ? a : b));
		return false;
	}
	local engine = this.BestBus();
	if (engine == null) {
		AILog.Info("No hay buses para comprar");
		return false;
	}

	local path = this.FindRoad(ta, tb);
	if (path == null) {
		AILog.Info("Sin camino para buses entre " + AITown.GetName(a) + " y " + AITown.GetName(b));
		this.Block("bus", a, b, 5);
		return false;
	}
	local cost;
	{
		local test = AITestMode();
		local account = AIAccounting();
		for (local i = 1; i < path.len(); i++) this.BuildRoadPiece(path[i - 1], path[i]);
		cost = account.GetCosts();
	}
	if (!this.Need(cost * 5 / 4 + 5000 + 3 * AIEngine.GetPrice(engine))) {
		this.Block("bus", a, b, 1);
		return false;
	}

	/* Primero los puentes: su comienzo no puede tener ya una calle. */
	foreach (bridges in [true, false]) for (local i = 1; i < path.len(); i++) {
		if (bridges != (AIMap.DistanceManhattan(path[i - 1], path[i]) > 1)) continue;
		if (!this.BuildRoadPiece(path[i - 1], path[i])) {
			AILog.Info("Camino cortado entre " + AITown.GetName(a) + " y " + AITown.GetName(b) + ": " + AIError.GetLastErrorString());
			this.Block("bus", a, b, 1);
			return false;
		}
	}
	local depot = this.BuildRoadDepotNear(path);
	if (depot == null) {
		this.Block("bus", a, b, 3);
		return false;
	}
	local line = this.AddLine("bus", a, b, ta, tb, [depot], AIVehicle.VT_ROAD, [ta, tb], []);
	for (local i = 0; i < 3; i++) {
		this.AddVehicle(line, depot);
		this.Sleep(74);
	}
	AILog.Info("Buses entre los paraderos de " + AITown.GetName(a) + " y " + AITown.GetName(b) + " (" + path.len() + " casillas)");
	return true;
}

/** Un puente de calle entre dos casillas; true si se puede construir. */
function MetroRival::BuildRoadBridge(from, to)
{
	local bridges = AIBridgeList_Length(AIMap.DistanceManhattan(from, to) + 1);
	bridges.Valuate(AIBridge.GetMaxSpeed);
	bridges.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	bridges.RemoveBelowValue(50);
	foreach (bridge, _ in bridges) {
		if (AIBridge.BuildBridge(AIVehicle.VT_ROAD, bridge, from, to)) return true;
	}
	return false;
}

function MetroRival::BuildRoadPiece(from, to)
{
	if (AIMap.DistanceManhattan(from, to) > 1) {
		if (AIBridge.IsBridgeTile(from) && AIBridge.GetOtherBridgeEnd(from) == to) return true;
		return this.BuildRoadBridge(from, to);
	}
	for (local tries = 0; tries < 12; tries++) {
		if (AIRoad.AreRoadTilesConnected(from, to) || AIRoad.BuildRoad(from, to)) return true;
		local error = AIError.GetLastError();
		if (error == AIError.ERR_ALREADY_BUILT) return true;
		if (error != AIError.ERR_VEHICLE_IN_THE_WAY) return false;
		this.Sleep(20);
	}
	return false;
}

/** Los dos lados por donde se entra a un paradero. */
function MetroRival::StopSides(stop)
{
	local sides = [];
	foreach (side in [AIRoad.GetRoadStationFrontTile(stop), AIRoad.GetDriveThroughBackTile(stop)]) {
		if (AIRoad.AreRoadTilesConnected(stop, side)) sides.append(side);
	}
	return sides;
}

/**
 * Busca un camino entre dos paraderos (A*). Prefiere las calles que ya existen.
 * Donde algo estorba prueba un puente corto. Cada nodo es [casilla, costo, nodo anterior].
 */
function MetroRival::FindRoad(from, to)
{
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, -1)];
	local goals = {};
	foreach (side in this.StopSides(to)) goals[side] <- true;
	if (goals.len() == 0) return null;

	local open = AIPriorityQueue(), closed = {};
	local start = [from, 0, null];
	closed[from] <- true;
	foreach (side in this.StopSides(from)) open.Insert([side, 0, start], AIMap.DistanceManhattan(side, to) * 60);

	local test = AITestMode();
	local count = 0;
	while (!open.IsEmpty()) {
		if (count++ > 12000) return null;
		local node = open.Pop();
		local tile = node[0], before = node[2][0], after_bridge = false;
		if (tile in closed) continue;
		if (AIMap.DistanceManhattan(before, tile) > 1) {
			/* Se sale de un puente derecho. */
			foreach (step in steps) if ((tile - before) % step == 0 && (tile - before) / step > 1 && (tile - before) / step < 9) before = tile - step;
			after_bridge = true;
		}
		closed[tile] <- true;
		if (tile in goals) {
			local path = [to];
			while (node != null) {
				path.append(node[0]);
				node = node[2];
			}
			path.reverse();
			return path;
		}
		foreach (step in steps) {
			local next = tile + step;
			if (next == before || next == to || next in closed || !AIMap.IsValidTile(next) || AIMap.DistanceManhattan(tile, next) != 1) continue;
			if (after_bridge && tile - before != step) continue;
			local cost = 60;
			if (!AIRoad.AreRoadTilesConnected(tile, next)) {
				if (AIRoad.IsRoadStationTile(tile) || AIRoad.IsRoadStationTile(next) || AIRoad.IsRoadDepotTile(next)) continue;
				if (!AITile.IsBuildable(next) && !AIRoad.IsRoadTile(next)) {
					/* Agua, vías o algo así: por encima. */
					if (after_bridge || tile - before != step || !AITile.IsBuildable(tile)) continue;
					for (local length = 2; length <= 7; length++) {
						local end = tile + step * length;
						if (!AIMap.IsValidTile(end) || AIMap.DistanceManhattan(tile, end) != length) break;
						if (end in closed || !AITile.IsBuildable(end) || !this.BuildRoadBridge(tile, end)) continue;
						local total = node[1] + 60 * length + 500;
						open.Insert([end, total, node], total + AIMap.DistanceManhattan(end, to) * 60);
						break;
					}
					continue;
				}
				if (AIRoad.CanBuildConnectedRoadPartsHere(tile, before, next) <= 0) continue;
				if (!AIRoad.BuildRoad(tile, next) && AIError.GetLastError() != AIError.ERR_ALREADY_BUILT && AIError.GetLastError() != AIError.ERR_VEHICLE_IN_THE_WAY && AIError.GetLastError() != AIError.ERR_NOT_ENOUGH_CASH) continue;
				cost = 160 + (AITile.GetSlope(next) == AITile.SLOPE_FLAT ? 0 : 60);
			}
			if (tile - before != step) cost += 25;
			local total = node[1] + cost;
			open.Insert([next, total, node], total + AIMap.DistanceManhattan(next, to) * 60);
		}
	}
	return null;
}

/** Un depósito junto al camino, lo más cerca posible del comienzo. */
function MetroRival::BuildRoadDepotNear(path)
{
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, -1)];
	/* Uno que ya tenga la empresa sirve también. */
	for (local i = 1; i < path.len() - 1; i++) {
		foreach (step in steps) {
			local tile = path[i] + step;
			if (AIRoad.IsRoadDepotTile(tile) && AICompany.IsMine(AITile.GetOwner(tile)) && AIRoad.AreRoadTilesConnected(tile, path[i])) return tile;
		}
	}
	for (local i = 1; i < path.len() - 1; i++) {
		local front = path[i];
		if (!AIRoad.IsRoadTile(front) || AIRoad.IsRoadStationTile(front) || AITile.GetSlope(front) != AITile.SLOPE_FLAT) continue;
		foreach (step in steps) {
			local tile = front + step;
			if (!AITile.IsBuildable(tile) || !AIRoad.BuildRoadDepot(tile, front)) continue;
			if (this.BuildRoadPiece(tile, front)) return tile;
			AIRoad.RemoveRoadDepot(tile);
		}
	}
	return null;
}

function MetroRival::BestBus()
{
	local engines = AIEngineList(AIVehicle.VT_ROAD);
	local best = null, best_score = 0;
	foreach (engine, _ in engines) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.CanRefitCargo(engine, this.passengers) || AIEngine.IsArticulated(engine)) continue;
		if (!AIRoad.RoadVehCanRunOnRoad(AIEngine.GetRoadType(engine), AIRoad.GetCurrentRoadType())) continue;
		local score = AIEngine.GetMaxSpeed(engine) * (AIEngine.GetCargoType(engine) == this.passengers ? AIEngine.GetCapacity(engine) : 5);
		if (score > best_score) {
			best = engine;
			best_score = score;
		}
	}
	return best;
}

/* ---- Metro ---- */

/**
 * Casillas de una vía de metro, desde el depósito hasta el final del segundo andén, vistas desde la superficie.
 * Va derecho o con una curva. Las vías 1 y 2 van por dentro de la curva, sin cruzarse.
 */
function MetroRival::MetroTiles(ta, tb, track)
{
	local ax = AIMap.GetTileX(ta), ay = AIMap.GetTileY(ta), bx = AIMap.GetTileX(tb), by = AIMap.GetTileY(tb);
	local dx = bx - ax, dy = by - ay;
	local sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
	local half = this.PLATFORM / 2, front = this.PLATFORM - 1 - half;
	local adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
	local tiles = [];
	if (ady <= 3) {
		for (local x = ax - sx * (half + 1); x != bx + sx * (half + 1); x += sx) tiles.append([x, ay + track * sy]);
	} else if (adx <= 3) {
		for (local y = ay - sy * (half + 1); y != by + sy * (half + 1); y += sy) tiles.append([ax + track * sx, y]);
	} else {
		if (adx < 4 + track || ady < 4 + track) return null;
		local row = ay + track * sy, column = bx - track * sx;
		for (local x = ax - sx * (half + 1); x != column; x += sx) tiles.append([x, row]);
		for (local y = row; y != by + sy * (half + 1); y += sy) tiles.append([column, y]);
	}
	local result = [];
	foreach (p in tiles) {
		if (p[0] < 3 || p[1] < 3 || p[0] > AIMap.GetMapSizeX() - 4 || p[1] > AIMap.GetMapSizeY() - 4) return null;
		result.append(AIMap.GetTileIndex(p[0], p[1]));
	}
	return result;
}

/** Construye (o prueba) una vía de metro con sus dos andenes y su depósito. */
function MetroRival::BuildTrack(tiles, join_a, join_b)
{
	local n = tiles.len(), length = this.PLATFORM;
	local ok = this.BuildPlatform(tiles[1], tiles[length], join_a) && this.BuildPlatform(tiles[n - length], tiles[n - 1], join_b);
	for (local i = length + 1; ok && i < n - length; i++) ok = AIRail.BuildRail(tiles[i - 1], tiles[i], tiles[i + 1]);
	return ok && AIRail.BuildRailDepot(tiles[0], tiles[1]);
}

function MetroRival::BuildPlatform(first, last, join)
{
	local along = AIMap.GetTileX(AITunnel.GetSurfaceTile(first)) != AIMap.GetTileX(AITunnel.GetSurfaceTile(last)) ? AIRail.RAILTRACK_NE_SW : AIRail.RAILTRACK_NW_SE;
	return AIRail.BuildRailStation(first < last ? first : last, along, 1, this.PLATFORM, join);
}

/** Las mismas casillas en un nivel del subsuelo; null si alguna no se puede usar. */
function MetroRival::AtLevel(tiles, level)
{
	local result = [];
	foreach (tile in tiles) {
		local below = AITunnel.GetUndergroundTile(tile, level);
		if (!AIMap.IsValidTile(below) || !AITunnel.CanBuildUnderground(below)) return null;
		result.append(below);
	}
	return result;
}

function MetroRival::TrackCost(tiles, join_a, join_b)
{
	local test = AITestMode();
	local account = AIAccounting();
	/* Sin plata suficiente también falla: se mira el precio igual. */
	if (!this.BuildTrack(tiles, join_a, join_b)) return -1;
	return account.GetCosts();
}

function MetroRival::ClearTrack(tiles)
{
	foreach (tile in tiles) AITile.DemolishTile(tile);
}

function MetroRival::OpenMetro(a, b)
{
	local ta = this.StopTile(a, AITown.GetLocation(b)), tb = this.StopTile(b, AITown.GetLocation(a));
	if (ta == null || tb == null) {
		AILog.Info("Falta un paradero en " + AITown.GetName(ta == null ? a : b));
		return false;
	}
	local surface = this.MetroTiles(ta, tb, 0);
	if (surface == null) {
		AILog.Info("Sin trazado de metro entre " + AITown.GetName(a) + " y " + AITown.GetName(b));
		this.Block("metro", a, b, 20);
		return false;
	}
	local top = 255;
	foreach (tile in surface) {
		local height = AITile.GetMinHeight(tile);
		if (height < top) top = height;
	}
	local train_cost = this.TrainCost();
	if (train_cost == null) return false;
	this.Need(this.Budget() - 1);
	local tiles = null, cost = -1;
	for (local level = top - 1; level > top - 8 && cost < 0; level--) {
		tiles = this.AtLevel(surface, level);
		if (tiles != null) cost = this.TrackCost(tiles, AIStation.STATION_NEW, AIStation.STATION_NEW);
	}
	if (cost < 0) {
		AILog.Info("Sin lugar para un metro entre " + AITown.GetName(a) + " y " + AITown.GetName(b) + ": " + (tiles == null ? "roca ocupada" : AIError.GetLastErrorString()));
		this.Block("metro", a, b, AIError.GetLastError() == AIError.ERR_NOT_ENOUGH_CASH ? 1 : 6);
		return false;
	}
	if (!this.Need(cost * 11 / 10 + train_cost)) {
		this.Block("metro", a, b, 1);
		return false;
	}
	if (!this.BuildTrack(tiles, AIStation.STATION_NEW, AIStation.STATION_NEW)) {
		AILog.Info("Metro no terminado: " + AIError.GetLastErrorString());
		this.ClearTrack(tiles);
		this.Block("metro", a, b, 2);
		return false;
	}
	local line = this.AddLine("metro", a, b, tiles[1], tiles[tiles.len() - 1], [tiles[0]], AIVehicle.VT_RAIL, [ta, tb], [tiles]);
	this.AddVehicle(line, tiles[0]);
	AILog.Info("Metro entre " + AITown.GetName(a) + " y " + AITown.GetName(b) + ", nivel " + AITunnel.GetTileLevel(tiles[0]) + ", " + tiles.len() + " casillas, costo " + cost);
	return true;
}

/** Otra vía al lado, con su tren, para una línea de metro donde espera mucha gente. */
function MetroRival::AddTrack(line)
{
	local level = AITunnel.GetTileLevel(line.ta);
	local surface = this.MetroTiles(line.stops[0], line.stops[1], line.paths.len());
	local train_cost = this.TrainCost();
	if (surface == null || train_cost == null) return false;
	local tiles = this.AtLevel(surface, level);
	if (tiles == null) return false;
	local join_a = AIStation.GetStationID(line.ta), join_b = AIStation.GetStationID(line.tb);
	this.Need(this.Budget() - 1);
	local cost = this.TrackCost(tiles, join_a, join_b);
	if (cost < 0 || !this.Need(cost * 11 / 10 + train_cost)) return false;
	if (!this.BuildTrack(tiles, join_a, join_b)) {
		this.ClearTrack(tiles);
		return false;
	}
	line.depots.append(tiles[0]);
	line.paths.append(tiles);
	AILog.Info("Vía " + line.paths.len() + " del metro entre " + AITown.GetName(line.a) + " y " + AITown.GetName(line.b));
	return this.AddVehicle(line, tiles[0]);
}

/** La mejor locomotora y el mejor vagón de pasajeros. */
function MetroRival::BestTrain()
{
	local rail = AIRail.GetCurrentRailType();
	local loco = null, loco_score = 0, wagon = null, wagon_score = 0;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.CanRunOnRail(engine, rail)) continue;
		if (AIEngine.IsWagon(engine)) {
			if (!AIEngine.CanRefitCargo(engine, this.passengers)) continue;
			local score = AIEngine.GetCargoType(engine) == this.passengers ? AIEngine.GetCapacity(engine) : 1;
			if (score > wagon_score) {
				wagon = engine;
				wagon_score = score;
			}
		} else if (AIEngine.HasPowerOnRail(engine, rail)) {
			local speed = AIEngine.GetMaxSpeed(engine);
			local score = speed * (AIEngine.GetPower(engine) + 500) / (AIEngine.GetPrice(engine) / 1000 + AIEngine.GetRunningCost(engine) / 100 + 10);
			if (score > loco_score) {
				loco = engine;
				loco_score = score;
			}
		}
	}
	return loco == null || wagon == null ? null : [loco, wagon];
}

function MetroRival::TrainCost()
{
	local train = this.BestTrain();
	return train == null ? null : AIEngine.GetPrice(train[0]) + AIEngine.GetPrice(train[1]) * this.PLATFORM * 2;
}

/* ---- Vehículos ---- */

/** Compra un vehículo para una línea y lo pone en marcha. */
function MetroRival::AddVehicle(line, depot)
{
	local vehicle;
	if (line.kind == "bus") {
		local engine = this.BestBus();
		if (engine == null || !this.Need(AIEngine.GetPrice(engine))) return false;
		vehicle = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(vehicle)) return false;
		if (AIEngine.GetCargoType(engine) != this.passengers) AIVehicle.RefitVehicle(vehicle, this.passengers);
	} else {
		local train = this.BestTrain();
		if (train == null || !this.Need(this.TrainCost())) return false;
		vehicle = AIVehicle.BuildVehicle(depot, train[0]);
		if (!AIVehicle.IsValidVehicle(vehicle)) {
			AILog.Info("Tren no comprado: " + AIError.GetLastErrorString());
			return false;
		}
		while (AIVehicle.GetLength(vehicle) < this.PLATFORM * 16) {
			local wagon = AIVehicle.BuildVehicle(depot, train[1]);
			if (!AIVehicle.IsValidVehicle(wagon)) break;
			if (AIEngine.GetCargoType(train[1]) != this.passengers) AIVehicle.RefitVehicle(wagon, this.passengers);
			if (AIVehicle.GetLength(vehicle) + AIVehicle.GetLength(wagon) > this.PLATFORM * 16 || !AIVehicle.MoveWagon(wagon, 0, vehicle, AIVehicle.GetNumWagons(vehicle) - 1)) {
				AIVehicle.SellVehicle(wagon);
				break;
			}
		}
	}
	AIOrder.AppendOrder(vehicle, line.ta, AIOrder.OF_NON_STOP_INTERMEDIATE);
	AIOrder.AppendOrder(vehicle, line.tb, AIOrder.OF_NON_STOP_INTERMEDIATE);
	if (AIOrder.GetOrderCount(vehicle) < 2) {
		AILog.Info("Órdenes rechazadas: " + AIError.GetLastErrorString());
		AIVehicle.SellVehicle(vehicle);
		return false;
	}
	AIGroup.MoveVehicle(line.group, vehicle);
	AIVehicle.StartStopVehicle(vehicle);
	line.added = AIDate.GetCurrentDate();
	return true;
}

/** Vende lo que ya llegó al depósito, y manda los que faltan. */
function MetroRival::SellVehicle(vehicle)
{
	if (AIVehicle.IsStoppedInDepot(vehicle)) return AIVehicle.SellVehicle(vehicle);
	if (!AIOrder.IsGotoDepotOrder(vehicle, AIOrder.ORDER_CURRENT)) AIVehicle.SendVehicleToDepot(vehicle);
	return false;
}

/** Revisa cada línea: agrega vehículos, renueva los viejos y cierra las que pierden. */
function MetroRival::ManageLines()
{
	local today = AIDate.GetCurrentDate();
	for (local i = this.lines.len() - 1; i >= 0; i--) {
		local line = this.lines[i];
		local vehicles = AIVehicleList_Group(line.group);
		if (line.closing) {
			local left = 0;
			foreach (vehicle, _ in vehicles) if (!this.SellVehicle(vehicle)) left++;
			if (left == 0) this.CloseLine(i);
			continue;
		}

		/* Cierra la línea si en su último año completo perdió plata. */
		local profit = 0, grown = 0, capacity = 0;
		foreach (vehicle, _ in vehicles) {
			if (AIVehicle.GetAge(vehicle) > 2 * 365) {
				profit += AIVehicle.GetProfitLastYear(vehicle);
				grown++;
			}
			local load = AIVehicle.GetCapacity(vehicle, this.passengers);
			if (load > capacity) capacity = load;
		}
		if (grown > 0 && today - line.since > 3 * 365 && profit < 0) {
			AILog.Info("Cierro la línea entre " + AITown.GetName(line.a) + " y " + AITown.GetName(line.b) + ": perdió " + (-profit));
			line.closing = true;
			continue;
		}

		/* Vende los viejos; más abajo se compra el reemplazo. */
		foreach (vehicle, _ in vehicles) {
			if (AIVehicle.GetAgeLeft(vehicle) < 100) this.SellVehicle(vehicle);
		}

		local count = vehicles.Count();
		if (count == 0) {
			this.AddVehicle(line, line.depots[0]);
			continue;
		}
		if (line.kind == "metro" && count < line.paths.len()) {
			/* Falta el tren de una vía: cada una tiene su depósito. */
			this.FillTracks(line, vehicles);
			continue;
		}

		/* Más vehículos donde espera mucha gente. */
		if (today - line.added < (line.kind == "metro" ? 300 : 45) || (grown > 0 && profit <= 0)) continue;
		local waiting = AIStation.GetCargoWaiting(AIStation.GetStationID(line.ta), this.passengers) + AIStation.GetCargoWaiting(AIStation.GetStationID(line.tb), this.passengers);
		if (line.kind == "bus") {
			if (count < this.MAX_BUSES && waiting > 2 * capacity) this.AddVehicle(line, line.depots[0]);
		} else if (line.paths.len() < this.MAX_TRACKS && waiting > 3 * capacity / 2) {
			if (!this.AddTrack(line)) line.added = today;
		}
	}
}

/** Pone un tren en una vía que no tiene. */
function MetroRival::FillTracks(line, vehicles)
{
	foreach (i, path in line.paths) {
		local used = false;
		foreach (vehicle, _ in vehicles) {
			local location = AIVehicle.GetLocation(vehicle);
			foreach (tile in path) if (tile == location) used = true;
		}
		if (used) continue;
		this.AddVehicle(line, line.depots[i]);
		return;
	}
}

/** Saca lo que queda de una línea sin vehículos: bajo tierra también cuesta mantención. */
function MetroRival::CloseLine(index)
{
	local line = this.lines[index];
	foreach (path in line.paths) this.ClearTrack(path);
	if (line.kind == "bus") {
		/* El depósito puede servir también a otra línea. */
		local shared = false;
		foreach (i, other in this.lines) if (i != index && other.kind == "bus" && other.depots[0] == line.depots[0]) shared = true;
		if (!shared) AIRoad.RemoveRoadDepot(line.depots[0]);
	}
	AIGroup.DeleteGroup(line.group);
	this.Block(line.kind, line.a, line.b, 10);
	this.lines.remove(index);
}
