/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_growth_test.cpp Test of the growth of towns, their ranks and their tall buildings. */

#include "stdafx.h"
#include "core/backup_type.hpp"
#include "company_func.h"
#include "console_func.h"
#include "fileio_func.h"
#include "gameplay.h"
#include "fios.h"
#include "saveload/saveload_func.h"
#include "station_base.h"
#include "screenshot.h"
#include "strings_func.h"
#include "town.h"
#include "town_growth.h"
#include "town_map.h"
#include "tile_cmd.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include <chrono>

#include "table/strings.h"

#include "safeguards.h"

/** Inhabitants and tall buildings of a town, counted on the map. */
static std::pair<uint, uint> CountTown(const Town *t)
{
	uint people = 0, towers = 0;
	for (TileIndex tile : Map::Iterate()) {
		if (!IsTileType(tile, TileType::House) || GetTownIndex(tile) != t->index) continue;
		const HouseSpec *hs = HouseSpec::Get(GetHouseType(tile));
		if (IsHouseCompleted(tile)) people += hs->population;
		if (IsTowerHouse(GetHouseType(tile)) && hs->building_flags.Any(BUILDING_HAS_1_TILE)) towers++;
	}
	return {people, towers};
}

/**
 * The ranks, scores and tall buildings of the towns of this game.
 * @param file Result file.
 * @param state Only tell what there is, for example after loading.
 */
