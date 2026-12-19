/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file underground_test.cpp Self-test of the underground layer.
 *
 * The console command 'underground_test' builds a ramp from the surface to the underground,
 * underground rails, a depot and a train, then runs the game for a while and checks that
 * the train travels between both layers. The results are written to the console and to
 * 'underground_test.txt' in the personal directory.
 */

#include "stdafx.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "console_func.h"
#include "console_type.h"
#include "core/backup_type.hpp"
#include "core/string_consumer.hpp"
#include "engine_base.h"
#include "engine_func.h"
#include "fileio_func.h"
#include "rail_cmd.h"
#include "rock_map.h"
#include "slope_func.h"
#include "train.h"
#include "tunnel_map.h"
#include "tunnelbridge_cmd.h"
#include "vehicle_cmd.h"
#include "order_base.h"
#include "order_cmd.h"
#include "saveload/saveload_func.h"
#include "screenshot.h"
#include "station_base.h"
#include "station_cmd.h"
#include "newgrf_station.h"
#include "town.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_game_tick.h"
#include "signal_func.h"
#include "network/network_type.h"

#include "safeguards.h"

extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());

/**
 * Find a surface tile where a ramp to the underground can be built, with room for rails behind its exit.
 * @param rt The rail type to build.
 * @param rail_length Number of free underground tiles needed behind the exit.
 * @return The tile, or INVALID_TILE if there is none.
 */
static TileIndex FindRampLocation(RailType rt, int rail_length)
{
	for (TileIndex tile : Map::Iterate()) {
		if (DistanceFromEdge(tile) < 6) continue;
		if (Command<Commands::BuildLayerTunnel>::Do({}, tile, rt).Failed()) continue;

		DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile));
		TileIndex exit = TileAddByDiagDir(TileOnLayer(tile, MAP_LAYER_UNDERGROUND), dir);
		bool room = true;
		TileIndex t = exit;
		for (int i = 0; i < rail_length && room; i++) {
			t = TileAddByDiagDir(t, dir);
			room = IsValidTile(t) && IsInnerTile(t) && IsTileType(t, TileType::Rock);
		}
		if (room) return tile;
	}
	return INVALID_TILE;
}

/**
 * Find a train engine the company can build for the given rail type.
 * @param company The company.
 * @param rt The rail type.
 * @return The engine, or EngineID::Invalid().
 */
static EngineID FindTrainEngine(CompanyID company, RailType rt)
{
	for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
		if (!IsEngineBuildable(e->index, VehicleType::Train, company)) continue;
		if (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon) continue;
		if (!e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) continue;
		return e->index;
	}
	return EngineID::Invalid();
}

/** State of a running underground self-test. */
struct UndergroundTestState {
	std::optional<FileHandle> file; ///< File to write the results to.
	VehicleID vehicle; ///< The train being watched.
	uint ticks_left = 0; ///< Ticks to keep watching.
	uint tick = 0; ///< Ticks watched so far.
	bool seen_underground = false; ///< Has the train been seen driving underground?
	bool seen_surface = false; ///< Has the train been seen driving on the surface?
	int layer_changes = 0; ///< Number of times the train changed layers.
	int last_layer = -1; ///< Layer the train was on in the previous tick.
	bool save_when_done = false; ///< Save the game when the test is done.
	StationID station_a = StationID::Invalid(); ///< First station of the route test, if any.
	StationID station_b = StationID::Invalid(); ///< Second station of the route test, if any.
	StationID last_visited = StationID::Invalid(); ///< Last station the train stopped at.
	int visits_a = 0; ///< Number of stops at the first station.
	int visits_b = 0; ///< Number of stops at the second station.

	/**
	 * Write a line to the console and the result file.
	 * @param message The line.
	 */
	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (this->file.has_value()) {
			fmt::print(*this->file, "{}\n", message);
			fflush(*this->file);
		}
	}
};

static std::unique_ptr<UndergroundTestState> _test; ///< The running self-test, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _test_timer; ///< Timer that watches the self-test.

