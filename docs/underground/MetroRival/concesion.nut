/*
 * El Concesionario: vive de los peajes. Busca ciudades entre las que viajan muchos autos y donde una autopista les
 * ahorra tiempo, la construye si se paga en pocos años, pone una caseta en cada sentido y ajusta el precio cada tres meses:
 * sigue subiendo o bajando mientras gane más, y no deja que otro cobre menos cerca de lo suyo.
 *
 * Una autopista es una tabla: { a, b (pueblos), booths, since, cost }; una caseta: { tile, step, income, since }.
 */

/** En cuántos años tiene que pagarse una autopista. */
CONCESION_YEARS <- 12;

/** Hasta dónde baja un peaje para competir, en porcentaje del normal. */
CONCESION_FLOOR <- 60;

/** Lo que dejarían los peajes de una autopista en un año. Con el precio normal, uno de cada cuatro autos se queda en casa. */
function MetroRival::TollYear(cars)
{
	return cars * 12 * AIRoad.GetNormalToll() * 3 / 4;
}

/** Construye la autopista que más conviene; true si lo hizo. */
function MetroRival::OpenHighway()
{
	local today = AIDate.GetCurrentDate();
	if (today < this.highway_next || this.highways.len() >= 8 * this.level) return false;
	if (this.Budget() < 60000) {
		this.broke = true;
		return false;
	}
	this.highway_next = today + 45;

	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(400);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	towns.KeepTop(40);
	local big = [];
	foreach (town, _ in towns) big.append(town);

	local pairs = AIPriorityQueue();
	foreach (a in big) foreach (b in big) {
		if (a >= b || this.IsBlocked("highway", a, b) || this.HasHighway(a, b)) continue;
		local distance = AITown.GetDistanceManhattanToTile(a, AITown.GetLocation(b));
		if (distance < 25 || distance > 130) continue;
		local cars = AIRoad.GetCarsBetween(a, b);
		/* Lo que deja por casilla; y algo de gusto propio. */
		if (cars > 0) pairs.Insert([a, b, cars, distance], -this.TollYear(cars) / distance * (80 + AIBase.RandRange(40)) / 100);
	}

	for (local tries = 0; tries < 4 && !pairs.IsEmpty(); tries++) {
		local pair = pairs.Pop(), a = pair[0], b = pair[1];
		/* Los autos solo cambian de camino si llegan antes, también contando el peaje. */
		local now = AIRoad.GetCarTripCost(a, b), new = pair[3] * 12 + 200;
		if (now != 0 && now < new) {
			this.Block("highway", a, b, 2);
			continue;
		}
		local cost = -1;
		{
			local test = AITestMode(), account = AIAccounting();
			if (AIRoad.BuildHighway(a, b)) cost = account.GetCosts();
		}
		if (cost < 0) {
			this.Block("highway", a, b, 5);
			continue;
		}
		if (cost > this.TollYear(pair[2]) * CONCESION_YEARS) {
			this.Block("highway", a, b, 2);
			continue;
		}
		if (!this.Need(cost * 11 / 10)) {
			this.broke = true;
			continue;
		}
		if (!AIRoad.BuildHighway(a, b)) {
			this.Block("highway", a, b, 2);
			continue;
		}
		AILog.Info("Highway between " + AITown.GetName(a) + " and " + AITown.GetName(b) + ": cost " + cost + ", expecting " + this.TollYear(pair[2]) + " a year from " + pair[2] + " cars a month");
		this.AddHighway(a, b, cost);
		return true;
	}
	return false;
}

function MetroRival::HasHighway(a, b)
{
	foreach (h in this.highways) if (h.a == a && h.b == b || h.a == b && h.b == a) return true;
	return false;
}

/** Anota una autopista ya construida y le pone sus casetas. */
function MetroRival::AddHighway(a, b, cost)
{
	local h = { a = a, b = b, booths = [], since = AIDate.GetCurrentDate(), cost = cost };
	this.highways.append(h);
	this.PlaceBooths(h);
	AICompany.AnnounceLine(AICompany.LK_HIGHWAY, a, b);
}

/** Pone las casetas que falten: una en cada sentido. */
function MetroRival::PlaceBooths(h)
{
	local ta = AITown.GetLocation(h.a), tb = AITown.GetLocation(h.b);
	foreach (way in [[ta, tb], [tb, ta]]) {
		local tile = AIRoad.GetTollSite(way[0], way[1]);
		if (!AIMap.IsValidTile(tile)) continue;
		if (!AIRoad.IsTollBooth(tile) && !AIRoad.BuildTollBooth(tile)) continue;
		local known = false;
		foreach (other in this.highways) foreach (booth in other.booths) if (booth.tile == tile) known = true;
		if (!known) {
			h.booths.append({ tile = tile, step = 10, income = -1, since = AIDate.GetCurrentDate() });
			this.PriceBooth(h.booths.top(), 100);
		}
	}
	if (h.booths.len() == 0) AILog.Warning("The highway between " + AITown.GetName(h.a) + " and " + AITown.GetName(h.b) + " was left without toll booths");
}

/** Cambia el precio de una caseta: autos y buses pagan lo mismo; los camiones, su doble de siempre. */
function MetroRival::PriceBooth(booth, percent)
{
	local rival = AIRoad.GetRivalTollPercent(booth.tile, 30);
	/* Compite, pero sin regalar el peaje: en una guerra de precios pierden los dos. */
	if (rival > 0 && percent >= rival) percent = max(CONCESION_FLOOR, rival - 10);
	if (percent < 20) percent = 20;
	if (percent > 250) percent = 250;
	if (AIRoad.GetTollPercent(booth.tile) == percent) return percent;
	AIRoad.SetTollPercent(booth.tile, AIRoad.TP_CARS, percent);
	/* Los buses largos de otros son buenos clientes: a ellos no se les sube tanto. */
	AIRoad.SetTollPercent(booth.tile, AIRoad.TP_BUSES, percent > 120 ? 120 : percent);
	AIRoad.SetTollPercent(booth.tile, AIRoad.TP_TRUCKS, percent > 120 ? 120 : percent);
	return percent;
}

/** Cada tres meses revisa sus casetas. */
function MetroRival::ManageTolls()
{
	local today = AIDate.GetCurrentDate();
	if (this.highways.len() == 0 || today < this.tolls_next) return;
	this.tolls_next = today + 90;
	foreach (h in this.highways) {
		for (local i = h.booths.len() - 1; i >= 0; i--) if (!AIRoad.IsTollBooth(h.booths[i].tile)) h.booths.remove(i);
		if (h.booths.len() < 2) this.PlaceBooths(h);
		foreach (booth in h.booths) {
			/* Todavía no hay un mes completo de autos que contar. */
			if (today - booth.since < 62) continue;
			local now = AIRoad.GetTollPercent(booth.tile), income = AIRoad.GetTollPayers(booth.tile) * now;
			/* Ganó menos que antes: el último cambio fue para el lado equivocado. */
			if (income == 0) booth.step = -10;
			else if (booth.income >= 0 && income < booth.income * 97 / 100) booth.step = -booth.step;
			booth.income = income;
			local new = this.PriceBooth(booth, now + booth.step);
			if (new != now) AILog.Info("Toll between " + AITown.GetName(h.a) + " and " + AITown.GetName(h.b) + ": from " + now + " % to " + new + " %, paid by " + AIRoad.GetTollPayers(booth.tile) + " last month");
		}
	}
}
