/*
 * Buses de larga distancia: van directo entre dos ciudades lejanas, por las carreteras que haya, sean de quien sean.
 * Una autopista ajena les sirve, y pagan su peaje si sale a cuenta.
 * Si no hay camino, lo van armando de pueblo en pueblo.
 */

/** ¿Es una línea de buses de larga distancia? */
function MetroRival::IsLong(line)
{
	return "long" in line && line.long;
}

/** Cuántos días demora un bus en un camino de tantas casillas. */
function MetroRival::TripDays(engine, tiles)
{
	local speed = AIEngine.GetMaxSpeed(engine);
	return tiles * 30 / (speed > 0 ? speed : 1) + 1;
}

/**
 * Lo que deja un bus al año entre dos lugares, a un poco más de media carga.
 * @param distance La distancia en línea recta: por ella pagan los pasajeros.
 * @param tiles El largo del camino.
 * @param toll Los peajes de un viaje.
 */
function MetroRival::LongBusProfit(engine, room, distance, tiles, toll)
{
	local days = this.TripDays(engine, tiles);
	return (AICargo.GetCargoIncome(this.passengers, distance, days) * room * 6 / 10 - toll) * 365 / (days + 20) - AIEngine.GetRunningCost(engine);
}

/** Abre una línea larga, si no tiene ya las que quiere; true si lo hizo. */
function MetroRival::OpenLongBus(most)
{
	local today = AIDate.GetCurrentDate(), count = 0;
	foreach (line in this.lines) if (this.IsLong(line)) count++;
	if (count >= most || today < this.long_next || this.RoadRoom() < 6) return false;
	local engine = this.BestBus();
	if (engine == null) return false;
	if (this.Budget() < 30000 + 4 * AIEngine.GetPrice(engine)) {
		this.broke = true;
		return false;
	}
	this.long_next = today + (this.who == 10 ? 60 : 200);

	local room = this.models[this.passengers].room, enough = AIEngine.GetRunningCost(engine);
	local towns = AITownList();
	towns.Valuate(AITown.GetCommonStopCount);
	towns.KeepAboveValue(0);
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(500);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	towns.KeepTop(30);
	local pairs = AIPriorityQueue();
	/* Una lista no se puede recorrer dentro de sí misma. */
	local big = [];
	foreach (town, people in towns) big.append([town, people]);
	foreach (first in big) foreach (second in big) {
		local a = first[0], b = second[0], pop_a = first[1], pop_b = second[1];
		if (a >= b || this.IsBlocked("bus", a, b) || this.IsBlocked("long", a, b)) continue;
		local distance = AITown.GetDistanceManhattanToTile(a, AITown.GetLocation(b));
		if (distance < 90 || distance > 350) continue;
		local profit = this.LongBusProfit(engine, room, distance, distance * 6 / 5, 0);
		if (profit < enough) continue;
		/* Lejos es mejor: ahí casi nadie más llega. Y algo de gusto propio, para no elegir todos lo mismo. */
		pairs.Insert([a, b], -((pop_a < pop_b ? pop_a : pop_b) + (pop_a + pop_b) / 4) * (distance + 100) / 100 * (50 + AIBase.RandRange(100)) / 100);
	}

	/* Primero las que ya tienen camino: basta con comprar los buses. */
	local without = AIPriorityQueue();
	for (local tries = 0; tries < 8 && !pairs.IsEmpty(); tries++) {
		local pair = pairs.Pop();
		local ta = this.StopTile(pair[0], AITown.GetLocation(pair[1])), tb = this.StopTile(pair[1], AITown.GetLocation(pair[0]));
		if (ta == null || tb == null) continue;
		local tiles = this.TripThere(ta, tb), distance = AIMap.DistanceManhattan(ta, tb);
		if (tiles == 0) {
			without.Insert([pair[0], pair[1], ta, tb], distance);
			continue;
		}
		local toll = AIRoad.GetTripToll(ta, tb);
		if (this.LongBusProfit(engine, room, distance, tiles, toll) < enough) {
			this.Block("long", pair[0], pair[1], 3);
			continue;
		}
		if (this.StartLongBus(pair[0], pair[1], ta, tb, tiles, toll)) return true;
	}
	if (this.Budget() < 90000 + 4 * AIEngine.GetPrice(engine)) return false;

	/* Si no, construye: la más corta que se pueda armar de pueblo en pueblo. */
	while (!without.IsEmpty()) {
		local pair = without.Pop(), towns = this.TownsBetween(pair[0], pair[1]);
		if (towns == null) {
			this.Block("long", pair[0], pair[1], 5);
			continue;
		}
		this.broke = false;
		local tiles = this.JoinTowns(towns, engine) ? this.TripThere(pair[2], pair[3]) : 0;
		if (tiles != 0) return this.StartLongBus(pair[0], pair[1], pair[2], pair[3], tiles, AIRoad.GetTripToll(pair[2], pair[3]));
		if (!this.broke) this.Block("long", pair[0], pair[1], 5);
		return false;
	}
	return false;
}