/** Check the train of the running self-test; called every tick. */
static void WatchUndergroundTest()
{
	if (_test == nullptr) return;
	UndergroundTestState &test = *_test;

	bool done = false;
	const Train *t = Train::GetIfValid(test.vehicle);
	if (t == nullptr) {
		test.Log(fmt::format("FAIL train disappeared at tick {}", test.tick));
		done = true;
	} else {
		const int layer = t->y_pos / (int)(Map::SizeY() * TILE_SIZE);
		if (layer != test.last_layer) {
			if (test.last_layer != -1) test.layer_changes++;
			test.Log(fmt::format("INFO tick {}: train now on layer {} at {}x{}, hidden={}", test.tick, layer, TileX(t->tile), TileLayerY(t->tile), t->vehstatus.Test(VehState::Hidden)));
			test.last_layer = layer;
		}
		if (test.tick % 500 == 0) {
			test.Log(fmt::format("INFO tick {}: tile {}x{} layer {}, track {:x}, speed {}, crashed={}", test.tick, TileX(t->tile), TileLayerY(t->tile), layer, t->track.base(), t->cur_speed, t->vehstatus.Test(VehState::Crashed)));
		}
		if (!t->vehstatus.Test(VehState::Hidden) && t->track != Track::Wormhole && t->track != Track::Depot) {
			if (layer == (int)MAP_LAYER_SURFACE) test.seen_surface = true;
			if (layer == (int)MAP_LAYER_UNDERGROUND) test.seen_underground = true;
		}
		if (t->last_station_visited != test.last_visited) {
			test.last_visited = t->last_station_visited;
			if (test.last_visited == test.station_a) test.visits_a++;
			if (test.last_visited == test.station_b) test.visits_b++;
			if (test.last_visited != StationID::Invalid()) {
				test.Log(fmt::format("INFO tick {}: train stopped at station {} on layer {}", test.tick, test.last_visited.base(), GetTileLayer(Station::Get(test.last_visited)->xy)));
			}
		}
		if (t->vehstatus.Test(VehState::Crashed)) {
			test.Log(fmt::format("FAIL train crashed at tick {}", test.tick));
			done = true;
		}
	}

	test.tick++;
	if (test.tick >= test.ticks_left) done = true;
	if (!done) return;

	bool pass = test.seen_underground && test.seen_surface && test.layer_changes >= 2;
	if (test.station_a != StationID::Invalid()) {
		/* Route test: the train must have served both stations, on both layers, more than once. */
		test.Log(fmt::format("INFO stops at surface station: {}, stops at underground station: {}", test.visits_a, test.visits_b));
		pass = pass && test.visits_a >= 1 && test.visits_b >= 1 && test.visits_a + test.visits_b >= 3;
	}
	test.Log(fmt::format("RESULT {}: seen underground={}, seen surface={}, layer changes={}", pass ? "PASS" : "FAIL", test.seen_underground, test.seen_surface, test.layer_changes));
	if (test.save_when_done) {
		bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		test.Log(fmt::format("{} saved the game as ug_test.sav", saved ? "OK  " : "FAIL"));
	}
	_test.reset();
	_exit_game = true;
}

/**
 * Check whether a route test can be laid out with a ramp at the given tile:
 * a surface station in front of the ramp, and rails, a station and a depot behind its exit.
 * @param tile The surface tile for the ramp.
 * @param rt The rail type.
 * @return true iff everything can be built.
 */
static bool CanBuildRouteAt(TileIndex tile, RailType rt)
{
	if (DistanceFromEdge(tile) < 8) return false;
	if (Command<Commands::BuildLayerTunnel>::Do({}, tile, rt).Failed()) return false;

	DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile));
	DiagDirection back = ReverseDiagDir(dir);
	Track track = DiagDirToDiagTrack(dir);

	/* Underground: free rock behind the exit, also next to the line for the curve tests. */
	TileIndex t = TileAddByDiagDir(TileOnLayer(tile, MAP_LAYER_UNDERGROUND), dir);
	for (int i = 0; i < 6; i++) {
		t = TileAddByDiagDir(t, dir);
		if (!IsValidTile(t) || !IsInnerTile(t) || !IsTileType(t, TileType::Rock)) return false;
	}

	/* Surface: a rail tile and a three tile station in front of the entrance. */
	TileIndex s1 = TileAddByDiagDir(tile, back);
	if (Command<Commands::BuildRail>::Do({}, s1, rt, track, false).Failed()) return false;
	TileIndex s2 = TileAddByDiagDir(s1, back);
	TileIndex s4 = TileAddByDiagDir(TileAddByDiagDir(s2, back), back);
	TileArea station(s2, s4);
	return Command<Commands::BuildRailStation>::Do({}, station.tile, rt, DiagDirToAxis(dir), 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
}

