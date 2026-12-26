/*
 * Trenes largos: una sola vía por la superficie que pasa por muchas ciudades, y crece ciudad por ciudad.
 *
 * Cada estación tiene dos andenes: por la fila 0 pasan los trenes que van hacia adelante y por la fila 1 los que
 * vuelven. Así se cruzan en las estaciones, aunque entre ellas haya una sola vía. Las señales no dejan salir a un tren
 * si no tiene libre la vía y el andén siguiente; por eso nunca puede haber más trenes que estaciones.
 *
 * Columnas de una estación, hacia adelante: -3 vía, -2 desvío, -1 señal, 0 a 3 andenes, 4 señal, 5 desvío, 6 vía.
 * En la primera, los depósitos van en la columna -1, detrás de los andenes.
 */

/** Casilla de una estación. */
function MetroRival::Spot(site, column, row)
{
	return site.base + site.step * column + site.side * row;
}

/** Las casillas que ocupa una estación, con sus desvíos. */
function MetroRival::Footprint(site)
{
	local tiles = [];
	for (local column = -3; column <= 6; column++) {
		tiles.append(this.Spot(site, column, 0));
		tiles.append(this.Spot(site, column, 1));
	}
	return tiles;
}

/** Los mejores lugares para una estación en un pueblo, mirando de from hacia to. */
function MetroRival::ExpressSites(town, from, to)
{
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_TRAIN);
	local centre = AITown.GetLocation(town), reach = 12 + AITown.GetPopulation(town) / 400;
	if (reach > 36) reach = 36;
	local cx = AIMap.GetTileX(centre), cy = AIMap.GetTileY(centre), margin = 14;
	local x0 = max(margin, cx - reach), y0 = max(margin, cy - reach);
	local x1 = min(AIMap.GetMapSizeX() - margin, cx + reach), y1 = min(AIMap.GetMapSizeY() - margin, cy + reach);
	if (x0 >= x1 || y0 >= y1) return [];

	local dx = AIMap.GetTileX(to) - AIMap.GetTileX(from), dy = AIMap.GetTileY(to) - AIMap.GetTileY(from);
	local step_x = AIMap.GetTileIndex(1, 0), step_y = AIMap.GetTileIndex(0, 1);
	/* Primero en el sentido en que más avanza la línea. */
	local result = [];
	foreach (along_x in abs(dx) > abs(dy) ? [true, false] : [false, true]) {
		/* Solo donde cabe entera: 10 casillas de largo y 2 de ancho, desde su esquina de arriba. */
		local corners = AITileList();
		corners.AddRectangle(AIMap.GetTileIndex(x0, y0), AIMap.GetTileIndex(x1, y1));
		corners.Valuate(AITile.IsBuildableRectangle, along_x ? 10 : 2, along_x ? 2 : 10);
		corners.KeepValue(1);
		corners.Valuate(AITile.GetCargoAcceptance, this.passengers, along_x ? 10 : 2, along_x ? 2 : 10, radius - 2);
		corners.KeepAboveValue(7);
		corners.Valuate(AITile.GetCargoProduction, this.passengers, along_x ? 10 : 2, along_x ? 2 : 10, radius - 2);
		corners.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
		corners.KeepTop(80);
		local along = along_x ? step_x : step_y, across = along_x ? step_y : step_x;
		local back = along_x ? dx < 0 : dy < 0, found = 0;
		foreach (corner, _ in corners) {
			if (found >= 2) break;
			local near = false;
			foreach (site in result) if (AIMap.DistanceManhattan(site.base, corner) < 8) near = true;
			if (near) continue;
			foreach (other_row in [false, true]) {
				local site = { base = corner + along * (back ? 6 : 3) + (other_row ? across : 0), step = back ? -along : along, side = other_row ? -across : across };
				if (!this.FitsExpress(site)) continue;
				/* Que la gente alcance los andenes, no solo los desvíos. */
				if (AITile.GetCargoAcceptance(site.base + site.step * 2, this.passengers, 1, 1, radius) < 8) continue;
				result.append(site);
				found++;
				break;
			}
		}
	}
	return result;
}

