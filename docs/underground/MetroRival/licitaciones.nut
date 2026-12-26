/*
 * Las licitaciones: un pueblo quiere una autopista o un tren hasta otro, y gana la oferta más barata.
 * Cada rival oferta solo por lo que sabe hacer: calcula lo que le costaría y le suma su ganancia.
 */

/** ¿Es de los que hacen esta clase de obra? */
function MetroRival::DoesTender(kind)
{
	if (kind == AIContract.CT_HIGHWAY) return this.who == 2 || this.who == 6 || this.who == 7 || this.who == 8 || this.who == 10 || this.who == 11;
	return this.who == 1 || this.who == 5 || this.who == 6 || this.who == 7;
}

/** Lo que le costaría la autopista de una licitación; -1 si no encuentra por dónde. */
function MetroRival::HighwayCost(tender)
{
	local test = AITestMode(), account = AIAccounting();
	return AIContract.BuildHighway(tender) ? account.GetCosts() : -1;
}

/** Mira las licitaciones: construye las que ganó y oferta en las abiertas. */
function MetroRival::ManageTenders()
{
	if (this.level == 1) return;
	local today = AIDate.GetCurrentDate(), list = [], mine = 0;
	for (local i = 0; i < AIContract.GetContractCount(); i++) {
		local c = AIContract.GetContract(i);
		if (!AIContract.IsTender(c)) continue;
		list.append(c);
		if (AIContract.GetCompany(c) == this.Me()) mine++;
	}
	foreach (c in list) {
		if (AIContract.GetCompany(c) == this.Me()) {
			if (c in this.tenders && this.tenders[c] > today) continue;
			this.tenders[c] <- today + 45;
			this.DoTender(c);
			return;
		}
		if (AIContract.GetCompany(c) != AICompany.COMPANY_INVALID || c in this.tenders || mine >= 2) continue;
		local kind = AIContract.GetType(c), most = AIContract.GetReward(c), price = 0;
		if (!this.DoesTender(kind)) continue;
		if (kind == AIContract.CT_HIGHWAY) {
			if (this.Budget() < most / 3) continue;
			this.tenders[c] <- 0;
			local cost = this.HighwayCost(c);
			/* Tiene que alcanzarle con lo que tiene y el anticipo. */
			if (cost < 0 || cost > this.Budget() + most / 8) continue;
			/* El que vive de los peajes puede cobrar casi lo justo: después gana con los autos. */
			price = cost * ((this.who == 11 ? 92 : 112) + AIBase.RandRange(this.who == 11 ? 25 : 35)) / 100;
		} else {
			/* El tren queda para él: puede cobrar menos de lo que cuesta. */
			if (this.Budget() < 130000 || this.IsBlocked("metro", AIContract.GetTown(c), AIContract.GetOtherTown(c))) continue;
			this.tenders[c] <- 0;
			price = most * (55 + AIBase.RandRange(40)) / 100;
		}
		if (price > most) {
			AILog.Info("Licitación " + c + ": no me sale a cuenta");
			continue;
		}
		if (AIContract.Bid(c, price)) AILog.Info("Licitación " + c + ": oferto " + price + " de " + most);
		return;
	}
}

/** Construye lo que falta de una licitación que ganó. */
function MetroRival::DoTender(c)
{
	local a = AIContract.GetTown(c), b = AIContract.GetOtherTown(c);
	if (AIContract.GetType(c) == AIContract.CT_HIGHWAY) {
		if ("built" + c in this.tenders) return;
		local cost = this.HighwayCost(c);
		if (cost < 0 || !this.Need(cost * 11 / 10)) {
			AILog.Info("Licitación " + c + ": todavía no puedo construir la autopista" + (cost < 0 ? ", no hay por dónde" : ""));
			return;
		}
		if (!AIContract.BuildHighway(c)) return;
		this.tenders["built" + c] <- 0;
		AILog.Info("Licitación " + c + ": autopista entre " + AITown.GetName(a) + " y " + AITown.GetName(b) + ", costo " + cost);
		if (this.who == 11) this.AddHighway(a, b, cost);
		return;
	}
	foreach (line in this.lines) if (line.kind == "metro" && !line.closing && this.Key("metro", line.a, line.b) == this.Key("metro", a, b)) return;
	if (this.OpenMetro(a, b) || this.OpenHighLine(a, b)) AILog.Info("Licitación " + c + ": tren entre " + AITown.GetName(a) + " y " + AITown.GetName(b));
}