void RunTownGrowthTest(std::optional<FileHandle> &&file, bool state)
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

	/* What the towns are like, and how fast they would grow with the original rules. */
	std::vector<Town *> towns;
	for (Town *t : Town::Iterate()) towns.push_back(t);
	std::ranges::sort(towns, std::greater<>{}, [](const Town *t) { return t->cache.population; });
	std::array<uint, to_underlying(TownRank::End)> ranks{};
	double before = 0, after = 0;
	uint served = 0;
	for (Town *t : towns) {
		ranks[to_underlying(GetPopulationRank(t->cache.population))]++;
		const TownService s = GetTownService(t);
		uint stations = 0;
		for (StationID id : GetStationsNearTown(t)) if (const Station *st = Station::GetIfValid(id); st != nullptr && (st->time_since_load <= 20 || st->time_since_unload <= 20)) stations++;
		static constexpr uint ORIGINAL[] = {320, 420, 300, 220, 160, 100};
		if (stations > 0) {
			served++;
			before += 1.0 / ORIGINAL[std::min(stations, 5U)] * (t->cache.num_houses / 50 + 1);
			after += 1.0 / GetScoreGrowthRate(s.score) * (t->cache.num_houses / 50 + 1);
		}
		if (t != towns.front() && towns.size() > 30 && GetTownRank(t) < TownRank::City && t->index.base() % 12 != 0) continue;
		log(fmt::format("INFO {}: {} people, {} houses, rank {}, {} towers, score {} (saved {}): carried {}% {}, {} of {} towns {}, rating {}% {}, {} jams -{}, rail {} metro {}, {} stations: {} instead of {}",
				GetString(STR_TOWN_NAME, t->index), t->cache.population, t->cache.num_houses, to_underlying(GetTownRank(t)), t->cache.towers, s.score, t->growth_score, s.carried, s.carried_points,
				s.destinations, s.wanted_destinations, s.destination_points, s.rating, s.service_points, s.jams, s.jam_points, s.rail, s.metro, stations, GetScoreGrowthRate(s.score), ORIGINAL[std::min(stations, 5U)]));
	}
	log(fmt::format("INFO {} towns: {} villages, {} towns, {} cities, {} big cities, {} metropolises; {} served, they grow {:.2f} times as fast as in the original game", towns.size(), ranks[0], ranks[1], ranks[2], ranks[3], ranks[4], served, before == 0 ? 0 : after / before));
	if (!expect(!towns.empty(), "there are towns")) return;
	uint wrong = 0;
	for (Town *t : std::span(towns).first(std::min<size_t>(towns.size(), 12))) {
		const auto [people, towers] = CountTown(t);
		if (people != t->cache.population || towers != t->cache.towers) wrong++;
	}
	expect(wrong == 0, fmt::format("inhabitants and towers are counted right: {} wrong", wrong));
	if (state) {
		uint towers = 0;
		for (const Town *t : towns) towers += t->cache.towers;
		expect(towers > 0, fmt::format("{} tall buildings", towers));
		return log(ok ? "RESULT PASS: town growth state" : "RESULT FAIL: town growth state");
	}

	/* Rules that do not need a map. */
	expect(GetPopulationRank(0) == TownRank::Village && GetPopulationRank(999) == TownRank::Village && GetPopulationRank(1000) == TownRank::Town && GetPopulationRank(1000000) == TownRank::Metropolis, "ranks by population");
	uint last = UINT_MAX;
	for (uint score = 0; score <= 100; score++) {
		const uint rate = GetScoreGrowthRate(score);
		if (rate > last || rate == 0) wrong++;
		last = rate;
	}
	expect(wrong == 0, "better transport never grows slower");
	const HouseSpec *high = nullptr, *low = nullptr;
	for (const HouseSpec &hs : HouseSpec::Specs()) {
		if (!hs.enabled || hs.probability == 0) continue;
		if (hs.population > 180) high = &hs;
		if (hs.population > 0 && hs.population < 40) low = &hs;
	}
	if (expect(high != nullptr && low != nullptr, "a high and a low house")) {
		auto share = [&](TownRank rank, bool trains) { return static_cast<double>(GetHouseWeight(*high, rank, trains)) / GetHouseWeight(*low, rank, trains); };
		expect(share(TownRank::Village, false) < share(TownRank::City, false) && share(TownRank::City, false) < share(TownRank::City, true), "high houses in cities, and more by the trains");
	}

	/* Every tall building, in the biggest town. */
	Town *t = towns.front();
	const TownRank rank = t->rank;
	uint built = 0;
	std::set<HouseID> kinds;
	for (uint tries = 0; tries < 400 && kinds.size() < TOWER_KINDS; tries++) {
		t->rank = TownRank::Metropolis;
		const uint had = t->cache.towers;
		if (!BuildTownTower(t)) continue; // Perhaps by another station.
		if (t->cache.towers != had + 1) break;
		built++;
		for (TileIndex tile : Map::Iterate()) {
			if (IsTileType(tile, TileType::House) && IsTowerHouse(GetHouseType(tile)) && HouseSpec::Get(GetHouseType(tile))->building_flags.Any(BUILDING_HAS_1_TILE)) kinds.insert(GetHouseType(tile));
		}
	}
	expect(kinds.size() >= 5, fmt::format("{} tall buildings of {} kinds", built, kinds.size()));
	MakeTileScreenshot(t->xy, 1200, 900, "ug_towers_new");
	/* Until they are finished. */
	auto unfinished = [&]() {
		uint n = 0;
		for (TileIndex tile : Map::Iterate()) if (IsTileType(tile, TileType::House) && IsTowerHouse(GetHouseType(tile)) && !IsHouseCompleted(tile)) n++;
		return n;
	};
	extern void AdvanceHouseConstruction(TileIndex tile);
	for (uint round = 0; round < 40 && unfinished() > 0; round++) {
		for (TileIndex tile : Map::Iterate()) {
			if (IsTileType(tile, TileType::House) && !IsHouseCompleted(tile)) AdvanceHouseConstruction(tile);
		}
		if (round == 6 || round == 13) MakeTileScreenshot(t->xy, 1200, 900, fmt::format("ug_towers_{}", round));
	}
	expect(unfinished() == 0, "they get finished");
	MakeTileScreenshot(t->xy, 1200, 900, "ug_towers");
	{
		const auto [people, towers] = CountTown(t);
		expect(people == t->cache.population && towers == t->cache.towers, fmt::format("{} people and {} towers, counted {} and {}", t->cache.population, t->cache.towers, people, towers));
	}
	expect(SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok, "saved the game as ug_test.sav");

	/* They can be described, and pulled down as a whole. */
	uint removed = 0, tiles = 0;
	const uint towers = t->cache.towers;
	for (TileIndex tile : Map::Iterate()) {
		if (!IsTileType(tile, TileType::House) || !IsTowerHouse(GetHouseType(tile))) continue;
		tiles++;
		TileDesc td{};
		GetTileDesc(tile, td);
		if (td.str == STR_NULL) wrong++;
		ClearTownHouse(t, tile);
		removed++;
	}
	expect(wrong == 0 && removed == towers && t->cache.towers == 0, fmt::format("{} towers pulled down from {} tiles, {} left", removed, tiles, t->cache.towers));
	{
		const auto [people, left] = CountTown(t);
		expect(people == t->cache.population && left == 0, fmt::format("{} people left, counted {}", t->cache.population, people));
	}
	t->rank = rank;

	/* The option. */
	const bool option = _gameplay_options.town_growth;
	_gameplay_options.town_growth = false;
	UpdateTownService(t);
	expect(t->growth_score == TOWN_SCORE_UNKNOWN, "without the option there is no score");
	_gameplay_options.town_growth = true;
	UpdateTownService(t);
	expect(t->growth_score <= 100, fmt::format("with it, the score is {}", t->growth_score));
	_gameplay_options.town_growth = option;
	log(ok ? "RESULT PASS: town growth test" : "RESULT FAIL: town growth test");
}