/** ¿Cabe una estación aquí? El suelo tiene que ser parejo, o poder emparejarse. */
function MetroRival::FitsExpress(site)
{
	local low = 255, high = 0;
	foreach (tile in this.Footprint(site)) {
		if (!AITile.IsBuildable(tile)) return false;
		local bottom = AITile.GetMinHeight(tile), top = AITile.GetMaxHeight(tile);
		if (bottom < low) low = bottom;
		if (top > high) high = top;
		if (high - low > 1) return false;
	}
	local test = AITestMode();
	/* En terreno parejo se prueba la estación misma: el pueblo puede decir que no. */
	if (low == high) return this.BuildExpressPlatforms(site) || AIError.GetLastError() == AIError.ERR_NOT_ENOUGH_CASH;
	return low > 0 && this.LevelExpress(site);
}

function MetroRival::LevelExpress(site)
{
	local tiles = this.Footprint(site), flat = true, height = AITile.GetMinHeight(tiles[0]);
	foreach (tile in tiles) if (AITile.GetSlope(tile) != AITile.SLOPE_FLAT || AITile.GetMinHeight(tile) != height) flat = false;
	if (flat) return true;
	/* Se emparejan esquinas, no casillas: por eso una más allá. */
	local x0 = 99999, y0 = 99999, x1 = 0, y1 = 0;
	foreach (tile in tiles) {
		local x = AIMap.GetTileX(tile), y = AIMap.GetTileY(tile);
		if (x < x0) x0 = x;
		if (y < y0) y0 = y;
		if (x > x1) x1 = x;
		if (y > y1) y1 = y;
	}
	return AITile.LevelTiles(AIMap.GetTileIndex(x0, y0), AIMap.GetTileIndex(x1 + 1, y1 + 1)) || AIError.GetLastError() == AITile.ERR_AREA_ALREADY_FLAT;
}

function MetroRival::BuildExpressPlatforms(site)
{
	local along = abs(site.step) == 1 ? AIRail.RAILTRACK_NE_SW : AIRail.RAILTRACK_NW_SE;
	local corner = this.Spot(site, 0, 0);
	foreach (tile in [this.Spot(site, 3, 0), this.Spot(site, 0, 1), this.Spot(site, 3, 1)]) if (tile < corner) corner = tile;
	return AIRail.BuildRailStation(corner, along, 2, this.PLATFORM, AIStation.STATION_NEW);
}

/** Construye (o prueba) una estación con sus señales y desvíos; first si es donde parte la línea. */
function MetroRival::BuildExpressStation(site, first)
{
	if (!this.LevelExpress(site)) return false;
	local one_way = AIRail.SIGNALTYPE_PBS_ONEWAY, both = AIRail.SIGNALTYPE_PBS;
	if (!this.BuildExpressPlatforms(site)) return false;
	/* Hacia adelante. */
	if (!this.BuildThroat(site, 4, 5, 6, 3)) return false;
	if (!this.PutSignal(site, 4, 0, 5, first ? both : one_way)) return false;
	if (first) return this.PutSignal(site, 4, 1, 5, both) && AIRail.BuildRailDepot(this.Spot(site, -1, 0), this.Spot(site, 0, 0)) && AIRail.BuildRailDepot(this.Spot(site, -1, 1), this.Spot(site, 0, 1));
	/* Hacia atrás: mientras sea la última, los trenes se dan vuelta en la fila 0. */
	return this.BuildThroat(site, -1, -2, -3, 0) && this.PutSignal(site, -1, 0, -2, both) && this.PutSignal(site, -1, 1, -2, one_way);
}

