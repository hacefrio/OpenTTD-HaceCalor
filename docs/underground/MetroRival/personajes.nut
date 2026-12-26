/*
 * Los personajes: qué construye cada rival, con cuánto riesgo, y cómo se llama.
 *  kinds: lo que prefiere abrir, en orden. fallback: con qué empieza si lo suyo todavía no se puede.
 *  lines: líneas como máximo, en porcentaje de la opción "max_lines".
 *  loan: parte del préstamo máximo que se atreve a pedir después de su primera línea, en porcentaje.
 *  contracts: 0 no le interesan, 1 toma los que cumple con lo que ya tiene, 2 construye para cumplirlos.
 *  pace: rondas de más que abre líneas cuando le va bien.
 *  fare: precio normal de sus pasajes, en porcentaje.
 */
PERSONAJES <- [
	null,
	{
		name = "El Metro", president = "Doña Rosa Túnez", female = true, colour = AICompany.COLOUR_PURPLE,
		kinds = ["metro"], fallback = "bus", lines = 40, buses = 4, tracks = 4, loan = 100, contracts = 1, pace = 1, per_town = 3, fare = 110,
		motto = "Pocas líneas, profundas y en las ciudades grandes"
	},
	{
		name = "Buses Baratos", president = "Lucho Micro", female = false, colour = AICompany.COLOUR_YELLOW,
		kinds = ["bus"], fallback = "bus", lines = 200, buses = 10, tracks = 1, loan = 100, contracts = 1, pace = 3, per_town = 6, fare = 70,
		motto = "Un bus en cada esquina"
	},
	{
		name = "El Carguero", president = "Ramón Carbón", female = false, colour = AICompany.COLOUR_BROWN,
		kinds = ["rail", "truck"], fallback = "truck", lines = 100, buses = 14, tracks = 1, loan = 60, contracts = 2, pace = 1, per_town = 3, fare = 100,
		motto = "Los pasajeros reclaman, el carbón no"
	},
	{
		name = "La Aerolínea", president = "Amelia Vuelo", female = true, colour = AICompany.COLOUR_LIGHT_BLUE,
		kinds = ["air"], fallback = "bus", lines = 60, buses = 6, tracks = 1, loan = 100, contracts = 0, pace = 1, per_town = 4, fare = 140,
		motto = "Lejos y rápido"
	},
	{
		name = "El Puentero", president = "Gustavo Pilares", female = false, colour = AICompany.COLOUR_ORANGE,
		kinds = ["viaduct"], fallback = "bus", lines = 50, buses = 4, tracks = 3, loan = 80, contracts = 1, pace = 1, per_town = 3, fare = 110,
		motto = "Por encima de todo, también del mar"
	},
	{
		name = "El Tiburón", president = "Max Colmillo", female = false, colour = AICompany.COLOUR_RED,
		kinds = ["metro", "bus"], fallback = "bus", lines = 130, buses = 16, tracks = 3, loan = 100, contracts = 2, pace = 2, per_town = 5, fare = 90,
		motto = "Tu mejor ruta también es mía"
	},
	{
		/* El de siempre: hace de todo un poco. */
		name = "Metro Rival", president = null, female = false, colour = null,
		kinds = null, fallback = "bus", lines = 100, buses = 12, tracks = 3, loan = 100, contracts = 2, pace = 1, per_town = 3, fare = 100,
		motto = "De todo un poco"
	},
	{
		name = "La Conectora", president = "Carmen Rutas", female = true, colour = AICompany.COLOUR_GREEN,
		kinds = ["bus"], fallback = "bus", lines = 100, buses = 6, tracks = 1, loan = 100, contracts = 1, pace = 2, per_town = 8, fare = 90,
		motto = "Ningún pueblo sin su bus"
	},
	{
		name = "El Expreso", president = "Ernesto Rieles", female = false, colour = AICompany.COLOUR_WHITE,
		kinds = ["express"], fallback = "bus", lines = 60, buses = 10, tracks = 1, loan = 100, contracts = 1, pace = 1, per_town = 4, fare = 100,
		motto = "Una sola línea, todas las ciudades"
	},
	{
		name = "El Interurbano", president = "Nelson Ruta", female = false, colour = AICompany.COLOUR_MAUVE,
		kinds = ["long"], fallback = "bus", lines = 80, buses = 12, tracks = 1, loan = 100, contracts = 1, pace = 1, per_town = 6, fare = 100,
		motto = "De punta a punta por la autopista"
	},
	{
		name = "El Concesionario", president = "Arturo Peaje", female = false, colour = AICompany.COLOUR_DARK_GREEN,
		kinds = ["highway"], fallback = "bus", lines = 40, buses = 6, tracks = 1, loan = 100, contracts = 0, pace = 1, per_town = 3, fare = 100,
		motto = "Pase nomás, son dos moneditas"
	}
];

