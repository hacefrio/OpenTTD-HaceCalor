/*
 * La flota de carretera. Cada partida puede poner un máximo de buses y camiones por rival: el que tiene de más vende
 * los que menos ganan, y el que está cerca del máximo cambia los chicos por otros más grandes.
 */

/** Buses y camiones que tiene, sin contar los que va a vender. */
function MetroRival::RoadFleet()
{
	local vehicles = AIVehicleList();
	vehicles.Valuate(AIVehicle.GetVehicleType);
	vehicles.KeepValue(AIVehicle.VT_ROAD);
	return vehicles;
}

/** Cuántos buses o camiones más puede comprar. */
function MetroRival::RoadRoom()
{
	return AIVehicle.GetRoadVehicleLimit() - this.RoadFleet().Count();
}

/** Qué tan bueno es un modelo para una carga: gente por velocidad. */
function MetroRival::RoadScore(engine)
{
	return AIEngine.GetMaxSpeed(engine) * AIEngine.GetCapacity(engine);
}

/** Vende lo que sobra sobre el máximo, y de a poco cambia los modelos chicos. */
function MetroRival::ManageFleet()
{
	/* Los que ya se eligieron: al depósito, y se venden. */
	for (local i = this.leaving.len() - 1; i >= 0; i--) {
		local vehicle = this.leaving[i];
		if (!AIVehicle.IsValidVehicle(vehicle) || AIVehicle.GetVehicleType(vehicle) != AIVehicle.VT_ROAD || this.SellVehicle(vehicle)) this.leaving.remove(i);
	}
	if (this.leaving.len() >= 12) return;

	local fleet = this.RoadFleet(), limit = AIVehicle.GetRoadVehicleLimit();
	local over = fleet.Count() - this.leaving.len() - limit;
	if (over < -limit / 10) return;

	/* Cuántos quedan en cada línea: a ninguna se le quita el último. */
	local going = {}, sell = AIList(), left = {}, change = AIList(), bests = {};
	foreach (vehicle in this.leaving) going[vehicle] <- true;
	foreach (line in this.lines) {
		if (line.closing || (line.kind != "bus" && line.kind != "truck" && line.kind != "feeder")) continue;
		left[line.group] <- 0;
		local cargo = this.Cargo(line);
		if (!(cargo in bests)) {
			local best = this.BestRoadVehicle(cargo);
			bests[cargo] <- best == null ? 0 : this.RoadScore(best);
		}
		foreach (vehicle, _ in AIVehicleList_Group(line.group)) {
			if (vehicle in going) continue;
			left[line.group]++;
			if (AIVehicle.GetAge(vehicle) < 365) continue;
			sell.AddItem(vehicle, AIVehicle.GetProfitLastYear(vehicle));
			local score = this.RoadScore(AIVehicle.GetEngineType(vehicle));
			if (score * 14 / 10 < bests[cargo]) change.AddItem(vehicle, score);
		}
	}

	if (over > 0) {
		sell.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
		local n = 0;
		foreach (vehicle, _ in sell) {
			if (n >= over || n >= 8) break;
			local group = AIVehicle.GetGroupID(vehicle);
			if (!(group in left) || left[group] <= 1) continue;
			left[group]--;
			n++;
			this.leaving.append(vehicle);
			this.SellVehicle(vehicle);
		}
		if (n > 0) AILog.Info("Hay " + fleet.Count() + " buses y camiones, el máximo es " + limit + ": vendo " + n);
		else if (this.leaving.len() == 0) this.CloseWorstRoadLine();
		return;
	}

	/* Cerca del máximo, cada bus tiene que llevar más gente. */
	if (this.Budget() < 40000) return;
	change.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	change.KeepTop(2);
	foreach (vehicle, _ in change) {
		this.leaving.append(vehicle);
		this.SellVehicle(vehicle);
	}
}

/** Todas las líneas quedaron con un solo vehículo y todavía sobran: cierra la que menos gana. */
function MetroRival::CloseWorstRoadLine()
{
	local worst = null, worst_profit = 0;
	foreach (line in this.lines) {
		if (line.closing) {
			if (!this.IsTrain(line)) return;
			continue;
		}
		if ((line.kind != "bus" && line.kind != "truck") || AIDate.GetCurrentDate() - line.since < 2 * 365) continue;
		local profit = 0;
		foreach (vehicle, _ in AIVehicleList_Group(line.group)) profit += AIVehicle.GetProfitLastYear(vehicle);
		if (worst != null && profit >= worst_profit) continue;
		worst = line;
		worst_profit = profit;
	}
	if (worst == null) return;
	AILog.Info("Demasiados buses y camiones: cierro la línea entre " + this.LineName(worst));
	worst.closing = true;
}
