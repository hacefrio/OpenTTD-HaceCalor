/*
 * Metro de ejemplo: muestra cómo una IA usa el subsuelo con AITunnel.
 *  1. Busca una ladera cerca de un pueblo grande.
 *  2. Construye una rampa (AITunnel.BuildUndergroundRamp) que entra en el cerro.
 *  3. Bajo tierra: vía, una estación de 3 casillas y un depósito.
 *  4. En la superficie: vía y otra estación delante de la rampa.
 *  5. Un tren de pasajeros va y viene entre las dos estaciones.
 */
class MetroDemo extends AIController {
	built = false;
	tries = 0;
}

function MetroDemo::Save()
{
	return { built = this.built };
}

function MetroDemo::Load(version, data)
{
	if ("built" in data) this.built = data.built;
}

function MetroDemo::Start()
{
	AICompany.SetName("Metro de ejemplo");
	AICompany.SetLoanAmount(AICompany.GetMaxLoanAmount());
	local types = AIRailTypeList();
	AIRail.SetCurrentRailType(types.Begin());
	AILog.Info("Subsuelo: niveles " + AITunnel.GetHighestUndergroundLevel() + " a " + AITunnel.GetLowestUndergroundLevel());

	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	if (!this.built) foreach (town, population in towns) {
		if (this.TryTown(town)) {
			this.built = true;
			break;
		}
	}
	AILog.Info(this.built ? "Metro construido" : "No se encontro donde construir el metro");
	while (true) this.Sleep(500);
}

/** The offset to the next tile in a direction, from a tile to a neighbour. */
function MetroDemo::Step(from, to)
{
	return to - from;
}

function MetroDemo::TryTown(town)
{
	local centre = AITown.GetLocation(town);
	local tiles = AITileList();
	tiles.AddRectangle(centre - AIMap.GetTileIndex(14, 14), centre + AIMap.GetTileIndex(14, 14));
	tiles.Valuate(AITile.GetSlope);
	foreach (tile, slope in tiles) {
		if (slope != AITile.SLOPE_NE && slope != AITile.SLOPE_SE && slope != AITile.SLOPE_SW && slope != AITile.SLOPE_NW) continue;
		if (this.TryRamp(tile)) return true;
	}
	return false;
}

function MetroDemo::TryRamp(ramp)
{
	{
		local test = AITestMode();
		if (!AITunnel.BuildUndergroundRamp(AIVehicle.VT_RAIL, ramp)) {
			if (this.tries++ < 5) AILog.Info("Rampa no posible en " + AIMap.GetTileX(ramp) + "x" + AIMap.GetTileY(ramp) + ": " + AIError.GetLastErrorString());
			return false;
		}
	}
	if (!AITunnel.BuildUndergroundRamp(AIVehicle.VT_RAIL, ramp)) {
		AILog.Info("Rampa no construida: " + AIError.GetLastErrorString());
		return false;
	}

	/* The ramp comes out one tile further, one level lower. */
	local exit = AITunnel.GetOtherTunnelEnd(ramp);
	local d = AITunnel.GetSurfaceTile(exit) - ramp;
	local track = (d == 1 || d == -1) ? AIRail.RAILTRACK_NE_SW : AIRail.RAILTRACK_NW_SE;

	local u1 = exit + d, u2 = exit + 2 * d, u4 = exit + 4 * d, depot = exit + 5 * d;
	local s1 = ramp - d, s2 = ramp - 2 * d, s4 = ramp - 4 * d;
	local ok = true;
	{
		/* Try everything first, so nothing is left half built. */
		local test = AITestMode();
		local failed = null;
		if (!AIRail.BuildRail(exit, u1, u2)) failed = "via bajo tierra";
		else if (!AIRail.BuildRailStation(u2 < u4 ? u2 : u4, track, 1, 3, AIStation.STATION_NEW)) failed = "estacion bajo tierra";
		else if (!AIRail.BuildRailDepot(depot, u4)) failed = "deposito";
		else if (!AIRail.BuildRail(ramp, s1, s2)) failed = "via en superficie";
		else if (!AIRail.BuildRailStation(s2 < s4 ? s2 : s4, track, 1, 3, AIStation.STATION_NEW)) failed = "estacion en superficie";
		if (failed != null) {
			if (this.tries++ < 8) AILog.Info("Aqui no: no se puede construir " + failed + " (" + AIError.GetLastErrorString() + ")");
			ok = false;
		}
	}
	if (!ok) {
		AITunnel.RemoveTunnel(ramp);
		return false;
	}
	AILog.Info("Rampa en " + AIMap.GetTileX(ramp) + "x" + AIMap.GetTileY(ramp) + ", sale en el nivel " + AITunnel.GetTileLevel(exit));
	AIRail.BuildRail(exit, u1, u2);
	AIRail.BuildRailStation(u2 < u4 ? u2 : u4, track, 1, 3, AIStation.STATION_NEW);
	AIRail.BuildRailDepot(depot, u4);
	AIRail.BuildRail(ramp, s1, s2);
	AIRail.BuildRailStation(s2 < s4 ? s2 : s4, track, 1, 3, AIStation.STATION_NEW);

	this.BuildTrain(depot, u2, s2);
	return true;
}

function MetroDemo::BuildTrain(depot, under, surface)
{
	local rail = AIRail.GetCurrentRailType();
	local engines = AIEngineList(AIVehicle.VT_RAIL);
	engines.Valuate(AIEngine.IsBuildable);
	engines.KeepValue(1);
	local loco = null, wagon = null, passengers = null;
	local cargos = AICargoList();
	foreach (cargo, _ in cargos) {
		if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS)) passengers = cargo;
	}
	foreach (engine, _ in engines) {
		if (!AIEngine.CanRunOnRail(engine, rail)) continue;
		if (AIEngine.IsWagon(engine)) {
			if (wagon == null && passengers != null && AIEngine.CanRefitCargo(engine, passengers)) wagon = engine;
		} else if (loco == null && AIEngine.HasPowerOnRail(engine, rail)) {
			loco = engine;
		}
	}
	if (loco == null) {
		AILog.Warning("No hay locomotora");
		return;
	}
	local train = AIVehicle.BuildVehicle(depot, loco);
	if (!AIVehicle.IsValidVehicle(train)) {
		AILog.Warning("No se pudo comprar el tren: " + AIError.GetLastErrorString());
		return;
	}
	if (wagon != null) {
		for (local i = 0; i < 2; i++) {
			local w = AIVehicle.BuildVehicle(depot, wagon);
			if (AIVehicle.IsValidVehicle(w)) {
				AIVehicle.RefitVehicle(w, passengers);
				AIVehicle.MoveWagon(w, 0, train, 0);
			}
		}
	}
	AIOrder.AppendOrder(train, under, AIOrder.OF_NONE);
	AIOrder.AppendOrder(train, surface, AIOrder.OF_NONE);
	AIVehicle.StartStopVehicle(train);
	AILog.Info("Tren en marcha entre el subsuelo y la superficie");
}