/** Los personajes que entran solos; el 7 es para partidas antiguas y para quien lo pida. */
ELENCO <- [1, 2, 3, 4, 5, 6, 8, 9, 10, 11];

/** Elige un personaje que no esté jugando; si están todos, uno al azar. Le pone nombre, presidente y color a la empresa. */
function MetroRival::BecomeSomeone()
{
	local wanted = this.GetSetting("personality");
	if (wanted == 0) {
		local free = [];
		foreach (i in ELENCO) if (!this.IsPlaying(PERSONAJES[i].name)) free.append(i);
		if (free.len() == 0) free = ELENCO;
		wanted = free[AIBase.RandRange(free.len())];
	}
	this.who = wanted;
	this.me = PERSONAJES[wanted];
	if (!AICompany.SetName(this.me.name)) {
		local n = 2;
		while (n < 20 && !AICompany.SetName(this.me.name + " " + n)) n++;
	}
	if (this.me.president != null) {
		AICompany.SetPresidentGender(this.me.female ? AICompany.GENDER_FEMALE : AICompany.GENDER_MALE);
		AICompany.SetPresidentName(this.me.president);
	}
	if (this.me.colour != null) AICompany.SetPrimaryLiveryColour(AICompany.LS_DEFAULT, this.me.colour);
}

function MetroRival::IsPlaying(name)
{
	for (local c = AICompany.COMPANY_FIRST; c <= AICompany.COMPANY_LAST; c++) {
		if (AICompany.ResolveCompanyID(c) == AICompany.COMPANY_INVALID || AICompany.IsMine(c)) continue;
		local other = AICompany.GetName(c);
		if (other != null && other.find(name) == 0) return true;
	}
	return false;
}

/** Abre líneas según el personaje; true si abrió alguna. */
function MetroRival::ExpandInStyle()
{
	/* Mientras no le alcance para lo suyo, junta plata con algo más barato. */
	local own = 0, other = 0;
	foreach (line in this.lines) {
		if (line.kind == "feeder") continue;
		local mine = false;
		foreach (kind in this.me.kinds) if (this.Style(line) == kind) mine = true;
		if (mine) own++; else other++;
	}
	if (this.who == 3) {
		/* Trenes si alcanza; camiones para partir y en el medio. */
		local trucks = this.CountLines("truck", null), rails = this.CountLines("rail", null);
		if (trucks >= 1 && rails <= trucks && this.OpenLine("rail")) return true;
		if (trucks > 2 * rails + 2 && this.Budget() < 150000) return false;
		return this.OpenLine("truck") || this.OpenLine("rail");
	}
	if ((this.who == 1 || this.who == 5) && !this.CanKeepTrack(own, other)) {
		/* Todavía no le alcanza para mantener otra línea así: junta plata con buses. */
		return other < 6 + 2 * own && this.OpenLine("bus");
	}
	if (this.who == 6) {
		if (this.CanKeepTrack(this.CountLines("metro", null), this.CountLines("bus", null)) && this.CountLines("metro", null) < this.CountLines("bus", null) / 3 && this.OpenLine("metro")) return true;
		return this.OpenLine("bus");
	}
	/* El subsuelo se paga todos los años, ande o no: cada metro necesita buses que lo acompañen. */
	if (this.who == 1 && own > 0 && other < 2 * own && this.Budget() < 400000 && this.OpenLine("bus")) return true;
	if (this.who == 1 && own > 1 && other < own) return false;
	if (this.who == 8) return this.ConnectNext();
	if (this.who == 9) {
		this.broke = false;
		if (this.ExpandExpress()) return true;
		if (this.broke && other >= 4) return false;
		return other < 3 + own * 2 && this.OpenLine("bus");
	}
	if (this.who == 10) {
		this.broke = false;
		if (this.OpenLongBus(40)) return true;
		if (this.broke && other >= 4) return false;
		return other < 4 + own && this.OpenLine("bus");
	}
	if (this.who == 11) {
		this.broke = false;
		if (this.OpenHighway()) return true;
		/* Unos pocos buses para partir; después, la plata es para la próxima autopista. */
		if (this.broke && other >= 4) return false;
		return other < 4 + this.highways.len() && this.OpenLine("bus");
	}
	foreach (kind in this.me.kinds) if (this.OpenLine(kind)) return true;
	if (this.me.fallback != this.me.kinds[0] && other < 3 + own / 2) return this.OpenLine(this.me.fallback);
	return false;
}

/**
 * ¿Le alcanza para otra línea bajo tierra o en altura? Esas se pagan todos los años, ande lleno el tren o no.
 * La primera la abre de entrada solo donde hay ciudades grandes; en un mapa chico parte con buses.
 */
function MetroRival::CanKeepTrack(own, buses)
{
	if (own > 0) return this.YearResult() >= 8000 * own;
	if (buses >= 3 && this.YearResult() >= 6000) return true;
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.KeepAboveValue(2500);
	return towns.Count() >= 2;
}

