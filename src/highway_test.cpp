/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file highway_test.cpp Test of the highways: 'underground_test highway'. */

#include "stdafx.h"
#include "bridge_map.h"
#include "build_ghost.h"
#include "command_func.h"
#include "company_base.h"
#include "company_cmd.h"
#include "company_func.h"
#include "console_func.h"
#include "core/backup_type.hpp"
#include "engine_base.h"
#include "engine_func.h"
#include "fileio_func.h"
#include "gameplay_cmd.h"
#include "highway.h"
#include "landscape_cmd.h"
#include "misc_cmd.h"
#include "order_cmd.h"
#include "private_cars.h"
#include "rail_cmd.h"
#include "road_cmd.h"
#include "road_map.h"
#include "roadstop_base.h"
#include "roadveh.h"
#include "saveload/saveload_func.h"
#include "screenshot.h"
#include "station_base.h"
#include "station_cmd.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_game_tick.h"
#include "tunnelbridge_map.h"
#include "undo.h"
#include "vehicle_cmd.h"
#include "viewport_func.h"

#include <chrono>
#include <set>

#include "table/strings.h"

#include "safeguards.h"

extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());

/** State of the test. */
struct HighwayTest {
	std::optional<FileHandle> file; ///< Result file.
	bool ok = true; ///< No check failed yet.
	VehicleID bus = VehicleID::Invalid(); ///< The bus.
	StationID stop_a = StationID::Invalid(); ///< Where it starts.
	StationID stop_b = StationID::Invalid(); ///< Where it goes.
	StationID last = StationID::Invalid(); ///< The last stop it visited.
	uint visits = 0; ///< Stops visited.
	uint ticks_left = 0; ///< Ticks to go.
	std::map<TileIndex, DiagDirection> lanes; ///< One way tiles and where vehicles drive on them.
	uint on_lanes = 0; ///< Ticks on the highway.
	uint wrong_way = 0; ///< Ticks against the traffic.
	TileIndex middle = INVALID_TILE; ///< For the last picture.
	TileIndex interchange = INVALID_TILE; ///< Tile of the highway under the interchange.

	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (!this->file.has_value()) return;
		fmt::print(*this->file, "{}\n", message);
		fflush(*this->file);
	}

	bool Expect(bool good, const std::string &what)
	{
		this->Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
		this->ok &= good;
		return good;
	}

	void Finish() { this->Log(this->ok ? "RESULT PASS: highway test" : "RESULT FAIL: highway test"); }
};
static std::unique_ptr<HighwayTest> _highway_test; ///< The running test.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _highway_test_timer; ///< Timer that watches it.

/** A screenshot around a tile. */
static bool HighwayScreenshot(TileIndex tile, const std::string &name)
{
	return MakeTileScreenshot(tile, 1200, 760, name);
}

/** Watch the bus. */
static void WatchHighwayTest()
{
	if (_highway_test == nullptr) return;
	HighwayTest &test = *_highway_test;
	const Vehicle *v = Vehicle::GetIfValid(test.bus);
	if (v != nullptr) {
		if (v->last_station_visited != test.last) {
			test.last = v->last_station_visited;
			test.visits++;
			test.Log(fmt::format("INFO the bus is at stop {}, {} ticks to go", test.last == test.stop_a ? "A" : "B", test.ticks_left));
		}
		if (auto it = test.lanes.find(v->tile); it != test.lanes.end()) {
			test.on_lanes++;
			if (DirToDiagDir(v->direction) == ReverseDiagDir(it->second)) test.wrong_way++;
		}
	}
	if (--test.ticks_left > 0 && test.visits < 4) return;
	test.Expect(test.visits >= 4, fmt::format("the bus drives there and back again: {} stops", test.visits));
	test.Expect(test.on_lanes > 100, fmt::format("it uses the highway: {} ticks", test.on_lanes));
	test.Expect(test.wrong_way == 0, fmt::format("never against the traffic: {} ticks", test.wrong_way));
	test.Expect(SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok, "saved the game as ug_test.sav");
	HighwayScreenshot(test.middle, "ug_highway");
	if (test.interchange != INVALID_TILE) HighwayScreenshot(test.interchange, "ug_highway_interchange");
	test.Finish();
	_highway_test.reset();
	_highway_test_timer.reset();
}

/** The road tiles that can be reached from one, on the roads as they are. */
static std::set<TileIndex> ReachRoads(TileIndex from)
{
	std::set<TileIndex> seen{from};
	std::vector<TileIndex> todo{from};
	while (!todo.empty() && seen.size() < 5000) {
		const TileIndex t = todo.back();
		todo.pop_back();
		auto visit = [&](TileIndex n) { if (n != INVALID_TILE && seen.insert(n).second) todo.push_back(n); };
		if (IsTileType(t, TileType::TunnelBridge)) visit(GetOtherTunnelBridgeEnd(t));
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) visit(GetCarExit(t, d));
	}
	return seen;
}

/**
 * Build a highway between two roads, over a railway, with an interchange, and let a bus drive over it.
 * @param file Result file.
 */