/** Las dos vías que salen de los andenes y se juntan en una. */
function MetroRival::BuildThroat(site, signal, turn, beyond, platform)
{
	return AIRail.BuildRail(this.Spot(site, platform, 0), this.Spot(site, signal, 0), this.Spot(site, turn, 0))
		&& AIRail.BuildRail(this.Spot(site, signal, 0), this.Spot(site, turn, 0), this.Spot(site, beyond, 0))
		&& AIRail.BuildRail(this.Spot(site, platform, 1), this.Spot(site, signal, 1), this.Spot(site, turn, 1))
		&& AIRail.BuildRail(this.Spot(site, signal, 1), this.Spot(site, turn, 1), this.Spot(site, turn, 0))
		&& AIRail.BuildRail(this.Spot(site, turn, 1), this.Spot(site, turn, 0), this.Spot(site, beyond, 0));
}

/** Una señal para los trenes que salen del andén hacia la columna ahead. */
function MetroRival::PutSignal(site, column, row, ahead, type)
{
	/* La señal mira hacia el tren: su frente es la casilla de donde viene. */
	return AIRail.BuildSignal(this.Spot(site, column, row), this.Spot(site, 2 * column - ahead, row), type);
}

/** El camino entre dos estaciones: desde el desvío de una hasta el de la otra, o null. */
function MetroRival::ExpressPath(from, to)
{
	local start = [], goal = [], avoid = {};
	for (local i = 1; i <= 6; i++) start.append(this.Spot(from, i, 0));
	for (local i = 2; i >= -3; i--) goal.append(this.Spot(to, i, 0));
	foreach (site in [from, to]) foreach (tile in this.Footprint(site)) avoid[tile] <- true;
	delete avoid[this.Spot(from, 6, 0)];
	delete avoid[this.Spot(to, -3, 0)];
	local whole = this.FindRail(start, goal, avoid);
	return whole == null ? null : whole.slice(this.PLATFORM, whole.len() - this.PLATFORM + 1);
}

/** Construye (o prueba) la vía entre dos estaciones. Las puntas del camino ya son de las estaciones. */
function MetroRival::BuildExpressPath(path)
{
	local n = path.len();
	for (local i = 1; i < n - 2; i++) {
		if (AIMap.DistanceManhattan(path[i], path[i + 1]) > 1 && !this.BuildRailBridge(path[i], path[i + 1])) return false;
	}
	for (local i = 1; i < n - 1; i++) {
		if (AIMap.DistanceManhattan(path[i], path[i + 1]) > 1 || AIMap.DistanceManhattan(path[i - 1], path[i]) > 1) continue;
		local ok = false;
		for (local tries = 0; tries < 8 && !ok; tries++) {
			ok = AIRail.BuildRail(path[i - 1], path[i], path[i + 1]);
			if (!ok && AIError.GetLastError() == AIError.ERR_VEHICLE_IN_THE_WAY) this.Sleep(15); else break;
		}
		if (!ok) return false;
	}
	return true;
}

/** Los pueblos por donde puede seguir una línea que ya pasa por otros, el mejor primero. */
function MetroRival::NextTowns(towns)
{
	local served = {};
	foreach (line in this.lines) if (line.kind == "express") foreach (town in line.towns) served[town] <- true;
	foreach (town in towns) served[town] <- true;
	local first = AITown.GetLocation(towns[0]), last = AITown.GetLocation(towns.top());
	local so_far = AIMap.DistanceManhattan(first, last), result = AIPriorityQueue();
	foreach (town, people in this.BigTowns()) {
		if (town in served) continue;
		local distance = AITown.GetDistanceManhattanToTile(town, last);
		if (distance < 22 || distance > 85 || this.IsBlocked("express", towns.top(), town)) continue;
		/* Que avance: cada ciudad más lejos de donde parte la línea. */
		if (towns.len() > 1 && AITown.GetDistanceManhattanToTile(town, first) < so_far + distance / 4) continue;
		result.Insert(town, -(people + 300) * 10 / (distance + 25));
	}
	return result;
}

function MetroRival::BigTowns()
{
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(250);
	return towns;
}

