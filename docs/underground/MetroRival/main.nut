/*
 * MetroRival: rivales que juegan con las reglas del mod subterráneo.
 * Son varios personajes (personajes.nut) con el mismo cerebro; cada uno construye a su manera.
 *  - Buses entre los paraderos comunes de dos pueblos, por las calles que ya hay o construyendo las que faltan.
 *  - Buses de larga distancia entre ciudades lejanas, por las carreteras y autopistas que haya (interurbano.nut).
 *  - Metros debajo de los paraderos comunes; el juego los une solo con un pasillo de transbordo.
 *  - Metros en viaducto, donde el subsuelo no sirve o de vez en cuando para variar.
 *  - Trenes largos por la superficie, que pasan por muchas ciudades (expreso.nut).
 *  - Abre sus estaciones a los demás: paraderos y buses de acercamiento en aeropuertos y estaciones (intercambio.nut).
 *  - Cambia el precio de sus pasajes según la gente que espera y lo que cobran los demás (precios.nut).
 *  - Construye autopistas con peaje y vive de los autos (concesion.nut).
 *  - Compite por los contratos: pasajeros a un pueblo, o camiones con carga para una industria.
 *  - Agrega vehículos (o una segunda vía de metro) donde espera mucha gente, renueva los viejos
 *    y cierra las líneas que pierden plata.
 *
 * Una línea es una tabla: { kind, a, b (pueblos), ta, tb (casillas de las estaciones), depots, group, since, added, closing, stops, paths }
 * stops son los dos paraderos comunes; paths, las casillas de cada vía de metro, desde su depósito
 * En una línea de camiones (kind "truck") o de trenes de carga ("rail") a y b son industrias, y cargo es lo que lleva.
 * En una de aviones ("air") ta y tb son aeropuertos, y extra los que se agregaron después.
 * high es true en los metros que van en viaducto.
 */
class MetroRival extends AIController {
	lines = null;      // Las líneas que tiene.
	blocked = null;    // Pares de pueblos que no resultaron: clave -> año en que se puede volver a probar.
	passengers = null; // La carga de pasajeros.
	loaded = false;

	static PLATFORM = 4;   // Largo de los andenes del metro, en casillas.
	level = 2;         // Dificultad: 1 fácil, 2 normal, 3 difícil.
	max_tracks = 3;    // Vías por línea de metro.
	max_buses = 12;    // Buses por línea.
	max_lines = 30;    // Líneas en total.
	who = 7;           // Qué personaje es; 7 es el de siempre, también en partidas viejas.
	me = null;         // Sus gustos, de PERSONAJES.
	prey = null;       // Servicio de otras empresas en cada pueblo, para esta ronda.
	links = null;      // Con cuánto servicio de otras empresas se combina en cada paradero, para esta ronda.
	long_next = 0;     // Cuándo vuelve a buscar una línea de buses larga.
	highways = null;   // Las autopistas con peaje que construyó.
	highway_next = 0;  // Cuándo vuelve a buscar dónde hacer una autopista.
	tolls_next = 0;    // Cuándo toca revisar los peajes.
	tenders = null;    // Licitaciones que ya miró, y cuándo volver a intentar las que ganó.
	broke = false; ///< El último camino existía, pero no alcanzó la plata.
	complete = false; ///< Si La Conectora ya unió todos los pueblos.
	used = null;       // Cuántas veces habían parado otros en cada estación, la última vez que miró.
	fees_date = 0;     // Cuándo toca revisar lo que cobra por sus estaciones.
	trains = null;     // El mejor tren para cada vía y carga, y cuándo se buscó.
	bad = null;        // Locomotoras y vagones que no sirvieron para armar un tren.
	leaving = null;    // Buses y camiones que van a vender.
	models = null;     // El mejor bus o camión para cada carga, cuánto le cabe, y cuándo se buscó.
	saving = false;    // Junta plata para cumplir un contrato: mientras, no abre otras líneas.

	constructor()
	{
		this.lines = [];
		this.blocked = {};
		this.prey = {};
		this.links = {};
		this.used = {};
		this.fees_date = 0;
		this.trains = {};
		this.bad = {};
		this.leaving = [];
		this.models = {};
		this.tenders = {};
		this.highways = [];
	}
}

require("personajes.nut");
require("carga.nut");
require("aviones.nut");
require("expreso.nut");
require("precios.nut");
require("intercambio.nut");
require("tarifas.nut");
require("flota.nut");
require("interurbano.nut");
require("licitaciones.nut");
require("concesion.nut");

function MetroRival::Save()
{
	return { lines = this.lines, blocked = this.blocked, who = this.who, leaving = this.leaving, highways = this.highways };
}

function MetroRival::Load(version, data)
{
	if ("lines" in data) this.lines = data.lines;
	if ("blocked" in data) this.blocked = data.blocked;
	if ("who" in data) this.who = data.who;
	if ("leaving" in data) this.leaving = data.leaving;
	if ("highways" in data) this.highways = data.highways;
	this.loaded = true;
}

function MetroRival::Start()
{
	if (!this.loaded) this.BecomeSomeone();
	this.me = PERSONAJES[this.who];
	foreach (cargo, _ in AICargoList()) {
		if (AICargo.HasCargoClass(cargo, AICargo.CC_PASSENGERS) && (this.passengers == null || AICargo.GetTownEffect(cargo) == AICargo.TE_PASSENGERS)) this.passengers = cargo;
	}
	this.level = this.GetSetting("difficulty");
	this.max_tracks = this.level == 1 ? 1 : this.me.tracks;
	this.max_buses = this.me.buses * this.level / 2;
	this.max_lines = (this.level == 1 ? (this.GetSetting("max_lines") + 2) / 3 : this.GetSetting("max_lines")) * this.me.lines / 100;
	if (this.max_lines < 2) this.max_lines = 2;
	/* Una línea por pueblo, y algunas para reforzar. */
	if (this.who == 8) this.max_lines = AITown.GetTownCount() * this.level / 2 + 5;
	AILog.Info(this.me.name + ": " + this.me.motto + ". Dificultad " + this.level);
	this.ChooseRail();
	AIRoad.SetCurrentRoadType(AIRoadTypeList(AIRoad.ROADTRAMTYPES_ROAD).Begin());

	AIVehicle.SetCompanyFare(AIVehicle.VT_INVALID, this.me.fare);
	local round = 0;
	while (true) {
		while (AIEventController.IsEventWaiting()) AIEventController.GetNextEvent();
		this.ManageLines();
		this.ManageFleet();
		this.Rescue();
		this.ManageFares();
		this.ManageHubs();
		this.ManageUseFees();
		this.ManageContracts();
		this.ManageTenders();
		this.ManageTolls();
		this.prey = {};
		this.links = {};
		if (round % [9, 3, 1][this.level - 1] == 0) {
			for (local i = 0; i < this.me.pace; i++) {
				this.ChooseRail();
				if (!this.Expand()) break;
			}
		}
		this.PayLoan();
		round++;
		this.Sleep(74 * [10, 5, 3][this.level - 1]);
	}
}

