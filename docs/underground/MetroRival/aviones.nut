/* Aviones entre ciudades lejanas. Los aeropuertos se comparten entre las líneas y crecen cuando no dan abasto. */

function MetroRival::BestPlane(big)
{
	local best = null, best_score = 0;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_AIR)) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.CanRefitCargo(engine, this.passengers)) continue;
		local type = AIEngine.GetPlaneType(engine);
		if (type == AIAirport.PT_HELICOPTER || (type == AIAirport.PT_BIG_PLANE && !big)) continue;
		if (AIEngine.GetPrice(engine) > this.Budget()) continue;
		local score = AIEngine.GetMaxSpeed(engine) * AIEngine.GetCapacity(engine);
		if (score > best_score) {
			best = engine;
			best_score = score;
		}
	}
	return best;
}

/** El aeropuerto que ya tiene en un pueblo; null si no hay. */
function MetroRival::AirportOf(town)
{
	foreach (line in this.lines) {
		if (line.kind != "air" || line.closing) continue;
		if (line.a == town && this.IsOwn(line.ta)) return line.ta;
		if (line.b == town && this.IsOwn(line.tb)) return line.tb;
	}
	return null;
}

/** El mejor aeropuerto que se puede pagar sin quedar en la calle. */
function MetroRival::AirportTypes()
{
	local types = [];
	foreach (type in [AIAirport.AT_INTERNATIONAL, AIAirport.AT_METROPOLITAN, AIAirport.AT_LARGE, AIAirport.AT_COMMUTER, AIAirport.AT_SMALL]) {
		if (AIAirport.IsValidAirportType(type) && AIAirport.GetPrice(type) * 6 < this.Budget()) types.append(type);
	}
	if (types.len() == 0) {
		foreach (type in [AIAirport.AT_SMALL, AIAirport.AT_COMMUTER, AIAirport.AT_LARGE]) if (types.len() == 0 && AIAirport.IsValidAirportType(type)) types.append(type);
	}
	return types;
}

/** ¿Pueden bajar ahí los aviones grandes? */
function MetroRival::TakesBig(airport)
{
	local type = AIAirport.GetAirportType(airport);
	return type != AIAirport.AT_SMALL && type != AIAirport.AT_COMMUTER;
}

/** Busca lugar para un aeropuerto cerca de un pueblo y lo construye; devuelve su casilla. */
function MetroRival::BuildAirportAt(town, only_test)
{
	local centre = AITown.GetLocation(town);
	local cx = AIMap.GetTileX(centre), cy = AIMap.GetTileY(centre);
	foreach (type in this.AirportTypes()) {
		local w = AIAirport.GetAirportWidth(type), h = AIAirport.GetAirportHeight(type), radius = AIAirport.GetAirportCoverageRadius(type);
		local sites = AITileList();
		local reach = 14 + AITown.GetPopulation(town) / 800;
		if (reach > 24) reach = 24;
		local x0 = max(2, cx - reach - w), y0 = max(2, cy - reach - h);
		local x1 = min(AIMap.GetMapSizeX() - w - 3, cx + reach), y1 = min(AIMap.GetMapSizeY() - h - 3, cy + reach);
		if (x0 >= x1 || y0 >= y1) continue;
		sites.AddRectangle(AIMap.GetTileIndex(x0, y0), AIMap.GetTileIndex(x1, y1));
		sites.Valuate(AITile.IsBuildableRectangle, w, h);
		sites.KeepValue(1);
		sites.Valuate(AITile.GetCargoAcceptance, this.passengers, w, h, radius);
		sites.KeepAboveValue(15);
		sites.Valuate(AITile.GetCargoProduction, this.passengers, w, h, radius);
		sites.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
		sites.KeepTop(60);
		foreach (tile, _ in sites) {
			if (only_test) {
				local test = AITestMode();
				if (AIAirport.BuildAirport(tile, type, AIStation.STATION_NEW)) return tile;
			} else if (AIAirport.BuildAirport(tile, type, AIStation.STATION_NEW)) {
				return tile;
			}
		}
	}
	return null;
}

function max(a, b) { return a > b ? a : b; }
function min(a, b) { return a < b ? a : b; }