/** Lo que mide el camino entre dos paraderos, si se puede ir y volver; si no, 0. */
function MetroRival::TripThere(ta, tb)
{
	local there = AIRoad.GetTripLength(ta, tb);
	if (there == 0) return 0;
	local back = AIRoad.GetTripLength(tb, ta);
	return back == 0 ? 0 : (there + back) / 2;
}

/** Los pueblos por donde pasar entre dos ciudades lejanas, sin tramos muy largos; null si no hay. */
function MetroRival::TownsBetween(a, b)
{
	local goal = AITown.GetLocation(b), at = a, towns = [a], all = AITownList();
	all.Valuate(AITown.GetCommonStopCount);
	all.KeepAboveValue(0);
	while (at != b) {
		local left = AITown.GetDistanceManhattanToTile(at, goal), next = b;
		if (left > 65) {
			local best = 0;
			next = null;
			foreach (town, _ in all) {
				if (town == at || town == b) continue;
				local step = AITown.GetDistanceManhattanToTile(town, AITown.GetLocation(at)), rest = AITown.GetDistanceManhattanToTile(town, goal);
				if (step > 65 || rest > left - 15) continue;
				/* El que menos desvía; entre parecidos, el que más avanza. */
				local score = (step + rest) * 4 - step;
				if (next != null && score >= best) continue;
				next = town;
				best = score;
			}
			if (next == null) return null;
		}
		towns.append(next);
		at = next;
	}
	return towns;
}

/** Une por carretera una cadena de pueblos, donde falte camino; true si resultó. */
function MetroRival::JoinTowns(towns, engine)
{
	local stop = this.StopTile(towns[0], AITown.GetLocation(towns.top()));
	for (local i = 1; i < towns.len(); i++) {
		local to = this.StopTile(towns[i], AITown.GetLocation(towns[i - 1]));
		if (stop == null || to == null) return false;
		if (AIRoad.GetTripLength(stop, to) == 0 && this.BuildRoadRoute(stop, to, 4 * AIEngine.GetPrice(engine)) == null) return false;
		stop = to;
	}
	return true;
}

/** Calles cerca de un paradero, para poner un depósito. */
function MetroRival::RoadsNear(stop)
{
	local steps = [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1), AIMap.GetTileIndex(-1, 0), AIMap.GetTileIndex(0, -1)];
	local roads = [stop], seen = {};
	seen[stop] <- true;
	for (local i = 0; i < roads.len() && roads.len() < 150; i++) {
		foreach (step in steps) {
			local next = roads[i] + step;
			if (next in seen || !AIRoad.IsRoadTile(next) && !AIRoad.IsDriveThroughRoadStationTile(next) || !AIRoad.AreRoadTilesConnected(roads[i], next)) continue;
			seen[next] <- true;
			roads.append(next);
		}
	}
	roads.append(stop); // BuildRoadDepotNear no mira las puntas.
	return roads;
}

/** Compra los buses de una línea larga. */
function MetroRival::StartLongBus(a, b, ta, tb, tiles, toll)
{
	local depot = this.BuildRoadDepotNear(this.RoadsNear(ta));
	if (depot == null) depot = this.BuildRoadDepotNear(this.RoadsNear(tb));
	if (depot == null) {
		this.Block("long", a, b, 2);
		return false;
	}
	local line = this.AddLine("bus", a, b, ta, tb, [depot], AIVehicle.VT_ROAD, [ta, tb], []);
	line.long <- true;
	for (local i = 0; i < 4; i++) {
		this.AddVehicle(line, depot);
		this.Sleep(4 * 74);
	}
	AILog.Info("Buses de larga distancia entre " + this.LineName(line) + " (" + tiles + " casillas, peajes " + toll + ")");
	this.Announce(AICompany.LK_BUS, line);
	return true;
}