/** Abre una línea larga: parte con dos ciudades y sigue mientras alcance la plata. */
function MetroRival::OpenExpress()
{
	if (this.Budget() < 90000 || this.TrainCost() == null) return false;
	local served = {};
	foreach (line in this.lines) if (line.kind == "express") foreach (town in line.towns) served[town] <- true;
	local starts = AIPriorityQueue();
	foreach (town, people in this.BigTowns()) {
		if (town in served) continue;
		/* Mejor desde un borde del mapa: así queda más espacio para crecer. */
		local x = AIMap.GetTileX(AITown.GetLocation(town)) * 100 / AIMap.GetMapSizeX() - 50, y = AIMap.GetTileY(AITown.GetLocation(town)) * 100 / AIMap.GetMapSizeY() - 50;
		starts.Insert(town, -people * (40 + abs(x) + abs(y)) / 100);
	}
	for (local tries = 0; tries < 4 && !starts.IsEmpty(); tries++) {
		local a = starts.Pop(), nexts = this.NextTowns([a]);
		for (local more = 0; more < 2 && !nexts.IsEmpty(); more++) {
			local b = nexts.Pop();
			local line = this.StartExpress(a, b);
			if (line == null) {
				if (this.broke) return false;
				continue;
			}
			while (line.towns.len() < 4 && this.ExtendExpress(line));
			this.AddVehicle(line, line.depots[0]);
			this.Announce(AICompany.LK_EXPRESS, line);
			return true;
		}
	}
	return false;
}

/** Las primeras dos estaciones de una línea, o null; broke dice si solo faltó plata. */
function MetroRival::StartExpress(a, b)
{
	this.broke = false;
	local pa = AITown.GetLocation(a), pb = AITown.GetLocation(b);
	local starts = this.ExpressSites(a, pa, pb), ends = this.ExpressSites(b, pa, pb), looked = 0;
	/* Primero los mejores lugares de cada pueblo, después las otras combinaciones. */
	for (local sum = 0; sum < 7; sum++) for (local i = 0; i <= sum; i++) {
		if (i >= starts.len() || sum - i >= ends.len()) continue;
		if (++looked > 5) break;
		local from = starts[i], to = ends[sum - i];
		local path = this.ExpressPath(from, to);
		if (path == null) continue;
		if (!this.PayExpress(path, [from, to], this.TrainCost())) return null;
		local step = !this.BuildExpressStation(from, true) ? "first station" : !this.BuildExpressStation(to, false) ? "second station" : !this.BuildExpressPath(path) ? "track" : null;
		if (step != null) {
			AILog.Info("Long railway not finished, " + step + ": " + AIError.GetLastErrorString());
			this.ClearTrack(path);
			this.ClearExpress(from);
			this.ClearExpress(to);
			continue;
		}
		local line = this.AddLine("express", a, b, this.Spot(from, 0, 0), this.Spot(to, 0, 0), [this.Spot(from, -1, 0), this.Spot(from, -1, 1)], AIVehicle.VT_RAIL, [], [path]);
		line.towns <- [a, b];
		line.sites <- [from, to];
		AILog.Info("Long railway between " + this.LineName(line) + ", " + path.len() + " tiles");
		return line;
	}
	AILog.Info("No long railway between " + AITown.GetName(a) + " and " + AITown.GetName(b) + ": " + starts.len() + " and " + ends.len() + " places");
	this.Block("express", a, b, 4);
	return null;
}

/** Junta la plata para una vía, sus estaciones nuevas y algo más. */
function MetroRival::PayExpress(path, sites, extra)
{
	this.Need(this.Budget() - 1);
	local cost;
	{
		local test = AITestMode();
		local account = AIAccounting();
		this.BuildExpressPath(path);
		cost = account.GetCosts();
	}
	/* Las pruebas en terreno vacío no cuentan los desvíos: una estación completa sale unas veinte vías. */
	cost += sites.len() * (20 * AIRail.GetBuildCost(AIRail.GetCurrentRailType(), AIRail.BT_TRACK) + 8 * AIRail.GetBuildCost(AIRail.GetCurrentRailType(), AIRail.BT_STATION) + 6 * AIRail.GetBuildCost(AIRail.GetCurrentRailType(), AIRail.BT_SIGNAL) + 3000);
	if (this.Need(cost * 6 / 5 + extra)) return true;
	this.broke = true;
	return false;
}