/* ---- Plata ---- */

/** Lo que puede gastar, contando lo que le presta el banco. */
function MetroRival::Budget()
{
	/* Los prudentes no usan todo el préstamo, salvo para partir. */
	local limit = this.lines.len() == 0 ? AICompany.GetMaxLoanAmount() : AICompany.GetMaxLoanAmount() / 100 * this.me.loan;
	local left = limit - AICompany.GetLoanAmount();
	return AICompany.GetBankBalance(AICompany.COMPANY_SELF) + (left > 0 ? left : 0) - 10000;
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

/** Lo que dejó la empresa en sus últimos cuatro trimestres completos, sin contar lo que construyó. */
function MetroRival::YearResult()
{
	local total = 0;
	for (local quarter = 1; quarter <= 4; quarter++) total += AICompany.GetQuarterlyIncome(AICompany.COMPANY_SELF, quarter) + AICompany.GetQuarterlyExpenses(AICompany.COMPANY_SELF, quarter);
	return total;
}

/** Lo que cuesta en un año mantener una vía bajo tierra o en altura, ande el tren o no. */
function MetroRival::Upkeep(tiles)
{
	local total = 0;
	foreach (tile in tiles) total += AITunnel.GetMonthlyMaintenanceCost(tile);
	return total * 12;
}

/** ¿Es la última línea de lo suyo que le queda a El Metro o a El Puentero? Esa la defienden mientras puedan. */
function MetroRival::IsFlagship(line)
{
	if ((this.who != 1 && this.who != 5) || line.kind != "metro") return false;
	foreach (other in this.lines) if (other != line && other.kind == "metro" && !other.closing) return false;
	return true;
}

/** Sin plata y perdiendo: cierra la línea que más pierde antes de que quiebre la empresa. */
function MetroRival::Rescue()
{
	if (this.Budget() > 15000 || this.YearResult() >= 0) return;
	local today = AIDate.GetCurrentDate(), worst = null, worst_result = 0;
	foreach (line in this.lines) {
		if (line.closing) return;
		if (today - line.since < 500 || this.lines.len() < 2) continue;
		if (this.IsFlagship(line) && this.Budget() > 3000) continue;
		local result = 0;
		foreach (vehicle, _ in AIVehicleList_Group(line.group)) result += AIVehicle.GetProfitLastYear(vehicle);
		foreach (path in line.paths) result -= this.Upkeep(path);
		if (result >= worst_result) continue;
		worst = line;
		worst_result = result;
	}
	if (worst == null) return;
	AILog.Info("Falta plata: cierro la línea entre " + this.LineName(worst) + ", que perdió " + (-worst_result));
	worst.closing = true;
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

/** Abre una línea nueva, según el personaje; true si lo hizo. */
function MetroRival::Expand()
{
	if (this.saving) return false;
	/* Con plata de sobra y un negocio andando, varios se animan con una línea larga. */
	if ((this.who == 5 || this.who == 6 || this.who == 7) && this.level > 1 && this.lines.len() >= 8 && this.Budget() > 250000 && this.ExpandExpress(1 + this.lines.len() / 15)) return true;
	if ((this.who == 2 || this.who >= 6 && this.who <= 8) && this.level > 1 && this.lines.len() >= 6 && this.Budget() > 100000 && this.OpenLongBus(1 + this.lines.len() / 12)) return true;
	if (this.lines.len() - this.CountLines("feeder", null) >= this.max_lines) return false;
	if (this.me.kinds != null) return this.ExpandInStyle();
	/* El de siempre: un metro si alcanza la plata y ya hay buses, o buses. */
	local buses = this.CountLines("bus", null), metros = this.CountLines("metro", null);
	if (buses >= 1 && metros <= buses / 2 && this.OpenLine("metro")) return true;
	/* Con varias líneas de buses, junta plata para el próximo metro. */
	if (this.level > 1 && buses >= 3 && metros < buses / 3 && this.Budget() < 130000) return false;
	if (this.OpenLine("bus")) return true;
	return (metros > buses / 2 || buses == 0) && this.OpenLine("metro");
}

/** Prueba los mejores pares de pueblos para una línea; con only, solo los que incluyen ese pueblo. */
function MetroRival::OpenLine(kind, only = null)
{
	if ((kind == "bus" || kind == "truck") && this.RoadRoom() < 3) return false;
	if (kind == "rail" || kind == "truck") return this.OpenFreightLine(kind);
	local train = kind == "metro" || kind == "viaduct";
	if (this.Budget() < (train ? 60000 : kind == "air" ? 65000 : 25000)) return false;

	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(kind == "air" ? 800 : train ? (this.who == 1 ? 900 : 500) : this.who == 2 ? 150 : 300);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	local others = AIList();
	others.AddList(towns);
	towns.KeepTop(40);
	if (only != null) {
		towns.Clear();
		towns.AddItem(only, AITown.GetPopulation(only));
	}

	local pairs = AIPriorityQueue(), seen = {};
	local near = kind == "air" ? 90 : kind == "viaduct" ? 24 : train ? 14 : 16, far = kind == "air" ? 400 : kind == "viaduct" ? (this.who == 5 && this.YearResult() < 40000 ? 60 : 110) : train ? (this.who == 1 && this.YearResult() < 40000 ? 50 : 80) : this.who == 2 ? 50 : 65;
	/* Un viaducto es una línea de metro por arriba. */
	local stored = kind == "viaduct" ? "metro" : kind;
	foreach (a, pop_a in towns) {
		if ((kind != "air" && AITown.GetCommonStopCount(a) <= 0) || this.CountLines(stored, a) >= this.me.per_town) continue;
		/* Los pueblos grandes suelen estar lejos entre sí: se buscan vecinos entre todos. */
		local around = AIList();
		around.AddList(others);
		around.Valuate(AITown.GetDistanceManhattanToTile, AITown.GetLocation(a));
		around.KeepBetweenValue(near - 1, far + 1);
		foreach (b, distance in around) {
			local key = this.Key(kind, a, b);
			if (key in seen || this.IsBlocked(kind, a, b) || (kind == "viaduct" && this.IsBlocked("metro", a, b))) continue;
			if ((kind != "air" && AITown.GetCommonStopCount(b) <= 0) || this.CountLines(stored, b) >= this.me.per_town) continue;
			seen[key] <- true;
			local pop_b = AITown.GetPopulation(b);
			pairs.Insert([a, b], -this.PairScore(kind, a, b, pop_a, pop_b, distance));
		}
	}
	for (local tries = 0; tries < 6 && !pairs.IsEmpty(); tries++) {
		local pair = pairs.Pop();
		local done = false;
		switch (kind) {
			case "metro": done = this.OpenMetro(pair[0], pair[1]); break;
			case "viaduct": done = this.OpenHighLine(pair[0], pair[1]); break;
			case "air": done = this.OpenAir(pair[0], pair[1]); break;
			default: done = this.OpenBus(pair[0], pair[1]); break;
		}
		if (done) return true;
	}
	return false;
}

/** Paradero común de un pueblo que queda más cerca de una casilla, o donde se combina con otras empresas. */
function MetroRival::StopTile(town, to)
{
	local best = null, best_distance = 0;
	for (local i = 0; i < AITown.GetCommonStopCount(town); i++) {
		local stop = AITown.GetCommonStop(town, i), tile = AIBaseStation.GetLocation(stop);
		/* Puede que alguien se haya reservado esa parada. */
		if (!AIRoad.CanUseRoadStop(tile)) foreach (bay, _ in AITileList_StationType(stop, AIStation.STATION_BUS_STOP)) if (AIRoad.CanUseRoadStop(bay)) tile = bay;
		if (!AIRoad.IsDriveThroughRoadStationTile(tile)) continue;
		local distance = AIMap.DistanceManhattan(tile, to);
		/* En pueblos grandes conviene el centro, no el borde. */
		distance += AIMap.DistanceManhattan(tile, AITown.GetLocation(town)) * 3;
		/* Mejor donde la gente puede seguir viaje con otra empresa. */
		distance -= this.Links(stop) * (this.who == 1 || this.who == 8 ? 3 : 1);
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
		group = AIGroup.CreateGroup(vehicle_type, AIGroup.GROUP_INVALID), cargo = this.passengers, high = false,
		since = AIDate.GetCurrentDate(), added = AIDate.GetCurrentDate(), closing = false, stops = stops, paths = paths
	};
	this.lines.append(line);
	return line;
}

/** ¿Es de carga? Entonces va entre industrias. */
function MetroRival::IsFreight(line)
{
	return line.kind == "truck" || line.kind == "rail";
}

function MetroRival::IsTrain(line)
{
	return line.kind == "metro" || line.kind == "rail" || line.kind == "express";
}

/** Le cuenta al mundo que abrió una línea. */
function MetroRival::Announce(kind, line)
{
	AICompany.AnnounceLine(kind, line.a, line.b);
}

/** Lo que lleva una línea; las de partidas viejas llevan pasajeros. */
function MetroRival::Cargo(line)
{
	return "cargo" in line ? line.cargo : this.passengers;
}

function MetroRival::LineName(line)
{
	if (this.IsFreight(line)) return AIIndustry.GetName(line.a) + " y " + AIIndustry.GetName(line.b);
	return AITown.GetName(line.a) + " y " + AITown.GetName(line.b);
}

/* ---- Contratos ---- */

/** ¿Hay un contrato de la empresa que esta línea ayuda a cumplir? */
function MetroRival::HelpsContract(line)
{
	for (local i = 0; i < AIContract.GetContractCount(); i++) {
		local c = AIContract.GetContract(i);
		if (AIContract.GetCompany(c) == this.Me() && this.Serves(line, c)) return true;
	}
	return false;
}

function MetroRival::Me()
{
	return AICompany.ResolveCompanyID(AICompany.COMPANY_SELF);
}

/** ¿Esta línea entrega lo que pide un contrato? */
function MetroRival::Serves(line, contract)
{
	if (line.closing || this.Cargo(line) != AIContract.GetCargo(contract)) return false;
	if (AIContract.GetType(contract) == AIContract.CT_INDUSTRY) return this.IsFreight(line) && line.b == AIContract.GetIndustry(contract);
	local town = AIContract.GetTown(contract);
	return !this.IsFreight(line) && (line.a == town || line.b == town);
}

/** Cuánto alcanzan a entregar en un año, más o menos, las líneas que sirven a un contrato. */
function MetroRival::YearlyDelivery(contract)
{
	local total = 0;
	foreach (line in this.lines) {
		if (!this.Serves(line, contract)) continue;
		local distance = AIMap.DistanceManhattan(AITunnel.GetSurfaceTile(line.ta), AITunnel.GetSurfaceTile(line.tb));
		foreach (vehicle, _ in AIVehicleList_Group(line.group)) {
			/* A unos 3 días por casilla de ida y vuelta, y a media carga. */
			total += AIVehicle.GetCapacity(vehicle, this.Cargo(line)) * 365 / (3 * distance + 40) / 2;
		}
	}
	return total;
}

/** Toma los contratos que puede cumplir. Si no tiene una línea que sirva, intenta abrirla. */
function MetroRival::ManageContracts()
{
	this.saving = false;
	if (this.level == 1 || this.me.contracts == 0) return;
	local offers = [], mine = 0;
	for (local i = 0; i < AIContract.GetContractCount(); i++) {
		local c = AIContract.GetContract(i);
		if (AIContract.IsTender(c)) continue;
		if (AIContract.GetCompany(c) == this.Me()) mine++;
		if (AIContract.GetCompany(c) == AICompany.COMPANY_INVALID) offers.append(c);
	}
	if (mine >= 3) return;

	foreach (c in offers) {
		if (this.YearlyDelivery(c) < AIContract.GetGoal(c)) {
			if (this.me.contracts < 2) continue;
			/* El difícil construye para cualquier contrato; el normal, para uno a la vez. */
			if ((this.level == 2 && mine > 0 && this.who != 6) || this.lines.len() >= this.max_lines + 5) continue;
			local key = "contract-" + c;
			if (key in this.blocked) continue;
			local industry = AIContract.GetType(c) == AIContract.CT_INDUSTRY;
			if (!industry && (AIContract.GetCargo(c) != this.passengers || this.who == 3)) continue;
			if (this.Budget() < (industry ? 48000 : 35000)) {
				this.saving = true;
				continue;
			}
			this.blocked[key] <- AIDate.GetYear(AIDate.GetCurrentDate()) + 1;
			if (industry) {
				if (!this.OpenFreight(AIContract.GetIndustry(c), AIContract.GetCargo(c), AIContract.GetGoal(c))) continue;
			} else {
				if (!this.OpenLine("bus", AIContract.GetTown(c)) && this.YearlyDelivery(c) < AIContract.GetGoal(c) / 2) continue;
			}
		}
		if (!AIContract.IsValidContract(c) || AIContract.GetCompany(c) != AICompany.COMPANY_INVALID || !AIContract.Accept(c)) continue;
		mine++;
		AILog.Info("Contrato " + c + ": " + AIContract.GetGoal(c) + " de " + AICargo.GetCargoLabel(AIContract.GetCargo(c)) + ", premio " + AIContract.GetReward(c));
		if (mine >= 3) return;
	}
}

/* ---- Camiones ---- */

/** Camiones desde la mejor industria que produce una carga hasta la que la pide. */
function MetroRival::OpenFreight(industry, cargo, goal)
{
	if (this.Budget() < 40000) return false;
	local target = AIIndustry.GetLocation(industry);
	local sources = AIIndustryList_CargoProducing(cargo);
	sources.Valuate(AIIndustry.GetDistanceManhattanToTile, target);
	sources.KeepBetweenValue(12, 90);
	sources.RemoveItem(industry);
	foreach (source, distance in sources) {
		local free = AIIndustry.GetLastMonthProduction(source, cargo) * (100 - AIIndustry.GetLastMonthTransportedPercentage(source, cargo)) / 100;
		sources.SetValue(source, free * 6 < goal ? -1 : free * 100 / (distance + 30));
	}
	sources.RemoveBelowValue(0);
	sources.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	sources.KeepTop(3);
	if (sources.IsEmpty()) AILog.Info("Sin origen de " + AICargo.GetCargoLabel(cargo) + " para " + AIIndustry.GetName(industry));
	foreach (source, _ in sources) {
		if (!this.IsBlocked("truck", source, industry) && this.OpenTrucks(source, industry, cargo, goal)) return true;
	}
	return false;
}

/** Abre una línea de camiones entre dos industrias, con los que hacen falta para mover una cantidad en medio año. */
function MetroRival::OpenTrucks(source, industry, cargo, goal)
{
	local truck = this.BestRoadVehicle(cargo);
	if (truck == null || this.RoadRoom() < 3) return false;
	local ta = this.BuildTruckStop(source, cargo, true, AIIndustry.GetLocation(industry));
	if (ta == null) {
		this.Block("truck", source, industry, 3);
		return false;
	}
	local tb = this.BuildTruckStop(industry, cargo, false, AIIndustry.GetLocation(source));
	local depot = null, path = null;
	if (tb != null) path = this.BuildRoadRoute(ta, tb, 4 * AIEngine.GetPrice(truck));
	if (path != null) depot = this.BuildRoadDepotNear(path);
	if (depot == null) {
		AILog.Info("Sin camiones para " + AIIndustry.GetName(industry) + ": " + (tb == null ? "paradero" : path == null ? "camino" : "depósito") + ", " + AIError.GetLastErrorString());
		AIRoad.RemoveRoadStation(ta);
		if (tb != null) AIRoad.RemoveRoadStation(tb);
		this.Block("truck", source, industry, 3);
		return false;
	}
	local line = this.AddLine("truck", source, industry, ta, tb, [depot], AIVehicle.VT_ROAD, [ta, tb], []);
	line.cargo = cargo;
	/* Los que hacen falta para la mitad del plazo. */
	local trip = 3 * AIMap.DistanceManhattan(ta, tb) + 40;
	local count = goal * trip / 180 / (AIEngine.GetCapacity(truck) > 0 ? AIEngine.GetCapacity(truck) : 20) + 1;
	if (count < 3) count = 3;
	if (count > this.max_buses) count = this.max_buses;
	for (local i = 0; i < count; i++) {
		if (!this.AddVehicle(line, depot)) break;
		this.Sleep(30);
	}
	if (AIVehicleList_Group(line.group).Count() == 0) {
		line.closing = true;
		return false;
	}
	AILog.Info("Camiones entre " + this.LineName(line) + " (" + count + ")");
	this.Announce(AICompany.LK_TRUCK, line);
	return true;
}

/** Un paradero de camiones junto a una industria, con sus dos salidas; null si no cabe. */
function MetroRival::BuildTruckStop(industry, cargo, load, toward)
{
	local corner = AIIndustry.GetLocation(industry);
	local radius = AIStation.GetCoverageRadius(AIStation.STATION_TRUCK_STOP);
	local sites = AITileList();
	foreach (tile, _ in load ? AITileList_IndustryProducing(industry, radius) : AITileList_IndustryAccepting(industry, radius)) {
		if (!AITile.IsBuildable(tile) || AITile.GetSlope(tile) != AITile.SLOPE_FLAT) continue;
		if (!load && AITile.GetCargoAcceptance(tile, cargo, 1, 1, radius) < 8) continue;
		sites.AddItem(tile, AIMap.DistanceManhattan(tile, toward));
	}
	sites.Sort(AIList.SORT_BY_VALUE, AIList.SORT_ASCENDING);
	foreach (tile, _ in sites) {
		foreach (step in [AIMap.GetTileIndex(1, 0), AIMap.GetTileIndex(0, 1)]) {
			local ok = true;
			foreach (side in [tile + step, tile - step]) {
				ok = ok && AIMap.IsValidTile(side) && AITile.GetSlope(side) == AITile.SLOPE_FLAT && (AITile.IsBuildable(side) || (AIRoad.IsRoadTile(side) && !AIRoad.IsDriveThroughRoadStationTile(side)));
			}
			if (!ok || !AIRoad.BuildDriveThroughRoadStation(tile, tile + step, AIRoad.ROADVEHTYPE_TRUCK, AIStation.STATION_NEW)) continue;
			if (this.BuildRoadPiece(tile, tile + step) && this.BuildRoadPiece(tile, tile - step)) return tile;
			AIRoad.RemoveRoadStation(tile);
		}
	}
	return null;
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

	/* La segunda línea de un pueblo llega a un aeropuerto o estación abierta a todos, propia o de otro. */
	local path = null, hub_a = this.CountLines("bus", a) > 0 ? this.HubTile(a) : null, hub_b = hub_a == null && this.CountLines("bus", b) > 0 ? this.HubTile(b) : null;
	if (hub_a != null || hub_b != null) {
		path = this.BuildRoadRoute(hub_a != null ? hub_a : ta, hub_b != null ? hub_b : tb, 3 * AIEngine.GetPrice(engine));
		if (path != null) {
			if (hub_a != null) ta = hub_a; else tb = hub_b;
			AILog.Info("Buses hasta la estación abierta " + AIBaseStation.GetName(AIStation.GetStationID(hub_a != null ? hub_a : hub_b)));
		}
	}
	if (path == null) path = this.BuildRoadRoute(ta, tb, 3 * AIEngine.GetPrice(engine));
	/* Si faltó plata, se junta y se prueba de nuevo. */
	if (path == null && this.broke && this.who == 8) return false;
	if (path == null) {
		AILog.Info("Sin camino para buses entre " + AITown.GetName(a) + " y " + AITown.GetName(b));
		this.Block("bus", a, b, 2);
		return false;
	}
	local depot = this.BuildRoadDepotNear(path);
	if (depot == null) {
		this.Block("bus", a, b, 3);
		return false;
	}
	local line = this.AddLine("bus", a, b, ta, tb, [depot], AIVehicle.VT_ROAD, [ta, tb], []);
	for (local i = 0; i < 2; i++) {
		this.AddVehicle(line, depot);
		this.Sleep(74);
	}
	AILog.Info("Buses entre los paraderos de " + AITown.GetName(a) + " y " + AITown.GetName(b) + " (" + path.len() + " casillas)");
	this.Announce(AICompany.LK_BUS, line);
	return true;
}

/** Busca y construye el camino entre dos paraderos, si alcanza la plata para él y para lo que sigue; null si no se puede. */
function MetroRival::BuildRoadRoute(ta, tb, extra)
{
	this.broke = false;
	local path = this.FindRoad(ta, tb);
	if (path == null) return null;
	local cost;
	{
		local test = AITestMode();
		local account = AIAccounting();
		for (local i = 1; i < path.len(); i++) this.BuildRoadPiece(path[i - 1], path[i]);
		cost = account.GetCosts();
	}
	if (!this.Need(cost * 5 / 4 + 5000 + extra)) {
		this.broke = cost < 80000;
		return null;
	}

	/* Primero los puentes: su comienzo no puede tener ya una calle. */
	foreach (bridges in [true, false]) for (local i = 1; i < path.len(); i++) {
		if (bridges != (AIMap.DistanceManhattan(path[i - 1], path[i]) > 1)) continue;
		if (!this.BuildRoadPiece(path[i - 1], path[i])) {
			AILog.Info("Camino cortado: " + AIError.GetLastErrorString());
			return null;
		}
	}
	return path;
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
			cost += this.TollDetour(next);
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
	return this.BestRoadVehicle(this.passengers);
}

/** El mejor vehículo de carretera para una carga. */
function MetroRival::BestRoadVehicle(cargo)
{
	local today = AIDate.GetCurrentDate();
	if (cargo in this.models) {
		local known = this.models[cargo];
		if (today - known.date < (known.engine == null ? 20 : 90) && (known.engine == null || AIEngine.IsBuildable(known.engine))) return known.engine;
	}
	/* Un depósito dice cuánto le cabe de esta carga a un modelo que viene para otra. */
	local depot = null;
	foreach (line in this.lines) if (line.kind == "bus" || line.kind == "truck") depot = line.depots[0];
	local engines = AIEngineList(AIVehicle.VT_ROAD);
	local best = null, best_score = 0, best_room = 0;
	foreach (engine, _ in engines) {
		if (!AIEngine.IsBuildable(engine) || !AIEngine.CanRefitCargo(engine, cargo) || AIEngine.IsArticulated(engine)) continue;
		if (!AIRoad.RoadVehCanRunOnRoad(AIEngine.GetRoadType(engine), AIRoad.GetCurrentRoadType())) continue;
		local room = 5;
		if (AIEngine.GetCargoType(engine) == cargo) {
			room = AIEngine.GetCapacity(engine);
		} else if (depot != null) {
			room = AIVehicle.GetBuildWithRefitCapacity(depot, engine, cargo);
			if (room < 5) room = 5;
		}
		/* Entre dos que mueven casi lo mismo, el más grande: hacen falta menos. */
		local score = this.RoadScore(engine, room) * (room + 100);
		if (score > best_score) {
			best = engine;
			best_score = score;
			best_room = room;
		}
	}
	this.models[cargo] <- { engine = best, room = best_room, date = today };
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
	local viaducts = 0;
	foreach (line in this.lines) if (line.kind == "metro" && "high" in line && line.high) viaducts++;
	/* De cada tres metros, uno por arriba. */
	local high_first = this.who != 1 && this.level > 1 && viaducts * 3 < this.CountLines("metro", null);
	if (high_first && this.OpenViaduct(a, b, ta, tb)) return true;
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
	/* El Metro va más hondo: no estorba y nadie se lo tapa. */
	local deep = this.who == 1 && AITown.GetPopulation(a) > 2000 && AITown.GetPopulation(b) > 2000; // Más hondo también cuesta más todos los años.
	for (local level = top - (deep ? 3 : 1); level > top - 10 && cost < 0; level--) {
		tiles = this.AtLevel(surface, level);
		if (tiles != null) cost = this.TrackCost(tiles, AIStation.STATION_NEW, AIStation.STATION_NEW);
	}
	if (cost < 0 && this.who != 1 && this.level > 1 && !high_first && this.OpenViaduct(a, b, ta, tb)) return true;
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
	this.Announce(AICompany.LK_METRO, line);
	return true;
}

/** Una línea en viaducto entre dos pueblos, sin probar por abajo. */
function MetroRival::OpenHighLine(a, b)
{
	local ta = this.StopTile(a, AITown.GetLocation(b)), tb = this.StopTile(b, AITown.GetLocation(a));
	if (ta == null || tb == null) return false;
	if (this.OpenViaduct(a, b, ta, tb)) return true;
	this.Block("viaduct", a, b, this.Budget() < 200000 ? 1 : 5);
	return false;
}

/**
 * Un metro en viaducto: sale de un pueblo por una fila y llega al otro por una columna.
 * Los pilares no pueden ir sobre casas: las estaciones quedan donde caben y hay más gente cerca.
 */
function MetroRival::OpenViaduct(a, b, ta, tb)
{
	local train_cost = this.TrainCost();
	if (train_cost == null || this.Budget() < 60000 + train_cost) return false;
	return this.TryViaduct(a, b, ta, tb, train_cost) || this.TryViaduct(b, a, tb, ta, train_cost);
}

/** Lugares para una estación sobre pilares cerca de un paradero, los de más pasajeros primero. */
function MetroRival::ViaductSites(stop, step, from, to)
{
	local sites = AIList();
	local x0 = AIMap.GetTileX(stop), y0 = AIMap.GetTileY(stop);
	for (local x = x0 - 9; x <= x0 + 9; x++) for (local y = y0 - 9; y <= y0 + 9; y++) {
		if (x < 18 || y < 18 || x > AIMap.GetMapSizeX() - 19 || y > AIMap.GetMapSizeY() - 19) continue;
		local tile = AIMap.GetTileIndex(x, y), ok = true;
		for (local i = from; ok && i <= to; i++) ok = this.CanHoldPillars(tile + step * i);
		if (!ok || AITile.GetCargoAcceptance(tile, this.passengers, 1, 1, 3) < 8) continue;
		sites.AddItem(tile, AITile.GetCargoProduction(tile, this.passengers, 1, 1, 3));
	}
	sites.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	sites.KeepTop(16);
	return sites;
}

function MetroRival::TryViaduct(a, b, ta, tb, train_cost)
{
	local dx = AIMap.GetTileX(tb) - AIMap.GetTileX(ta), dy = AIMap.GetTileY(tb) - AIMap.GetTileY(ta);
	local step_x = AIMap.GetTileIndex(1, 0) * (dx < 0 ? -1 : 1), step_y = AIMap.GetTileIndex(0, 1) * (dy < 0 ? -1 : 1);
	local half = this.PLATFORM / 2;
	/* El depósito va detrás de la primera estación. La salida del pueblo también tiene que estar libre. */
	local starts = this.ViaductSites(ta, step_x, -half - 1, this.PLATFORM - 1 - half + 12);
	local ends = this.ViaductSites(tb, step_y, half + 1 - this.PLATFORM - 12, half);
	local held = 0, reason = "";
	this.Need(this.Budget() - 1);
	foreach (from, _ in starts) foreach (to, _ in ends) {
		local fx = AIMap.GetTileX(to) - AIMap.GetTileX(from), fy = AIMap.GetTileY(to) - AIMap.GetTileY(from);
		/* Tiene que doblar para el mismo lado que se probó. */
		if ((fx < 0) != (dx < 0) || (fy < 0) != (dy < 0) || abs(fx) <= 6 || abs(fy) <= 6) continue;
		local surface = this.MetroTiles(from, to, 0);
		if (surface == null) continue;
		local n = surface.len(), ok = true, top = 0;
		for (local i = 0; ok && i < n; i++) {
			ok = this.CanHoldPillars(surface[i]);
			local height = AITile.GetMaxHeight(surface[i]);
			if (height > top) top = height;
		}
		if (!ok) continue;
		local tiles = this.AtLevel(surface, top + 1);
		if (tiles == null) continue;
		if (++held > 10) break;
		local cost = this.TrackCost(tiles, AIStation.STATION_NEW, AIStation.STATION_NEW);
		if (cost < 0) {
			reason = AIError.GetLastErrorString();
			continue;
		}
		if (!this.Need(cost * 11 / 10 + train_cost)) {
			reason = "cuesta " + cost;
			continue;
		}
		if (!this.BuildTrack(tiles, AIStation.STATION_NEW, AIStation.STATION_NEW)) {
			AILog.Info("Viaducto no terminado: " + AIError.GetLastErrorString());
			this.ClearTrack(tiles);
			return false;
		}
		local line = this.AddLine("metro", a, b, tiles[1], tiles[n - 1], [tiles[0]], AIVehicle.VT_RAIL, [from, to], [tiles]);
		line.high = true;
		this.AddVehicle(line, tiles[0]);
		AILog.Info("Viaducto entre " + this.LineName(line) + ", nivel " + (top + 1) + ", " + n + " casillas, costo " + cost);
		this.Announce(AICompany.LK_VIADUCT, line);
		return true;
	}
	AILog.Info("Sin viaducto entre " + AITown.GetName(a) + " y " + AITown.GetName(b) + ": " + starts.Count() + " y " + ends.Count() + " lugares, " + held + " trazados " + reason);
	return false;
}

/** ¿Puede ir un pilar del nivel más bajo posible sobre esta casilla? */
function MetroRival::CanHoldPillars(tile)
{
	local above = AITunnel.GetUndergroundTile(tile, AITile.GetMaxHeight(tile) + 1);
	return AIMap.IsValidTile(above) && AITunnel.CanBuildUnderground(above);
}

/** Otra vía al lado, con su tren, para una línea de metro donde espera mucha gente. */
function MetroRival::AddTrack(line)
{
	this.UseRailOf(line.ta);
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
	AILog.Info("Vía " + line.paths.len() + " del metro entre " + this.LineName(line));
	return this.AddVehicle(line, tiles[0]);
}

/**
 * Elige un tipo de vía que tenga trenes a la venta. Con vehículos extra (NewGRF) el primero puede no tener
 * ninguno, o solo trenes que no puede pagar.
 */
function MetroRival::ChooseRail(cargo = null)
{
	local first = null, usable = null;
	foreach (rail, _ in AIRailTypeList()) {
		if (!AIRail.IsRailTypeAvailable(rail)) continue;
		if (first == null) first = rail;
		AIRail.SetCurrentRailType(rail);
		local train = this.BestTrain(cargo);
		if (train == null) continue;
		if (AIEngine.GetPrice(train[0]) <= this.TrainLimit()) return;
		if (usable == null) usable = rail;
	}
	if (usable != null) first = usable;
	if (first != null) AIRail.SetCurrentRailType(first);
}

/** Lo más que conviene pagar por una locomotora: una carísima deja sin plata para la vía. */
function MetroRival::TrainLimit()
{
	local limit = AICompany.GetMaxLoanAmount(), balance = AICompany.GetBankBalance(AICompany.COMPANY_SELF);
	return (balance > limit ? balance : limit) / 4;
}

/** Usa el mismo tipo de vía que ya tiene esta casilla. */
function MetroRival::UseRailOf(tile)
{
	local rail = AIRail.GetRailType(tile);
	if (AIRail.IsRailTypeAvailable(rail)) AIRail.SetCurrentRailType(rail);
}

/** La mejor locomotora y el mejor vagón para una carga; sin carga, pasajeros. Se acuerda por unos meses: hay miles. */
function MetroRival::BestTrain(cargo = null)
{
	if (cargo == null) cargo = this.passengers;
	local key = AIRail.GetCurrentRailType() * 256 + cargo, today = AIDate.GetCurrentDate();
	if (key in this.trains && today - this.trains[key].date < 120) return this.trains[key].train;
	local train = this.FindTrain(cargo);
	this.trains.rawset(key, { train = train, date = today });
	AILog.Info("Trenes para " + AICargo.GetCargoLabel(cargo) + " en " + AIRail.GetName(AIRail.GetCurrentRailType()) + ": " + (train == null ? "ninguno" : AIEngine.GetName(train[0]) + " (" + AIEngine.GetPrice(train[0]) + ") con " + AIEngine.GetName(train[1]) + " (" + AIEngine.GetPrice(train[1]) + ")"));
	return train;
}

function MetroRival::FindTrain(cargo)
{
	local rail = AIRail.GetCurrentRailType();
	/* Las carísimas se usan solo si no hay otra. */
	local limit = this.TrainLimit();
	local loco = null, loco_score = 0, loco_cheap = false, wagon = null, wagon_score = 0;
	foreach (engine, _ in AIEngineList(AIVehicle.VT_RAIL)) {
		if (engine in this.bad || !AIEngine.IsBuildable(engine) || !AIEngine.CanRunOnRail(engine, rail)) continue;
		if (AIEngine.IsWagon(engine)) {
			if (!AIEngine.CanRefitCargo(engine, cargo)) continue;
			local score = AIEngine.GetCargoType(engine) == cargo ? AIEngine.GetCapacity(engine) : 1;
			if (score > wagon_score) {
				wagon = engine;
				wagon_score = score;
			}
		} else if (AIEngine.HasPowerOnRail(engine, rail)) {
			local speed = AIEngine.GetMaxSpeed(engine);
			local score = speed * (AIEngine.GetPower(engine) + 500) / (AIEngine.GetPrice(engine) / 1000 + AIEngine.GetRunningCost(engine) / 100 + 10);
			local cheap = AIEngine.GetPrice(engine) <= limit;
			if (cheap == loco_cheap ? score > loco_score : cheap) {
				loco = engine;
				loco_score = score;
				loco_cheap = cheap;
			}
		}
	}
	return loco == null || wagon == null ? null : [loco, wagon];
}

/** Compra un tren que de verdad lleve la carga. Lo que no se puede enganchar se descarta y se prueba con otro. */
function MetroRival::BuyTrain(depot, cargo)
{
	local fails = {};
	for (local attempt = 0; attempt < 12; attempt++) {
		local train = this.BestTrain(cargo);
		if (train == null || !this.Need(this.TrainCost(cargo))) return null;
		local vehicle = AIVehicle.BuildVehicle(depot, train[0]);
		if (!AIVehicle.IsValidVehicle(vehicle)) {
			AILog.Info("Tren no comprado: " + AIError.GetLastErrorString());
			return null;
		}
		local broke = false;
		while (AIVehicle.GetLength(vehicle) < this.PLATFORM * 16) {
			local wagon = AIVehicle.BuildVehicle(depot, train[1]);
			if (!AIVehicle.IsValidVehicle(wagon)) {
				broke = AIError.GetLastError() == AIError.ERR_NOT_ENOUGH_CASH;
				break;
			}
			if (AIEngine.GetCargoType(train[1]) != cargo) AIVehicle.RefitVehicle(wagon, cargo);
			if (AIVehicle.GetLength(vehicle) + AIVehicle.GetLength(wagon) > this.PLATFORM * 16 || !AIVehicle.MoveWagon(wagon, 0, vehicle, AIVehicle.GetNumWagons(vehicle) - 1)) {
				AIVehicle.SellVehicle(wagon);
				break;
			}
		}
		if (AIVehicle.GetCapacity(vehicle, cargo) > 0) return vehicle;
		AIVehicle.SellWagonChain(vehicle, 0);
		if (broke) return null;
		/* Primero se sospecha de la locomotora; si varias fallan con el mismo vagón, del vagón. */
		if (!(train[1] in fails)) fails.rawset(train[1], []);
		fails[train[1]].append(train[0]);
		this.bad.rawset(train[0], true);
		if (fails[train[1]].len() >= 3) {
			foreach (loco in fails[train[1]]) this.bad.rawdelete(loco);
			this.bad.rawset(train[1], true);
		}
		this.trains = {};
	}
	return null;
}

function MetroRival::TrainCost(cargo = null)
{
	local train = this.BestTrain(cargo);
	return train == null ? null : AIEngine.GetPrice(train[0]) + AIEngine.GetPrice(train[1]) * this.PLATFORM * 2;
}

/* ---- Vehículos ---- */

/** Compra un vehículo para una línea y lo pone en marcha. */
function MetroRival::AddVehicle(line, depot)
{
	local vehicle;
	local cargo = this.Cargo(line), others = AIVehicleList_Group(line.group);
	if (line.kind == "air") {
		local engine = this.BestPlane(this.TakesBig(line.ta) && this.TakesBig(line.tb));
		if (engine == null) engine = this.BestPlane(true);
		if (engine == null || !this.Need(AIEngine.GetPrice(engine))) return false;
		vehicle = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(vehicle)) {
			AILog.Info("Avión no comprado: " + AIError.GetLastErrorString());
			return false;
		}
		if (AIEngine.GetCargoType(engine) != cargo) AIVehicle.RefitVehicle(vehicle, cargo);
	} else if (!this.IsTrain(line)) {
		local engine = this.BestRoadVehicle(cargo);
		if (engine == null || !this.Need(AIEngine.GetPrice(engine))) return false;
		vehicle = AIVehicle.BuildVehicle(depot, engine);
		if (!AIVehicle.IsValidVehicle(vehicle)) return false;
		if (AIEngine.GetCargoType(engine) != cargo) AIVehicle.RefitVehicle(vehicle, cargo);
	} else {
		this.UseRailOf(depot);
		vehicle = this.BuyTrain(depot, cargo);
		if (vehicle == null) return false;
	}
	/* Las órdenes se comparten: así el juego los ve como una sola línea. */
	if (others.Count() > 0 && AIOrder.ShareOrders(vehicle, others.Begin())) {
		/* Listo. */
	} else if (line.kind == "express") {
		this.OrderExpress(vehicle, line);
	} else {
		local base = line.kind == "air" ? AIOrder.OF_NONE : AIOrder.OF_NON_STOP_INTERMEDIATE;
		AIOrder.AppendOrder(vehicle, line.ta, base | (this.IsFreight(line) ? AIOrder.OF_FULL_LOAD_ANY : 0));
		AIOrder.AppendOrder(vehicle, line.tb, base | (this.IsFreight(line) ? AIOrder.OF_NO_LOAD : 0));
	}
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
		local profit = 0, grown = 0, capacity = 0, room = 0, aboard = 0;
		foreach (vehicle, _ in vehicles) {
			if (AIVehicle.GetAge(vehicle) > 2 * 365) {
				profit += AIVehicle.GetProfitLastYear(vehicle);
				grown++;
			}
			local load = AIVehicle.GetCapacity(vehicle, this.Cargo(line));
			if (load > capacity) capacity = load;
			room += load;
			aboard += AIVehicle.GetCargoLoad(vehicle, this.Cargo(line));
		}
		/* Un metro también paga su túnel. Mientras a la empresa le vaya bien, aguanta uno que pierde poco. */
		if (line.kind == "metro" && grown > 0) {
			local upkeep = 0;
			foreach (path in line.paths) upkeep += this.Upkeep(path);
			local net = profit - upkeep * grown / vehicles.Count();
			if (net < 0 && (profit < 0 || (this.YearResult() < 0 && !this.IsFlagship(line)))) profit = net;
			else if (net < 0) profit = 0;
		}
		if (grown > 0 && today - line.since > 3 * 365 && profit < 0 && ((this.who != 8 && line.kind != "feeder") || this.Budget() < 20000)) {
			AILog.Info("Cierro la línea entre " + this.LineName(line) + ": perdió " + (-profit));
			line.closing = true;
			continue;
		}

		if (this.LostItsStation(line)) {
			AILog.Info("Cierro la línea entre " + this.LineName(line) + ": ya no está la estación");
			line.closing = true;
			continue;
		}

		/* Vende los viejos; más abajo se compra el reemplazo. */
		foreach (vehicle, _ in vehicles) {
			if (AIVehicle.GetAgeLeft(vehicle) >= 100) continue;
			local seats = AIVehicle.GetCapacity(vehicle, this.Cargo(line));
			if (this.SellVehicle(vehicle)) this.Owe(line, seats);
		}

		local count = vehicles.Count();
		if (count == 0) {
			this.AddVehicle(line, line.depots[0]);
			continue;
		}
		if (this.IsTrain(line) && line.kind != "express" && count < line.paths.len()) {
			/* Falta el tren de una vía: cada una tiene su depósito. */
			this.FillTracks(line, vehicles);
			continue;
		}

		if (this.IsRoad(line)) {
			this.CountAboard(line, aboard, room);
			if (this.PayBack(line)) continue;
		}

		/* Más vehículos donde espera mucha gente. */
		local contract = this.HelpsContract(line);
		if (this.IsRoad(line) && !contract && this.TrimLine(line, vehicles)) continue;
		if (this.saving && !contract) continue;
		if (today - line.added < (line.kind == "express" ? 60 : this.IsTrain(line) ? 300 : line.kind == "air" ? 120 : contract ? 20 : 45) || (grown > 0 && profit <= 0 && !contract && line.kind != "express" && line.kind != "feeder")) continue;
		local waiting = AIStation.GetCargoWaiting(AIStation.GetStationID(line.ta), this.Cargo(line)) + (this.IsFreight(line) ? 0 : AIStation.GetCargoWaiting(AIStation.GetStationID(line.tb), this.passengers));
		if (line.kind == "express") {
			this.ManageExpress(line, count, capacity);
		} else if (line.kind == "air") {
			this.ManageAir(line, count, waiting, capacity);
		} else if (!this.IsTrain(line)) {
			/* Otro más solo si los que hay van llenos. */
			local busy = contract || count < 2 || this.IsFreight(line) || line.full >= 45;
			if (count < (line.kind == "feeder" ? 5 : this.IsLong(line) ? this.max_buses + 8 : this.who == 8 && !this.complete ? 3 : this.max_buses) && busy && waiting > (contract || count < 2 ? 1 : 2) * capacity && this.RoadRoom() > 0) this.AddVehicle(line, line.depots[0]);
		} else if (line.kind == "metro" && line.paths.len() < this.max_tracks && waiting > 3 * capacity / 2 && this.YearResult() > this.Upkeep(line.paths[0])) {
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
	if (line.kind == "express") foreach (site in line.sites) this.ClearExpress(site);
	if (line.kind == "air") {
		this.CloseAir(index);
	} else if (!this.IsTrain(line)) {
		/* El depósito puede servir también a otra línea. */
		local shared = false;
		foreach (i, other in this.lines) if (i != index && (other.kind == "bus" || other.kind == "truck" || other.kind == "feeder") && other.depots[0] == line.depots[0]) shared = true;
		if (!shared) AIRoad.RemoveRoadDepot(line.depots[0]);
		if (line.kind == "feeder") this.CloseHub(line.ta);
		if (line.kind == "truck") {
			AIRoad.RemoveRoadStation(line.ta);
			AIRoad.RemoveRoadStation(line.tb);
		}
	}
	AIGroup.DeleteGroup(line.group);
	this.Block(line.kind, line.a, line.b, 10);
	this.lines.remove(index);
}
