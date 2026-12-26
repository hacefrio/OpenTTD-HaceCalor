/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file tender_test.cpp Test of the tenders: 'underground_test tenders'. */

#include "stdafx.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "console_func.h"
#include "core/backup_type.hpp"
#include "fileio_func.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "saveload/saveload_func.h"
#include "screenshot.h"
#include "strings_func.h"
#include "town.h"

#include "table/strings.h"

#include "safeguards.h"

extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());
void GameplayMonthlyLoop();

/**
 * Two companies bid for a highway, one of them builds it; and one that is not built in time.
 * @param file Result file.
 */
void RunTenderTest(std::optional<FileHandle> &&file)
{
	bool ok = true;
	auto log = [&](const std::string &message) {
		IConsolePrint(CC_DEFAULT, message);
		if (!file.has_value()) return;
		fmt::print(*file, "{}\n", message);
		fflush(*file);
	};
	auto expect = [&](bool good, const std::string &what) {
		log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
		ok &= good;
		return good;
	};
	Company *ca = DoStartupNewCompany(false), *cb = DoStartupNewCompany(false);
	if (!expect(ca != nullptr && cb != nullptr, "two companies")) return;
	const CompanyID a = ca->index, b = cb->index;
	ca->money = cb->money = 10000000;
	_contracts.clear();

	auto bid = [](CompanyID company, uint32_t id, Money price) {
		AutoRestoreBackup cur_company(_current_company, company);
		return Command<Commands::BidTender>::Do(DoCommandFlag::Execute, id, price);
	};
	auto find = [](uint32_t id) -> Contract * {
		auto it = std::ranges::find_if(_contracts, [id](const Contract &c) { return c.id == id; });
		return it == _contracts.end() ? nullptr : &*it;
	};

	/* A pair of towns where a highway can be built. */
	uint32_t id = 0;
	Money price = 0;
	uint tries = 0;
	for (const Town *t : Town::Iterate()) {
		for (const Town *u : Town::Iterate()) {
			const uint distance = DistanceManhattan(t->xy, u->xy);
			if (id != 0 || t == u || distance < 35 || distance > 90 || tries >= 25) continue;
			if (!OfferTender(ContractKind::TownHighway, t->index, u->index)) continue;
			tries++;
			AutoRestoreBackup cur_company(_current_company, b);
			const CommandCost cost = Command<Commands::BuildTenderHighway>::Do(DoCommandFlag::Auto, _contracts.back().id, ROADTYPE_ROAD);
			if (cost.Failed()) {
				_contracts.pop_back();
				continue;
			}
			id = _contracts.back().id;
			price = cost.GetCost();
			log(fmt::format("INFO {}: {} tiles, up to {}, a highway costs {}", GetContractText(_contracts.back()), distance, _contracts.back().reward, price));
		}
	}
	log(fmt::format("INFO {} pairs of towns tried", tries));
	if (!expect(id != 0, "a tender for a highway that can be built")) return log("RESULT FAIL: tender test");
	const Money most = find(id)->reward;
	const TownID town = find(id)->town;
	expect(most > price, "the town pays more than it costs");
	expect(bid(a, id, most + 1).Failed(), "nobody can ask more than the town pays");
	expect(Command<Commands::AcceptContract>::Do(DoCommandFlag::Execute, id).Failed(), "a tender cannot be accepted like a contract");
	expect(bid(a, id, most).Succeeded() && bid(b, id, most * 7 / 10).Succeeded(), "two bids");
	expect(bid(a, id, most * 8 / 10).Succeeded() && find(id)->bids[a.base()] == most * 8 / 10, "a bid can be changed");

	/* The rating counts for a tenth, and no more. */
	Contract copy = *find(id);
	Town::Get(town)->ratings[a] = 1000;
	Town::Get(town)->ratings[b] = 0;
	copy.bids[a.base()] = 1050;
	copy.bids[b.base()] = 1000;
	ResolveTender(copy);
	expect(copy.company == a, "a good name wins with a price a little higher");
	copy = *find(id);
	copy.bids[a.base()] = 1200;
	copy.bids[b.base()] = 1000;
	ResolveTender(copy);
	expect(copy.company == b, "but not with one that is much higher");
	copy = *find(id);
	copy.bids.fill(0);
	ResolveTender(copy);
	expect(copy.company == CompanyID::Invalid(), "without bids nobody wins");

	const Money before = cb->money;
	ResolveTender(*find(id));
	const Money reward = most * 7 / 10, advance = reward * TENDER_ADVANCE / 100;
	expect(find(id)->company == b && cb->money - before == advance, fmt::format("the cheapest one wins and gets its advance: {}", cb->money - before));
	expect(bid(a, id, 1).Failed(), "it is closed now");
	expect(GetTenderProgress(*find(id)) == 0, "nothing is ready yet");
	expect(SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok, "saved the game as ug_test.sav");

	const Money before_building = cb->money;
	{
		AutoRestoreBackup cur_company(_current_company, b);
		expect(Command<Commands::BuildTenderHighway>::Do({DoCommandFlag::Execute, DoCommandFlag::Auto}, id, ROADTYPE_ROAD).Succeeded(), "the highway is built");
	}
	log(fmt::format("INFO paid {}, the estimate was {}", before_building - cb->money, price));
	const uint progress = GetTenderProgress(*find(id));
	MakeTileScreenshot(Town::Get(town)->xy, 1600, 1000, "ug_tender");
	const Money before_done = cb->money;
	if (expect(progress >= 100, fmt::format("it counts as ready: {}%", progress))) {
		UpdateTenders();
		expect(find(id) == nullptr && cb->money - before_done == reward - advance, fmt::format("the rest is paid: {}", cb->money - before_done));
		const Town *t = Town::Get(town);
		TownID other = TownID::Invalid();
		for (const Contract &c : {copy}) other = c.other_town;
		expect(!OfferTender(ContractKind::TownHighway, t->index, other), "nobody asks for it again");
	}

	/* One that is not done in time. */
	Contract late;
	late.id = _next_contract_id++;
	late.kind = ContractKind::TownRail;
	late.town = town;
	late.other_town = copy.other_town;
	late.goal = 100;
	late.company = a;
	late.reward = 100000;
	late.deadline = TimerGameEconomy::date;
	_contracts.push_back(late);
	const Money before_late = ca->money;
	GameplayMonthlyLoop();
	expect(find(late.id) == nullptr && before_late - ca->money == 35000, fmt::format("late: the advance back and a fine, {}", before_late - ca->money));

	/* They come by themselves. */
	uint opened = 0;
	for (int i = 0; i < 40; i++) {
		const size_t count = _contracts.size();
		UpdateTenders();
		if (_contracts.size() > count) log(fmt::format("INFO opened: {}, up to {}", GetContractText(_contracts.back()), _contracts.back().reward));
		opened += _contracts.size() > count;
	}
	expect(opened > 0 && opened <= TENDER_MAX_OPEN, fmt::format("towns open {} by themselves, and no more", opened));
	log(ok ? "RESULT PASS: tender test" : "RESULT FAIL: tender test");
}
