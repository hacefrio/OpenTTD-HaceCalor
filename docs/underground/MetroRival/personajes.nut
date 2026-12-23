/*
 * Los personajes: qué construye cada rival, con cuánto riesgo, y cómo se llama.
 *  kinds: lo que prefiere abrir, en orden. fallback: con qué empieza si lo suyo todavía no se puede.
 *  lines: líneas como máximo, en porcentaje de la opción "max_lines".
 *  loan: parte del préstamo máximo que se atreve a pedir después de su primera línea, en porcentaje.
 *  contracts: 0 no le interesan, 1 toma los que cumple con lo que ya tiene, 2 construye para cumplirlos.
 *  pace: rondas de más que abre líneas cuando le va bien.
 */
PERSONAJES <- [
	null,
	{
		name = "El Metro", president = "Doña Rosa Túnez", female = true, colour = AICompany.COLOUR_PURPLE,
		kinds = ["metro"], fallback = "bus", lines = 40, buses = 12, tracks = 4, loan = 100, contracts = 1, pace = 1, per_town = 3,
		motto = "Pocas líneas, profundas y en las ciudades grandes"
	},
	{
		name = "Buses Baratos", president = "Lucho Micro", female = false, colour = AICompany.COLOUR_YELLOW,
		kinds = ["bus"], fallback = "bus", lines = 200, buses = 10, tracks = 1, loan = 100, contracts = 1, pace = 3, per_town = 6,
		motto = "Un bus en cada esquina"
	},
	{
		name = "El Carguero", president = "Ramón Carbón", female = false, colour = AICompany.COLOUR_BROWN,
		kinds = ["rail", "truck"], fallback = "truck", lines = 100, buses = 14, tracks = 1, loan = 60, contracts = 2, pace = 1, per_town = 3,
		motto = "Los pasajeros reclaman, el carbón no"
	},
	{
		name = "La Aerolínea", president = "Amelia Vuelo", female = true, colour = AICompany.COLOUR_LIGHT_BLUE,
		kinds = ["air"], fallback = "bus", lines = 60, buses = 6, tracks = 1, loan = 100, contracts = 0, pace = 1, per_town = 4,
		motto = "Lejos y rápido"
	},
	{
		name = "El Puentero", president = "Gustavo Pilares", female = false, colour = AICompany.COLOUR_ORANGE,
		kinds = ["viaduct"], fallback = "bus", lines = 50, buses = 10, tracks = 3, loan = 80, contracts = 1, pace = 1, per_town = 3,
		motto = "Por encima de todo, también del mar"
	},
	{
		name = "El Tiburón", president = "Max Colmillo", female = false, colour = AICompany.COLOUR_RED,
		kinds = ["metro", "bus"], fallback = "bus", lines = 130, buses = 16, tracks = 3, loan = 100, contracts = 2, pace = 2, per_town = 5,
		motto = "Tu mejor ruta también es mía"
	},
	{
		/* El de siempre: hace de todo un poco. */
		name = "Metro Rival", president = null, female = false, colour = null,
		kinds = null, fallback = "bus", lines = 100, buses = 12, tracks = 3, loan = 100, contracts = 2, pace = 1, per_town = 3,
		motto = "De todo un poco"
	}
];

/** Elige un personaje que no esté jugando; si están todos, uno al azar. Le pone nombre, presidente y color a la empresa. */
function MetroRival::BecomeSomeone()
{
	local wanted = this.GetSetting("personality");
	if (wanted == 0) {
		local free = [];
		for (local i = 1; i <= 6; i++) if (!this.IsPlaying(PERSONAJES[i].name)) free.append(i);
		wanted = free.len() > 0 ? free[AIBase.RandRange(free.len())] : 1 + AIBase.RandRange(6);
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
	if (this.who == 6) {
		if (this.CountLines("metro", null) < this.CountLines("bus", null) / 3 && this.OpenLine("metro")) return true;
		return this.OpenLine("bus");
	}
	foreach (kind in this.me.kinds) if (this.OpenLine(kind)) return true;
	if (this.me.fallback != this.me.kinds[0] && other < 3 + own / 2) return this.OpenLine(this.me.fallback);
	return false;
}

/** El estilo de una línea: un metro en viaducto es otra cosa que uno profundo. */
function MetroRival::Style(line)
{
	return line.kind == "metro" && "high" in line && line.high ? "viaduct" : line.kind;
}

/** Cuánto le gusta un par de pueblos: gente y distancia, según el personaje. */
function MetroRival::PairScore(kind, a, b, pop_a, pop_b, distance)
{
	local people = (pop_a < pop_b ? pop_a : pop_b) + (pop_a + pop_b) / 4;
	switch (this.who) {
		case 1: return people * 40; // Las ciudades grandes, sin importar tanto la distancia.
		case 2: return people * (60 - (distance > 50 ? 50 : distance)); // Cerca es más barato.
		case 6: return people * (distance + 20) / 4 * (1 + this.Prey(a)) * (1 + this.Prey(b)); // Donde ya hay otros, y más si es una persona.
	}
	return people * (distance + 20);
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