/** La Conectora: une a su red el pueblo suelto que le quede más a mano, hasta que no falte ninguno. */
function MetroRival::ConnectNext()
{
	if (this.Budget() < 25000 || this.RoadRoom() < 2) return false;
	local joined = {};
	foreach (line in this.lines) {
		if (line.kind != "bus" || line.closing) continue;
		joined[line.a] <- true;
		joined[line.b] <- true;
	}
	local towns = AITownList();
	towns.Valuate(AITown.GetPopulation);
	towns.Sort(AIList.SORT_BY_VALUE, AIList.SORT_DESCENDING);
	if (joined.len() == 0) {
		/* La red parte en la ciudad más grande que tenga paradero. */
		foreach (town, _ in towns) {
			if (AITown.GetCommonStopCount(town) <= 0) continue;
			joined[town] <- true;
			break;
		}
	}
	local pairs = AIPriorityQueue(), left = 0;
	foreach (town, people in towns) {
		if (town in joined || AITown.GetCommonStopCount(town) <= 0) continue;
		left++;
		local place = AITown.GetLocation(town), best = null, best_distance = 121;
		foreach (other, _ in joined) {
			local distance = AITown.GetDistanceManhattanToTile(other, place);
			/* Vale la pena ir un poco más lejos si ahí se puede seguir viaje en el tren de otra empresa. */
			distance -= this.LinksOf(other);
			if (distance >= best_distance || this.IsBlocked("bus", other, town)) continue;
			best = other;
			best_distance = distance;
		}
		/* Primero lo cercano; un pueblo grande vale un viaje un poco más largo. */
		if (best != null) pairs.Insert([best, town], best_distance - (people > 3000 ? 30 : people / 100));
	}
	if (left == 0) {
		if (!this.complete) AILog.Info("Todos los pueblos conectados: " + joined.len());
		this.complete = true;
		return this.OpenLine("bus");
	}
	this.complete = false;
	for (local tries = 0; tries < 4 && !pairs.IsEmpty(); tries++) {
		local pair = pairs.Pop();
		this.broke = false;
		if (this.OpenBus(pair[0], pair[1])) return true;
		if (this.broke) return false;
	}
	return false;
}

/** El estilo de una línea: un metro en viaducto es otra cosa que uno profundo. */
function MetroRival::Style(line)
{
	if (this.IsLong(line)) return "long";
	return line.kind == "metro" && "high" in line && line.high ? "viaduct" : line.kind;
}

/** Cuánto le gusta un par de pueblos: gente y distancia, según el personaje. */
function MetroRival::PairScore(kind, a, b, pop_a, pop_b, distance)
{
	local people = (pop_a < pop_b ? pop_a : pop_b) + (pop_a + pop_b) / 4;
	switch (this.who) {
		case 1:
			if (kind == "bus") break;
			return people * 4 * (10 + this.LinksOf(a) + this.LinksOf(b)) * distance / (distance + 25) * 60 / (distance + 30); // Las ciudades grandes, y donde los buses de otros le llevan gente.
		case 2: return people * (60 - (distance > 50 ? 50 : distance)); // Cerca es más barato.
		case 6: return people * (distance + 20) / 4 * (1 + this.Prey(a)) * (1 + this.Prey(b)); // Donde ya hay otros, y más si es una persona.
		case 8: return people * (distance + 20) / 10 * (10 + this.LinksOf(a) + this.LinksOf(b)); // Donde la gente sigue viaje con otros.
	}
	return people * (distance + 20) / 20 * (20 + this.LinksOf(a) + this.LinksOf(b));
}

/** Con cuánto servicio de otras empresas se combina en un paradero, de 0 a 10. Los trenes y las personas cuentan más. */
function MetroRival::Links(stop)
{
	if (!(stop in this.links)) {
		local n = AIStation.GetConnectingVehicleCount(stop, AIVehicle.VT_INVALID, false)
			+ 3 * AIStation.GetConnectingVehicleCount(stop, AIVehicle.VT_RAIL, false)
			+ 3 * AIStation.GetConnectingVehicleCount(stop, AIVehicle.VT_INVALID, true);
		this.links[stop] <- n > 20 ? 10 : n / 2;
	}
	return this.links[stop];
}

/** Lo mismo para un pueblo: su mejor paradero. */
function MetroRival::LinksOf(town)
{
	local best = 0;
	for (local i = 0; i < AITown.GetCommonStopCount(town); i++) {
		local n = this.Links(AITown.GetCommonStop(town, i));
		if (n > best) best = n;
	}
	return best;
}

/** Cuánto servicio de otros hay en un pueblo, de 0 a 10. */
function MetroRival::Prey(town)
{
	if (!(town in this.prey)) {
		local n = AITown.GetCompetitorVehicleCount(town, false) + 4 * AITown.GetCompetitorVehicleCount(town, true);
		this.prey[town] <- n > 40 ? 10 : n / 4;
	}
	return this.prey[town];
}
