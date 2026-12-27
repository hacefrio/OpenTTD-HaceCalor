/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file companies_test.cpp Test of a game with 100 companies: 'underground_test companies' and 'underground_test owners'. */

#include "stdafx.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "console_func.h"
#include "core/backup_type.hpp"
#include "engine_base.h"
#include "engine_func.h"
#include "fileio_func.h"
#include "landscape.h"
#include "rail_cmd.h"
#include "road_cmd.h"
#include "road_map.h"
#include "saveload/saveload_func.h"
#include "signal_func.h"
#include "signs_base.h"
#include "station_base.h"
#include "station_cmd.h"
#include "station_map.h"
#include "tile_map.h"
#include "tilearea_type.h"
#include "town.h"
#include "tunnelbridge_cmd.h"
#include "vehicle_base.h"
#include "vehicle_cmd.h"

#include "safeguards.h"

extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());

/** What a look at every owner of the game gave. */
struct OwnerCheck {
	uint wrong = 0; ///< Things with an owner that does not exist.
	std::string first_wrong; ///< The first of them.
	uint64_t digest = 14695981039346656037ULL; ///< Changes when any owner changes.
	std::array<uint, MAX_COMPANIES> things{}; ///< How many things each company owns.

	/**
	 * Count an owner.
	 * @param o The owner.
	 * @param special Whether a town, water or nobody may be the owner too.
	 * @param what What kind of thing it is.
	 * @param index Which one.
	 */
	void Add(Owner o, bool special, std::string_view what, uint index)
	{
		for (uint64_t v : {uint64_t{index}, uint64_t{o.base()}}) this->digest = (this->digest ^ v) * 1099511628211ULL;
		if (Company::IsValidID(o)) {
			this->things[o.base()]++;
		} else if (!special || o < MAX_COMPANIES || o >= OWNER_END) {
			if (this->wrong++ == 0) this->first_wrong = fmt::format("{} {} of owner {}", what, index, o);
		}
	}
};

/**
 * Look at the owner of everything.
 * @return What was found.
 */
static OwnerCheck CheckOwners()
{
	OwnerCheck check;
	for (TileIndex t : Map::IterateAll()) {
		if (!IsTileType(t, TileType::House) && !IsTileType(t, TileType::Industry) && !IsTileType(t, TileType::Void)) check.Add(GetTileOwner(t), true, "tile", t.base());
		if (!MayHaveRoad(t)) continue;
		for (RoadTramType rtt : ROADTRAMTYPES_ALL) {
			if (HasTileRoadType(t, rtt)) check.Add(GetRoadOwner(t, rtt), true, rtt == RoadTramType::Road ? "road" : "tram", t.base());
		}
	}
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->type < VehicleType::CompanyEnd) check.Add(v->owner, false, "vehicle", v->index.base()); // Smoke and the like have no owner at all.
	}
	for (const BaseStation *st : BaseStation::Iterate()) check.Add(st->owner, true, "station", st->index.base());
	for (const Sign *si : Sign::Iterate()) check.Add(si->owner, true, "sign", si->index.base());
	return check;
}

/**
 * Tell whether every owner in this game exists, with a number that has to be the same after saving and loading.
 * @param file Result file.
 */
void RunOwnersTest(std::optional<FileHandle> &&file)
{
	const OwnerCheck check = CheckOwners();
	const std::string text = fmt::format("INFO {} companies, digest {:016x}, wrong {} {}\nRESULT {}: owners\n", Company::GetNumItems(), check.digest, check.wrong, check.first_wrong, check.wrong == 0 ? "PASS" : "FAIL");
	IConsolePrint(CC_DEFAULT, text);
	if (file.has_value()) fmt::print(*file, "{}", text);
}

/**
 * Fill the game with companies that all build something, also on each other's roads.
 * @param file Result file.
 */