void RunHighwayTest(std::optional<FileHandle> &&file)
{
	_highway_test = std::make_unique<HighwayTest>();
	HighwayTest &test = *_highway_test;
	test.file = std::move(file);
	CompanyID company = _local_company;
	if (!Company::IsValidID(company)) {
		Company *c = DoStartupNewCompany(false);
		if (!test.Expect(c != nullptr, "a company")) return test.Finish();
		company = c->index;
	}
	AutoRestoreBackup local_company(_local_company, company);
	AutoRestoreBackup cur_company(_current_company, company);
	Company::Get(company)->money = 100000000;
	const RoadType rt = ROADTYPE_ROAD;
	const DoCommandFlags execute{DoCommandFlag::Execute, DoCommandFlag::Auto};
	auto road = [&](TileIndex t, RoadBits bits) { return Command<Commands::BuildRoad>::Do(execute, t, bits, rt, {}, TownID::Invalid()); };
	auto free_flat = [](TileIndex t) { return IsValidTile(t) && GetTileSlope(t) == SLOPE_FLAT && (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && !IsBridgeAbove(t); };

	/* Two places for the ends, with room for a depot and a stop each, and a way with curves between them. */
	TileIndex a = INVALID_TILE, b = INVALID_TILE;
	double slowest = 0;
	uint searches = 0;
	for (TileIndex tile : Map::Iterate()) {
		if (a != INVALID_TILE || searches > 60) break;
		if (DistanceFromEdge(tile) < 45 || TileX(tile) % 5 != 0 || TileY(tile) % 5 != 0) continue;
		const TileIndex end = TileAddXY(tile, 28, 13);
		bool room = true;
		for (int i = -3; i <= 3 && room; i++) room = free_flat(TileAddXY(tile, i, 0)) && free_flat(TileAddXY(end, i, 0));
		if (!room) continue;
		const auto t0 = std::chrono::steady_clock::now();
		const HighwayPlan plan = FindHighway({tile, end}, rt);
		slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		searches++;
		if (plan.pieces.empty()) continue;
		a = tile;
		b = end;
	}
	test.Log(fmt::format("INFO {} searches, the slowest took {:.1f} ms", searches, slowest));
	if (!test.Expect(a != INVALID_TILE, "found a place")) return test.Finish();

	bool built = true;
	built &= Command<Commands::BuildRoadDepot>::Do(execute, TileAddXY(a, -2, 0), rt, DiagDirection::SW).Succeeded();
	built &= Command<Commands::BuildRoadStop>::Do(execute, TileAddXY(a, -1, 0), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, rt, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
	built &= road(a, ROAD_X).Succeeded();
	built &= road(b, ROAD_X).Succeeded();
	built &= Command<Commands::BuildRoadStop>::Do(execute, TileAddXY(b, 1, 0), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, rt, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
	built &= road(TileAddXY(b, 2, 0), RoadBits{RoadBit::NE}).Succeeded();
	if (!test.Expect(built, "a depot, two stops and the roads to join")) return test.Finish();

	HighwayPlan plan = FindHighway({a, b}, rt);
	if (!test.Expect(!plan.pieces.empty(), "a way between two roads")) return test.Finish();

	/* A railway across it, that it has to go over. */
	for (const auto &[p, t] : plan.pieces) {
		if (p.kind != SectionPieceKind::Road || p.one_way.None() || DistanceManhattan(t, a) < 8 || DistanceManhattan(t, b) < 8) continue;
		const Axis axis = p.road_bits == ROAD_X ? Axis::X : Axis::Y;
		bool room = true;
		for (int i = -3; i <= 3 && room; i++) {
			for (int j = -2; j <= 2 && room; j++) room = free_flat(axis == Axis::X ? TileAddXY(t, i, j) : TileAddXY(t, j, i));
		}
		if (!room) continue;
		uint rails = 0;
		for (int j = -30; j <= 30; j++) {
			const TileIndex r = axis == Axis::X ? TileAddXY(t, 0, j) : TileAddXY(t, j, 0);
			if (IsValidTile(r) && Command<Commands::BuildRail>::Do(execute, r, RAILTYPE_RAIL, AxisToTrack(OtherAxis(axis)), false).Succeeded()) rails++;
		}
		test.Log(fmt::format("INFO {} tiles of rail across the way", rails));
		break;
	}
	plan = FindHighway({a, b}, rt);
	if (!test.Expect(!plan.pieces.empty() && plan.bridges >= 1, fmt::format("now it goes over the railway: {} tiles, {} crossings, cost {}", plan.length, plan.bridges, plan.cost))) return test.Finish();

	SetViewLayer(MAP_LAYER_SURFACE);
	BuildGhost ghost;
	AddGhostPieces(ghost, plan.pieces, std::vector<bool>(plan.pieces.size(), true));
	SetBuildGhost(std::move(ghost));
	const TileIndex middle = TileAddXY(a, 14, 6);
	HighwayScreenshot(middle, "ug_highway_preview");
	ClearBuildGhost();

	/* Build it as the player does. */
	auto count_built = [&] {
		size_t n = 0;
		for (const auto &[p, t] : plan.pieces) {
			if (p.kind == SectionPieceKind::Bridge) {
				n += IsBridgeTile(t) && GetOtherBridgeEnd(t) == TileAdd(t, TileOffsByDiagDir(p.direction) * p.length);
			} else {
				n += IsNormalRoadTile(t) && GetRoadBits(t, RoadTramType::Road).All(p.road_bits) && (p.one_way.None() || GetDisallowedRoadDirections(t) == p.one_way);
			}
		}
		return n;
	};
	const Money before = Company::Get(company)->money;
	const uint undo = GetUndoCount();
	HighwayClick(a, rt, false);
	HighwayClick(b, rt, false);
	test.Expect(count_built() == 0, "marking the points builds nothing");
	HighwayClick(b, rt, false);
	test.Expect(count_built() == plan.pieces.size(), fmt::format("all of it is built: {} of {} pieces", count_built(), plan.pieces.size()));
	test.Expect(before - Company::Get(company)->money == plan.cost, fmt::format("it costs what the preview said: {} and {}", before - Company::Get(company)->money, plan.cost));
	test.Expect(GetUndoCount() == undo + 1, "it is one thing to undo");
	Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
	test.Expect(count_built() == 0, "undo removes all of it");
	test.Expect(RedoBuild() && count_built() == plan.pieces.size(), "redo builds all of it again");
	test.Expect(ReachRoads(a).contains(b) && ReachRoads(b).contains(a), "one can drive to the other end and back");

	for (const auto &[p, t] : plan.pieces) {
		if (p.kind != SectionPieceKind::Road || p.one_way.None()) continue;
		for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
			if (AxisToRoadBits(DiagDirToAxis(d)) == p.road_bits && GetOneWayFor(d) == p.one_way) test.lanes[t] = d;
		}
	}
	test.Expect(PlanInterchange(a, rt).pieces.empty(), "no interchange on a normal road");

	/* An interchange, wherever there is room. */
	HighwayPlan inter;
	TileIndex where = INVALID_TILE;
	for (const auto &[t, d] : test.lanes) {
		if (DistanceManhattan(t, a) < 6 || DistanceManhattan(t, b) < 6) continue;
		inter = PlanInterchange(t, rt);
		if (inter.pieces.empty()) continue;
		where = t;
		break;
	}
	if (test.Expect(where != INVALID_TILE, "found room for an interchange")) {
		const Money money = Company::Get(company)->money;
		HighwayClick(where, rt, true);
		const DiagDirection d = test.lanes[where];
		const DiagDirection out = ChangeDiagDir(d, _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right ? DiagDirDiff::Right90 : DiagDirDiff::Left90);
		const TileIndex this_side = TileAdd(where, TileOffsByDiagDir(out) * 2), other_side = TileAdd(where, TileOffsByDiagDir(ReverseDiagDir(out)) * 3);
		test.Expect(money - Company::Get(company)->money == inter.cost, fmt::format("the interchange costs what the preview said: {} and {}", money - Company::Get(company)->money, inter.cost));
		bool all = true;
		for (TileIndex from : {a, b, this_side, other_side}) {
			const std::set<TileIndex> reach = ReachRoads(from);
			for (TileIndex to : {a, b, this_side, other_side}) all &= reach.contains(to);
		}
		test.Expect(all, "from both ends and both sides of the interchange one can drive to all the others");
		test.Expect(PlanInterchange(where, rt).pieces.empty(), "no second interchange in the same place");
		for (TileIndex t : {TileAdd(where, TileOffsByDiagDir(d)), TileAdd(where, -TileOffsByDiagDir(d))}) {
			test.lanes.erase(t);
			test.lanes.erase(TileAdd(t, TileOffsByDiagDir(ReverseDiagDir(out))));
		}
		HighwayScreenshot(where, "ug_highway_cost");
	}
	test.middle = middle;
	test.interchange = where;

	/* A bus that goes back and forth. */
	EngineID engine = EngineID::Invalid();
	for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
		if (IsEngineBuildable(e->index, VehicleType::Road, company) && e->VehInfo<RoadVehicleInfo>().roadtype == rt && IsCargoInClass(e->GetDefaultCargoType(), CargoClass::Passengers)) { engine = e->index; break; }
	}
	auto [cost, bus, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, TileAddXY(a, -2, 0), engine, true, INVALID_CARGO, ClientID::Invalid);
	if (!test.Expect(cost.Succeeded(), "a bus")) return test.Finish();
	test.bus = bus;
	test.stop_a = GetStationIndex(TileAddXY(a, -1, 0));
	test.stop_b = GetStationIndex(TileAddXY(b, 1, 0));
	for (StationID st : {test.stop_b, test.stop_a}) {
		Order order;
		order.MakeGoToStation(st);
		order.SetStopLocation(OrderStopLocation::FarEnd);
		test.Expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, bus, Vehicle::Get(bus)->GetNumOrders(), order).Succeeded(), "an order");
	}
	Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, bus, false);
	test.ticks_left = 20000;
	_highway_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchHighwayTest(); });
}