/** Agrega una ciudad más al final de la línea. */
function MetroRival::ExtendExpress(line)
{
	this.UseRailOf(line.ta);
	this.broke = false;
	local last = line.towns.top(), from = line.sites.top(), nexts = this.NextTowns(line.towns);
	for (local tries = 0; tries < 5 && !nexts.IsEmpty(); tries++) {
		local town = nexts.Pop(), looked = 0;
		foreach (to in this.ExpressSites(town, AITown.GetLocation(last), AITown.GetLocation(town))) {
			if (++looked > 3) break;
			local path = this.ExpressPath(from, to);
			if (path == null) continue;
			if (!this.PayExpress(path, [to], this.TrainCost())) return false;
			local step = !this.BuildExpressStation(to, false) ? "station" : !this.BuildExpressPath(path) ? "track" : null;
			if (step != null) {
				AILog.Info("Extension not finished, " + step + ": " + AIError.GetLastErrorString());
				this.ClearTrack(path.slice(1));
				this.ClearExpress(to);
				continue;
			}
			line.paths.append(path);
			line.sites.append(to);
			line.towns.append(town);
			line.b = town;
			line.tb = this.Spot(to, 0, 0);
			/* Las órdenes son de ida y vuelta: la ciudad nueva va en el medio, y después se vuelve a la que era la última. */
			local vehicles = AIVehicleList_Group(line.group);
			if (vehicles.Count() > 0) {
				local one = vehicles.Begin(), at = line.sites.len() - 1;
				AIOrder.InsertOrder(one, at, line.tb, AIOrder.OF_NON_STOP_INTERMEDIATE);
				if (at > 1) AIOrder.InsertOrder(one, at + 1, this.Spot(from, 0, 0), AIOrder.OF_NON_STOP_INTERMEDIATE);
			}
			AILog.Info("The line from " + AITown.GetName(line.a) + " reaches " + AITown.GetName(town) + ": " + line.towns.len() + " towns");
			return true;
		}
		this.Block("express", last, town, 2);
	}
	return false;
}

/** Las órdenes de un tren largo: todas las estaciones de ida, y de vuelta. */
function MetroRival::OrderExpress(vehicle, line)
{
	local n = line.sites.len();
	for (local i = 0; i < n; i++) AIOrder.AppendOrder(vehicle, this.Spot(line.sites[i], 0, 0), AIOrder.OF_NON_STOP_INTERMEDIATE);
	for (local i = n - 2; i > 0; i--) AIOrder.AppendOrder(vehicle, this.Spot(line.sites[i], 0, 0), AIOrder.OF_NON_STOP_INTERMEDIATE);
}

/** Más trenes o más ciudades para una línea que ya anda. */
function MetroRival::ManageExpress(line, count, capacity)
{
	local waiting = 0;
	foreach (site in line.sites) waiting += AIStation.GetCargoWaiting(AIStation.GetStationID(this.Spot(site, 0, 0)), this.passengers);
	/* Nunca más trenes que tramos: si no, no tendrían dónde cruzarse. */
	local most = line.sites.len() - 1;
	if (count < most && waiting > (count < (most + 1) / 2 ? capacity / 4 : capacity)) this.AddVehicle(line, line.depots[count % 2]);
}

/** Alargar las líneas que tiene, y abrir otra cuando ya no crecen; most es cuántas puede tener. */
function MetroRival::ExpandExpress(most = 1000)
{
	foreach (line in this.lines) {
		if (line.kind != "express" || line.closing || line.towns.len() >= this.level * 6) continue;
		if (this.Budget() > 60000 && this.ExtendExpress(line)) return true;
		/* Si solo faltó plata, se junta para la próxima ciudad. */
		if (this.broke) return false;
		/* Mientras le falten trenes, la plata es para ellos. */
		if (AIVehicleList_Group(line.group).Count() < line.sites.len() / 2) return false;
	}
	return this.CountLines("express", null) < most && this.OpenExpress();
}

function MetroRival::ClearExpress(site)
{
	this.ClearTrack(this.Footprint(site));
}