void RunCompaniesTest(std::optional<FileHandle> &&file)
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
	/* For things that are done by each company: only tell what goes wrong. */
	auto need = [&](bool good, const std::string &what) {
		if (!good) expect(false, what);
		return good;
	};

	while (Company::GetNumItems() < MAX_COMPANIES && DoStartupNewCompany(false) != nullptr) {}
	expect(Company::GetNumItems() == MAX_COMPANIES, fmt::format("{} companies", Company::GetNumItems()));
	expect(DoStartupNewCompany(false) == nullptr, "not one more");

	std::set<std::pair<Colours, Colours>> colours;
	for (const Company *c : Company::Iterate()) colours.emplace(c->livery[LiveryScheme::Default].colour1, c->livery[LiveryScheme::Default].colour2);
	expect(colours.size() == MAX_COMPANIES, fmt::format("{} pairs of colours", colours.size()));

	CompanyMask mask;
	for (const Company *c : Company::Iterate()) if (c->index.base() % 7 == 3) mask.Set(c->index);
	uint members = 0;
	for (CompanyID c : mask) members += c.base() % 7 == 3;
	expect(members == mask.Count() && members == 14 && mask.Test(CompanyID{94}) && !mask.Test(CompanyID{95}) && !mask.Test(OWNER_TOWN), "a set of companies");

	/* Every combination of owners in one tile. */
	const TileIndex scratch = [&]() {
		for (TileIndex t : Map::Iterate()) if (IsTileType(t, TileType::Clear)) return t;
		return INVALID_TILE;
	}();
	uint mixed = 0;
	for (uint8_t i = 0; i < OWNER_END.base(); i++) {
		if (Owner{i} == OWNER_NONE || Owner{i} == OWNER_WATER || Owner{i} == OWNER_DEITY) continue;
		const Owner rail{static_cast<uint8_t>((i * 7) % MAX_COMPANIES)}, road{i}, tram{static_cast<uint8_t>((i * 13 + 5) % MAX_COMPANIES)};
		MakeRoadCrossing(scratch, road, tram, rail, Axis::X, RAILTYPE_RAIL, ROADTYPE_ROAD, ROADTYPE_TRAM, TownID::Invalid());
		bool good = GetTileOwner(scratch) == rail && GetRoadOwner(scratch, RoadTramType::Road) == road && GetRoadOwner(scratch, RoadTramType::Tram) == tram;
		MakeRoadNormal(scratch, ROAD_X, ROADTYPE_ROAD, ROADTYPE_TRAM, TownID::Invalid(), road, tram);
		good &= GetTileOwner(scratch) == road && GetRoadOwner(scratch, RoadTramType::Road) == road && GetRoadOwner(scratch, RoadTramType::Tram) == tram;
		if (!good) mixed++;
	}
	expect(mixed == 0, fmt::format("owners of rail, road and tram on one tile, {} wrong", mixed));
	DoClearSquare(scratch);

	/* Every company builds on its own piece of land. */
	std::vector<TileIndex> plots;
	for (uint y = 4; y + 8 < Map::SizeY() && plots.size() < MAX_COMPANIES; y += 4) {
		for (uint x = 4; x + 8 < Map::SizeX() && plots.size() < MAX_COMPANIES; x += 5) {
			const TileArea area(TileXY(x, y), 4, 3);
			bool good = true;
			for (TileIndex t : area) good &= IsTileType(t, TileType::Clear) && IsTileFlat(t);
			if (good) plots.push_back(area.tile);
		}
	}
	if (!expect(plots.size() == MAX_COMPANIES, fmt::format("{} pieces of land", plots.size()))) return log("RESULT FAIL: companies test");

	const DoCommandFlags execute = {DoCommandFlag::Execute, DoCommandFlag::Auto};
	auto at = [&](CompanyID c, int x, int y) { return TileAddXY(plots[c.base()], x, y); };
	auto engine_for = [](VehicleType type, CompanyID company) {
		for (const Engine *e : Engine::IterateType(type)) {
			if (!IsEngineBuildable(e->index, type, company)) continue;
			if (type == VehicleType::Train ? e->VehInfo<RailVehicleInfo>().railtypes.Test(RAILTYPE_RAIL) && e->VehInfo<RailVehicleInfo>().railveh_type != RailVehicleType::Wagon : e->VehInfo<RoadVehicleInfo>().roadtype == ROADTYPE_ROAD) return e->index;
		}
		return EngineID::Invalid();
	};
	for (Company *c : Company::Iterate()) {
		const CompanyID me = c->index;
		c->money = 10000000;
		c->avail_roadtypes.Set(ROADTYPE_TRAM);
		AutoRestoreBackup cur_company(_current_company, me);
		need(Command<Commands::BuildRailDepot>::Do(execute, at(me, 0, 0), RAILTYPE_RAIL, DiagDirection::SW).Succeeded(), fmt::format("rail depot of {}", me));
		need(Command<Commands::BuildRail>::Do(execute, at(me, 1, 0), RAILTYPE_RAIL, Track::X, false).Succeeded(), fmt::format("rail of {}", me));
		need(Command<Commands::BuildRoadDepot>::Do(execute, at(me, 0, 1), ROADTYPE_ROAD, DiagDirection::SW).Succeeded(), fmt::format("road depot of {}", me));
		for (int x = 1; x < 4; x++) need(Command<Commands::BuildRoad>::Do(execute, at(me, x, 1), ROAD_X, ROADTYPE_ROAD, {}, TownID::Invalid()).Succeeded(), fmt::format("road {} of {}", x, me));
		need(Command<Commands::BuildRailStation>::Do(execute, at(me, 2, 0), RAILTYPE_RAIL, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded(), fmt::format("station of {}", me));
		need(Command<Commands::BuildRoadStop>::Do(execute, at(me, 1, 1), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, GetStationIndex(at(me, 2, 0)), false).Succeeded(), fmt::format("road stop of {}", me));
		need(Command<Commands::BuildBridge>::Do(execute, at(me, 3, 2), at(me, 0, 2), TransportType::Rail, 0, RAILTYPE_RAIL, INVALID_ROADTYPE).Succeeded(), fmt::format("bridge of {}", me));
		for (auto [type, depot] : {std::pair{VehicleType::Train, at(me, 0, 0)}, std::pair{VehicleType::Road, at(me, 0, 1)}}) {
			auto [cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, engine_for(type, me), true, INVALID_CARGO, ClientID::Invalid);
			need(cost.Succeeded() && Vehicle::Get(vehicle)->owner == me, fmt::format("vehicle of {}", me));
		}
		UpdateSignalsInBuffer(); // As at the end of every command of a player.
	}
	/* And on the road of the next one: a tram line, and a railway across. */
	for (const Company *c : Company::Iterate()) {
		const CompanyID me = c->index, next{static_cast<uint8_t>((me.base() + 1) % MAX_COMPANIES)}, third{static_cast<uint8_t>((me.base() + 2) % MAX_COMPANIES)};
		AutoRestoreBackup cur_company(_current_company, me);
		need(Command<Commands::BuildRoad>::Do(execute, at(next, 2, 1), ROAD_X, ROADTYPE_TRAM, {}, TownID::Invalid()).Succeeded(), fmt::format("tram of {} on the road of {}", me, next));
		need(Command<Commands::BuildRail>::Do(execute, at(third, 3, 1), RAILTYPE_RAIL, Track::Y, false).Succeeded(), fmt::format("crossing of {} on the road of {}", me, third));
		UpdateSignalsInBuffer();
	}
	uint wrong = 0;
	for (const Company *c : Company::Iterate()) {
		const CompanyID me = c->index, next{static_cast<uint8_t>((me.base() + 1) % MAX_COMPANIES)}, third{static_cast<uint8_t>((me.base() + 2) % MAX_COMPANIES)};
		wrong += GetRoadOwner(at(next, 2, 1), RoadTramType::Tram) != me || GetRoadOwner(at(next, 2, 1), RoadTramType::Road) != next;
		wrong += GetTileOwner(at(third, 3, 1)) != me || GetRoadOwner(at(third, 3, 1), RoadTramType::Road) != third;
		wrong += GetTileOwner(at(me, 0, 0)) != me || GetTileOwner(at(me, 0, 1)) != me || GetTileOwner(at(me, 1, 0)) != me;
		wrong += GetTileOwner(at(me, 2, 0)) != me || GetTileOwner(at(me, 1, 1)) != me || GetRoadOwner(at(me, 1, 1), RoadTramType::Road) != me || GetTileOwner(at(me, 3, 2)) != me || Station::GetByTile(at(me, 1, 1))->owner != me;
		wrong += c->infrastructure.road[ROADTYPE_TRAM] != 2 || c->infrastructure.GetRailTotal() == 0;
	}
	expect(wrong == 0, fmt::format("everybody owns what it built, {} wrong", wrong));

	/* A company that ends leaves nothing behind. */
	const CompanyID last{MAX_COMPANIES - 1}, buyer{40};
	auto others = CheckOwners();
	expect(others.wrong == 0 && std::ranges::all_of(others.things, [](uint n) { return n >= 9; }), fmt::format("owners exist, wrong {} {}", others.wrong, others.first_wrong));
	expect(SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok, "saved the game as ug_test.sav");
	log(fmt::format("INFO saved with digest {:016x}", others.digest));

	{
		AutoRestoreBackup cur_company(_current_company, last);
		ChangeOwnershipOfCompanyItems(last, buyer);
	}
	delete Company::Get(last);
	const OwnerCheck after = CheckOwners();
	expect(after.wrong == 0 && after.things[buyer.base()] == others.things[buyer.base()] + others.things[last.base()], fmt::format("one bought another: {} + {} = {} things, wrong {} {}", others.things[buyer.base()], others.things[last.base()], after.things[buyer.base()], after.wrong, after.first_wrong));
	{
		const CompanyID gone{70};
		AutoRestoreBackup cur_company(_current_company, gone);
		ChangeOwnershipOfCompanyItems(gone, INVALID_OWNER);
		delete Company::Get(gone);
		const OwnerCheck closed = CheckOwners();
		expect(closed.wrong == 0, fmt::format("one closed, wrong {} {}", closed.wrong, closed.first_wrong));
	}
	Company *again = DoStartupNewCompany(false);
	expect(again != nullptr && again->index == CompanyID{70}, "a new one takes its place");

	log(ok ? "RESULT PASS: companies test" : "RESULT FAIL: companies test");
}