function MetroRival::OpenAir(a, b)
{
	local ta = this.AirportOf(a), tb = this.AirportOf(b);
	/* Un extremo puede ser el aeropuerto abierto de otra empresa; el otro es propio, porque ahí se compran los aviones. */
	local guest = false;
	if (tb == null && this.OpenAirportOf(b) != null) {
		tb = this.OpenAirportOf(b);
		guest = true;
	} else if (ta == null && this.OpenAirportOf(a) != null) {
		local town = a;
		a = b;
		b = town;
		ta = tb;
		tb = this.OpenAirportOf(b);
		guest = true;
	}
	local old_a = ta != null, old_b = tb != null;
	local engine = this.BestPlane(false);
	if (engine == null) engine = this.BestPlane(true);
	if (engine == null) return false;
	this.Need(this.Budget() - 1);
	/* Primero mira si caben los dos, para no dejar uno solo. */
	if ((!old_a && this.BuildAirportAt(a, true) == null) || (!old_b && this.BuildAirportAt(b, true) == null)) {
		this.Block("air", a, b, 3);
		return false;
	}
	if (!old_a) ta = this.BuildAirportAt(a, false);
	if (ta != null && !old_b) tb = this.BuildAirportAt(b, false);
	if (ta == null || tb == null || AIEngine.GetPrice(engine) > this.Budget()) {
		AILog.Info("Airports not finished between " + AITown.GetName(a) + " and " + AITown.GetName(b) + ": " + AIError.GetLastErrorString());
		if (!old_a && ta != null) AIAirport.RemoveAirport(ta);
		if (!old_b && tb != null) AIAirport.RemoveAirport(tb);
		this.Block("air", a, b, 2);
		return false;
	}
	local line = this.AddLine("air", a, b, ta, tb, [AIAirport.GetHangarOfAirport(ta)], AIVehicle.VT_AIR, [ta, tb], []);
	line.extra <- [];
	if (!this.AddVehicle(line, line.depots[0])) {
		line.closing = true;
		return false;
	}
	AILog.Info("Aircraft between " + this.LineName(line) + (guest ? " (with the open airport of another company)" : old_a || old_b ? " (with an airport it already had)" : ""));
	this.Announce(AICompany.LK_AIR, line);
	return true;
}

/** Otro aeropuerto pegado al que ya hay, en la misma estación: el mod lo permite. */
function MetroRival::GrowAirport(line, airport)
{
	if (!this.IsOwn(airport)) return false;
	local station = AIStation.GetStationID(airport);
	local old = AIAirport.GetAirportType(airport);
	local ow = AIAirport.GetAirportWidth(old), oh = AIAirport.GetAirportHeight(old);
	local ax = AIMap.GetTileX(airport), ay = AIMap.GetTileY(airport);
	foreach (type in this.AirportTypes()) {
		local w = AIAirport.GetAirportWidth(type), h = AIAirport.GetAirportHeight(type);
		for (local x = ax - w; x <= ax + ow; x++) for (local y = ay - h; y <= ay + oh; y++) {
			if (x < 2 || y < 2 || x + w > AIMap.GetMapSizeX() - 3 || y + h > AIMap.GetMapSizeY() - 3) continue;
			local tile = AIMap.GetTileIndex(x, y);
			if (!AITile.IsBuildableRectangle(tile, w, h) || !AIAirport.BuildAirport(tile, type, station)) continue;
			line.extra.append(tile);
			AILog.Info("Another airport at " + AIBaseStation.GetName(station));
			return true;
		}
	}
	return false;
}

/** Más aviones donde espera gente, y más aeropuerto cuando ya no caben. */
function MetroRival::ManageAir(line, count, waiting, capacity)
{
	local room = 2 + this.level * (1 + line.extra.len());
	if (waiting < 2 * capacity) return;
	if (count < room) {
		this.AddVehicle(line, line.depots[0]);
	} else if (line.extra.len() < 3 && this.Budget() > 150000) {
		if (!this.GrowAirport(line, line.ta) && !this.GrowAirport(line, line.tb)) line.added = AIDate.GetCurrentDate() + 365;
	}
}

function MetroRival::CloseAir(index)
{
	local line = this.lines[index];
	foreach (tile in line.extra) AIAirport.RemoveAirport(tile);
	foreach (tile in [line.ta, line.tb]) {
		if (!this.IsOwn(tile)) continue;
		/* Si otras empresas lo usan, se queda. */
		local used = AIStation.GetConnectingVehicleCount(AIStation.GetStationID(tile), AIVehicle.VT_AIR, false) > 0;
		foreach (i, other in this.lines) if (i != index && other.kind == "air" && (other.ta == tile || other.tb == tile)) used = true;
		if (!used) AIAirport.RemoveAirport(tile);
	}
}