/** Run the underground self-test. @copydoc IConsoleCmdProc */
bool ConUndergroundTest(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Self-test of the underground layer: builds a ramp, rails, a depot and a train, then runs the game. Usage: 'underground_test [<ticks>]'.");
		return true;
	}

	uint ticks = 3000;
	bool verify = argv.size() > 1 && argv[1] == "verify";
	bool route = argv.size() > 1 && argv[1] == "route";
	size_t ticks_arg = (verify || route) ? 2 : 1;
	if (argv.size() > ticks_arg) {
		auto value = ParseInteger<uint>(argv[ticks_arg]);
		if (value.has_value()) ticks = *value;
	}

	auto file = FileHandle::Open(_personal_dir + "underground_test.txt", "w");
	auto log = [&file](const std::string &message) {
		IConsolePrint(CC_DEFAULT, message);
		if (file.has_value()) fmt::print(*file, "{}\n", message);
	};
	auto check = [&log](std::string_view what, const CommandCost &cost) {
		if (cost.Succeeded()) {
			log(fmt::format("OK   {} (cost {})", what, cost.GetCost()));
		} else {
			log(fmt::format("FAIL {} (error string {})", what, cost.GetErrorMessage().base()));
		}
		return cost.Succeeded();
	};

	if (route) {
		/* A passenger line between a surface station and an underground station, through a ramp, with path signals. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		Backup<CompanyID> cur_company(_current_company, company);
		const RailType rt = RAILTYPE_RAIL;

		TileIndex ramp = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (CanBuildRouteAt(tile, rt)) {
				ramp = tile;
				break;
			}
		}
		if (ramp == INVALID_TILE) {
			log("FAIL no place found for the route test");
			cur_company.Restore();
			return true;
		}

		DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(ramp));
		DiagDirection back = ReverseDiagDir(dir);
		Track track = DiagDirToDiagTrack(dir);
		Axis axis = DiagDirToAxis(dir);

		check(fmt::format("build ramp at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt));
		TileIndex exit = GetOtherTunnelEnd(ramp);

		/* Surface side. */
		TileIndex s1 = TileAddByDiagDir(ramp, back);
		TileIndex s2 = TileAddByDiagDir(s1, back);
		TileIndex s4 = TileAddByDiagDir(TileAddByDiagDir(s2, back), back);
		check("build surface rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, s1, rt, track, false));
		check("build surface station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, TileArea(s2, s4).tile, rt, axis, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false));

		/* Underground side. */
		TileIndex u1 = TileAddByDiagDir(exit, dir);
		TileIndex u2 = TileAddByDiagDir(u1, dir);
		TileIndex u4 = TileAddByDiagDir(TileAddByDiagDir(u2, dir), dir);
		TileIndex depot = TileAddByDiagDir(u4, dir);
		check("build underground rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, u1, rt, track, false));
		check("build underground station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, TileArea(u2, u4).tile, rt, axis, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false));
		check("build underground depot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, rt, back));

		/* Path signals on both sides of the ramp. */
		check("build surface path signal", Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, s1, track, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Path, 0, 0));
		check("build underground path signal", Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, u1, track, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Path, 0, 0));
		check("build underground block signal on station track", Command<Commands::BuildSignal>::Do({}, u1, track, SignalType::Block, SignalVariant::Semaphore, true, false, false, SignalType::Block, SignalType::Path, 0, 0));

		/* Curves and junctions next to the line, to see they can be built underground. */
		DiagDirection side = ChangeDiagDir(dir, DiagDirDiff::Right90);
		TileIndex curve_tile = TileAddByDiagDir(TileAddByDiagDir(u2, side), side);
		TileIndex junction_tile = TileAddByDiagDir(TileAddByDiagDir(u4, side), side);
		if (IsValidTile(curve_tile) && IsTileType(curve_tile, TileType::Rock) && IsValidTile(junction_tile) && IsTileType(junction_tile, TileType::Rock)) {
			check("build underground curves", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, curve_tile, rt, Track::Upper, false));
			check("build underground opposite curve", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, curve_tile, rt, Track::Lower, false));
			check("build underground straight track", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, junction_tile, rt, Track::X, false));
			check("build underground junction", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, junction_tile, rt, Track::Left, false));
			check("build underground crossing", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, junction_tile, rt, Track::Y, false));
		} else {
			log("INFO no room next to the line for the curve tests");
		}

		/* A train running between both stations. */
		EngineID engine = FindTrainEngine(company, rt);
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, engine, true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		StationID surface_station = GetStationIndex(s2);
		StationID underground_station = GetStationIndex(u2);
		Order order_a;
		order_a.MakeGoToStation(surface_station);
		Order order_b;
		order_b.MakeGoToStation(underground_station);
		check("order to the surface station", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 0, order_a));
		check("order to the underground station", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 1, order_b));
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();

		log(fmt::format("{} screenshot of the underground line", MakeTileScreenshot(u2, 800, 500, "ug_route_underground") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot of the surface line", MakeTileScreenshot(s2, 800, 500, "ug_route_surface") ? "OK  " : "FAIL"));

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->station_a = surface_station;
		_test->station_b = underground_station;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train run between both stations for {} ticks", ticks));
		return true;
	}

	if (verify) {
		/* Check what was built by an earlier run, after saving and loading the game. */
		uint layer_tunnels = 0;
		uint underground_rails = 0;
		uint underground_stations = 0;
		for (TileIndex tile : Map::IterateAll()) {
			if (IsLayerTunnelTile(tile)) layer_tunnels++;
			if (!IsUndergroundTile(tile)) continue;
			if (IsTileType(tile, TileType::Railway)) underground_rails++;
			if (IsTileType(tile, TileType::Station)) underground_stations++;
		}
		log(fmt::format("{} after loading: {} ramp ends, {} underground rail tiles, {} underground station tiles", layer_tunnels == 2 && underground_rails > 0 && underground_stations > 0 ? "OK  " : "FAIL", layer_tunnels, underground_rails, underground_stations));

		VehicleID vehicle = VehicleID::Invalid();
		for (const Train *t : Train::Iterate()) {
			if (t->IsFrontEngine()) {
				vehicle = t->index;
				break;
			}
		}
		if (vehicle == VehicleID::Invalid()) {
			log("FAIL no train found after loading");
			return true;
		}

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the loaded train for {} ticks", ticks));
		return true;
	}

	CompanyID company = _local_company;
	if (!Company::IsValidID(company)) {
		/* Without a user interface there may be no company yet; start one. */
		Company *c = DoStartupNewCompany(false);
		if (c == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		company = c->index;
		log(fmt::format("INFO started company {}", company.base()));
	}

	Backup<CompanyID> cur_company(_current_company, company);
	const RailType rt = RAILTYPE_RAIL;
	const int rail_length = 5;

	TileIndex ramp = FindRampLocation(rt, rail_length + 1);
	if (ramp == INVALID_TILE) {
		log("FAIL no place found for a ramp to the underground");
		cur_company.Restore();
		return true;
	}

	DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(ramp));
	Track track = DiagDirToDiagTrack(dir);
	if (!check(fmt::format("build ramp at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt))) {
		cur_company.Restore();
		return true;
	}

	TileIndex exit = GetOtherTunnelEnd(ramp);
	log(fmt::format("INFO ramp exit at {}x{} on layer {}, back to entrance: {}", TileX(exit), TileLayerY(exit), GetTileLayer(exit), GetOtherTunnelEnd(exit) == ramp ? "yes" : "NO"));

	TileIndex rail_start = TileAddByDiagDir(exit, dir);
	TileIndex rail_end = rail_start;
	for (int i = 1; i < rail_length; i++) rail_end = TileAddByDiagDir(rail_end, dir);
	TileIndex depot = TileAddByDiagDir(rail_end, dir);

	check("build underground rails", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, rail_end, rail_start, rt, track, false, true));
	check("build underground depot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, rt, ReverseDiagDir(dir)));

	/* An underground station on the rails; it must serve the surface above it. */
	TileIndex platform_end = TileAddByDiagDir(TileAddByDiagDir(rail_start, dir), dir);
	TileArea platform(rail_start, platform_end);
	if (check("build underground station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, platform.tile, rt, DiagDirToAxis(dir), 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false))) {
		UpdateSignalsInBuffer();
		const Station *st = Station::GetByTile(rail_start);
		TileIndex above = TileOnLayer(rail_start, MAP_LAYER_SURFACE);
		const Town *town = st->town;
		log(fmt::format("{} station catchment covers the surface above it", st->TileIsInCatchment(above) ? "OK  " : "FAIL"));
		log(fmt::format("{} station town is the town closest to the surface above (distance {})", town == CalcClosestTownFromTile(above) ? "OK  " : "FAIL", DistanceManhattan(above, town->xy)));
	}

	/* Some rails in front of the entrance on the surface; the train reverses at their end. */
	TileIndex surface_start = TileAddByDiagDir(ramp, ReverseDiagDir(dir));
	TileIndex surface_end = TileAddByDiagDir(TileAddByDiagDir(surface_start, ReverseDiagDir(dir)), ReverseDiagDir(dir));
	check("build surface rails", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, surface_end, surface_start, rt, track, false, false));

	EngineID engine = FindTrainEngine(company, rt);
	if (engine == EngineID::Invalid()) {
		log("FAIL no train engine available");
		cur_company.Restore();
		return true;
	}

	auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, engine, true, INVALID_CARGO, ClientID::Invalid);
	if (!check("build train", build_cost)) {
		cur_company.Restore();
		return true;
	}
	check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
	/* Commands from the user interface do this after every command. */
	UpdateSignalsInBuffer();
	cur_company.Restore();

	/* Pictures of both ends of the ramp, to check how things look. */
	log(fmt::format("{} screenshot of the underground", MakeTileScreenshot(rail_start, 800, 500, "ug_underground") ? "OK  " : "FAIL"));
	log(fmt::format("{} screenshot of the surface", MakeTileScreenshot(ramp, 800, 500, "ug_surface") ? "OK  " : "FAIL"));

	/* Let the game run and watch the train on every tick. */
	_test = std::make_unique<UndergroundTestState>();
	_test->file = std::move(file);
	_test->vehicle = vehicle;
	_test->ticks_left = ticks;
	_test->save_when_done = true;
	_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
	_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
	return true;
}
