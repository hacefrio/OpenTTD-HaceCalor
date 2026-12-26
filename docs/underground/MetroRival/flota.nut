/*
 * La flota de carretera. Cada partida puede poner un máximo de buses y camiones por rival: el que tiene de más vende
 * los que menos ganan.
 * Además, cada línea se queda con los que llena, y de a poco cambia los chicos por otros más grandes: mueven a la
 * misma gente con menos.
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

/** Si es una línea de buses o camiones. */
function MetroRival::IsRoad(line)
{
	return line.kind == "bus" || line.kind == "truck" || line.kind == "feeder";
}

/** Cuánto mueve un modelo al que le cabe esto: lo que lleva, por los viajes que alcanza a hacer contando las paradas. */
function MetroRival::RoadScore(engine, room)
{
	local speed = AIEngine.GetMaxSpeed(engine);
	return room * 1000 / (8400 / (speed > 0 ? speed : 1) + 40);
}

/** Anota qué tan llenos van los vehículos de una línea, en porcentaje: el promedio de las últimas revisiones. */
function MetroRival::CountAboard(line, aboard, room)
{
	if (!("full" in line)) {
		line.full <- 50;
		line.owed <- 0;
		line.trimmed <- AIDate.GetCurrentDate();
	}
	if (room > 0) line.full = (line.full * 9 + aboard * 100 / room + 5) / 10;
}

/** Se vendió un vehículo que iba bien: la línea tiene que recuperar esos asientos. */
function MetroRival::Owe(line, seats)
{
	if (this.IsRoad(line) && "full" in line && line.full >= (this.IsFreight(line) ? 25 : 45)) line.owed += seats;
}

/** Compra un vehículo grande cuando ya se vendieron asientos para llenarlo. */
function MetroRival::PayBack(line)
{
	if (line.owed <= 0 || this.RoadRoom() < 1) return false;
	local cargo = this.Cargo(line);
	if (this.BestRoadVehicle(cargo) == null) return false;
	local room = this.models[cargo].room;
	if (line.owed < room * 2 / 3 || !this.AddVehicle(line, line.depots[0])) return false;
	line.owed = line.owed > room ? line.owed - room : 0;
	return true;
}

/** Cada dos meses: vende los que sobran en una línea, o cambia los chicos. true si vendió por sobrar. */
function MetroRival::TrimLine(line, vehicles)
{
	local today = AIDate.GetCurrentDate();
	if (today - line.trimmed < 60 || today - line.added < 120) return false;
	line.trimmed = today;
	if (this.leaving.len() >= this.MostLeaving()) return false;

	local cargo = this.Cargo(line), freight = this.IsFreight(line), going = {}, stay = AIList();
	foreach (vehicle in this.leaving) going[vehicle] <- true;
	foreach (vehicle, _ in vehicles) if (!(vehicle in going)) stay.AddItem(vehicle, AIVehicle.GetProfitLastYear(vehicle));
	local count = stay.Count(), wanted = freight ? 40 : 50;

	/* Van medio vacíos: sobran. Si igual hay gente en el paradero común, espera a otra empresa. Siempre quedan dos, para que la gente no espere tanto. */
	if (line.full < wanted * 3 / 4) {
		local need = (count * line.full + wanted - 1) / wanted;
		if (need < 2) need = 2;
		local n = count - need;
		if (n > count / 5 + 1) n = count / 5 + 1;
		if (n < 1) return false;
		stay.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
		foreach (vehicle, _ in stay) {
			if (n <= 0) break;
			if (AIVehicle.GetAge(vehicle) < 365) continue;
			n--;
			this.leaving.append(vehicle);
			this.SellVehicle(vehicle);
		}
		return true;
	}

	/* Van bien: los chicos dejan su lugar a otros más grandes. */
	if (this.saving || this.Budget() < 40000) return false;
	local best = this.BestRoadVehicle(cargo);
	if (best == null) return false;
	local room = this.models[cargo].room, score = this.RoadScore(best, room), left = count / 4 + 1;
	foreach (vehicle, _ in stay) {
		if (left <= 0) break;
		local seats = AIVehicle.GetCapacity(vehicle, cargo);
		if (AIVehicle.GetAge(vehicle) < 3 * 365 || seats * 5 / 4 > room || this.RoadScore(AIVehicle.GetEngineType(vehicle), seats) * 11 / 10 > score) continue;
		left--;
		this.Owe(line, seats);
		this.leaving.append(vehicle);
		this.SellVehicle(vehicle);
	}
	return false;
}

/** Cuántos pueden ir camino a venderse a la vez. */
function MetroRival::MostLeaving()
{
	local most = this.RoadFleet().Count() / 15;
	return most < 12 ? 12 : most;
}

/** Manda a vender lo que ya se eligió, y lo que sobra sobre el máximo de la partida. */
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
	if (over <= 0) return;

	/* Cuántos quedan en cada línea: a ninguna se le quita el último. */
	local going = {}, sell = AIList(), left = {};
	foreach (vehicle in this.leaving) going[vehicle] <- true;
	foreach (line in this.lines) {
		if (line.closing || !this.IsRoad(line)) continue;
		left[line.group] <- 0;
		foreach (vehicle, _ in AIVehicleList_Group(line.group)) {
			if (vehicle in going) continue;
			left[line.group]++;
			if (AIVehicle.GetAge(vehicle) < 365) continue;
			sell.AddItem(vehicle, AIVehicle.GetProfitLastYear(vehicle));
		}
	}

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
	if (n > 0) AILog.Info("There are " + fleet.Count() + " buses and lorries, the limit is " + limit + ": selling " + n);
	else if (this.leaving.len() == 0) this.CloseWorstRoadLine();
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
	AILog.Info("Too many buses and lorries: closing the line between " + this.LineName(worst));
	worst.closing = true;
}