/** The towns while years go by, to compare the game with and without the option. */
struct TownYears {
	std::optional<FileHandle> file; ///< Result file.
	uint half_years = 0; ///< Reports still to come.
	uint done = 0; ///< Reports made.
	uint months = 0; ///< Months since the last report.
	std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now(); ///< Real time of the last report.
};
static std::optional<TownYears> _town_years; ///< The running test.
static std::unique_ptr<IntervalTimer<TimerGameEconomy>> _town_years_timer; ///< Watches it.

/** Write down how big the towns are now. */
static void ReportTownYears()
{
	TownYears &test = *_town_years;
	std::array<uint, to_underlying(TownRank::End)> ranks{};
	uint64_t people = 0, towers = 0, scores = 0, scored = 0;
	const Town *top = nullptr;
	for (const Town *t : Town::Iterate()) {
		people += t->cache.population;
		towers += t->cache.towers;
		ranks[to_underlying(GetPopulationRank(t->cache.population))]++;
		if (t->growth_score <= 100) { scores += t->growth_score; scored++; }
		if (top == nullptr || t->cache.population > top->cache.population) top = t;
	}
	const auto now = std::chrono::steady_clock::now();
	fmt::print(*test.file, "INFO {} half years: {} people, biggest {}, ranks {}/{}/{}/{}/{}, {} towers, average score {}, {} s\n", test.done, people, top == nullptr ? 0 : top->cache.population,
			ranks[0], ranks[1], ranks[2], ranks[3], ranks[4], towers, scored == 0 ? 0 : scores / scored, std::chrono::duration_cast<std::chrono::seconds>(now - test.since).count());
	fflush(*test.file);
	test.since = now;
}

/**
 * Let years go by.
 * @param file Result file.
 * @param half_years How many half years.
 * @param option Whether towns grow by the quality of their transport.
 */
void RunTownYearsTest(std::optional<FileHandle> &&file, uint half_years, bool option)
{
	if (!file.has_value()) return;
	_gameplay_options.town_growth = option;
	_town_years.emplace();
	_town_years->file = std::move(file);
	_town_years->half_years = half_years;
	ReportTownYears();
	_town_years_timer = std::make_unique<IntervalTimer<TimerGameEconomy>>(TimerGameEconomy::TPeriod{TimerGameEconomy::Trigger::Month, TimerGameEconomy::Priority::None}, [](auto) {
		if (!_town_years.has_value() || ++_town_years->months < 6) return;
		_town_years->months = 0;
		_town_years->done++;
		ReportTownYears();
		if (_town_years->done < _town_years->half_years) return;
		fmt::print(*_town_years->file, "RESULT PASS: town years\n");
		fflush(*_town_years->file);
		_town_years.reset();
		_exit_game = true;
	});
}
