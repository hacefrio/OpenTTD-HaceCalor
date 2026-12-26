/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file challenge_test.cpp Test of the challenges and of the town highways: 'underground_test challenges'. */

#include "stdafx.h"
#include "challenges.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "concessions.h"
#include "console_func.h"
#include "core/backup_type.hpp"
#include "fileio_func.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "private_cars.h"
#include "road_cmd.h"
#include "road_toll.h"
#include "saveload/saveload_func.h"
#include "strings_func.h"
#include "town.h"

#include "table/strings.h"

#include "safeguards.h"

extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());

/**
 * A company builds a toll highway between two towns and lives from it; the medals; and what is refused.
 * @param file Result file.
 */
void RunChallengeTest(std::optional<FileHandle> &&file)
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
	Company *ca = DoStartupNewCompany(false);
	if (!expect(ca != nullptr, "a company")) return;
	const CompanyID a = ca->index;
	ca->money = 10000000;
	AutoRestoreBackup cur_company(_current_company, a);
	AutoRestoreBackup local(_local_company, a);
	const DoCommandFlags execute = {DoCommandFlag::Execute, DoCommandFlag::Auto};
	auto start = [&](ChallengeKind kind) { return Command<Commands::StartChallenge>::Do(DoCommandFlag::Execute, kind); };
	auto own = [&]() -> Challenge * { auto it = _challenges.find(a); return it == _challenges.end() ? nullptr : &it->second; };
	auto won = [&](ChallengeKind kind) { auto it = _challenge_medals.find({a, kind}); return it == _challenge_medals.end() ? Medal::None : it->second; };
	ClearChallenges();

	/* Every challenge can be told, and what is refused. */
	for (uint i = 0; i < to_underlying(ChallengeKind::End); i++) log(fmt::format("INFO {}: {}", GetString(STR_CHALLENGE_NAME_TOLLS + i), GetChallengeText(static_cast<ChallengeKind>(i))));
	expect(start(ChallengeKind::End).Failed(), "nothing to give up");
	if (Company::GetNumItems() < 3) expect(start(ChallengeKind::Leader).Failed(), "nobody to lead");
	expect(start(ChallengeKind::Growth).Succeeded() && own()->town != TownID::Invalid(), "a town to grow");
	log(fmt::format("INFO {}", GetChallengeText(ChallengeKind::Growth, own()->town)));
	expect(start(ChallengeKind::Tenders).Failed(), "only one at a time");
	expect(own()->progress == 0, "the people who live there already do not count");
	expect(start(ChallengeKind::End).Succeeded() && own() == nullptr, "given up");

	/* The highway: a pair of towns with many cars. */
	const Town *from = nullptr, *to = nullptr;
	CarDemand demand;
	for (const Town *t : Town::Iterate()) {
		for (const Town *u : Town::Iterate()) {
			const uint distance = DistanceManhattan(t->xy, u->xy);
			if (t->index >= u->index || distance < 25 || distance > 90) continue;
			const CarDemand d = GetCarDemand(t->index, u->index);
			if (d.cars <= demand.cars || (d.cost != 0 && d.cost < distance * 12)) continue;
			if (Command<Commands::BuildTownHighway>::Do(DoCommandFlag::Auto, t->index, u->index, ROADTYPE_ROAD).Failed()) continue;
			demand = d;
			from = t;
			to = u;
		}
	}
	if (!expect(from != nullptr, "two towns for a highway")) return log("RESULT FAIL: challenge test");
	log(fmt::format("INFO {} to {}: {} cars a month, way of today costs {}, {} tiles apart", from->index, to->index, demand.cars, demand.cost, DistanceManhattan(from->xy, to->xy)));
	const Money before = ca->money;
	expect(Command<Commands::BuildTownHighway>::Do(execute, from->index, to->index, ROADTYPE_ROAD).Succeeded(), "the highway is built");
	log(fmt::format("INFO it cost {}", before - ca->money));
	const CarDemand after = GetCarDemand(from->index, to->index);
	expect(after.cost > 0 && (demand.cost == 0 || after.cost < demand.cost), fmt::format("the way is better now: {}", after.cost));

	uint booths = 0;
	for (const auto &[x, y] : {std::pair{from, to}, std::pair{to, from}}) {
		const RoadTrip trip = FindRoadTrip(x->xy, y->xy, a);
		for (size_t i = trip.way.size() / 2; i < trip.way.size(); i++) {
			if (!IsTollBoothSite(trip.way[i], a)) continue;
			booths += Command<Commands::BuildTollBooth>::Do(execute, trip.way[i]).Succeeded();
			break;
		}
	}
	expect(booths == 2, fmt::format("{} toll booths", booths));

	/* Its money counts, and only while there are no vehicles. */
	expect(start(ChallengeKind::Tolls).Succeeded(), "the challenge of the tolls");
	const Money poor = ca->money;
	SimulateAllPrivateCars();
	const Money month = ca->money - poor;
	expect(month > 0 && own()->counted == month.base(), fmt::format("tolls of a month: {}, counted {}", month, own()->counted));
	log(fmt::format("INFO the highway earns {} a year", month * 12));

	expect(SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok, "saved the game as ug_test.sav");

	/* The medals. */
	const int all = GetChallengeSpec(ChallengeKind::Tolls).years * CalendarTime::DAYS_IN_YEAR;
	auto finish = [&](int days) {
		if (own() == nullptr) start(ChallengeKind::Tolls);
		own()->start = TimerGameEconomy::date - days;
		PayInfraFee(InfraKind::Toll, nullptr, a, GetChallengeSpec(ChallengeKind::Tolls).goal);
		ChallengesMonthlyLoop();
	};
	finish(all * 9 / 10);
	expect(own() == nullptr && won(ChallengeKind::Tolls) == Medal::Bronze, "bronze near the end");
	finish(all * 6 / 10);
	expect(won(ChallengeKind::Tolls) == Medal::Silver, "silver after the half");
	finish(all / 3);
	expect(won(ChallengeKind::Tolls) == Medal::Gold && GetBestMedal(ChallengeKind::Tolls) == Medal::Gold, "gold in the first half");
	finish(all * 9 / 10);
	expect(won(ChallengeKind::Tolls) == Medal::Gold, "a worse medal does not replace it");

	/* Out of time. */
	start(ChallengeKind::Passengers);
	NoteChallengePassengers(a, 1000);
	ChallengesMonthlyLoop();
	expect(own() != nullptr && own()->progress == 1000, "passengers count");
	own()->start = TimerGameEconomy::date - 20 * CalendarTime::DAYS_IN_YEAR;
	ChallengesMonthlyLoop();
	expect(own() == nullptr && won(ChallengeKind::Passengers) == Medal::None, "out of time");
	log(ok ? "RESULT PASS: challenge test" : "RESULT FAIL: challenge test");
}
