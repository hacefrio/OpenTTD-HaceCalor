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
#include "articulated_vehicles.h"
#include "concessions.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "console_func.h"
#include "console_type.h"
#include "viewport_func.h"
#include "vehicle_gui.h"
#include "zoom_func.h"
#include "tilehighlight_func.h"
#include "core/backup_type.hpp"
#include "core/string_consumer.hpp"
#include "engine_base.h"
#include "engine_func.h"
#include "gfx_func.h"
#include "newgrf_engine.h"
#include "newgrf_config.h"
#include "fileio_func.h"
#include "rail_cmd.h"
#include "rail_map.h"
#include "rock_map.h"
#include "station_func.h"
#include "linkgraph/linkgraph.h"
#include "toolbar_gui.h"
#include "rail.h"
#include "widgets/toolbar_widget.h"
#include "widgets/metro_map_widget.h"
#include "widgets/rail_widget.h"
#include "widgets/road_widget.h"
#include "rail_gui.h"
#include "road_gui.h"
#include "error.h"
#include "slope_func.h"
#include "train.h"
#include "tunnel_map.h"
#include "tunnelbridge_map.h"
#include "tunnelbridge_cmd.h"
#include "signal_rules.h"
#include "bridge_map.h"
#include "road_func.h"
#include "road_cmd.h"
#include "roadveh.h"
#include "vehicle_cmd.h"
#include "terraform_cmd.h"
#include "vehicle_func.h"
#include "order_base.h"
#include "order_cmd.h"
#include "autoreplace_cmd.h"
#include "group_cmd.h"
#include "group.h"
#include "train_cmd.h"
#include "saveload/saveload_func.h"
#include "screenshot.h"
#include "roadstop_base.h"
#include "station_base.h"
#include "station_cmd.h"
#include "newgrf_station.h"
#include "town.h"
#include "widgets/smallmap_widget.h"
#include "graph_gui.h"
#include "league_gui.h"
#include "linkgraph/linkgraph_gui.h"
#include "script/script_gui.h"
#include "smallmap_gui.h"
#include "strings_func.h"
#include "table/strings.h"
#include "tilearea_spiral.h"
#include "cargotype.h"
#include "landscape_cmd.h"
#include "water_map.h"
#include "tile_map.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_game_tick.h"
#include "network/network.h"
#include "underground_economy.h"
#include "timer/timer_window.h"
#include "openttd.h"
#include "signal_func.h"
#include "network/network_type.h"
#include "waypoint_cmd.h"
#include "ai/ai.hpp"
#include "ai/ai_config.hpp"
#include "economy_base.h"
#include "ai/ai_instance.hpp"
#include "window_func.h"
#include "widgets/underground_layers_widget.h"
#include "newgrf_roadstop.h"
#include "road_toll.h"
#include "passenger_map.h"
#include "private_cars.h"
#include "town_destinations.h"
#include "section_copy.h"
#include "lines.h"
#include "gameplay.h"
#include "challenges.h"
#include "town_growth.h"
#include "gameplay_cmd.h"
#include "build_plan.h"
#include "metro_map.h"
#include "underground_tutorial.h"
#include "construction_hooks.h"
#include "depot_map.h"
#include "town.h"
#include "undo.h"
#include "industry.h"
#include "timetable_cmd.h"
#include "newgrf_roadstop.h"
#include <filesystem>
#include "road_map.h"
#include "gui.h"
#include "rail_sharing.h"
#include "elevated.h"
#include "underground_draw.h"
#include "auto_route.h"
#include "build_ghost.h"
#include "terraform_cmd.h"
#include "company_gui.h"
#include "town_stops.h"
#include "aircraft.h"
#include "airport.h"
#include "airport_cmd.h"
#include "newgrf_airport.h"
#include "cheat_type.h"
#include "widgets/graph_widget.h"
#include <cmath>
#include "game_stats.h"
#include "fileio_type.h"
#include "widgets/game_stats_widget.h"
#include "widgets/lines_widget.h"
#include "widgets/timetable_widget.h"
#include "timetable.h"
#include "effectvehicle_func.h"
#include "effectvehicle_base.h"
#include <chrono>
#include <thread>

#include "fares.h"
#include "engine_base.h"
#include "newgrf_config.h"
#include "network/network_content.h"
#undef near // From the Windows headers.
#undef far
#include "safeguards.h"

extern uint64_t _underground_tile_loop_count;
extern TileIndex _build_tunnel_endtile;
void CcBuildRailTunnel(Commands, const CommandCost &result, TileIndex tile);
extern Company *DoStartupNewCompany(bool is_ai, CompanyID company = CompanyID::Invalid());

/**
 * Can something be built on this underground tile: free rock with ground above and room above and below?
 * @param t The tile.
 * @return True when it can be used.
 */
static bool CanDigAt(TileIndex t)
{
	return IsValidTile(t) && IsInnerTile(t) && IsTileType(t, TileType::Rock) && Command<Commands::LandscapeClear>::Do({}, t).Succeeded();
}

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
		if (Command<Commands::BuildLayerTunnel>::Do({}, tile, rt, DiagDirection::Invalid).Failed()) continue;

		if (GetTileSlope(tile) == SLOPE_FLAT) continue; // Entrances into a hillside.
		DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile));
		TileIndex exit = _build_tunnel_endtile;
		bool room = true;
		TileIndex t = exit;
		for (int i = 0; i < rail_length && room; i++) {
			t = TileAddByDiagDir(t, dir);
			room = CanDigAt(t);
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
static EngineID FindRoadEngine(CompanyID company, RoadType rt)
{
	for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
		if (!IsEngineBuildable(e->index, VehicleType::Road, company)) continue;
		if (e->VehInfo<RoadVehicleInfo>().roadtype != rt) continue;
		return e->index;
	}
	return EngineID::Invalid();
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

/**
 * Find a passenger wagon the company can build for the given rail type.
 * @param company The company.
 * @param rt The rail type.
 * @return The engine, or EngineID::Invalid().
 */
static EngineID FindPassengerWagon(CompanyID company, RailType rt)
{
	for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
		if (!IsEngineBuildable(e->index, VehicleType::Train, company)) continue;
		if (e->VehInfo<RailVehicleInfo>().railveh_type != RailVehicleType::Wagon) continue;
		if (!e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) continue;
		CargoType cargo = e->GetDefaultCargoType();
		if (!IsValidCargoType(cargo) || !IsCargoInClass(cargo, CargoClass::Passengers)) continue;
		return e->index;
	}
	return EngineID::Invalid();
}

/**
 * Count the houses on the surface within the catchment of a station area.
 * @param area The station area, on any layer.
 * @param radius The catchment radius.
 * @return Number of house tiles.
 */
static int CountHousesAround(TileArea area, int radius)
{
	area.tile = TileOnLayer(area.tile, MAP_LAYER_SURFACE);
	area.Expand(radius);
	int houses = 0;
	for (TileIndex t : area) {
		if (IsTileType(t, TileType::House)) houses++;
	}
	return houses;
}

/**
 * Check that the spread of every station covers all its tiles, on every layer.
 * The spread is not saved; it is rebuilt from the map after loading.
 * @return Number of station tiles outside the spread of their station.
 */
static int CountTilesOutsideStationSpread()
{
	int outside = 0;
	for (TileIndex t : Map::IterateAll()) {
		if (!IsTileType(t, TileType::Station)) continue;
		const BaseStation *st = BaseStation::GetByTile(t);
		if (!st->spread.Contains(t)) outside++;
	}
	return outside;
}

/**
 * Check that the company infrastructure counts match a recount of the whole map.
 * @return true iff all counts match.
 */
static bool InfrastructureMatchesRecount()
{
	extern void AfterLoadCompanyStats();
	std::vector<CompanyInfrastructure> before;
	for (const Company *c : Company::Iterate()) before.push_back(c->infrastructure);
	AfterLoadCompanyStats();
	size_t i = 0;
	bool same = true;
	for (const Company *c : Company::Iterate()) {
		const CompanyInfrastructure &old = before[i++];
		if (old.rail != c->infrastructure.rail || old.signal != c->infrastructure.signal || old.station != c->infrastructure.station || old.road != c->infrastructure.road) same = false;
	}
	return same;
}

/**
 * A view of 800x600 around a point, to click in its middle (400, 300).
 * @param pt The point, in viewport coordinates.
 * @return The viewport.
 */
static Viewport TestViewportAround(Point pt)
{
	Viewport vp{};
	vp.width = 800;
	vp.height = 600;
	vp.zoom = ZoomLevel::Normal;
	vp.virtual_width = ScaleByZoom(vp.width, vp.zoom);
	vp.virtual_height = ScaleByZoom(vp.height, vp.zoom);
	vp.virtual_left = pt.x - vp.virtual_width / 2;
	vp.virtual_top = pt.y - vp.virtual_height / 2;
	return vp;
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
	std::set<int> layers_seen; ///< The layers the train was seen driving on.
	bool require_deep = false; ///< Must the train reach the second underground layer?
	bool underground_only = false; ///< The line is all underground: the train need not reach the surface.
	size_t min_layers = 0; ///< Least number of different layers the train must drive on.
	bool need_layer_changes = true; ///< Must the train change layers?
	TileIndex must_reach = INVALID_TILE; ///< A tile the train must drive over, if any.
	bool reached = false; ///< Has the train driven over that tile?
	TileIndex sunk_ramp = INVALID_TILE; ///< Sunk ramp entrance to photograph the train in.
	uint light_ticks = 0; ///< Ticks the train drove in the rock before that picture.
	bool light_shot = false; ///< Whether the picture of a train in a tunnel was made.
	bool sunk_shot_taken = false; ///< Has the train been photographed going down the sunk ramp?
	int sunk_lowest = 0; ///< Lowest height of the train on the sunk ramp, relative to the floor.
	bool save_when_done = false; ///< Save the game when the test is done.
	bool stop_mid_ramp = false; ///< Stop (and save) as soon as the train is split over two layers.
	bool stopped_mid_ramp = false; ///< The run was cut short in the middle of a ramp.
	StationID station_a = StationID::Invalid(); ///< First station of the route test, if any.
	StationID station_b = StationID::Invalid(); ///< Second station of the route test, if any.
	StationID last_visited = StationID::Invalid(); ///< Last station the train stopped at.
	int visits_a = 0; ///< Number of stops at the first station.
	int visits_b = 0; ///< Number of stops at the second station.
	CargoType passengers = INVALID_CARGO; ///< Passenger cargo to follow, if any.
	uint max_waiting_b = 0; ///< Most passengers seen waiting at the second station.
	uint max_on_board = 0; ///< Most passengers seen in the train.
	uint delivered_before = 0; ///< Passengers the company had delivered when the test started.
	CompanyID company = CompanyID::Invalid(); ///< Company running the train.
	TileIndex demolish_ramp = INVALID_TILE; ///< Ramp of the demolish test.
	CompanyID demolish_company = CompanyID::Invalid(); ///< Company of the demolish test.
	bool demolish_ok = true; ///< Have all demolish checks passed so far?
	CompanyID share_owner = CompanyID::Invalid(); ///< Owner of the tracks the train borrows, in the shared tracks test.
	uint share_open_at = 0; ///< Tick at which the owner opens its tracks.
	bool share_entered_closed = false; ///< Did the train drive onto the tracks while they were closed?
	Money share_payer_money = 0; ///< Money of the train's company when the tracks opened.
	bool viaduct = false; ///< Viaduct test: photograph the train on the viaduct from the surface.
	bool viaduct_shot = false; ///< Has the train been photographed on the viaduct?
	int air_ticks = 0; ///< Ticks the train was seen in the air.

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
	const Vehicle *t = Vehicle::GetIfValid(test.vehicle);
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
			test.Log(fmt::format("INFO tick {}: tile {}x{} layer {}, speed {}, crashed={}", test.tick, TileX(t->tile), TileLayerY(t->tile), layer, t->cur_speed, t->vehstatus.Test(VehState::Crashed)));
		}
		bool driving_in_open;
		if (t->type == VehicleType::Train) {
			const Train *tr = Train::From(t);
			driving_in_open = tr->track != Track::Wormhole && tr->track != Track::Depot;
		} else {
			const RoadVehicle *rv = RoadVehicle::From(t);
			driving_in_open = rv->state != RVSB_WORMHOLE && !rv->IsInDepot();
		}
		if (t->tile == test.must_reach) test.reached = true;
		if (test.viaduct && IsAirTile(t->tile) && !t->vehstatus.Test(VehState::Hidden)) {
			test.air_ticks++;
			if (!test.viaduct_shot && test.air_ticks > 40) {
				test.viaduct_shot = MakeTileScreenshot(TileOnLayer(t->tile, MAP_LAYER_SURFACE), 800, 500, "ug_viaduct_train");
				test.Log(fmt::format("{} tick {}: screenshot of the train on the viaduct, seen from the surface", test.viaduct_shot ? "OK  " : "FAIL", test.tick));
				/* Click on it and on its rail, where they are seen from the surface. */
				const uint layer = GetTileLayer(t->tile);
				const int band = layer * Map::SizeY() * TILE_SIZE;
				const int level_z = GetLayerLevel(layer) * TILE_HEIGHT;
				const Vehicle *hit = CheckClickOnVehicle(TestViewportAround(RemapCoords(t->x_pos, t->y_pos - band, level_z + t->z_pos + 3)), 400, 300);
				test.Log(fmt::format("{} a click on the train opens it", hit != nullptr && hit->First() == t->First() ? "OK  " : "FAIL"));
				const TileIndex seen = GetTileSeenFromSurface(TestViewportAround(RemapCoords(TileX(t->tile) * TILE_SIZE + 8, TileY(t->tile) * TILE_SIZE + 8 - band, level_z)), 400, 300);
				test.Log(fmt::format("{} a click on its rail finds the viaduct", seen == t->tile ? "OK  " : "FAIL"));
			}
		}
		if (test.share_owner != CompanyID::Invalid()) {
			/* Shared tracks: closed at first, so the train must stay off them; then the owner opens them. */
			if (test.tick < test.share_open_at && t->type == VehicleType::Train && Train::From(t)->track != Track::Depot && GetTileOwner(t->tile) == test.share_owner) {
				test.share_entered_closed = true;
			}
			if (test.tick == test.share_open_at) {
				Backup<CompanyID> owner_company(_current_company, test.share_owner);
				const bool opened = Command<Commands::SetOpenTracks>::Do(DoCommandFlag::Execute, true, 20).Succeeded();
				owner_company.Restore();
				test.share_payer_money = Company::Get(t->owner)->money;
				test.Log(fmt::format("{} tick {}: the owner opens its tracks with twice the normal fee ({} per tile); the train waits at {}x{}", opened ? "OK  " : "FAIL", test.tick, GetTrackFee(20), TileX(t->tile), TileLayerY(t->tile)));
				if (!opened) test.share_entered_closed = true;
			}
		}
		if (!t->vehstatus.Test(VehState::Hidden) && driving_in_open) {
			if (layer == (int)MAP_LAYER_SURFACE) test.seen_surface = true;
			if (layer != (int)MAP_LAYER_SURFACE) test.seen_underground = true;
			test.layers_seen.insert(layer);
			/* Once, a train driving in the rock, with its light. */
			if (!test.light_shot && layer != (int)MAP_LAYER_SURFACE && !IsAirTile(t->tile) && IsTileType(t->tile, TileType::Railway) && t->cur_speed > 0 && ++test.light_ticks > 50) {
				test.light_shot = true;
				test.Log(fmt::format("{} screenshot of a train in a tunnel", MakeTileScreenshot(t->tile, 480, 300, "ug_headlight") ? "OK  " : "FAIL"));
			}
		}
		if (test.stop_mid_ramp) {
			const int front_layer = t->y_pos / (int)(Map::SizeY() * TILE_SIZE);
			const int back_layer = t->Last()->y_pos / (int)(Map::SizeY() * TILE_SIZE);
			if (front_layer != back_layer && test.layer_changes >= 2) {
				test.Log(fmt::format("INFO tick {}: train split over layers {} and {}, stopping here to save", test.tick, front_layer, back_layer));
				test.stop_mid_ramp = false;
				test.stopped_mid_ramp = true;
				test.ticks_left = test.tick;
			}
		}
		if (test.sunk_ramp != INVALID_TILE && t->tile == test.sunk_ramp && !t->vehstatus.Test(VehState::Hidden)) {
			int rel = t->z_pos - GetTilePixelZ(test.sunk_ramp);
			test.sunk_lowest = std::min(test.sunk_lowest, rel);
			if (!test.sunk_shot_taken && rel <= -3) {
				test.sunk_shot_taken = true;
				test.Log(fmt::format("{} screenshot of the train going down the ramp (height {} below the floor)", MakeTileScreenshot(test.sunk_ramp, 480, 300, "ug_deep_descending") ? "OK  " : "FAIL", -rel));
			}
		}
		if (t->last_station_visited != test.last_visited) {
			test.last_visited = t->last_station_visited;
			if (test.last_visited == test.station_a) test.visits_a++;
			if (test.last_visited == test.station_b) test.visits_b++;
			if (test.last_visited != StationID::Invalid()) {
				test.Log(fmt::format("INFO tick {}: train stopped at station {} on layer {}", test.tick, test.last_visited.base(), GetTileLayer(Station::Get(test.last_visited)->xy)));
			}
		}
		if (IsValidCargoType(test.passengers)) {
			const Station *st = Station::GetIfValid(test.station_b);
			if (st != nullptr) test.max_waiting_b = std::max(test.max_waiting_b, st->goods[test.passengers].TotalCount());
			uint on_board = 0;
			for (const Vehicle *u = t; u != nullptr; u = u->Next()) {
				if (u->cargo_type == test.passengers) on_board += u->cargo.StoredCount();
			}
			test.max_on_board = std::max(test.max_on_board, on_board);
		}
		if (t->vehstatus.Test(VehState::Crashed)) {
			test.Log(fmt::format("FAIL train crashed at tick {}", test.tick));
			done = true;
		}
	}

	test.tick++;
	if (test.tick >= test.ticks_left) done = true;
	if (!done) return;

	bool pass = test.seen_underground && (test.seen_surface || test.underground_only) && (test.layer_changes >= 2 || !test.need_layer_changes);
	if (test.must_reach != INVALID_TILE) {
		test.Log(fmt::format("{} train drove over the far end at {}x{}", test.reached ? "OK  " : "FAIL", TileX(test.must_reach), TileLayerY(test.must_reach)));
		pass = pass && test.reached;
	}
	if (test.viaduct) {
		const bool flew = test.air_ticks > 0;
		test.Log(fmt::format("{} the train drove {} ticks on the viaduct, in the air", flew ? "OK  " : "FAIL", test.air_ticks));
		pass = pass && flew;
	}
	if (test.share_owner != CompanyID::Invalid()) {
		test.Log(fmt::format("{} while the tracks were closed the other company's train stayed off them", !test.share_entered_closed ? "OK  " : "FAIL"));
		pass = pass && !test.share_entered_closed;
		const Company *owner = Company::GetIfValid(test.share_owner);
		const Vehicle *t = Vehicle::GetIfValid(test.vehicle);
		const Money fees = owner != nullptr ? owner->track_fees_this_year + owner->track_fees_last_year : 0;
		const bool paid = fees > 0 && fees % GetTrackFee(20) == 0;
		test.Log(fmt::format("{} the owner earned {} in track fees ({} tiles)", paid ? "OK  " : "FAIL", fees, GetTrackFee(20) > 0 ? fees / GetTrackFee(20) : 0));
		pass = pass && paid;
		if (t != nullptr) test.Log(fmt::format("INFO the train's company had {} when the tracks opened and {} now", test.share_payer_money, Company::Get(t->owner)->money));
	}
	if (test.min_layers > 0) {
		bool layers_ok = test.layers_seen.size() >= test.min_layers;
		test.Log(fmt::format("{} train drove on {} different levels (at least {} needed)", layers_ok ? "OK  " : "FAIL", test.layers_seen.size(), test.min_layers));
		pass = pass && layers_ok;
	}
	if (test.require_deep) {
		bool deep_ok = test.layers_seen.contains(MAP_LAYER_SURFACE) && test.layers_seen.size() >= 3;
		test.Log(fmt::format("{} train went down into the sunk ramp entrance, {} pixels below the floor", test.sunk_lowest < 0 ? "OK  " : "FAIL", -test.sunk_lowest));
		deep_ok = deep_ok && test.sunk_lowest < 0;
		test.Log(fmt::format("{} train drove on the surface and two underground levels (seen {} layers)", deep_ok ? "OK  " : "FAIL", test.layers_seen.size()));
		pass = pass && deep_ok;
	}
	if (test.station_a != StationID::Invalid()) {
		/* Route test: the train must have served both stations, on both layers, more than once. */
		test.Log(fmt::format("INFO stops at surface station: {}, stops at underground station: {}", test.visits_a, test.visits_b));
		pass = pass && test.visits_a >= 1 && test.visits_b >= 1 && (test.visits_a + test.visits_b >= 3 || test.stopped_mid_ramp);
	}
	if (IsValidCargoType(test.passengers) && Company::IsValidID(test.company)) {
		const Company *c = Company::Get(test.company);
		uint delivered = c->cur_economy.delivered_cargo[test.passengers];
		for (const CompanyEconomyEntry &e : c->old_economy) delivered += e.delivered_cargo[test.passengers];
		delivered -= std::min(delivered, test.delivered_before);
		test.Log(fmt::format("INFO passengers: most waiting at the underground station {}, most on board {}, delivered about {}", test.max_waiting_b, test.max_on_board, delivered));
		/* Stopping in the middle of the ramp leaves no time to carry passengers; only waiting ones count then. */
		bool passengers_ok = test.max_waiting_b > 0 && (test.max_on_board > 0 || test.stopped_mid_ramp);
		test.Log(fmt::format("{} passengers from the houses above board at the underground station", passengers_ok ? "OK  " : "FAIL"));
		pass = pass && passengers_ok;
		const Station *st_b = Station::GetIfValid(test.station_b);
		if (st_b != nullptr && st_b->town != nullptr && !test.stopped_mid_ramp) {
			const std::vector<StationID> near = GetStationsNearTown(st_b->town);
			const bool counted = std::ranges::find(near, st_b->index) != near.end();
			const bool served = st_b->time_since_load <= 20 || st_b->time_since_unload <= 20;
			test.Log(fmt::format("{} the town counts the underground station as served (rating {} for the company)", counted && served ? "OK  " : "FAIL", st_b->town->ratings[test.company]));
			pass = pass && counted && served;
		}
	}
	{
		/* The periodic tile update must also visit the underground, and keep the ground there bare. */
		int not_barren = 0;
		for (TileIndex t : Map::IterateAll()) {
			if (IsUndergroundTile(t) && IsTileType(t, TileType::Railway) && GetRailGroundType(t) != RailGroundType::Barren) not_barren++;
		}
		bool loop_ok = _underground_tile_loop_count > 0 && not_barren == 0;
		test.Log(fmt::format("{} periodic update reached {} underground tiles, {} underground rail tiles with grass or snow", loop_ok ? "OK  " : "FAIL", _underground_tile_loop_count, not_barren));
		pass = pass && loop_ok;
	}
	{
		int outside = CountTilesOutsideStationSpread();
		bool infra = InfrastructureMatchesRecount();
		test.Log(fmt::format("{} station areas cover all their tiles ({} outside), infrastructure {} a recount of all layers", outside == 0 && infra ? "OK  " : "FAIL", outside, infra ? "matches" : "does not match"));
		pass = pass && outside == 0 && infra;
	}
	{
		uint32_t busiest = 0;
		for (const auto &[t, pt] : _passenger_traffic) busiest = std::max({busiest, pt.this_month, pt.last_month});
		test.Log(fmt::format("INFO passenger map: {} places with passengers, the busiest has {} a month", _passenger_traffic.size(), busiest));
	}
	{
		/* Statistics: how full the lines run, what each cargo and station earned. */
		for (const auto &[ol, ls] : _line_stats) {
			test.Log(fmt::format("INFO statistics of line {}: last month profit {}, {}% full; this month {} load samples, {}% full so far",
				ol, ls.history[HISTORY_MONTH.first].profit, ls.history[HISTORY_MONTH.first].load, ls.load_samples, ls.load_samples == 0 ? 0 : ls.load_sum / ls.load_samples));
		}
		Money cargo_income = 0;
		for (const auto &[c, ci] : _cargo_income) {
			for (const Money &m : ci.this_year) cargo_income += m;
			for (const Money &m : ci.last_year) cargo_income += m;
		}
		Money station_income = 0;
		for (const auto &[st, si] : _station_income) station_income += si.this_month + si.last_month;
		test.Log(fmt::format("INFO statistics: cargo income {}, station income {} at {} stations, {} milestones", cargo_income, station_income, _station_income.size(), _milestones.size()));
		for (const Milestone &m : _milestones) test.Log(fmt::format("INFO milestone: {} on {}", GetMilestoneText(m), GetString(STR_JUST_DATE_LONG, m.date)));
		for (const Town *t : Town::Iterate()) {
			auto it = _town_milestones.find(t->index);
			test.Log(fmt::format("INFO town {} has {} inhabitants, milestone level {}, today {}", t->index, t->cache.population, it == _town_milestones.end() ? -1 : it->second, GetString(STR_JUST_DATE_LONG, TimerGameCalendar::date)));
			break;
		}
		/* The stations keep only the last two months, the cargoes the whole year. */
		const bool same = station_income <= cargo_income && (cargo_income == 0 || station_income > 0);
		test.Log(fmt::format("{} the income of the stations of the last two months is part of the income of the cargoes", same ? "OK  " : "FAIL"));
		pass = pass && same;
	}
	test.Log(fmt::format("RESULT {}: seen underground={}, seen surface={}, layer changes={}", pass ? "PASS" : "FAIL", test.seen_underground, test.seen_surface, test.layer_changes));
	if (test.save_when_done) {
		for (Company *c : Company::Iterate()) c->settings.viaduct_style = 2; // Looked for by the scenario "verify".
		bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		test.Log(fmt::format("{} saved the game as ug_test.sav", saved ? "OK  " : "FAIL"));
	}
	_test.reset();
	_exit_game = true;
}

/** State of the toll test, which watches a bus of one company drive through the toll booth of another. */
struct TollTestState {
	std::optional<FileHandle> file; ///< Result file.
	TileIndex booth = INVALID_TILE; ///< The booth on the bus line.
	CompanyID owner = CompanyID::Invalid(); ///< Company of the booth.
	VehicleID bus = VehicleID::Invalid(); ///< Bus of the other company.
	int tick = 0; ///< Ticks run.
	int phase_ticks = 3000; ///< Ticks per phase.
	uint32_t paid_at_phase_start = 0; ///< Vehicles that had paid when the phase started.
	uint32_t last_paid = 0; ///< Vehicles that had paid in the previous tick.
	Money expected_income = 0; ///< Sum of the fees paid, worked out tick by tick.
	uint32_t paid_normal = 0; ///< Vehicles that paid with the normal fee.
	uint32_t paid_high = 0; ///< Vehicles that paid with a very high fee.
	uint32_t paid_low = 0; ///< Vehicles that paid with a very low fee.
	StationID common_station = StationID::Invalid(); ///< Common station of company A used by a vehicle of company B.
	TileIndex stop_a = INVALID_TILE; ///< Stop of company A in it.
	TileIndex stop_b = INVALID_TILE; ///< Stop of company B in it.
	VehicleID guest = VehicleID::Invalid(); ///< The vehicle of company B.
	RoadStopType stop_type = RoadStopType::Bus; ///< Kind of the stops.
	std::map<TileIndex, uint> stopped; ///< Ticks the vehicle stood loading, by tile.
	bool ok = true; ///< Have all checks passed so far?

	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (this->file.has_value()) {
			fmt::print(*this->file, "{}\n", message);
			fflush(*this->file);
		}
	}
};
static Money _toll_test_old_income = 0; ///< What cars paid in the toll test at a booth that is gone, or in a year the booths forgot.
static std::unique_ptr<TollTestState> _toll_test; ///< The running toll test, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _toll_timer; ///< Timer that watches the toll test.

/**
 * What companies paid each other, their fees and reserved stops in one line, to compare a game with its saved copy.
 * @return The text.
 */
static std::string GetInfraState()
{
	std::string s = "STATE";
	for (const auto &[companies, a] : _infra_accounts) s += fmt::format(" {}<{}:{}/{}", companies.first, companies.second, a.this_year, a.last_year);
	for (const Company *c : Company::Iterate()) {
		s += fmt::format(" c{}", c->index);
		for (const Money &m : c->yearly_expenses[0]) s += fmt::format(",{}", m);
	}
	for (const Station *st : Station::Iterate()) if (st->visits_this_year > 0 || st->visit_fee != STATION_FEE_NORMAL_LEVEL) s += fmt::format(" s{}:{}/{}/{}", st->index, st->visit_fee, st->visits_this_year, st->visit_income_this_year);
	for (const RoadStop *rs : RoadStop::Iterate()) if (rs->reserved || Company::IsValidID(rs->builder)) s += fmt::format(" r{}:{}{}", rs->index, rs->builder, rs->reserved ? "!" : "");
	return s;
}

/** Per tick check of the toll test. */
static void WatchTollTest()
{
	if (_toll_test == nullptr) return;
	TollTestState &test = *_toll_test;
	const TollBooth *tb = GetTollBooth(test.booth);
	if (tb == nullptr) {
		test.Log("FAIL the toll booth disappeared");
		test.ok = false;
		test.tick = test.phase_ticks * 3;
	} else if (tb->vehicles_this_year != test.last_paid) {
		test.expected_income += GetTollFee(tb->GetLevel(TollFeeKind::Buses)) * (tb->vehicles_this_year - test.last_paid);
		test.last_paid = tb->vehicles_this_year;
	}
	test.tick++;

	if (const Vehicle *guest = Vehicle::GetIfValid(test.guest); guest != nullptr && guest->current_order.IsType(OT_LOADING) && guest->last_station_visited == test.common_station) test.stopped[guest->tile]++;

	auto set_fee = [&](uint8_t level) {
		Backup<CompanyID> cur_company(_current_company, test.owner);
		CommandCost c = Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, test.booth, TollFeeKind::All, level);
		cur_company.Restore();
		test.Log(fmt::format("{} set the fee to level {}", c.Succeeded() ? "OK  " : "FAIL", level));
		test.ok &= c.Succeeded();
	};

	if (tb != nullptr && test.tick == test.phase_ticks) {
		test.paid_normal = tb->vehicles_this_year - test.paid_at_phase_start;
		test.Log(fmt::format("INFO with a low fee (20% of normal) {} vehicles paid", test.paid_normal));
		test.paid_at_phase_start = tb->vehicles_this_year;
		set_fee(TOLL_MAX_LEVEL);

		/* Now the other way round: company A builds a reserved stop where that of company B was, and opens its first one. */
		if (Station *st = Station::GetIfValid(test.common_station); st != nullptr) {
			auto expect = [&](bool good, const std::string &what) {
				test.Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
				test.ok &= good;
			};
			expect(test.stopped[test.stop_b] > 0 && test.stopped[test.stop_a] == 0, fmt::format("with the stop of company A reserved, the vehicle of company B loads only at its own ({} ticks there, {} at the other)", test.stopped[test.stop_b], test.stopped[test.stop_a]));
			expect(st->visits_this_year == 0 && st->visit_income_this_year == 0, "company B pays nothing at the stop it built");
			const CompanyID b = Vehicle::Get(test.guest)->owner;
			/* Nobody may be on the tiles. */
			for (Vehicle *v : Vehicle::Iterate()) {
				if (v->index == test.guest && v->tile == test.stop_b) test.Log("INFO the vehicle is at the stop, waiting for it to go");
			}
			if (Vehicle::Get(test.guest)->tile == test.stop_b || Vehicle::Get(test.guest)->tile == test.stop_a) {
				test.tick--;
				test.paid_at_phase_start -= test.paid_normal;
				return;
			}
			Backup<CompanyID> cur_company(_current_company, b);
			expect(Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute, test.stop_b, 1, 1, test.stop_type, false).Succeeded(), "company B removes the stop it built in the station of company A");
			cur_company.Change(test.owner);
			expect(Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, test.stop_b, 1, 1, test.stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, test.common_station, false).Succeeded(), "company A builds one there");
			expect(Command<Commands::SetRoadStopReserved>::Do(DoCommandFlag::Execute, test.common_station, test.stop_b, 1, 1, true).Succeeded(), "and reserves it");
			expect(Command<Commands::SetRoadStopReserved>::Do(DoCommandFlag::Execute, test.common_station, test.stop_a, 1, 1, false).Succeeded(), "company A opens its first stop");
			cur_company.Restore();
			test.stopped.clear();
		}
		return;
	}
	if (tb != nullptr && test.tick == test.phase_ticks * 2) {
		test.paid_high = tb->vehicles_this_year - test.paid_at_phase_start;
		test.Log(fmt::format("INFO with ten times the normal fee {} vehicles paid", test.paid_high));
		test.paid_at_phase_start = tb->vehicles_this_year;
		set_fee(1);
		return;
	}
	if (test.tick < test.phase_ticks * 3) return;

	if (tb != nullptr) {
		test.paid_low = tb->vehicles_this_year - test.paid_at_phase_start;
		test.Log(fmt::format("INFO with a tenth of the normal fee {} vehicles paid", test.paid_low));
		auto expect = [&](bool good, const std::string &what) {
			test.Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			test.ok &= good;
		};
		expect(test.paid_normal >= 2, "with a low fee the bus of the other company pays at the booth");
		expect(test.paid_high <= 2, "with a very high fee the bus drives around the booth");
		expect(test.paid_low >= 2, "with a very low fee the bus drives through the booth again");
		expect(GetRoadTraffic(test.booth) > 0, fmt::format("the traffic map counts the bus at the booth: {} vehicles a month", GetRoadTraffic(test.booth)));
		{
			uint32_t busiest = 0;
			for (const auto &[t, pt] : _passenger_traffic) busiest = std::max({busiest, pt.this_month, pt.last_month});
			test.Log(fmt::format("INFO passenger map: {} places with passengers, the busiest has {} a month", _passenger_traffic.size(), busiest));
			for (const Company *c : Company::Iterate()) {
				const AnnualReport r = MakeAnnualReport(c->index);
				test.Log(fmt::format("INFO annual report of company {}: result {}, {} vehicles earned {} ({} losing), {} passengers, {} other cargo, tolls {}, track fees {}, {} lines",
					c->index, r.result, r.vehicles, r.vehicle_profit, r.losing, r.passengers, r.other_cargo, r.tolls, r.track_fees, r.lines.size()));
				bool sorted = std::ranges::is_sorted(r.lines, std::greater<>{}, &LineRow::profit_last_year);
				expect(sorted, "the annual report lists the best lines first");
			}
			uint towns_logged = 0;
			for (const Town *t : Town::Iterate()) {
				if (towns_logged++ >= 5) break;
				const TownDestinations d = GetTownDestinations(t->index);
				uint wanted = 0;
				for (const TownDestination &dest : d.towns) wanted += dest.wanted;
				test.Log(fmt::format("INFO destinations of town {}: {} passengers last month, {} carried, {} stations, {} towns wanted, {} wanted in all",
					t->index, d.generated, d.transported, d.stations, d.towns.size(), wanted));
				expect(wanted <= d.generated, "the destinations of a town share out no more passengers than the town has");
				expect(std::ranges::is_sorted(d.towns, std::greater<>{}, &TownDestination::wanted), "the most wanted destination comes first");
			}

			/* Statistics: the profit of each line this month is what its vehicles earned since the last month. */
			std::map<OrderListID, Money> expected;
			for (const Vehicle *v : Vehicle::Iterate()) {
				if (!v->IsPrimaryVehicle() || v->orders == nullptr) continue;
				auto it = _vehicle_profit_marks.find(v->index);
				const bool known = it != _vehicle_profit_marks.end() && v->economy_age.base() >= it->second.age;
				expected[v->orders->index] += v->profit_this_year - (known ? it->second.profit : Money{0});
			}
			const bool january = TimerGameEconomy::month == 0;
			GameStatsMonthlyLoop();
			bool profits_right = true;
			uint lines_with_stats = 0;
			for (const auto &[ol, profit] : expected) {
				const LineStats *ls = GetLineStats(ol);
				if (ls == nullptr) continue;
				lines_with_stats++;
				if (ls->history[HISTORY_MONTH.first].profit != (profit >> 8)) profits_right = false;
				test.Log(fmt::format("INFO line {}: profit this month {}, {}% full", ol, ls->history[HISTORY_MONTH.first].profit, ls->history[HISTORY_MONTH.first].load));
			}
			expect(lines_with_stats == expected.size() && lines_with_stats > 0, fmt::format("every line has statistics: {} of {}", lines_with_stats, expected.size()));
			expect(profits_right || january, "the profit of each line this month is what its vehicles earned since last month");
			expect(!_milestones.empty() && _milestones.front().kind == MilestoneKind::Start, fmt::format("the timeline starts: {} milestones", _milestones.size()));
			for (const Milestone &m : _milestones) test.Log(fmt::format("INFO milestone: {}", GetMilestoneText(m)));
			Money cargo_income = 0;
			for (const auto &[c, ci] : _cargo_income) {
				for (const Money &m : ci.this_year) cargo_income += m;
			}
			test.Log(fmt::format("INFO cargo income this year {}, {} stations with income", cargo_income, _station_income.size()));
			for (const Company *c : Company::Iterate()) {
				for (const LevelStats &ls : CollectLevelStats(c->index)) {
					test.Log(fmt::format("INFO company {} level {}: {} rail, {} road, {} station tiles, {} ramps, {} depots, {} vehicles, upkeep {}", c->index, ls.level, ls.rail, ls.road, ls.station, ls.ramps, ls.depots, ls.vehicles, ls.upkeep));
				}
			}
			const std::string dir = ExportStatistics();
			bool files = !dir.empty();
			for (const char *name : {"population.csv", "companies.csv", "lines.csv", "stations.csv", "income_by_cargo.csv", "milestones.csv"}) {
				files &= FileHandle::Open(dir + name, "rb").has_value();
			}
			expect(files, fmt::format("the statistics are written to CSV files in {}", dir));
		}
		if (const Station *common = Station::GetIfValid(test.common_station); common != nullptr) {
			const bool visited = common->had_vehicle_of_type.Test(StationVehicleType::Bus) || common->had_vehicle_of_type.Test(StationVehicleType::Truck);
			expect(test.stopped[test.stop_a] > 0 && test.stopped[test.stop_b] == 0, fmt::format("the vehicle of company B loads at the open stop and drives through the reserved one ({} ticks, {} at the reserved one)", test.stopped[test.stop_a], test.stopped[test.stop_b]));
			const Money fee = GetStationFee(common->visit_fee, VehicleType::Road);
			const CompanyID b = Vehicle::Get(test.guest)->owner;
			expect(common->visits_this_year > 0 && fee > 0 && common->visit_income_this_year == fee * common->visits_this_year, fmt::format("each of the {} visits paid {}: {} in all", common->visits_this_year, fee, common->visit_income_this_year));
			const Company *ca = Company::Get(test.owner), *cb = Company::Get(b);
			auto year = [](const Company *c, ExpensesType type) { return c->yearly_expenses[0][type]; };
			expect(year(ca, ExpensesType::StationFeeRevenue) == -common->visit_income_this_year && year(cb, ExpensesType::StationFeeCosts) == common->visit_income_this_year, fmt::format("the finances show it apart: income {} for company A, cost {} for company B", -year(ca, ExpensesType::StationFeeRevenue), year(cb, ExpensesType::StationFeeCosts)));
			Money booths = 0, cars = _toll_test_old_income;
			for (const auto &[t, booth] : _toll_booths) {
				if (booth.owner != test.owner) continue;
				booths += booth.vehicle_income_this_year;
				cars += booth.car_income_this_year + booth.car_income_last_year;
			}
			expect(year(ca, ExpensesType::TollRevenue) == -(booths + cars) && year(cb, ExpensesType::TollCosts) == booths, fmt::format("and the tolls: income {}, of which company B paid {}", -year(ca, ExpensesType::TollRevenue), year(cb, ExpensesType::TollCosts)));
			const InfraAccount account = _infra_accounts[{test.owner, b}];
			expect(account.this_year == booths + common->visit_income_this_year, fmt::format("company B paid company A {} for tolls and stops", account.this_year));
			const std::vector<ConcessionRow> rows = CollectConcessions(test.owner);
			bool listed = false;
			for (const ConcessionRow &r : rows) {
				test.Log(fmt::format("INFO concession {}: {} uses, income {}, value {}, {} years", to_underlying(r.kind), r.uses_this_year, r.income_this_year, r.value, r.years));
				listed |= r.kind == InfraKind::Station && r.station == common->index && r.income_this_year == common->visit_income_this_year && r.value > 0 && r.years > 0;
			}
			expect(listed, "the panel lists the station with what it earns and when it pays off");
			expect(visited, fmt::format("a vehicle of company B loaded at the common stop of company A ({}, owner {})", visited ? "it stopped there" : "it never stopped", common->owner.base()));
		} else {
			expect(false, "the common stop is still there");
		}
		{
			uint64_t towns_last_month = 0;
			bool towns_valid = true;
			for (const Town *t : Town::Iterate()) {
				towns_last_month += t->population_history[LAST_MONTH].population;
				towns_valid &= HasBit(t->population_valid, LAST_MONTH);
			}
			const uint32_t world = _world_population_history[LAST_MONTH].population;
			expect(HasBit(_world_population_valid, LAST_MONTH) && towns_valid && world > 0 && world == towns_last_month,
				fmt::format("the population graph recorded last month: {} inhabitants on the map, {} adding up the towns", world, towns_last_month));
		}
		expect(tb->vehicle_income_this_year == test.expected_income, fmt::format("the booth got exactly the fees paid ({} of {})", tb->vehicle_income_this_year, test.expected_income));
		/* Lines: the bus of company B and a copy with shared orders. */
		if (Vehicle *bus = Vehicle::GetIfValid(test.bus); bus != nullptr && bus->orders != nullptr) {
			Backup<CompanyID> cur_company(_current_company, bus->owner);
			Company::Get(bus->owner)->money = std::max<Money>(Company::Get(bus->owner)->money, 1000000);
			const ClosestDepot depot = bus->FindClosestDepot();
			auto [clone_cost, copy] = depot.found ? Command<Commands::CloneVehicle>::Do(DoCommandFlag::Execute, depot.location, bus->index, true) : std::tuple<CommandCost, VehicleID>{CMD_ERROR, VehicleID::Invalid()};
			expect(clone_cost.Succeeded() && bus->orders->GetNumVehicles() == 2, fmt::format("a copy of the bus shares its orders: a line of {} vehicles", bus->orders->GetNumVehicles()));
			if (copy != VehicleID::Invalid()) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, copy, false);
			const int first = GetLineFirstStationOrder(bus->orders);
			const TimerGameTick::Ticks interval = GetLineInterval(bus->orders);
			int64_t round_trip = 0;
			for (VehicleOrderID i = 0; i < bus->orders->GetNumOrders(); i++) {
				round_trip += bus->orders->GetOrderAt(i)->GetTravelTime();
				if (i != first) round_trip += bus->orders->GetOrderAt(i)->GetWaitTime();
			}
			expect(first == 0 && interval > 0 && interval == round_trip / 2, fmt::format("spread line: a round trip of {} ticks, a vehicle every {} ticks", round_trip, interval));
			expect(Command<Commands::SetLineOptions>::Do(DoCommandFlag::Execute, bus->index, true, true).Succeeded() && bus->orders->spread && bus->orders->auto_add, "the company switches on spreading and adding vehicles");
			cur_company.Restore();
			{
				Backup<CompanyID> other(_current_company, bus->owner == CompanyID{0} ? CompanyID{1} : CompanyID{0});
				expect(Command<Commands::SetLineOptions>::Do({}, bus->index, false, false).Failed(), "another company can't change the line");
				other.Restore();
			}

			/* Holding at the first station: only right after another vehicle of the line left it. */
			const uint64_t saved_departure = bus->orders->last_departure;
			const Order saved_order = bus->current_order;
			const VehicleOrderID saved_index = bus->cur_real_order_index;
			bus->cur_real_order_index = first;
			bus->current_order.MakeLoading(false);
			bus->current_order.SetDestination(bus->orders->GetOrderAt(first)->GetDestination());
			bus->orders->last_departure = TimerGameTick::counter;
			const bool held = LineHoldsVehicle(bus);
			bus->orders->last_departure = TimerGameTick::counter > static_cast<uint64_t>(interval) ? TimerGameTick::counter - interval : 1;
			const bool released = !LineHoldsVehicle(bus);
			bus->orders->spread = false;
			bus->orders->last_departure = TimerGameTick::counter;
			const bool off = !LineHoldsVehicle(bus);
			bus->orders->spread = true;
			bus->current_order = saved_order;
			bus->cur_real_order_index = saved_index;
			bus->orders->last_departure = saved_departure;
			expect(held && released && off, fmt::format("a vehicle waits at the first station right after the one before left ({}), not once the interval passed ({}), and not without spreading ({})", held, released, off));

			/* Adding a vehicle: much cargo waiting and the line earning money. */
			const uint before = bus->orders->GetNumVehicles();
			for (Vehicle *u = bus; u != nullptr; u = u->NextShared()) u->profit_this_year = std::max<Money>(u->profit_this_year, 1000);
			const Order *o1 = bus->orders->GetOrderAt(first);
			Station *st1 = Station::Get(o1->GetDestination().ToStationID());
			const CargoType carried = bus->cargo_type;
			const uint cap = bus->cargo_cap;
			expect(!LineNeedsVehicle(bus->orders) || (st1->goods[carried].HasData() && st1->goods[carried].GetData().cargo.AvailableCount() > 2 * cap), "no new vehicle while little cargo waits");
			if (CargoPacket::CanAllocateItem()) st1->goods[carried].GetOrCreateData().cargo.Append(CargoPacket::Create(st1->index, static_cast<uint16_t>(3 * cap + 5), Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
			expect(LineNeedsVehicle(bus->orders), fmt::format("{} waiting for vehicles of {}: the line needs one more", st1->goods[carried].GetData().cargo.AvailableCount(), cap));
			LinesMonthlyLoop();
			const uint after = bus->orders->GetNumVehicles();
			bool all_running = true;
			for (const Vehicle *u = bus->orders->GetFirstSharedVehicle(); u != nullptr; u = u->NextShared()) all_running &= !u->vehstatus.Test(VehState::Stopped);
			expect(after == before + 1 && bus->orders->auto_added == 1 && all_running, fmt::format("the month adds a vehicle with the same orders: {} to {}, all running {}", before, after, all_running));
			st1->goods[carried].GetOrCreateData().cargo.Truncate();
			test.Log(fmt::format("INFO line options kept for the saved game: spread {}, adds {}, {} vehicles", bus->orders->spread, bus->orders->auto_add, after));
		}
		const Vehicle *v = Vehicle::GetIfValid(test.bus);
		expect(v != nullptr && !v->vehstatus.Test(VehState::Crashed), "the bus is still running");
		test.Log(fmt::format("{} screenshot of the toll booth", MakeTileScreenshot(test.booth, 640, 400, "ug_toll") ? "OK  " : "FAIL"));
	}
	test.Log(GetInfraState());
	const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
	test.Log(fmt::format("{} saved the game as ug_test.sav with {} toll booths", saved ? "OK  " : "FAIL", _toll_booths.size()));
	test.Log(fmt::format("RESULT {}: toll test", test.ok && saved ? "PASS" : "FAIL"));
	_toll_test.reset();
	_exit_game = true;
}

/** Per tick check of the demolish test: try to remove the ramp while the train is inside it. */
static void WatchDemolishTest()
{
	UndergroundTestState &test = *_test;
	test.tick++;
	const Train *t = Train::GetIfValid(test.vehicle);
	bool inside = t != nullptr && t->track == Track::Wormhole;
	if (!inside && test.tick < 2000) return;

	if (inside) {
		Backup<CompanyID> cur_company(_current_company, test.demolish_company);
		CommandCost cost = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, test.demolish_ramp);
		UpdateSignalsInBuffer();
		cur_company.Restore();
		test.Log(fmt::format("{} removing the ramp with a train inside is refused (tick {})", cost.Failed() ? "OK  " : "FAIL", test.tick));
		test.demolish_ok &= cost.Failed();
	} else {
		test.Log("FAIL the train never entered the ramp");
		test.demolish_ok = false;
	}
	test.Log(fmt::format("RESULT {}: demolish test", test.demolish_ok ? "PASS" : "FAIL"));
	_test_timer.reset();
	_test.reset();
	_exit_game = true;
}

/** State of the stress test: many vehicles on several levels at once. */
struct StressTestState {
	std::optional<FileHandle> file; ///< Result file.
	struct Watched {
		VehicleID id; ///< The vehicle.
		std::string what; ///< What it is and where, for the log.
		std::set<StationID> must_visit; ///< Stations and waypoints it must stop at or pass.
		std::set<StationID> visited; ///< The ones it did.
	};
	std::vector<Watched> vehicles; ///< Vehicles to watch.
	int ticks_left = 0; ///< Ticks left to run.
	int tick = 0; ///< Ticks run.
	bool ok = true; ///< Have all checks passed so far?
	std::chrono::steady_clock::time_point start; ///< When the run started.

	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (this->file.has_value()) {
			fmt::print(*this->file, "{}\n", message);
			fflush(*this->file);
		}
	}
};
static std::unique_ptr<StressTestState> _stress; ///< The running stress test, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _stress_timer; ///< Timer that watches the stress test.

/** Per tick check of the stress test. */
static void WatchStressTest()
{
	if (_stress == nullptr) return;
	StressTestState &test = *_stress;
	if (test.tick == 0) test.start = std::chrono::steady_clock::now();
	test.tick++;
	for (auto &w : test.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(w.id);
		if (v == nullptr) continue;
		if (w.must_visit.contains(v->last_station_visited)) w.visited.insert(v->last_station_visited);
	}
	if (--test.ticks_left > 0) return;

	const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - test.start).count();
	for (auto &w : test.vehicles) {
		const Vehicle *v = Vehicle::GetIfValid(w.id);
		if (v == nullptr) {
			test.Log(fmt::format("FAIL {} disappeared", w.what));
			test.ok = false;
			continue;
		}
		const bool crashed = v->vehstatus.Test(VehState::Crashed);
		const bool all = w.visited.size() == w.must_visit.size();
		test.Log(fmt::format("{} {}: visited {} of {} stops, crashed={}", all && !crashed ? "OK  " : "FAIL", w.what, w.visited.size(), w.must_visit.size(), crashed));
		test.ok &= all && !crashed;
	}
	const int outside = CountTilesOutsideStationSpread();
	const bool infra = InfrastructureMatchesRecount();
	test.Log(fmt::format("{} station areas cover all their tiles ({} outside), infrastructure {} a recount of all layers", outside == 0 && infra ? "OK  " : "FAIL", outside, infra ? "matches" : "does not match"));
	test.ok &= outside == 0 && infra;
	test.Log(fmt::format("INFO {} ticks took {} ms, {:.3f} ms per tick, {} underground pages stored ({} MB)", test.tick, elapsed / 1000, elapsed / 1000.0 / test.tick,
			Map::CountUndergroundPages(), Map::CountUndergroundPages() * 256 * 12 / (1024 * 1024)));
	const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
	test.Log(fmt::format("{} saved the game as ug_test.sav", saved ? "OK  " : "FAIL"));
	test.Log(fmt::format("RESULT {}: stress test", test.ok && saved ? "PASS" : "FAIL"));
	_stress.reset();
	_exit_game = true;
}

/** State of the AI test: an AI script builds and runs an underground line. */
struct AiTestState {
	std::optional<FileHandle> file; ///< Result file.
	int ticks_left = 0; ///< Ticks left to run.
	std::set<StationID> visited_underground; ///< Underground stations AI trains stopped at.
	std::set<StationID> visited_air; ///< Stations on viaducts where a train of the AI stopped.
	bool long_run = false; ///< Long enough, and not on the easy level: contracts have to be done.
	std::map<uint32_t, TimerGameEconomy::Date> contracts; ///< Contracts the AI accepted, and their end.
	std::map<uint32_t, bool> contracts_over; ///< Those that are over, and whether they were done.
	std::set<StationID> visited_surface; ///< Surface stations AI trains stopped at.

	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (this->file.has_value()) {
			fmt::print(*this->file, "{}\n", message);
			fflush(*this->file);
		}
	}
};
static std::unique_ptr<AiTestState> _ai_test; ///< The running AI test, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _ai_test_timer; ///< Timer that watches the AI test.

/** Per tick check of the AI test. */
static void WatchAiTest()
{
	if (_ai_test == nullptr) return;
	AiTestState &test = *_ai_test;
	for (const Train *t : Train::Iterate()) {
		if (!t->IsFrontEngine() || !Company::IsValidAiID(t->owner)) continue;
		const Station *st = Station::GetIfValid(t->last_station_visited);
		if (st == nullptr) continue;
		(IsUndergroundTile(st->xy) ? test.visited_underground : test.visited_surface).insert(st->index);
	}
	if (--test.ticks_left > 0) return;

	bool ok = true;
	const Company *ai = nullptr;
	for (const Company *c : Company::Iterate()) if (c->is_ai) ai = c;
	if (ai == nullptr) {
		test.Log("FAIL no AI company started");
		ok = false;
	} else {
		if (ai->ai_instance != nullptr) {
			for (const auto &line : ai->ai_instance->GetLogData()) test.Log(fmt::format("AI   {}", line.text));
		}
		int ramp_ends = 0, rails = 0, stations = 0;
		for (TileIndex t : Map::IterateAll()) {
			if (!IsUndergroundTile(t) && !IsTileType(t, TileType::TunnelBridge)) continue;
			if (IsTileType(t, TileType::TunnelBridge) && IsTunnel(t) && IsLayerTunnelTile(t) && GetTileOwner(t) == ai->index) ramp_ends++;
			if (IsUndergroundTile(t) && IsTileType(t, TileType::Railway) && GetTileOwner(t) == ai->index) rails++;
			if (IsUndergroundTile(t) && IsTileType(t, TileType::Station) && GetTileOwner(t) == ai->index) stations++;
		}
		test.Log(fmt::format("{} the AI built a ramp ({} ends), {} underground rail tiles and {} underground station tiles", ramp_ends >= 2 && rails > 0 && stations > 0 ? "OK  " : "FAIL", ramp_ends, rails, stations));
		ok &= ramp_ends >= 2 && rails > 0 && stations > 0;
		test.Log(fmt::format("{} the AI train stopped at {} underground and {} surface stations", !test.visited_underground.empty() && !test.visited_surface.empty() ? "OK  " : "FAIL", test.visited_underground.size(), test.visited_surface.size()));
		ok &= !test.visited_underground.empty() && !test.visited_surface.empty();
	}
	test.Log(fmt::format("RESULT {}: AI test", ok ? "PASS" : "FAIL"));
	_ai_test.reset();
	_exit_game = true;
}

/** What a company of the test of all the characters has done so far. */
struct RivalRecord {
	std::string name{}; ///< Name of the company.
	int character = 0; ///< Character that plays, from 1.
	Colours colour{}; ///< Its colour.
	std::set<StationID> metro{}; ///< Underground stations where its trains stopped.
	std::set<StationID> air{}; ///< Stations on viaducts where its trains stopped.
	std::set<uint32_t> contracts{}; ///< Contracts it accepted.
	int trains = 0, road = 0, planes = 0, freight = 0, other = 0; ///< Vehicles now.
	size_t longest = 0; ///< Most towns on one line of trains.
	std::set<TownID> towns{}; ///< Towns where its road vehicles stop now.
	Money freight_profit = 0; ///< Profit of its freight vehicles, this year and the last.
	Money profit = 0; ///< Profit of all its vehicles, this year and the last.
};

/** Per tick check of the test of all the characters of the rival AI. */
/** What the test of scheduled departures saw of one line. */
struct DepartureRecord {
	uint64_t slot = 0; ///< Last departure seen.
	uint count = 0; ///< Departures taken.
	uint late = 0; ///< Departures taken more than half a day late.
	uint64_t worst = 0; ///< Most ticks late.
};
static std::map<OrderListID, DepartureRecord> _departure_records;
static bool _test_departures = false; ///< Whether scheduled departures are given to the lines of the loaded game.

/** Give every line with enough vehicles scheduled departures from its first station, and see that they are kept. */
static void WatchDepartures(AiTestState &test, bool last)
{
	static bool started = false;
	if (!started) {
		started = true;
		for (OrderList *ol : OrderList::Iterate()) {
			const Vehicle *v = ol->GetFirstSharedVehicle();
			const int first = GetLineFirstStationOrder(ol);
			const int64_t round_trip = GetLineRoundTrip(ol);
			if (v == nullptr || first < 0 || ol->GetNumVehicles() < 2 || round_trip <= 0 || ol->GetOrderAt(first)->GetNonStopType().Test(OrderNonStopFlag::GoVia)) continue;
			const uint16_t interval = static_cast<uint16_t>(std::clamp<int64_t>(round_trip / ol->GetNumVehicles() / Ticks::DAY_TICKS + 1, 1, LINE_TARGET_MAX_DAYS));
			Backup<CompanyID> cur_company(_current_company, v->owner);
			if (Command<Commands::SetDepartures>::Do(DoCommandFlag::Execute, v->index, first, interval, ol->index.base() % interval).Succeeded()) _departure_records[ol->index] = {};
			cur_company.Restore();
		}
		test.Log(fmt::format("INFO {} lines got scheduled departures", _departure_records.size()));
	}
	uint wrong = 0;
	for (auto &[id, r] : _departure_records) {
		const OrderList *ol = OrderList::GetIfValid(id);
		if (ol == nullptr) continue;
		for (const Order &o : ol->GetOrders()) {
			if (!o.HasDepartures() || o.last_departure_slot == r.slot || o.last_departure_slot == 0) continue;
			const uint64_t late = TimerGameTick::counter - o.last_departure_slot;
			if (o.last_departure_slot < r.slot || o.last_departure_slot % (o.departure_interval * Ticks::DAY_TICKS) != static_cast<uint64_t>(o.departure_offset * Ticks::DAY_TICKS)) wrong++;
			r.slot = o.last_departure_slot;
			r.count++;
			if (late > Ticks::DAY_TICKS / 2) r.late++;
			r.worst = std::max(r.worst, late);
		}
	}
	if (wrong > 0) test.Log(fmt::format("FAIL {} departures out of the schedule", wrong));
	if (!last) return;
	uint count = 0, late = 0, lines = 0;
	for (const auto &[id, r] : _departure_records) {
		count += r.count;
		late += r.late;
		if (r.count > 0) lines++;
	}
	test.Log(fmt::format("DEPARTURES {} lines, {} with departures, {} departures, {} more than half a day late", _departure_records.size(), lines, count, late));
}

static void WatchRivalsTest()
{
	static std::map<CompanyID, RivalRecord> records;
	if (_ai_test == nullptr) return;
	AiTestState &test = *_ai_test;
	const bool last = --test.ticks_left <= 0;
	if (_test_departures) WatchDepartures(test, last);
	const bool quarter = test.ticks_left % (91 * Ticks::DAY_TICKS) == 0 || last;
	if (!quarter && test.ticks_left % 16 != 0) return;

	for (const Company *c : Company::Iterate()) {
		if (!c->is_ai) continue;
		RivalRecord &r = records[c->index];
		r.name = GetString(STR_COMPANY_NAME, c->index);
		r.colour = c->colour;
		if (c->ai_config != nullptr) r.character = c->ai_config->GetSetting("personality");
		r.trains = r.road = r.planes = r.freight = r.other = 0;
		r.freight_profit = r.profit = 0;
		r.towns.clear();
	}
	for (const Contract &c : _contracts) if (records.contains(c.company)) records[c.company].contracts.insert(c.id);
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || !records.contains(v->owner)) continue;
		RivalRecord &r = records[v->owner];
		(v->type == VehicleType::Train ? r.trains : v->type == VehicleType::Road ? r.road : v->type == VehicleType::Aircraft ? r.planes : r.other)++;
		const Money profit = v->profit_this_year + v->profit_last_year;
		r.profit += profit;
		if (v->type == VehicleType::Road) for (const Order &o : v->Orders()) {
			const Station *stop = o.IsType(OT_GOTO_STATION) ? Station::GetIfValid(o.GetDestination().ToStationID()) : nullptr;
			if (stop != nullptr) r.towns.insert(stop->town->index);
		}
		if (v->type == VehicleType::Train) {
			std::set<TownID> along;
			for (const Order &o : v->Orders()) if (const Station *stop = o.IsType(OT_GOTO_STATION) ? Station::GetIfValid(o.GetDestination().ToStationID()) : nullptr; stop != nullptr) along.insert(stop->town->index);
			r.longest = std::max(r.longest, along.size());
		}
		bool people = v->type == VehicleType::Aircraft;
		for (const Vehicle *u = v; u != nullptr; u = u->Next()) if (u->cargo_cap > 0 && IsCargoInClass(u->cargo_type, CargoClass::Passengers)) people = true;
		if (!people) { r.freight++; r.freight_profit += profit; }
		const Station *st = Station::GetIfValid(v->last_station_visited);
		if (st == nullptr || v->type != VehicleType::Train) continue;
		if (IsAirTile(st->xy)) r.air.insert(st->index);
		else if (IsUndergroundTile(st->xy)) r.metro.insert(st->index);
	}
	if (!quarter) return;
	{
		static auto since = std::chrono::steady_clock::now();
		static auto tick = TimerGameTick::counter;
		const auto now = std::chrono::steady_clock::now();
		const double ms = std::chrono::duration<double, std::milli>(now - since).count() / std::max<double>(1, TimerGameTick::counter - tick);
		test.Log(fmt::format("INFO {}-{:02} {} companies, {} vehicles, {:.2f} ms each tick", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, Company::GetNumItems(), Vehicle::GetNumItems(), ms));
		since = now;
		tick = TimerGameTick::counter;
	}

	for (const auto &[id, r] : records) {
		const Company *c = Company::GetIfValid(id);
		if (c == nullptr) {
			test.Log(fmt::format("INFO {} {} is gone", TimerGameEconomy::year.base(), r.name));
			continue;
		}
		test.Log(fmt::format("INFO {}-{:02} {}: money {}, loan {}, value {}, {} trains, {} road, {} planes ({} freight), {} metro and {} viaduct stations, {} contracts, profit {} (freight {}), road to {} of {} towns, longest railway {}",
				TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, r.name, c->money.base(), c->current_loan.base(), CalculateCompanyValue(c).base(),
				r.trains, r.road, r.planes, r.freight, r.metro.size(), r.air.size(), r.contracts.size(), r.profit.base(), r.freight_profit.base(), r.towns.size(), Town::GetNumItems(), r.longest));
	}
	{
		/* How big and how full the road vehicles are. */
		struct Fleet {
			uint number = 0, parts = 0, capacity = 0, load = 0;
			Money profit = 0;
			std::map<EngineID, uint> models;
		};
		std::map<CompanyID, Fleet> fleets;
		Fleet all;
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (v->type != VehicleType::Road || !v->IsPrimaryVehicle() || !records.contains(v->owner)) continue;
			for (Fleet *f : {&fleets[v->owner], &all}) {
				f->number++;
				f->profit += v->profit_last_year;
				f->models[v->engine_type]++;
				for (const Vehicle *u = v; u != nullptr; u = u->Next()) {
					f->parts++;
					f->capacity += u->cargo_cap;
					f->load += u->cargo.StoredCount();
				}
			}
		}
		auto tell = [&test](const std::string &name, const Fleet &f) {
			if (f.number == 0) return;
			auto most = std::ranges::max_element(f.models, {}, &std::pair<const EngineID, uint>::second);
			test.Log(fmt::format("FLEET {}-{:02} {}: {} road vehicles of {} parts, room for {} each, {}% full, profit last year {}, {} models, most {} of {}", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, name,
					f.number, f.parts, f.capacity / f.number, f.load * 100 / std::max(1U, f.capacity), f.profit.base() / 256, f.models.size(), most->second, GetString(STR_ENGINE_NAME, PackEngineNameDParam(most->first, EngineNameContext::Generic))));
		};
		for (const auto &[id, f] : fleets) tell(records[id].name, f);
		tell("ALL", all);
		const VehiclePictureStats &pictures = _vehicle_picture_stats;
		if (pictures.check) test.Log(fmt::format("PICTURES known {}, worked out {}, wrong {}", pictures.known, pictures.found, pictures.wrong));
		uint made = 0, moved = 0;
		for (const Town *t : Town::Iterate()) {
			for (const auto &s : t->supplied) {
				made += s.history[LAST_MONTH].production;
				moved += s.history[LAST_MONTH].transported;
			}
		}
		test.Log(fmt::format("MOVED {}-{:02} {} of {} from towns last month", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, moved, made));
		static bool told = false;
		if (!told) {
			told = true;
			for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
				if (e->company_avail.None()) continue;
				test.Log(fmt::format("MODEL {}: {} of cargo {}, speed {}, {}", GetString(STR_ENGINE_NAME, PackEngineNameDParam(e->index, EngineNameContext::Generic)), e->GetDisplayDefaultCapacity(), e->GetDefaultCargoType(), e->GetDisplayMaxSpeed(), IsArticulatedEngine(e->index) ? "articulated" : "single"));
			}
		}
	}
	/* Where the trains of long lines are, to see that they keep moving; and a picture of one. */
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->type != VehicleType::Train || !v->IsPrimaryVehicle() || !records.contains(v->owner) || records[v->owner].character != 9) continue;
		test.Log(fmt::format("LONG {}-{:02} train {} at {}x{} speed {} next order {} of {} last station {} stopped {} age {} profit {} {} load {} breakdowns {}", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, v->unitnumber,
				TileX(v->tile), TileY(v->tile), v->cur_speed, v->cur_real_order_index, v->GetNumOrders(), v->last_station_visited.base(), v->vehstatus.Test(VehState::Stopped), v->age.base(), v->profit_this_year.base() / 256, v->profit_last_year.base() / 256, v->Next() != nullptr ? v->Next()->cargo.TotalCount() : 0, v->reliability));
		if (last && v->GetNumOrders() > 0) if (const Station *st = Station::GetIfValid(v->last_station_visited); st != nullptr) MakeTileScreenshot(st->xy, 1200, 700, "ug_express");
	}
	/* The toll booths of the rivals. */
	{
		struct Tolls {
			uint booths = 0;
			uint64_t cars = 0, vehicles = 0;
			Money income = 0;
			std::string levels;
		};
		std::map<Owner, Tolls> tolls;
		for (const auto &[tile, tb] : _toll_booths) {
			Tolls &t = tolls[tb.owner];
			t.booths++;
			t.cars += tb.cars_last_year;
			t.vehicles += tb.vehicles_last_year;
			t.income += tb.car_income_last_year + tb.vehicle_income_last_year;
			t.levels += fmt::format(" {}", tb.fee_level * 10);
		}
		for (const auto &[id, t] : tolls) test.Log(fmt::format("TOLLS {}-{:02} {}: {} booths, last year {} cars and {} vehicles paid {}, percent{}", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, records.contains(id) ? records[id].name : fmt::format("company {}", id), t.booths, t.cars, t.vehicles, t.income, t.levels));
	}
	/* How the tenders go. */
	{
		static std::map<uint32_t, Contract> tenders;
		for (auto &[id, old] : tenders) {
			if (old.goal == 0 || std::ranges::any_of(_contracts, [id](const Contract &c) { return c.id == id; })) continue;
			test.Log(fmt::format("TENDER {}-{:02} {} is over: company {}, last seen {}% ready, {} days before its end", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, GetContractText(old), old.company, old.progress, (old.deadline - TimerGameEconomy::date).base()));
			old.goal = 0;
		}
		for (const Contract &c : _contracts) {
			if (!c.IsTender()) continue;
			tenders[c.id] = c;
			if (c.company != CompanyID::Invalid()) test.Log(fmt::format("TENDER {}-{:02} {}: company {}, {}% ready, {} days left", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, GetContractText(c), c.company, c.progress, (c.deadline - TimerGameEconomy::date).base()));
		}
	}
	{
		/* The long distance buses: how many, how far, and what they earn. */
		struct LongBuses {
			uint number = 0, distance = 0, longest = 0;
			Money profit = 0;
		};
		std::map<CompanyID, LongBuses> coaches;
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (v->type != VehicleType::Road || !v->IsPrimaryVehicle() || !records.contains(v->owner) || v->GetNumOrders() != 2) continue;
			const Station *a = Station::GetIfValid(v->orders->GetOrders()[0].GetDestination().ToStationID()), *b = Station::GetIfValid(v->orders->GetOrders()[1].GetDestination().ToStationID());
			if (a == nullptr || b == nullptr || DistanceManhattan(a->xy, b->xy) < 80) continue;
			LongBuses &l = coaches[v->owner];
			l.number++;
			l.distance += DistanceManhattan(a->xy, b->xy);
			l.longest = std::max(l.longest, DistanceManhattan(a->xy, b->xy));
			l.profit += v->profit_last_year;
		}
		for (const auto &[id, l] : coaches) test.Log(fmt::format("COACH {}-{:02} {}: {} buses, {} tiles, longest {}, profit last year {} each", TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, records[id].name, l.number, l.distance / l.number, l.longest, l.profit.base() / 256 / l.number));
	}
	if (last || TimerGameEconomy::month == 11) {
		/* Where the money of the last whole year went. */
		for (const auto &[id, r] : records) {
			const Company *c = Company::GetIfValid(id);
			if (c == nullptr) continue;
			std::string line = fmt::format("COST {} {}:", TimerGameEconomy::year.base() - 1, r.name);
			for (ExpensesType e : EnumRange(ExpensesType::Construction, ExpensesType::End)) line += fmt::format(" {}={}", to_underlying(e), -c->yearly_expenses[1][e].base());
			for (const Vehicle *v : Vehicle::Iterate()) if (v->owner == id && v->IsPrimaryVehicle() && v->type == VehicleType::Train) line += fmt::format(" train {}", v->profit_last_year.base() / 256);
			test.Log(line);
		}
	}
	if (!last) return;

	bool ok = !records.empty();
	auto expect = [&](bool good, const std::string &what) {
		test.Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
		ok &= good;
	};
	{
		/* The quick lists of what is built on the layers may not miss anything: the game would skip it. */
		uint built = 0, no_hint = 0, not_visited = 0;
		for (TileIndex t : Map::IterateUnderground()) {
			const TileType type = GetTileType(t);
			if (type == TileType::Void || type == TileType::Rock) continue;
			built++;
			if (!Map::MayHaveLayers(t)) no_hint++;
			uint visits = 0;
			Map::ForEachActiveLayer(TileIndex(t.base() % Map::Size()), [&](uint layer) { if (layer == GetTileLayer(t)) visits++; });
			if (visits != 1) not_visited++;
		}
		expect(no_hint == 0 && not_visited == 0, fmt::format("the quick lists know the {} tiles built on layers ({} without hint, {} not visited once)", built, no_hint, not_visited));
	}
	if (_gameplay_options.rival_road_vehicles > 0) {
		std::map<CompanyID, uint> road;
		for (const RoadVehicle *v : RoadVehicle::Iterate()) if (v->IsPrimaryVehicle() && records.contains(v->owner)) road[v->owner]++;
		uint most = 0;
		for (const auto &[id, n] : road) most = std::max(most, n);
		/* In a loaded game they need more than a year to sell what they have too many of. */
		expect(most <= _gameplay_options.rival_road_vehicles || Company::GetNumItems() > 9, fmt::format("no rival has more buses and trucks than the limit ({} of {})", most, _gameplay_options.rival_road_vehicles));
	}
	{
		/* Stations the companies opened to all, and what others do with them. */
		uint open = 0, with_stops = 0, walkways = 0, guests = 0, guest_planes = 0;
		for (const Station *st : Station::Iterate()) {
			if (const Station *other = Station::GetIfValid(st->transfer_station); other != nullptr && other->owner != st->owner && !other->town_stop) walkways++;
			if (!st->shared || st->town_stop || !st->IsInUse()) continue;
			open++;
			if (st->facilities.Any({StationFacility::Airport, StationFacility::Train}) && st->facilities.Test(StationFacility::BusStop)) {
				test.Log(fmt::format("HUB {}x{}", TileX(st->xy), TileY(st->xy)));
				if (++with_stops <= 3) MakeTileScreenshot(st->xy, 1000, 600, fmt::format("ug_hub{}", with_stops));
			}
		}
		for (const OrderList *ol : OrderList::Iterate()) {
			const Vehicle *v = ol->GetFirstSharedVehicle();
			if (v == nullptr) continue;
			const bool guest = std::ranges::any_of(ol->GetOrders(), [v](const Order &o) {
				const Station *st = o.IsType(OT_GOTO_STATION) ? Station::GetIfValid(o.GetDestination().ToStationID()) : nullptr;
				return st != nullptr && st->shared && !st->town_stop && st->owner != v->owner;
			});
			if (guest) (v->type == VehicleType::Aircraft ? guest_planes : guests)++;
		}
		test.Log(fmt::format("HUBS {} open stations, {} airports or train stations with bus stops, {} walkways to stations of other companies, {} road lines and {} air lines to stations of others", open, with_stops, walkways, guests, guest_planes));
	}
	for (const auto &[companies, c] : _connections) test.Log(fmt::format("INFO {} carried on {} of {} this year for {}", records[companies.first].name, c.amount_this_year, records[companies.second].name, c.income_this_year.base()));
	std::set<std::string> names;
	std::set<Colours> colours;
	for (const auto &[id, r] : records) {
		const Company *c = Company::GetIfValid(id);
		expect(c != nullptr, fmt::format("{} is still in business", r.name));
		if (c == nullptr) continue;
		if (c->ai_instance != nullptr) for (const auto &line : c->ai_instance->GetLogData()) test.Log(fmt::format("AI {}  {}", id.base(), line.text));
		expect(c->ai_instance != nullptr && !c->ai_instance->IsDead(), fmt::format("the AI of {} did not crash", r.name));
		names.insert(r.name);
		colours.insert(r.colour);
		if (!test.long_run) continue;
		switch (r.character) {
			case 1: expect(r.trains > 0 && r.metro.size() >= 2, fmt::format("{} runs metros: {} stations", r.name, r.metro.size())); break;
			case 2: expect(r.road >= 20, fmt::format("{} fills the towns: {} buses", r.name, r.road)); break;
			case 3: expect(r.freight > 0 && r.trains > 0 && r.freight == r.trains + r.road + r.planes, fmt::format("{} carries only freight: {} vehicles, {} trains", r.name, r.freight, r.trains)); break;
			case 4: expect(r.planes >= 4, fmt::format("{} flies: {} aircraft", r.name, r.planes)); break;
			case 5: expect(r.trains > 0 && r.air.size() >= 2, fmt::format("{} runs on viaducts: {} stations", r.name, r.air.size())); break;
			case 6: expect(r.trains + r.road > 0 && std::ranges::any_of(records, [](const auto &p) { return !p.second.contracts.empty(); }), fmt::format("{} has {} contracts, and some rival has one", r.name, r.contracts.size())); break; // Which ones are offered is luck.
			case 8: expect(r.towns.size() >= std::min<size_t>(15, Town::GetNumItems() / 2), fmt::format("{} joins {} of {} towns", r.name, r.towns.size(), Town::GetNumItems())); break;
			case 9: expect(r.trains > 0 && r.longest >= 3, fmt::format("{} runs trains through {} towns in one line", r.name, r.longest)); break;
			case 11: {
				/* It lives from its toll booths; its few buses may be new. */
				Money income = 0;
				uint booths = 0;
				for (const auto &[tile, tb] : _toll_booths) {
					if (tb.owner != id) continue;
					booths++;
					income += tb.car_income_last_year + tb.vehicle_income_last_year;
				}
				expect(booths >= 4 && income > 0, fmt::format("{} lives from tolls: {} booths, {} last year", r.name, booths, income.base()));
				continue;
			}
			default: break;
		}
		expect(r.profit > 0, fmt::format("the vehicles of {} make money: {}", r.name, r.profit.base()));
	}
	expect(names.size() == records.size() && colours.size() == std::min<size_t>(records.size(), to_underlying(Colours::End)), fmt::format("{} names and {} colours for {} rivals", names.size(), colours.size(), records.size()));
	const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
	expect(saved, "saved the game as ug_test.sav");
	test.Log(fmt::format("RESULT {}: rivals test", ok ? "PASS" : "FAIL"));
	_ai_test.reset();
	_exit_game = true;
}

/** Per tick check of the rival AI test: how its company does each half year, and at the end what it built. */
static void WatchRivalTest()
{
	if (_ai_test == nullptr) return;
	AiTestState &test = *_ai_test;
	const Company *ai = nullptr;
	for (const Company *c : Company::Iterate()) if (c->is_ai) ai = c;
	const bool last = --test.ticks_left <= 0;
	if (ai != nullptr) {
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (!v->IsPrimaryVehicle() || v->owner != ai->index) continue;
			const Station *st = Station::GetIfValid(v->last_station_visited);
			if (st == nullptr) continue;
			if (v->type == VehicleType::Train && IsAirTile(st->xy)) {
				test.visited_air.insert(st->index);
			} else if (v->type == VehicleType::Train && IsUndergroundTile(st->xy)) {
				test.visited_underground.insert(st->index);
			}
			if (v->type == VehicleType::Road && st->town_stop) test.visited_surface.insert(st->index);
		}
		/* A contract of the rival that is gone long before its end was done. */
		for (const Contract &c : _contracts) if (c.company == ai->index) test.contracts[c.id] = c.deadline;
		for (const auto &[id, deadline] : test.contracts) {
			if (test.contracts_over.contains(id) || std::ranges::any_of(_contracts, [id](const Contract &c) { return c.id == id; })) continue;
			test.contracts_over[id] = deadline > TimerGameEconomy::date + 1;
		}
	}
	if (test.ticks_left % (91 * Ticks::DAY_TICKS) != 0 && !last) return;

	int trains = 0, buses = 0, stopped = 0;
	Money profit = 0;
	if (ai != nullptr) {
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (!v->IsPrimaryVehicle() || v->owner != ai->index) continue;
			(v->type == VehicleType::Train ? trains : buses)++;
			if (v->vehstatus.Test(VehState::Stopped)) stopped++;
			profit += v->profit_this_year;
		}
		test.Log(fmt::format("INFO year {} month {}: money {}, loan {}, income of the last quarter {}, expenses {}, {} trains, {} buses, {} stopped, vehicle profit this year {}",
			TimerGameEconomy::year.base(), static_cast<int>(TimerGameEconomy::month) + 1, ai->money.base(), ai->current_loan.base(), ai->old_economy[0].income.base(), ai->old_economy[0].expenses.base(), trains, buses, stopped, profit.base()));
	}
	if (!last) return;

	bool ok = ai != nullptr;
	if (ai != nullptr && ai->ai_instance != nullptr) {
		for (const auto &line : ai->ai_instance->GetLogData()) test.Log(fmt::format("AI   {}", line.text));
	}
	auto expect = [&](bool good, const std::string &what) {
		test.Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
		ok &= good;
	};
	expect(ai != nullptr, "the rival company is still there");
	expect(ai != nullptr && ai->ai_instance != nullptr && !ai->ai_instance->IsDead(), "the AI did not crash");
	expect(buses > 0 && test.visited_surface.size() >= 2, fmt::format("its {} buses stop at {} common stops of towns", buses, test.visited_surface.size()));
	expect(trains > 0 && test.visited_underground.size() >= 2, fmt::format("its {} metros stop at {} underground stations", trains, test.visited_underground.size()));
	const auto done = std::ranges::count_if(test.contracts_over, [](const auto &p) { return p.second; });
	test.Log(fmt::format("INFO {} contracts accepted, {} done, {} failed", test.contracts.size(), done, test.contracts_over.size() - done));
	test.Log(fmt::format("INFO its trains stop at {} stations on viaducts", test.visited_air.size()));
	if (test.long_run) expect(done > 0, "the rival did some contract");
	/* The fullest metro station, and one on a viaduct. */
	const Station *fullest = nullptr;
	uint most = 0;
	for (StationID id : test.visited_underground) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		uint waiting = 0;
		for (const CargoSpec *cs : CargoSpec::Iterate()) if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) waiting += st->goods[cs->Index()].AvailableCount();
		if (fullest == nullptr || waiting > most) { fullest = st; most = waiting; }
	}
	if (fullest != nullptr) expect(MakeTileScreenshot(fullest->xy, 480, 300, "ug_crowd"), fmt::format("screenshot of a metro station with {} people waiting", most));
	for (StationID id : test.visited_air) {
		const Station *st = Station::GetIfValid(id);
		if (st == nullptr) continue;
		expect(MakeTileScreenshot(TileOnLayer(st->xy, MAP_LAYER_SURFACE), 900, 560, "ug_rival_viaduct"), "screenshot of a viaduct of the rival");
		/* Its platform and its name can be clicked from the surface. */
		TileIndex platform = INVALID_TILE;
		for (TileIndex around : SpiralTileSequence(TileOnLayer(st->xy, MAP_LAYER_SURFACE), 31)) {
			for (uint16_t l : Map::StoredLayersBelow(around)) {
				const TileIndex t = TileOnLayer(around, l);
				if (platform == INVALID_TILE && IsAirTile(t) && IsTileType(t, TileType::Station) && GetStationIndex(t) == id) platform = t;
			}
		}
		auto click = [&](Point pt) {
			CloseWindowById(WindowClass::StationView, st->index);
			HandleViewportClicked(TestViewportAround(pt), 400, 300);
			const bool open = FindWindowById(WindowClass::StationView, st->index) != nullptr;
			CloseWindowById(WindowClass::StationView, st->index);
			return open;
		};
		if (platform != INVALID_TILE) {
			const uint layer = GetTileLayer(platform);
			const int band = layer * Map::SizeY() * TILE_SIZE;
			expect(click(RemapCoords(TileX(platform) * TILE_SIZE + 8, TileY(platform) * TILE_SIZE + 8 - band, GetLayerLevel(layer) * TILE_HEIGHT)), "a click on its platform opens the station");
		}
		const Point shift = GetTileLayer(st->xy) == MAP_LAYER_SURFACE ? Point{0, 0} : GetSurfaceShift(GetTileLayer(st->xy));
		expect(click({st->sign.center + shift.x, st->sign.top + shift.y + static_cast<int>(4 * ZOOM_BASE)}), "a click on its name opens the station");
		break;
	}
	uint joined = 0;
	for (const Station *st : Station::Iterate()) {
		const Station *to = Station::GetIfValid(st->transfer_station);
		if (ai != nullptr && st->owner == ai->index && to != nullptr && to->town_stop) joined++;
	}
	uint common = 0, lorries = 0;
	for (const Station *st : Station::Iterate()) {
		if (!st->town_stop) continue;
		common++;
		if (st->bus_stops != nullptr && st->truck_stops != nullptr) lorries++;
	}
	test.Log(fmt::format("INFO {} of {} common stops take buses and lorries", lorries, common));
	if (ai != nullptr) {
		/* What waits for each line: never more than what is at the station, and the most first. */
		const std::vector<LineWaiting> waiting = CollectLineWaiting(ai->index, true);
		bool fits = true, sorted = true;
		uint total = 0;
		for (size_t i = 0; i < waiting.size(); i++) {
			uint sum = 0;
			for (const LineStopWaiting &s : waiting[i].stops) {
				uint there = 0;
				for (const CargoSpec *cs : CargoSpec::Iterate()) {
					if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) there += Station::Get(s.station)->goods[cs->Index()].AvailableCount();
				}
				fits &= s.waiting <= there && s.lines >= 1;
				sum += s.waiting;
			}
			fits &= sum == waiting[i].waiting;
			if (i > 0) sorted &= waiting[i - 1].waiting >= waiting[i].waiting;
			total += sum;
		}
		expect(!waiting.empty() && total > 0 && fits && sorted, fmt::format("people wait for {} lines, {} in all, {} for the busiest", waiting.size(), total, waiting.empty() ? 0 : waiting.front().waiting));
	}
	expect(joined >= 2, fmt::format("{} of its stations are joined to a common stop", joined));
	const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
	expect(saved, "saved the game as ug_test.sav");
	test.Log(fmt::format("RESULT {}: rival test", ok ? "PASS" : "FAIL"));
	_ai_test.reset();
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
	if (GetTileSlope(tile) == SLOPE_FLAT) return false; // Entrances into a hillside.
	if (Command<Commands::BuildLayerTunnel>::Do({}, tile, rt, DiagDirection::Invalid).Failed()) return false;

	DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(tile));
	DiagDirection back = ReverseDiagDir(dir);
	Track track = DiagDirToDiagTrack(dir);

	/* Underground: free rock with ground above behind the exit, also next to the line for the curve tests. */
	TileIndex t = _build_tunnel_endtile;
	const DiagDirection side = ChangeDiagDir(dir, DiagDirDiff::Right90);
	for (int i = 0; i < 6; i++) {
		t = TileAddByDiagDir(t, dir);
		if (!CanDigAt(t)) return false;
		if (i >= 2 && !CanDigAt(TileAddByDiagDir(t, side))) return false;
	}

	/* Surface: a rail tile and a three tile station in front of the entrance. */
	TileIndex s1 = TileAddByDiagDir(tile, back);
	if (IsTileType(s1, TileType::Road)) return false; // Rail over a road becomes a level crossing, which cannot carry a signal.
	if (Command<Commands::BuildRail>::Do({}, s1, rt, track, false).Failed()) return false;
	TileIndex s2 = TileAddByDiagDir(s1, back);
	TileIndex s4 = TileAddByDiagDir(TileAddByDiagDir(s2, back), back);
	TileArea station(s2, s4);
	return Command<Commands::BuildRailStation>::Do({}, station.tile, rt, DiagDirToAxis(dir), 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
}

/** State of the test with several airports in a station. */
struct AirportTestState {
	std::optional<FileHandle> file; ///< Result file.
	int ticks_left = 0; ///< Ticks left to run.
	int ticks = 0; ///< Ticks run so far.
	bool ok = true; ///< Nothing went wrong yet.
	bool loaded = false; ///< Watching a loaded game: nothing is taken away.
	StationID a = StationID::Invalid(); ///< Station with two small airports and a heliport.
	StationID b = StationID::Invalid(); ///< Station with a small and a big airport.
	size_t aircraft = 0; ///< The number of aircraft that have to survive.
	std::map<TileIndex, std::set<VehicleID>> used; ///< Aircraft that stood on each airport, by its tile.
	std::map<TileIndex, std::set<VehicleID>> used_after; ///< The same, after the first airport was taken away.
	std::set<VehicleID> jets; ///< Fast jets.
	bool jet_on_short = false; ///< A jet used the short runway of the station with a long one.
	uint refusals = 0; ///< How often the airport could not be taken away because of the aircraft on it.
	bool removed = false; ///< The first airport of station a is gone.

	void Log(const std::string &message)
	{
		IConsolePrint(CC_DEFAULT, message);
		if (this->file.has_value()) {
			fmt::print(*this->file, "{}\n", message);
			fflush(*this->file);
		}
	}

	void Expect(bool good, const std::string &what)
	{
		this->Log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
		this->ok &= good;
	}
};
static std::unique_ptr<AirportTestState> _airport_test; ///< The running airport test, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _airport_test_timer; ///< Timer that watches it.

/** Per tick check of the airport test. */
static void WatchAirportTest()
{
	if (_airport_test == nullptr) return;
	AirportTestState &test = *_airport_test;
	test.ticks++;
	Station *a = Station::Get(test.a);
	Station *b = Station::Get(test.b);
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (!v->IsNormalAircraft() || (v->state >= TAKEOFF && v->state <= HELIENDLANDING)) continue;
		const Station *st = Station::GetIfValid(v->targetairport);
		if (st == nullptr) continue;
		const Airport &airport = st->GetAirport(v->airport_index);
		if (!airport.Contains(v->tile) && test.ok) test.Expect(false, fmt::format("aircraft {} in state {} is outside its airport", v->index, v->state));
		(test.removed ? test.used_after : test.used)[airport.tile].insert(v->index);
		if (st == b && v->airport_index == 0 && test.jets.contains(v->index)) test.jet_on_short = true;
	}

	if (!test.loaded && !test.removed && test.ticks > 12000) {
		/* Take the first airport away as soon as there is nothing on it. */
		const TileIndex tile = a->airport.tile;
		const TileIndex second = a->GetAirport(1).tile;
		bool busy = false;
		for (const Aircraft *v : Aircraft::Iterate()) busy |= v->IsNormalAircraft() && v->targetairport == a->index && v->airport_index == 0 && v->state != FLYING;
		Backup<CompanyID> cur_company(_current_company, a->owner);
		const CommandCost ret = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
		cur_company.Restore();
		if (ret.Succeeded()) {
			test.removed = true;
			test.Expect(!busy, "took the first airport away while the others were in use");
			test.Expect(a->GetAirportCount() == 2 && a->airport.tile == second && !IsTileType(tile, TileType::Station), "the second airport is the first one now");
			bool good = true;
			for (const Aircraft *v : Aircraft::Iterate()) good &= !v->IsNormalAircraft() || v->targetairport != a->index || v->airport_index < 2;
			test.Expect(good, "all aircraft know their airport");
		} else {
			test.refusals++;
			if (!busy && test.refusals == 1) test.Log("INFO refused without aircraft on it");
		}
	}
	if (--test.ticks_left > 0) return;

	auto count = [&](const std::map<TileIndex, std::set<VehicleID>> &used, const Station *st, uint i) {
		auto it = used.find(st->GetAirport(i).tile);
		return it == used.end() ? size_t{0} : it->second.size();
	};
	if (test.loaded) {
		for (const Station *st : {a, b}) {
			for (uint i = 0; i < st->GetAirportCount(); i++) test.Expect(count(test.used, st, i) > 0, fmt::format("airport {} of station {} served {} aircraft after loading", i, st->index, count(test.used, st, i)));
		}
	} else {
		test.Expect(test.removed, fmt::format("the first airport could be taken away, refused {} times before", test.refusals));
		test.Expect(count(test.used, a, 0) > 0 && count(test.used, a, 1) > 0 && test.used.size() >= 4, fmt::format("aircraft used {} airports, {} and {} on two of the first station", test.used.size(), count(test.used, a, 0), count(test.used, a, 1)));
		test.Expect(count(test.used_after, a, 0) > 0, fmt::format("{} aircraft used the airport that is left", count(test.used_after, a, 0)));
		test.Expect(count(test.used, b, 0) > 0 && count(test.used, b, 1) > 0, "both airports of the other station were used");
	}
	test.Expect(!test.jet_on_short, "jets took the long runway where there is one");
	for (const Aircraft *v : Aircraft::Iterate()) {
		if (v->IsNormalAircraft()) test.Log(fmt::format("INFO aircraft {} (engine {}): airport {}/{}, state {}, pos {}, order {} to {}, stopped {}, breakdown {}, blocks {:x}", v->index, v->engine_type, v->targetairport, v->airport_index, v->state, v->pos, to_underlying(v->current_order.GetType()), v->current_order.GetDestination().base(), v->vehstatus.Test(VehState::Stopped), v->breakdown_ctr, Station::Get(v->targetairport)->GetAirport(v->airport_index).blocks.base()));
	}
	size_t alive = 0;
	for (const Aircraft *v : Aircraft::Iterate()) alive += v->IsNormalAircraft() && !v->vehstatus.Test(VehState::Crashed) && !test.jets.contains(v->index);
	test.Expect(alive == test.aircraft - test.jets.size(), fmt::format("{} of {} aircraft are fine, apart from the jets that may crash on short runways", alive, test.aircraft - test.jets.size()));
	test.Expect(CountTilesOutsideStationSpread() == 0 && InfrastructureMatchesRecount(), "station areas and infrastructure match a recount");
	MakeTileScreenshot(a->airport.tile, 900, 600, "ug_airports_after");
	const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
	test.Expect(saved, "saved the game as ug_test.sav");
	test.Log(fmt::format("RESULT {}: airports test", test.ok ? "PASS" : "FAIL"));
	_airport_test.reset();
	_exit_game = true;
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
	bool route = argv.size() > 1 && (argv[1] == "route" || argv[1] == "midramp");
	size_t ticks_arg = (verify || route || (argv.size() > 1 && (argv[1] == "demolish" || argv[1] == "deep" || argv[1] == "levels" || argv[1] == "slopes" || argv[1] == "road" || argv[1] == "bridge" || argv[1] == "stress" || argv[1] == "ai" || argv[1] == "gameplay" || argv[1] == "toll" || argv[1] == "transfer" || argv[1] == "mine" || argv[1] == "autotunnel" || argv[1] == "sharedtracks" || argv[1] == "platforms" || argv[1] == "orders" || argv[1] == "parts" || argv[1] == "tunnelsignals" || argv[1] == "signalrules" || argv[1] == "viaduct" || argv[1] == "curvebridge" || argv[1] == "autoroute" || argv[1] == "townstops" || argv[1] == "airports" || argv[1] == "airportsload" || argv[1] == "rival" || argv[1] == "rivals" || argv[1] == "copypaste" || argv[1] == "features"))) ? 2 : 1;
	if (argv.size() > ticks_arg) {
		auto value = ParseInteger<uint>(argv[ticks_arg]);
		if (value.has_value()) ticks = *value;
	}

	auto file = FileHandle::Open(_personal_dir + "underground_test.txt", "w");
	auto log = [&file](const std::string &message) {
		IConsolePrint(CC_DEFAULT, message);
		if (file.has_value()) {
			fmt::print(*file, "{}\n", message);
			fflush(*file);
		}
	};
	auto check = [&log](std::string_view what, const CommandCost &cost) {
		if (cost.Succeeded()) {
			log(fmt::format("OK   {} (cost {})", what, cost.GetCost()));
		} else {
			log(fmt::format("FAIL {} ({})", what, cost.GetErrorMessage() == INVALID_STRING_ID ? std::string("no message") : GetString(cost.GetErrorMessage())));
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

		/* Prefer a place where the underground station lies below a town, to see it collect passengers. */
		TileIndex ramp = INVALID_TILE;
		std::vector<const Town *> towns;
		for (const Town *t : Town::Iterate()) towns.push_back(t);
		std::sort(towns.begin(), towns.end(), [](const Town *a, const Town *b) { return a->cache.population > b->cache.population; });
		int best_houses = 0;
		for (const Town *t : towns) {
			for (TileIndex tile : SpiralTileSequence(t->xy, 25)) {
				if (!CanBuildRouteAt(tile, rt)) continue;
				DiagDirection d = GetInclinedSlopeDirection(GetTileSlope(tile));
				TileIndex u2 = TileAddByDiagDir(TileAddByDiagDir(_build_tunnel_endtile, d), d);
				TileIndex u4 = TileAddByDiagDir(TileAddByDiagDir(u2, d), d);
				int houses = CountHousesAround(TileArea(u2, u4), CA_TRAIN);
				if (houses > best_houses) {
					best_houses = houses;
					ramp = tile;
				}
			}
			if (best_houses >= 4) break;
		}
		if (ramp != INVALID_TILE) {
			log(fmt::format("INFO route placed near a town: {} houses above the underground station's catchment", best_houses));
		} else {
			for (TileIndex tile : Map::Iterate()) {
				if (CanBuildRouteAt(tile, rt)) {
					ramp = tile;
					break;
				}
			}
			log("INFO no place below a town, passengers will not be checked");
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

		check(fmt::format("build ramp at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt, DiagDirection::Invalid));
		TileIndex exit = GetOtherTunnelEnd(ramp);

		/* Surface side. */
		TileIndex s1 = TileAddByDiagDir(ramp, back);
		TileIndex s2 = TileAddByDiagDir(s1, back);
		TileIndex s4 = TileAddByDiagDir(TileAddByDiagDir(s2, back), back);
		check("build surface rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, s1, rt, track, false));
		check("build surface station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, TileArea(s2, s4).tile, rt, axis, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false));

		/* Underground side; building it must not change the rating of the town above. */
		Town *rating_town = best_houses > 0 ? CalcClosestTownFromTile(exit) : nullptr;
		const int rating_before = rating_town != nullptr ? rating_town->ratings[company] : 0;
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

		if (rating_town != nullptr) {
			const int rating_after = rating_town->ratings[company];
			log(fmt::format("{} building under the town left its rating alone ({} before, {} after)", rating_after == rating_before ? "OK  " : "FAIL", rating_before, rating_after));
			const std::vector<StationID> near = GetStationsNearTown(rating_town);
			const bool counted = std::ranges::find(near, GetStationIndex(u2)) != near.end();
			log(fmt::format("{} the town counts the underground station for its rating and growth ({} stations near it)", counted ? "OK  " : "FAIL", near.size()));
		}

		/* A train running between both stations, with passenger wagons when there are houses above. */
		CargoType passengers = INVALID_CARGO;
		if (best_houses > 0) {
			EngineID wagon = FindPassengerWagon(company, rt);
			if (wagon != EngineID::Invalid()) {
				for (int i = 0; i < 2; i++) {
					auto [wagon_cost, wagon_id, wcap, wmail, wcaps] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, wagon, true, INVALID_CARGO, ClientID::Invalid);
					check("build passenger wagon", wagon_cost);
				}
				passengers = Engine::Get(wagon)->GetDefaultCargoType();
			} else {
				log("INFO no passenger wagon available");
			}
		}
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
		log(fmt::format("{} minimap of the underground", MakeLayerMinimapScreenshot(GetTileLayer(exit), "ug_minimap_underground") ? "OK  " : "FAIL"));
		log(fmt::format("{} minimap of the surface", MakeLayerMinimapScreenshot(MAP_LAYER_SURFACE, "ug_minimap_surface") ? "OK  " : "FAIL"));

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->station_a = surface_station;
		_test->station_b = underground_station;
		_test->passengers = passengers;
		_test->save_when_done = true;
		_test->stop_mid_ramp = argv[1] == "midramp";
		_test->company = company;
		if (IsValidCargoType(passengers)) {
			const Company *c = Company::Get(company);
			uint delivered = c->cur_economy.delivered_cargo[passengers];
			for (const CompanyEconomyEntry &e : c->old_economy) delivered += e.delivered_cargo[passengers];
			_test->delivered_before = delivered;
			const Train *front = Train::Get(vehicle);
			uint capacity = 0;
			for (const Train *u = front; u != nullptr; u = u->Next()) if (u->cargo_type == passengers) capacity += u->cargo_cap;
			_test->Log(fmt::format("INFO train has {} vehicles and room for {} passengers", CountVehiclesInChain(front), capacity));
		}
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train run between both stations for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "demolish") {
		/* Build ramps and take them down again from either end. */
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
		const Company *c = Company::Get(company);
		uint infra_before = c->infrastructure.rail[rt];
		bool ok = true;

		TileIndex ramp = FindRampLocation(rt, 3);
		if (ramp == INVALID_TILE) {
			log("FAIL no place found for a ramp");
			cur_company.Restore();
			return true;
		}
		/* The level right below the exit: too close to the ramp while it is there. */
		Command<Commands::BuildLayerTunnel>::Do({}, ramp, rt, DiagDirection::Invalid);
		TileIndex below = TileOnLayer(_build_tunnel_endtile, GetTileLayer(_build_tunnel_endtile) + 1);

		for (int round = 0; round < 2; round++) {
			bool from_below = round == 1;
			ok &= check(fmt::format("build ramp at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt, DiagDirection::Invalid));
			UpdateSignalsInBuffer();
			TileIndex exit = GetOtherTunnelEnd(ramp);
			log(fmt::format("INFO rail infrastructure with the ramp: {} (before: {})", c->infrastructure.rail[rt], infra_before));

			/* The level right below the exit must stay rock while the ramp is there. */
			CommandCost cost = Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, below);
			UpdateSignalsInBuffer();
			log(fmt::format("{} digging right below the ramp exit is refused", cost.Failed() ? "OK  " : "FAIL"));
			ok &= cost.Failed();

			TileIndex target = from_below ? exit : ramp;
			ok &= check(fmt::format("demolish the ramp from the {}", from_below ? "underground end" : "surface end"), Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, target));
			UpdateSignalsInBuffer();
			bool gone = !IsTileType(ramp, TileType::TunnelBridge) && IsTileType(exit, TileType::Rock) && IsRockExcavated(exit);
			log(fmt::format("{} both ends are gone (surface tile is {}, underground end is {})", gone ? "OK  " : "FAIL", IsTileType(ramp, TileType::TunnelBridge) ? "still a tunnel" : "free", IsTileType(exit, TileType::Rock) ? (IsRockExcavated(exit) ? "excavated rock" : "solid rock") : "something else"));
			ok &= gone;
			bool infra_ok = c->infrastructure.rail[rt] == infra_before;
			log(fmt::format("{} rail infrastructure back to {} (now {})", infra_ok ? "OK  " : "FAIL", infra_before, c->infrastructure.rail[rt]));
			ok &= infra_ok;

			/* The freed tiles can be used again. */
			ok &= check("build rail where the ramp ended", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, exit, rt, DiagDirToDiagTrack(GetInclinedSlopeDirection(GetTileSlope(ramp))), false));
			UpdateSignalsInBuffer();
			ok &= check("remove that rail again", Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, exit));
			UpdateSignalsInBuffer();
			ok &= check("dig below the old exit now that it is free", Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, below));
			/* Leave it as it was: excavated rock below the exit is free, but keep the next round identical. */
			UpdateSignalsInBuffer();
			UpdateSignalsInBuffer();
		}

		/* A ramp with a train inside cannot be removed. */
		ok &= check("build ramp for the busy test", Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt, DiagDirection::Invalid));
		UpdateSignalsInBuffer();
		TileIndex exit = GetOtherTunnelEnd(ramp);
		DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(ramp));
		TileIndex depot = TileAddByDiagDir(exit, dir);
		ok &= check("build depot behind the exit", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, rt, ReverseDiagDir(dir)));
		UpdateSignalsInBuffer();
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		UpdateSignalsInBuffer();
		ok &= check("build train", build_cost);
		ok &= check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		UpdateSignalsInBuffer();
		cur_company.Restore();

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = 0;
		_test->demolish_ramp = ramp;
		_test->demolish_company = company;
		_test->demolish_ok = ok;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchDemolishTest(); });
		_test->Log("INFO waiting for the train to enter the ramp");
		return true;
	}

	if (argv.size() > 1 && argv[1] == "ai") {
		/* The example AI builds a metro through the script API; check what it built and that its train runs. */
		log(fmt::format("INFO example AI {}", AI::FindInfo("MetroDemo", -1, false) != nullptr ? "found" : "NOT found"));
		IConsoleCmdExec("start_ai MetroDemo");
		_ai_test = std::make_unique<AiTestState>();
		_ai_test->file = std::move(file);
		_ai_test->ticks_left = ticks;
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchAiTest(); });
		_ai_test->Log(fmt::format("INFO started the example AI, watching for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "rival") {
		/* The rival AI plays by itself for some years: buses between the common stops of towns, and metros below them. */
		log(fmt::format("INFO rival AI {}", AI::FindInfo("MetroRival", -1, false) != nullptr ? "found" : "NOT found"));
		IConsoleCmdExec(fmt::format("start_ai MetroRival personality=7,difficulty={}", argv.size() > 3 ? argv[3] : "2"));
		_ai_test = std::make_unique<AiTestState>();
		_ai_test->file = std::move(file);
		_ai_test->ticks_left = ticks;
		_ai_test->long_run = ticks >= 100000 && !(argv.size() > 3 && argv[3] == "1");
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchRivalTest(); });
		return true;
	}

	if (argv.size() > 1 && argv[1] == "rivals") {
		/* All the characters of the rival AI at once, or only one. */
		const uint only = argv.size() > 3 ? ParseInteger<uint>(argv[3]).value_or(0) : 0;
		if (argv.size() > 4) _gameplay_options.rival_road_vehicles = ParseInteger<uint16_t>(argv[4]).value_or(0);
		const uint copies = argv.size() > 5 ? ParseInteger<uint>(argv[5]).value_or(1) : 1;
		for (uint n = 0; n < 10 * copies; n++) {
			const uint i = n % 10 + 1;
			if ((only != 0 && only != i) || Company::GetNumItems() == MAX_COMPANIES) continue;
			if (StringID error = StartRival(i, 2); error != STR_NULL) log(fmt::format("FAIL character {}: {}", i, GetString(error)));
		}
		_ai_test = std::make_unique<AiTestState>();
		_ai_test->file = std::move(file);
		_ai_test->ticks_left = ticks;
		_ai_test->long_run = ticks >= 100000;
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchRivalsTest(); });
		return true;
	}

	if (argv.size() > 1 && argv[1] == "transfer") {
		/* Combined surface and underground station: a walkway joins them and waiting passengers walk over. */
		Company *comp_a = DoStartupNewCompany(false);
		Company *comp_b = DoStartupNewCompany(false);
		if (comp_a == nullptr || comp_b == nullptr) {
			log("FAIL no companies to build with");
			return true;
		}
		const CompanyID a = comp_a->index;
		const CompanyID b = comp_b->index;
		comp_a->money = INT64_MAX / 4;
		comp_b->money = INT64_MAX / 4;
		_settings_game.linkgraph.distribution_pax = DistributionType::Manual;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		auto as = [&](CompanyID c, auto &&f) {
			Backup<CompanyID> cur_company(_current_company, c);
			CommandCost r = f();
			cur_company.Restore();
			UpdateSignalsInBuffer();
			return r;
		};

		/* Flat, clear ground for a station at rows 0 and 8, and ground high enough for underground stations at columns 0 to 22. */
		TileIndex base = INVALID_TILE;
		int base_z = 0;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 30) continue;
			auto [slope0, z0] = GetTileSlopeZ(tile);
			if (slope0 != SLOPE_FLAT || z0 < 3) continue;
			bool good = true;
			for (int x = 0; x < 3 && good; x++) {
				for (int y : {0, 4, 8}) {
					TileIndex t = TileAddXY(tile, x, y);
					auto [s2, z2] = GetTileSlopeZ(t);
					good &= s2 == SLOPE_FLAT && z2 == z0 && IsTileType(t, TileType::Clear);
				}
			}
			for (int x = 0; x < 23 && good; x++) good &= GetTileZ(TileAddXY(tile, x, 0)) >= z0 && !IsTileType(TileAddXY(tile, x, 0), TileType::Water);
			for (int x = 0; x < 3 && good; x++) good &= !IsTileType(TileAddXY(tile, x, 8), TileType::Water);
			if (good) { base = tile; base_z = z0; break; }
		}
		if (base == INVALID_TILE) {
			log("FAIL no place for the transfer test");
			return true;
		}
		const int level = base_z - 2;
		const uint layer = GetLevelLayer(level);
		auto at = [&](int x, int y) { return TileAddXY(base, x, y); };
		auto below = [&](int x, int y) { return TileOnLayer(at(x, y), layer); };
		auto station = [&](CompanyID c, TileIndex t) {
			return as(c, [&] { return Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, t, RAILTYPE_RAIL, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false); });
		};
		log(fmt::format("INFO surface at level {}, underground stations at level {}", base_z, level));

		expect(station(a, at(0, 0)).Succeeded(), "surface station");
		Station *top = Station::GetByTile(at(0, 0));
		expect(top->transfer_station == StationID::Invalid(), "a station alone has no walkway");
		expect(station(a, below(0, 0)).Succeeded(), fmt::format("underground station right below, on level {}", level));
		Station *deep = Station::GetByTile(below(0, 0));
		expect(top != deep, "they are two stations");
		expect(top->transfer_station == deep->index && deep->transfer_station == top->index, "built right below, they join by themselves with a walkway");

		/* Passengers waiting at the surface walk down when a train loads underground. */
		CargoType pax = INVALID_CARGO;
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) { pax = cs->Index(); break; }
		}
		[[maybe_unused]] const bool can = CargoPacket::CanAllocateItem();
		top->goods[pax].GetOrCreateData().cargo.Append(CargoPacket::Create(top->index, 100, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
		const uint walked = WalkTransferCargo(deep, pax, 30, deep->owner);
		const uint left_top = top->goods[pax].AvailableCount();
		const uint now_deep = deep->goods[pax].HasData() ? deep->goods[pax].GetData().cargo.TotalCount() : 0;
		expect(walked == 30 && left_top == 70 && now_deep == 30, fmt::format("30 of 100 passengers walk down ({} walked, {} left above, {} waiting below)", walked, left_top, now_deep));
		const uint walked_back = WalkTransferCargo(top, pax, 1000, top->owner);
		expect(walked_back == 30 && top->goods[pax].AvailableCount() == 100, fmt::format("and walk back up: {} walked, {} waiting above", walked_back, top->goods[pax].AvailableCount()));
		_settings_game.linkgraph.distribution_pax = DistributionType::Asymmetric;
		expect(WalkTransferCargo(deep, pax, 30, deep->owner) == 0, "with automatic cargo distribution nobody walks");
		_settings_game.linkgraph.distribution_pax = DistributionType::Manual;

		/* Taking the walkway away, joining again. */
		expect(as(b, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, top->index, false); }).Failed(), "another company can't take the walkway away");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, top->index, false); }).Succeeded(), "take the walkway away");
		expect(top->transfer_station == StationID::Invalid() && deep->transfer_station == StationID::Invalid(), "both stations lost the walkway");
		expect(WalkTransferCargo(deep, pax, 30, deep->owner) == 0, "without a walkway nobody walks");
		AutoJoinTransferStation(top);
		AutoJoinTransferStation(deep);
		expect(top->transfer_station == StationID::Invalid(), "a walkway taken away is not built again by itself");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, top->index, false); }).Failed(), "can't take away a walkway that isn't there");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, deep->index, true); }).Succeeded(), "join them again with the button");
		expect(top->transfer_station == deep->index && deep->transfer_station == top->index, "joined again");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do({}, top->index, true); }).Failed(), "can't build a second walkway");

		/* Too far, and stations of another company. */
		expect(station(a, below(20, 0)).Succeeded(), "underground station 20 tiles away");
		Station *far = Station::GetByTile(below(20, 0));
		expect(far->transfer_station == StationID::Invalid(), "a station far away is not joined");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do({}, far->index, true); }).Failed(), "no walkway to a station far away");
		expect(station(a, at(0, 8)).Succeeded(), "another surface station of the first company");
		expect(station(b, below(0, 8)).Succeeded(), "underground station of another company right below");
		Station *mine = Station::GetByTile(at(0, 8));
		Station *theirs = Station::GetByTile(below(0, 8));
		expect(mine->transfer_station == StationID::Invalid() && theirs->transfer_station == StationID::Invalid(), "stations of different companies are not joined");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do({}, mine->index, true); }).Failed(), "no walkway to a station of another company");
		expect(station(a, at(0, 4)).Succeeded(), "a surface station between the two");
		Station *between = Station::GetByTile(at(0, 4));
		expect(between->transfer_station == StationID::Invalid() && mine->transfer_station == StationID::Invalid(), "stations on the same level are not joined by themselves");
		expect(as(a, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, mine->index, true); }).Succeeded() && mine->transfer_station == between->index, "the button joins two stations on the same level");

		/* Automatic cargo distribution: cargo the distribution sends to the other station walks over once a day. */
		_settings_game.linkgraph.distribution_pax = DistributionType::Asymmetric;
		IncreaseStats(mine, pax, between->index, 1, 0, 1, EdgeUpdateMode::Increase);
		[[maybe_unused]] const bool can2 = CargoPacket::CanAllocateItem();
		mine->goods[pax].GetOrCreateData().cargo.Append(CargoPacket::Create(mine->index, 40, Source{Source::Invalid, SourceType::Industry}), between->index);
		[[maybe_unused]] const bool can3 = CargoPacket::CanAllocateItem();
		mine->goods[pax].GetOrCreateData().cargo.Append(CargoPacket::Create(mine->index, 25, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
		WalkwayDailyLoop();
		const uint auto_left = mine->goods[pax].GetData().cargo.TotalCount();
		const uint auto_over = between->goods[pax].HasData() ? between->goods[pax].GetData().cargo.TotalCount() : 0;
		expect(auto_left == 25 && auto_over == 40, fmt::format("automatic distribution: the 40 sent to the other station walk over, the 25 going anywhere stay ({} stay, {} walked)", auto_left, auto_over));
		expect(mine->goods[pax].link_graph != LinkGraphID::Invalid() && mine->goods[pax].link_graph == between->goods[pax].link_graph, "the link graph knows the walkway");
		[[maybe_unused]] const bool can4 = CargoPacket::CanAllocateItem();
		mine->goods[pax].GetOrCreateData().cargo.Append(CargoPacket::Create(mine->index, 900, Source{Source::Invalid, SourceType::Industry}), between->index);
		WalkwayDailyLoop();
		expect(mine->goods[pax].GetData().cargo.TotalCount() == 25 && between->goods[pax].GetData().cargo.TotalCount() == 940, "on a busy day 900 walk over");
		mine->goods[pax].GetOrCreateData().cargo.Truncate();
		between->goods[pax].GetOrCreateData().cargo.Truncate();
		_settings_game.linkgraph.distribution_pax = DistributionType::Manual;

		/* A walkway goes when one of its stations goes. */
		const StationID deep_id = deep->index;
		const TileIndex deep_tile = below(0, 0);
		as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, deep_tile); });
		as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, TileAddXY(deep_tile, 1, 0)); });
		as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, TileAddXY(deep_tile, 2, 0)); });
		expect(!IsTileType(deep_tile, TileType::Station), "underground station demolished");
		/* The station itself goes a while later; until then it keeps the walkway but has no tiles. */
		if (Station::IsValidID(deep_id)) delete Station::Get(deep_id);
		expect(top->transfer_station == StationID::Invalid(), "when a station is gone, the other loses the walkway");
		expect(station(a, below(0, 0)).Succeeded(), "build the underground station again");
		Station *again = Station::GetByTile(below(0, 0));
		expect(top->transfer_station == again->index, "the new station joins the surface station by itself");

		top->goods[pax].GetOrCreateData().cargo.Truncate();
		expect(as(a, [&] { return Command<Commands::BuildStationEscalators>::Do(DoCommandFlag::Execute, again->index); }).Succeeded() && again->escalators, "escalators in the underground station");
		const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		expect(saved, "saved the game as ug_test.sav");
		log(fmt::format("RESULT {}: transfer test", ok ? "PASS" : "FAIL"));
		return true;
	}

	if (argv.size() > 1 && (argv[1] == "airports" || argv[1] == "airportsload")) {
		/* Stations with several airports. */
		auto test = std::make_unique<AirportTestState>();
		test->file = std::move(file);
		test->ticks_left = ticks;
		test->loaded = argv[1] == "airportsload";
		_settings_game.vehicle.plane_crashes = 0;
		_cheats.no_jetcrash.value = false;
		auto start = [&] {
			for (const Aircraft *v : Aircraft::Iterate()) {
				if (!v->IsNormalAircraft()) continue;
				test->aircraft++;
				if ((AircraftVehInfo(v->engine_type)->subtype & AIR_FAST) != 0) test->jets.insert(v->index);
			}
			_airport_test = std::move(test);
			_airport_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchAirportTest(); });
			return true;
		};
		if (test->loaded) {
			for (const Station *st : Station::Iterate()) {
				if (st->GetAirportCount() < 2) continue;
				(test->a == StationID::Invalid() ? test->a : test->b) = st->index;
			}
			test->Expect(test->b != StationID::Invalid(), "the stations kept their airports");
			if (test->b == StationID::Invalid()) return true;
			return start();
		}

		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			test->Log("FAIL no company to build with");
			return true;
		}
		const CompanyID c = comp->index;
		comp->money = INT64_MAX / 4;
		_settings_game.station.never_expire_airports = true;
		for (uint8_t type : {AT_SMALL, AT_LARGE, AT_HELIPORT}) const_cast<AirportSpec *>(AirportSpec::Get(type))->min_year = CalendarTime::MIN_YEAR;
		EngineID plane = EngineID::Invalid(), jet = EngineID::Invalid(), heli = EngineID::Invalid();
		for (Engine *e : Engine::IterateType(VehicleType::Aircraft)) {
			if (!e->info.climates.Test(_settings_game.game_creation.landscape)) continue;
			const uint8_t subtype = e->VehInfo<AircraftVehicleInfo>().subtype;
			EngineID &id = (subtype & AIR_CTOL) == 0 ? heli : (subtype & AIR_FAST) != 0 ? jet : plane;
			if (id != EngineID::Invalid()) continue;
			id = e->index;
			e->company_avail.Set(c);
		}
		Backup<CompanyID> cur_company(_current_company, c);
		auto why = [](const CommandCost &r) { return r.Succeeded() ? std::string("ok") : r.GetErrorMessage() == INVALID_STRING_ID ? std::string("no message") : GetString(r.GetErrorMessage()); };
		auto flat = [](TileIndex tile, uint w, uint h) {
			if (TileX(tile) + w + 3 >= Map::SizeX() || TileY(tile) + h + 3 >= Map::SizeY()) return false;
			for (TileIndex t : TileArea(tile, w, h)) {
				if ((!IsTileType(t, TileType::Clear) && !IsTileType(t, TileType::Trees)) || GetTileSlope(t) != SLOPE_FLAT || TileHeight(t) != TileHeight(tile) || TileHeight(t) == 0) return false;
			}
			return true;
		};
		TileIndex ta = INVALID_TILE, tb = INVALID_TILE;
		for (uint i = 0; i < Map::Size(); i++) {
			const TileIndex tile{i};
			if (TileX(tile) < 3 || TileY(tile) < 3) continue;
			if (ta == INVALID_TILE) {
				if (flat(tile, 12, 4)) ta = tile;
			} else if (DistanceManhattan(ta, tile) > 60 && DistanceManhattan(ta, tile) < 160 && flat(tile, 10, 6)) {
				tb = tile;
				break;
			}
		}
		if (ta == INVALID_TILE || tb == INVALID_TILE) {
			test->Log("FAIL no room for the airports");
			return true;
		}
		auto build = [&](TileIndex tile, uint8_t type, StationID join) { return Command<Commands::BuildAirport>::Do(DoCommandFlag::Execute, tile, type, 0, join, false); };
		CommandCost r = build(ta, AT_SMALL, StationID::Invalid());
		test->Expect(r.Succeeded(), fmt::format("first airport ({})", why(r)));
		if (!test->ok) return true;
		Station *a = Station::GetByTile(ta);
		test->a = a->index;
		const Money upkeep = AirportMaintenanceCost(c);
		r = build(ta + TileDiffXY(4, 0), AT_SMALL, StationID::Invalid());
		test->Expect(r.Succeeded() && a->GetAirportCount() == 2 && GetStationIndex(ta + TileDiffXY(4, 0)) == a->index, fmt::format("second airport next to it joins the station ({})", why(r)));
		test->Expect(AirportMaintenanceCost(c) == 2 * upkeep, "both cost upkeep");
		r = build(ta + TileDiffXY(9, 1), AT_HELIPORT, a->index);
		test->Expect(r.Succeeded() && a->GetAirportCount() == 3, fmt::format("a heliport of the same station ({})", why(r)));
		r = build(ta + TileDiffXY(11, 1), AT_SMALL, a->index);
		test->Expect(r.Failed(), fmt::format("not beyond the largest size of a station ({})", why(r)));
		r = build(tb, AT_SMALL, StationID::Invalid());
		test->Expect(r.Succeeded(), fmt::format("airport of the other station ({})", why(r)));
		r = build(tb + TileDiffXY(4, 0), AT_LARGE, StationID::Invalid());
		test->Expect(r.Succeeded(), fmt::format("a big one next to it ({})", why(r)));
		if (!test->ok) return true;
		Station *b = Station::GetByTile(tb);
		test->b = b->index;
		test->Expect(b->GetAirportCount() == 2 && comp->infrastructure.airport == 5, fmt::format("{} airports in the other station, {} of the company", b->GetAirportCount(), comp->infrastructure.airport));

		r = Command<Commands::OpenCloseAirport>::Do(DoCommandFlag::Execute, a->index);
		bool closed = r.Succeeded();
		for (uint i = 0; i < 3; i++) closed &= a->GetAirport(i).blocks.Test(AirportBlock::AirportClosed);
		Command<Commands::OpenCloseAirport>::Do(DoCommandFlag::Execute, a->index);
		for (uint i = 0; i < 3; i++) closed &= !a->GetAirport(i).blocks.Test(AirportBlock::AirportClosed);
		test->Expect(closed, "all close and open together");

		auto buy = [&](EngineID engine, TileIndex hangar, bool from_b) {
			auto [cost, id, r1, r2, r3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, hangar, engine, true, INVALID_CARGO, ClientID::Invalid);
			if (cost.Failed()) {
				test->Expect(false, fmt::format("aircraft {} ({})", engine, why(cost)));
				return;
			}
			const Aircraft *v = Aircraft::Get(id);
			const Station *st = Station::GetByTile(hangar);
			test->Expect(st->GetAirport(v->airport_index).Contains(v->tile), fmt::format("aircraft {} starts in airport {} of station {}", id, v->airport_index, st->index));
			for (uint n = 0; n < 2; n++) {
				Order order;
				order.MakeGoToStation(((n == 0) != from_b) ? test->a : test->b);
				order.SetStopLocation(OrderStopLocation::FarEnd);
				test->Expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, id, n, order).Succeeded(), "order");
			}
			Order order;
			order.MakeGoToDepot(from_b ? test->a : test->b, OrderDepotTypeFlag::PartOfOrders, OrderNonStopFlags{});
			test->Expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, id, 2, order).Succeeded(), "order to a hangar");
			Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, id, false);
		};
		for (uint i = 0; i < 6; i++) buy(plane, a->GetAirport(i % 2).GetHangarTile(0), false);
		for (uint i = 0; i < 3; i++) buy(jet, b->GetAirport(1).GetHangarTile(0), true);
		for (uint i = 0; i < 4; i++) buy(heli, a->GetAirport(i % 2).GetHangarTile(0), false);
		cur_company.Restore();
		test->Expect(MakeTileScreenshot(ta + TileDiffXY(5, 1), 900, 600, "ug_airports_a") && MakeTileScreenshot(tb + TileDiffXY(5, 3), 900, 600, "ug_airports_b"), "screenshots");
		return start();
	}

	if (argv.size() > 1 && argv[1] == "engines") {
		/* How many vehicles there are to buy of each type, and whether any NewGRF failed. */
		log(fmt::format("INFO {} sets known, {} chosen for new games", _all_grfs.size(), _grfconfig_newgame.size()));
		/* The options each set has when the player adds it in the NewGRF window. */
		for (const auto &known : _all_grfs) {
			GRFConfig c(*known);
			c.SetParameterDefaults();
			std::string params;
			for (uint32_t p : c.param) params += fmt::format("{} ", p);
			log(fmt::format("DEFAULTS {}|{}|{} = {}", FormatArrayAsHex(c.ident.grfid), FormatArrayAsHex(c.ident.md5sum), c.filename, params));
		}
		for (const auto &c : _grfconfig) {
			log(fmt::format("GRF {} status {} errors {}", c->GetName(), to_underlying(c->status), c->errors.size()));
			for (const GRFError &e : c->errors) log(fmt::format("GRFERROR {}", StrMakeValid(GetString(e.severity, GetString(e.message != STR_NULL ? e.message : STR_JUST_RAW_STRING, e.custom_message, c->filename, e.data, e.param_value[0], e.param_value[1])))));
		}
		for (VehicleType type : {VehicleType::Train, VehicleType::Road, VehicleType::Ship, VehicleType::Aircraft}) {
			uint total = 0, now = 0, original = 0;
			for (const Engine *e : Engine::IterateType(type)) {
				if (!e->IsEnabled()) continue;
				total++;
				if (e->company_avail.Any()) now++;
				if (e->GetGRF() == nullptr) original++;
			}
			log(fmt::format("ENGINES type {}: {} in total, {} available now, {} original", to_underlying(type), total, now, original));
		}
		for (uint i = RAILTYPE_BEGIN; i != RAILTYPE_END; i++) {
			const RailType rt = static_cast<RailType>(i);
			if (GetRailTypeInfo(rt)->label.Empty()) continue;
			uint locos = 0, wagons = 0;
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (!e->IsEnabled() || !e->company_avail.Any()) continue;
				if (!IsCompatibleRail(e->VehInfo<RailVehicleInfo>().railtypes, rt)) continue;
				(e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon ? wagons : locos)++;
			}
			log(fmt::format("RAIL {} {}: {} locos, {} wagons", to_underlying(rt), GetString(GetRailTypeInfo(rt)->strings.name), locos, wagons));
		}
		log("RESULT PASS: engines");
		return true;
	}

	if (argv.size() > 2 && argv[1] == "getcontent") {
		/* Download content by its ids with the game's own downloader. */
		static std::vector<ContentID> ids;
		static std::chrono::steady_clock::time_point started;
		static uint stage;
		static std::optional<FileHandle> out;
		ids.clear();
		for (size_t i = 2; i < argv.size(); i++) ids.push_back(static_cast<ContentID>(ParseInteger<uint>(argv[i]).value_or(0)));
		started = std::chrono::steady_clock::now();
		stage = 0;
		out = std::move(file);
		_network_content_client.RequestContentList(std::span<const ContentID>(ids));
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) {
			std::this_thread::sleep_for(std::chrono::milliseconds(5));
			auto elapsed = std::chrono::steady_clock::now() - started;
			if (stage == 0 && elapsed > std::chrono::seconds(6)) {
				stage = 1;
				for (ContentID id : ids) _network_content_client.Select(id);
				uint files;
				uint64_t bytes;
				_network_content_client.DownloadSelectedContent(files, bytes);
				fmt::print(*out, "INFO 1 downloading {} files, {} bytes\n", files, bytes);
				fflush(*out);
			}
			if (stage == 1 && elapsed > std::chrono::seconds(45)) {
				stage = 2;
				for (const ContentInfo &ci : _network_content_client.Info()) fmt::print(*out, "INFO 2 {} state {}\n", ci.name, to_underlying(ci.state));
				fmt::print(*out, "RESULT PASS: content\n");
				out.reset();
				_exit_game = true;
			}
		});
		return true;
	}

	if (argv.size() > 1 && argv[1] == "infrastate") {
		log(GetInfraState());
		log("RESULT PASS: state");
		return true;
	}

	if (argv.size() > 1 && argv[1] == "townstops") {
		/* Common stops of towns: two companies use one, extend it, and join it to an underground station. */
		Company *comp_a = DoStartupNewCompany(false);
		Company *comp_b = DoStartupNewCompany(false);
		if (comp_a == nullptr || comp_b == nullptr) {
			log("FAIL no companies to build with");
			return true;
		}
		const CompanyID a = comp_a->index;
		const CompanyID b = comp_b->index;
		comp_a->money = INT64_MAX / 4;
		comp_b->money = INT64_MAX / 4;
		_settings_game.linkgraph.distribution_pax = DistributionType::Manual;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
			return good;
		};
		auto as = [&](CompanyID c, auto &&f) {
			Backup<CompanyID> cur_company(_current_company, c);
			CommandCost r = f();
			cur_company.Restore();
			UpdateSignalsInBuffer();
			return r;
		};
		auto why = [](const CommandCost &c) { return c.Succeeded() ? std::string("ok") : c.GetErrorMessage() == INVALID_STRING_ID ? std::string("no message") : GetString(c.GetErrorMessage()); };
		auto refused = [&](const CommandCost &c, StringID reason, const std::string &what) { expect(c.Failed() && c.GetErrorMessage() == reason, fmt::format("{} ({})", what, why(c))); };

		/* What the new map has. */
		std::map<TownID, std::vector<Station *>> stops;
		std::vector<Station *> all;
		bool sound = true;
		for (Station *st : Station::Iterate()) {
			if (!st->town_stop) continue;
			stops[st->town->index].push_back(st);
			sound &= st->shared && st->owner == OWNER_NONE && IsDriveThroughStopTile(st->xy) && IsRoadOwner(st->xy, RoadTramType::Road, OWNER_TOWN);
			for (const Station *o : all) sound &= DistanceManhattan(o->xy, st->xy) >= TOWN_STOP_DISTANCE;
			all.push_back(st);
		}
		expect(stops.size() * 10 >= Town::GetNumItems() * 8, fmt::format("{} of {} towns start with a common stop", stops.size(), Town::GetNumItems()));
		const auto with_lorries = std::ranges::count_if(all, [](const Station *st) { return st->bus_stops != nullptr && st->truck_stops != nullptr; });
		expect(with_lorries * 10 >= static_cast<int>(all.size()) * 8, fmt::format("{} of {} common stops take buses and lorries", with_lorries, all.size()));
		expect(sound, "they have no owner, are common, stand on town roads and keep their distance");
		expect(GetWantedTownStops(500) == 1 && GetWantedTownStops(4500) == 3 && GetWantedTownStops(90000) == TOWN_STOP_MAX, "bigger towns want more stops");

		/* A town with a stop, a second place for one, a place to extend it, and room for a depot. */
		const RoadType rt = ROADTYPE_ROAD;
		Station *first = nullptr, *second = nullptr;
		TileIndex extension = INVALID_TILE;
		std::vector<std::pair<TileIndex, DiagDirection>> depots;
		for (auto &[id, list] : stops) {
			Town *t = Town::Get(id);
			Station *st = list.front();
			if (IsUndergroundTile(st->xy) || GetTileZ(st->xy) < 3 || st->truck_stops == nullptr) continue;
			extension = INVALID_TILE;
			for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
				for (TileIndex piece : {st->truck_stops->xy, st->bus_stops->xy}) {
					const TileIndex next = TileAddByDiagDir(piece, d);
					if (DiagDirToAxis(d) == GetDriveThroughStopAxis(piece) && CanTownStopBeBuilt(next)) extension = next;
				}
			}
			if (extension == INVALID_TILE) continue;
			depots.clear();
			TileIndex place2 = INVALID_TILE;
			for (TileIndex tile : SpiralTileSequence(t->xy, 21)) {
				if (place2 == INVALID_TILE && DistanceManhattan(tile, st->xy) >= 6 && CanTownStopBeBuilt(tile) && ClosestTownFromTile(tile, UINT_MAX) == t) place2 = tile;
				if (depots.size() >= 2 || !IsValidTile(tile) || (!IsTileType(tile, TileType::Clear) && !IsTileType(tile, TileType::Trees)) || GetTileSlope(tile) != SLOPE_FLAT) continue;
				for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
					const TileIndex next = TileAddByDiagDir(tile, d);
					if (next == extension || next == place2 || !IsNormalRoadTile(next) || GetTileSlope(next) != SLOPE_FLAT || !IsRoadOwner(next, RoadTramType::Road, OWNER_TOWN)) continue;
					if (TileHeight(next) != TileHeight(tile)) continue;
					depots.emplace_back(tile, d);
					break;
				}
			}
			if (place2 == INVALID_TILE || depots.size() < 2) continue;
			for (const auto &[tile, d] : depots) if (TileAddByDiagDir(tile, d) == place2) place2 = INVALID_TILE;
			if (place2 == INVALID_TILE) continue;
			first = st;
			second = list.size() > 1 ? list[1] : MakeTownStop(t, place2);
			break;
		}
		if (!expect(first != nullptr && second != nullptr, "a town to try it in")) {
			log("RESULT FAIL: townstops test");
			return true;
		}
		log(fmt::format("INFO town {} with {} people, stops {} and {}", GetString(STR_TOWN_NAME, first->town->index), first->town->cache.population, first->index.base(), second->index.base()));

		/* Extending and removing. */
		const TileIndex own = first->xy;
		const DiagDirection dir = AxisToDiagDir(GetRoadBits(extension, RoadTramType::Road) == ROAD_X ? Axis::X : Axis::Y);
		auto build = [&](CompanyID c, TileIndex t, StationID join, bool adjacent, DoCommandFlags flags) { return as(c, [&] { return Command<Commands::BuildRoadStop>::Do(flags, t, 1, 1, RoadStopType::Bus, true, dir, rt, ROADSTOP_CLASS_DFLT, 0, join, adjacent); }); };
		auto remove = [&](CompanyID c, TileIndex t) { return as(c, [&] { return Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute, t, 1, 1, RoadStopType::Bus, false); }); };
		refused(remove(a, own), STR_ERROR_TOWN_STOP_CAN_T_CLOSE, "nobody can close the stop");
		refused(as(a, [&] { return Command<Commands::RemoveRoadStop>::Do(DoCommandFlag::Execute, first->truck_stops->xy, 1, 1, RoadStopType::Truck, false); }), STR_ERROR_TOWN_STOP_CAN_T_CLOSE, "nor its lorry stop");
		expect(as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, own); }).Failed() && IsTileType(own, TileType::Station), "not with dynamite either");
		{
			/* The player sees these errors in a window with the face of the owner, but there is none. */
			AutoRestoreBackup local_company(_local_company, a);
			const Axis axis = GetDriveThroughStopAxis(own);
			const RoadBits bits = axis == Axis::X ? ROAD_X : ROAD_Y;
			auto faceless = [&](const CommandCost &c, const std::string &what) { expect(c.Failed() && c.GetErrorOwner() == CompanyID::Invalid(), fmt::format("{} is refused without a face ({})", what, why(c))); };
			faceless(as(a, [&] { return CheckTileOwnership(own); }), "using the tile");
			faceless(as(a, [&] { return CheckOwnership(first->owner); }), "using the station");
			faceless(as(a, [&] { return Command<Commands::BuildRoad>::Do({}, own, bits, rt, DisallowedRoadDirection::Southbound, TownID::Invalid()); }), "a one-way road");
			const std::string text = as(a, [&] { return CheckTileOwnership(own); }).GetEncodedMessage().GetDecodedString();
			expect(text.find(GetString(STR_TOWN_NAME, first->town->index)) != std::string::npos, fmt::format("the message names the town ({})", text));
			CommandCost shown = as(a, [&] { return CheckTileOwnership(own); });
			ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_BUILD_ROAD_HERE), 0, 0, shown);
			UpdateWindows();
			CloseWindowById(WindowClass::ErrorMessage, 0);
		}
		refused(build(a, own, StationID::Invalid(), false, {}), STR_ERROR_COMMON_STOP_ALREADY_HERE, "nor build over it");
		const uint infra = comp_a->infrastructure.station;
		CommandCost extend = build(a, extension, StationID::Invalid(), false, DoCommandFlag::Execute);
		expect(extend.Succeeded() && IsTileType(extension, TileType::Station) && GetStationIndex(extension) == first->index && first->owner == OWNER_NONE, fmt::format("company A extends it ({})", why(extend)));
		expect(comp_a->infrastructure.station == infra, "and has no upkeep for it");
		CommandCost gone = remove(b, extension);
		expect(gone.Succeeded() && IsNormalRoadTile(extension) && IsRoadOwner(extension, RoadTramType::Road, OWNER_TOWN), fmt::format("company B may take the new piece away while nobody else comes, and the road stays with the town ({})", why(gone)));
		expect(build(a, extension, StationID::Invalid(), false, DoCommandFlag::Execute).Succeeded(), "company A builds it again");
		{
			/* Company A keeps its piece for itself; those of the town are for everybody. */
			auto reserve = [&](CompanyID c, TileIndex t, bool on) { return as(c, [&] { return Command<Commands::SetRoadStopReserved>::Do(DoCommandFlag::Execute, first->index, t, 1, 1, on); }); };
			expect(reserve(a, extension, true).Succeeded() && !CanCompanyUseRoadStop(extension, b) && CanCompanyUseRoadStop(extension, a), "company A reserves the piece it built in the stop of the town");
			expect(remove(b, extension).Failed(), "company B can't take away what is reserved for company A");
			const TileIndex town_piece = first->bus_stops->xy == extension ? first->truck_stops->xy : first->bus_stops->xy;
			refused(reserve(a, town_piece, true), STR_ERROR_ROAD_STOP_NOT_YOURS, "nobody reserves a piece of the town");
			RoadStop *piece = RoadStop::GetByTile(town_piece, GetRoadStopType(town_piece));
			if (GetRoadStopType(town_piece) == GetRoadStopType(extension) || piece->next == nullptr) {
				piece->builder = a;
				refused(reserve(a, town_piece, true), STR_ERROR_TOWN_STOP_CAN_T_CLOSE, "one stop for everybody has to stay");
				piece->builder = INVALID_OWNER;
			}
			expect(reserve(a, extension, false).Succeeded() && CanCompanyUseRoadStop(extension, b), "company A opens it again");
		}
		expect(as(a, [&] { return Command<Commands::SetStationShared>::Do({}, first->index, false); }).Failed(), "nobody makes it private");

		/* A bus of each company between the two stops. */
		auto new_stress = std::make_unique<StressTestState>();
		for (uint i = 0; i < 2; i++) {
			const CompanyID c = i == 0 ? a : b;
			const auto [tile, d] = depots[i];
			CommandCost dep = as(c, [&] { return Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, tile, rt, d); });
			const TileIndex next = TileAddByDiagDir(tile, d);
			const RoadBits missing = DiagDirToRoadBits(ReverseDiagDir(d));
			CommandCost link = GetRoadBits(next, RoadTramType::Road).Any(missing) ? CommandCost() : as(c, [&] { return Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, next, missing, rt, DisallowedRoadDirections{}, TownID::Invalid()); });
			expect(dep.Succeeded() && link.Succeeded(), fmt::format("depot of company {} ({}, {})", i == 0 ? "A" : "B", why(dep), why(link)));
			if (dep.Failed()) continue;
			Backup<CompanyID> cur_company(_current_company, c);
			auto [cost, bus, b1, b2, b3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, tile, FindRoadEngine(c, rt), true, INVALID_CARGO, ClientID::Invalid);
			if (check("bus", cost)) {
				VehicleOrderID n = 0;
				for (const Station *st : {first, second}) {
					Order o;
					o.MakeGoToStation(st->index);
					o.SetStopLocation(OrderStopLocation::FarEnd);
					ok &= check("order to the common stop", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, bus, n++, o));
				}
				ok &= check("start", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, bus, false));
				new_stress->vehicles.push_back({bus, fmt::format("bus of company {}", i == 0 ? "A" : "B"), {first->index, second->index}, {}});
			}
			cur_company.Restore();
		}
		/* And a mail lorry of company A. */
		if (expect(AddTownLorryStop(second), "the second stop takes lorries too")) {
			EngineID mail_engine = EngineID::Invalid();
			for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
				if (IsEngineBuildable(e->index, VehicleType::Road, a) && e->VehInfo<RoadVehicleInfo>().roadtype == rt && IsValidCargoType(e->GetDefaultCargoType()) && IsCargoInClass(e->GetDefaultCargoType(), CargoClass::Mail)) mail_engine = e->index;
			}
			Backup<CompanyID> cur_company(_current_company, a);
			auto [cost, lorry, l1, l2, l3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depots[0].first, mail_engine, true, INVALID_CARGO, ClientID::Invalid);
			if (check("mail lorry", cost)) {
				VehicleOrderID n = 0;
				for (const Station *st : {first, second}) {
					Order o;
					o.MakeGoToStation(st->index);
					o.SetStopLocation(OrderStopLocation::FarEnd);
					ok &= check("order for the mail lorry", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, lorry, n++, o));
				}
				ok &= check("start the lorry", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, lorry, false));
				new_stress->vehicles.push_back({lorry, "mail lorry of company A", {first->index, second->index}, {}});
			} else {
				ok = false;
			}
			cur_company.Restore();
		}
		refused(remove(a, extension), STR_ERROR_TOWN_STOP_IN_USE, "company A can't take a piece away while company B comes here");

		/* A metro below, of each company. */
		const int z = GetTileMaxZ(own);
		auto metro = [&](CompanyID c, int level) -> Station * {
			const TileIndex t = TileOnLayer(own, GetLevelLayer(level));
			CommandCost r = as(c, [&] { return Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, t, RAILTYPE_RAIL, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, StationID::Invalid(), false); });
			return expect(r.Succeeded(), fmt::format("underground station on level {} ({})", level, why(r))) ? Station::GetByTile(t) : nullptr;
		};
		Station *metro_a = metro(a, z - 2);
		Station *metro_b = metro(b, z - 4);
		if (metro_a != nullptr && metro_b != nullptr) {
			expect(!metro_a->town_stop && metro_a != first && metro_a->transfer_station == first->index, "the metro of company A joins the common stop by itself");
			expect(metro_b->transfer_station == first->index && first->transfer_station == StationID::Invalid(), "that of company B too: many can join the same stop");
			CargoType pax = INVALID_CARGO;
			for (const CargoSpec *cs : CargoSpec::Iterate()) if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) { pax = cs->Index(); break; }
			auto waiting = [&](Station *st) { return st->goods[pax].HasData() ? st->goods[pax].GetData().cargo.AvailableCount() : 0; };
			auto put = [&](Station *st, uint16_t n) {
				st->goods[pax].GetOrCreateData().cargo.Truncate();
				if (CargoPacket::CanAllocateItem()) st->goods[pax].GetOrCreateData().cargo.Append(CargoPacket::Create(st->index, n, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
			};
			put(first, 100); put(metro_a, 50); put(metro_b, 50);
			expect(WalkTransferCargo(metro_a, pax, 30, a) == 30 && waiting(first) == 70, "30 passengers of the stop walk down to a train of company A");
			expect(WalkTransferCargo(first, pax, 1000, b) == 50 && waiting(metro_b) == 0 && waiting(metro_a) == 80, "to a bus of company B walk only the passengers of its metro");
			for (Station *st : {first, metro_a, metro_b}) st->goods[pax].GetOrCreateData().cargo.Truncate();
			_settings_game.linkgraph.distribution_pax = DistributionType::Asymmetric;
			WalkwayDailyLoop();
			_settings_game.linkgraph.distribution_pax = DistributionType::Manual;
			expect(as(b, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, metro_b->index, false); }).Succeeded() && metro_b->transfer_station == StationID::Invalid() && metro_a->transfer_station == first->index, "company B takes its walkway away, that of company A stays");
			expect(as(b, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, metro_b->index, true); }).Succeeded() && metro_b->transfer_station == first->index, "and builds it again");
			{
				/* A station of company A, open to all, away from the common stop: company B joins its own to it. */
				const int dx = TileX(own) > Map::SizeX() / 2 ? -1 : 1;
				Station *open = nullptr, *guest = nullptr;
				auto build = [&](CompanyID c, int level, int away) -> Station * {
					const TileIndex t = TileOnLayer(TileAddXY(own, dx * away, 0), GetLevelLayer(level));
					return as(c, [&] { return Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, t, RAILTYPE_RAIL, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, StationID::Invalid(), false); }).Succeeded() ? Station::GetByTile(t) : nullptr;
				};
				for (int away = 14; away < 40 && guest == nullptr; away++) {
					open = build(a, z - 2, away);
					if (open == nullptr) continue;
					if (open->transfer_station == StationID::Invalid()) guest = build(b, z - 4, away);
				}
				if (expect(open != nullptr && guest != nullptr, "two stations of different companies, one above the other")) {
					const StationID open_id = open->index, guest_id = guest->index;
					auto join = [&](bool on) { return as(b, [&] { return Command<Commands::SetStationTransfer>::Do(DoCommandFlag::Execute, guest_id, on); }).Succeeded(); };
					auto share = [&](bool on) { return as(a, [&] { return Command<Commands::SetStationShared>::Do(DoCommandFlag::Execute, open_id, on); }).Succeeded(); };
					expect(guest->transfer_station == StationID::Invalid() && !join(true), "a private station can't be joined by others");
					expect(share(true) && join(true) && guest->transfer_station == open_id && open->transfer_station == StationID::Invalid() && HasWalkwayTo(open, guest) && HasWalkwayTo(guest, open), "an open one can");
					put(open, 60);
					expect(WalkTransferCargo(guest, pax, 25, b) == 25 && waiting(open) == 35, "passengers walk from the open station to the train of company B");
					put(guest, 40);
					expect(WalkTransferCargo(open, pax, 1000, a) == 0 && WalkTransferCargo(open, pax, 1000, b) == 40, "and only to vehicles of company B in the other direction, as at a common stop");
					for (Station *st : {open, guest}) st->goods[pax].GetOrCreateData().cargo.Truncate();
					_settings_game.linkgraph.distribution_pax = DistributionType::Asymmetric;
					WalkwayDailyLoop();
					_settings_game.linkgraph.distribution_pax = DistributionType::Manual;
					expect(share(false) && guest->transfer_station == StationID::Invalid(), "when company A closes it, the walkway goes too");
				}
			}
			refused(as(a, [&] { return Command<Commands::BuildRailStation>::Do({}, TileOnLayer(extension, GetLevelLayer(z - 2)), RAILTYPE_RAIL, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, first->index, true); }), STR_ERROR_TOWN_STOP_ONLY_ROAD_STOPS, "rails can't be part of the common stop");
		}

		/* Payment of each leg of a trip, by hand: the buses of both companies take turns. */
		if (new_stress->vehicles.size() >= 2) {
			CargoType pax = INVALID_CARGO;
			for (const CargoSpec *cs : CargoSpec::Iterate()) if (IsCargoInClass(cs->Index(), CargoClass::Passengers)) { pax = cs->Index(); break; }
			Vehicle *bus[2] = {Vehicle::Get(new_stress->vehicles[0].id), Vehicle::Get(new_stress->vehicles[1].id)};
			Company *comp[2] = {comp_a, comp_b};
			GoodsEntry &ge = second->goods[pax];
			const bool always = second->always_accepted.Test(pax);
			second->always_accepted.Set(pax);
			auto at = [](uint x, uint y, uint layer = MAP_LAYER_SURFACE) { return TileOnLayer(TileXY(x, y), layer); };
			auto fare = [&](uint n, uint distance, uint16_t periods) { return GetTransportedGoodsIncome(n, distance, periods, pax); };
			/** One leg: the company, where it ends, how long it takes, and the distance that should be paid. */
			struct Leg { uint who; TileIndex to; uint16_t periods; uint distance; };
			auto trip = [&](const std::string &what, TileIndex start, std::vector<Leg> legs, bool stage_twice = false) {
				_connections.clear();
				StationCargoList &waiting = ge.GetOrCreateData().cargo;
				waiting.Truncate();
				if (!CargoPacket::CanAllocateItem()) NOT_REACHED();
				waiting.Append(CargoPacket::Create(first->index, 40, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
				TileIndex here = start;
				Money total = 0;
				bool good = true;
				std::string text;
				for (size_t i = 0; i < legs.size(); i++) {
					const Leg &leg = legs[i];
					const bool final = i + 1 == legs.size();
					Vehicle *v = bus[leg.who];
					const Money before = comp[leg.who]->money, other = comp[1 - leg.who]->money, profit = v->profit_this_year;
					good &= waiting.Load(UINT_MAX, &v->cargo, {}, here) == 40;
					for (uint n = 0; n < leg.periods; n++) v->cargo.AgeCargo();
					v->last_station_visited = second->index;
					for (int times = 0; times < (stage_twice && !final ? 2 : 1); times++) {
						if (!CargoPayment::CanAllocateItem()) NOT_REACHED();
						CargoPayment *payment = CargoPayment::Create(v);
						v->cargo_payment = payment;
						v->cargo.Stage(final, second->index, {}, final ? OrderUnloadType::Unload : OrderUnloadType::Transfer, &ge, pax, payment, leg.to);
						if (!stage_twice || final || times == 1) v->cargo.Unload(UINT_MAX, &waiting, pax, payment, leg.to);
						delete payment;
					}
					const Money paid = comp[leg.who]->money - before, expected = fare(40, leg.distance, leg.periods);
					good &= paid == expected && comp[1 - leg.who]->money == other && (v->profit_this_year - profit) == paid * 256 && v->cargo.TotalCount() == 0;
					total += paid;
					text += fmt::format(" {}{}", leg.who == 0 ? "A" : "B", paid.base());
					if (paid != expected) text += fmt::format("(not {})", expected.base());
					here = leg.to;
				}
				expect(good, fmt::format("{}: paid{}, {} in all", what, text, total.base()));
				return total;
			};
			const Money whole = trip("one bus all the way", at(20, 20), {{0, at(80, 40), 0, 80}});
			const Money three = trip("three legs in a line", at(20, 20), {{0, at(30, 20), 0, 10}, {1, at(60, 20), 0, 30}, {0, at(80, 40), 0, 40}});
			expect(three <= whole && three >= whole - 3, "the legs add up to the whole trip");
			expect(_connections[{b, a}].amount_this_year == 40 && _connections[{a, b}].amount_this_year == 40 && _connections[{a, b}].income_this_year == fare(40, 40, 0), "the statistics know who brought them");
			trip("company B is slow, company A does not lose", at(20, 20), {{0, at(50, 20), 2, 30}, {1, at(80, 20), 200, 30}, {0, at(110, 20), 2, 30}});
			trip("away from the origin and back", at(20, 20), {{0, at(60, 20), 0, 40}, {1, at(30, 20), 0, 5}, {0, at(70, 20), 0, 10}});
			trip("three tiles in the wrong direction", at(20, 20), {{0, at(60, 20), 0, 40}, {1, at(57, 20), 0, 3}});
			trip("in a circle", at(20, 20), {{0, at(40, 20), 0, 20}, {1, at(40, 40), 0, 20}, {0, at(20, 40), 0, 5}, {1, at(20, 20), 0, 5}});
			trip("the level does not count", at(20, 20, GetLevelLayer(z - 4)), {{0, at(50, 20), 0, 30}, {1, at(80, 20, GetLevelLayer(z - 2)), 0, 30}});
			trip("nothing is paid twice at the same station", at(20, 20), {{0, at(50, 20), 3, 30}, {1, at(80, 20), 3, 30}}, true);
			{
				/* The station stops taking the cargo while the bus is there. */
				StationCargoList &waiting = ge.GetOrCreateData().cargo;
				if (!CargoPacket::CanAllocateItem()) NOT_REACHED();
				waiting.Append(CargoPacket::Create(first->index, 40, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
				waiting.Load(UINT_MAX, &bus[0]->cargo, {}, at(20, 20));
				const Money before = comp_a->money;
				if (!CargoPayment::CanAllocateItem()) NOT_REACHED();
				CargoPayment *payment = CargoPayment::Create(bus[0]);
				bus[0]->cargo_payment = payment;
				bus[0]->cargo.Stage(true, second->index, {}, OrderUnloadType::Unload, &ge, pax, payment, at(50, 20));
				bus[0]->cargo.PayUndelivered(pax, payment, at(50, 20));
				bus[0]->cargo.Reassign<VehicleCargoList::MoveToAction::Deliver, VehicleCargoList::MoveToAction::Transfer>(40);
				bus[0]->cargo.Unload(UINT_MAX, &waiting, pax, payment, at(50, 20));
				delete payment;
				expect(comp_a->money - before == fare(40, 30, 0) && waiting.AvailableCount() == 40, "cargo that is not taken any more is paid as a leg and waits");
				waiting.Truncate();
			}
			/* Prices: who asks what, what is paid, and which bus the people take. */
			auto set = [&](CompanyID c, uint8_t target, uint16_t percent) { return as(c, [&] { return Command<Commands::SetFare>::Do(DoCommandFlag::Execute, target, percent); }).Succeeded(); };
			auto set_line = [&](CompanyID c, Vehicle *v, uint16_t percent) { return as(c, [&] { return Command<Commands::SetLineFare>::Do(DoCommandFlag::Execute, v->index, percent); }).Succeeded(); };
			OrderList *line = bus[0]->orders;
			expect(GetLineFare(line) == 100 && GetLineAppeal(line, CollectFareServices()) == 100 && second->fare_appeal == 100, "without changes tickets cost the normal price, and as many people come as always");
			bool order = set(a, 0, 80) && GetLineFare(line) == 80;
			order &= set(a, 2, 120) && GetLineFare(line) == 120 && GetCompanyFare(a, VehicleType::Train) == 80;
			order &= set_line(a, bus[0], 150) && GetLineFare(line) == 150 && GetLineFare(bus[1]->orders) == 100;
			order &= set_line(a, bus[0], 0) && GetLineFare(line) == 120 && set(a, 2, 0) && GetLineFare(line) == 80 && set(a, 0, 100);
			expect(order, "the price of the line comes first, then that of the type of transport, then that of the company");
			expect(!set(a, 0, 0) && !set(a, 0, FARE_MAX + 1) && !set(a, 2, FARE_MIN - 1) && !set(a, 5, 100) && !set_line(b, bus[0], 90), "wrong prices, and lines of others, are refused");
			set_line(a, bus[0], 150);
			set_line(b, bus[1], 70);
			auto pay = [&](uint who, bool final) {
				StationCargoList &waiting = ge.GetOrCreateData().cargo;
				waiting.Truncate();
				if (!CargoPacket::CanAllocateItem()) NOT_REACHED();
				waiting.Append(CargoPacket::Create(first->index, 40, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
				waiting.Load(UINT_MAX, &bus[who]->cargo, {}, at(20, 20));
				const Money before = comp[who]->money;
				if (!CargoPayment::CanAllocateItem()) NOT_REACHED();
				CargoPayment *payment = CargoPayment::Create(bus[who]);
				bus[who]->cargo_payment = payment;
				bus[who]->cargo.Stage(final, second->index, {}, final ? OrderUnloadType::Unload : OrderUnloadType::Transfer, &ge, pax, payment, at(80, 20));
				bus[who]->cargo.Unload(UINT_MAX, &waiting, pax, payment, at(80, 20));
				delete payment;
				waiting.Truncate();
				return comp[who]->money - before;
			};
			const Money normal = fare(40, 60, 0);
			const Money dear = pay(0, true), dear_leg = pay(0, false), cheap = pay(1, true);
			expect(dear == normal * 150 / 100 && dear_leg == dear && cheap == normal * 70 / 100, fmt::format("a trip of {} pays {} at 150%, {} as a leg, and {} at 70%", normal.base(), dear.base(), dear_leg.base(), cheap.base()));

			const FareService slow{a, 70, 56}, fast{b, 100, 200}, same{b, 70, 56};
			expect(GetFareShare(slow, {}) == 100 && GetFareShare(slow, {&same, 1}) == 50, "alone it gets everybody; between equals, half");
			expect(GetFareShare({a, 70, 56}, {{FareService{b, 100, 56}}}) > 55 && GetFareShare({a, 100, 200}, {{slow}}) > 45 && GetFareShare({a, 300, 200}, {{slow}}) < 40, fmt::format("the cheap one gets {}%, a dearer but faster one {}%, and one that asks too much {}%", GetFareShare({a, 70, 56}, {{FareService{b, 100, 56}}}), GetFareShare({a, 100, 200}, {{slow}}), GetFareShare({a, 300, 200}, {{slow}})));
			const uint appeal_a = GetLineAppeal(line, CollectFareServices()), appeal_b = GetLineAppeal(bus[1]->orders, CollectFareServices());
			expect(appeal_a < 70 && appeal_b > 118, fmt::format("the dear line attracts {}% and the cheap one {}%", appeal_a, appeal_b));
			expect(second->fare_appeal == std::max(appeal_a, appeal_b), fmt::format("the stop they share is as good as the best of them ({})", second->fare_appeal));
			const auto rivals = GetRivalServices(line, CollectFareServices());
			expect(rivals.size() == 1 && rivals[0].company == b && rivals[0].fare == 70, "company A sees the price of company B");
			{
				/* 100 people wait: those who prefer the other one stay. */
				StationCargoList &waiting = first->goods[pax].GetOrCreateData().cargo;
				waiting.Truncate();
				if (!CargoPacket::CanAllocateItem()) NOT_REACHED();
				waiting.Append(CargoPacket::Create(first->index, 100, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
				for (Vehicle *v : bus) v->last_station_visited = first->index;
				const uint leave_a = GetPassengersForOthers(bus[0]), leave_b = GetPassengersForOthers(bus[1]);
				expect(leave_a > 60 && leave_b < 40 && leave_a + leave_b >= 98 && leave_a + leave_b <= 102, fmt::format("of 100 people {} let the dear bus go, and {} the cheap one", leave_a, leave_b));
				waiting.Truncate();
			}
			{
				/* Hardly any rating and dear tickets, at all the stations around: this divided by zero. */
				StationList around;
				for (Station *st : {first, second}) {
					around.insert(st);
					st->goods[pax].rating = 1;
					st->goods[pax].last_speed = 10;
					st->fare_appeal = 10;
				}
				const uint moved = MoveGoodsToStation(pax, 200, Source{Source::Invalid, SourceType::Industry}, around);
				expect(around.size() == 2 && moved <= 200, fmt::format("two stations with the worst rating and few passengers share them ({} of 200)", moved));
				for (Station *st : {first, second}) {
					st->goods[pax].rating = INITIAL_STATION_RATING;
					st->goods[pax].last_speed = 0;
					if (st->goods[pax].HasData()) st->goods[pax].GetData().cargo.Truncate();
				}
			}
			set_line(a, bus[0], 0);
			set_line(b, bus[1], 0);
			expect(second->fare_appeal == 100, "with normal prices all is as before");
			_connections.clear();
			if (!always) second->always_accepted.Reset(pax);
			for (Vehicle *v : bus) { v->last_station_visited = StationID::Invalid(); v->profit_this_year = 0; }
		}

		/* The windows, the option, and more stops as the towns grow. */
		ShowStationViewWindow(first->index);
		ShowStationViewWindow(second->index);
		as(a, [&] { return Command<Commands::SetGameplayOptions>::Do(DoCommandFlag::Execute, GameplayOption::TownStops, false); });
		auto count = [] { uint n = 0; for (const Station *st : Station::Iterate()) n += st->town_stop ? 1 : 0; return n; };
		const uint before = count();
		for (Town *t : Town::Iterate()) t->cache.population += 5000;
		BuildTownStops();
		const uint off = count();
		as(a, [&] { return Command<Commands::SetGameplayOptions>::Do(DoCommandFlag::Execute, GameplayOption::TownStops, true); });
		BuildTownStops();
		for (Town *t : Town::Iterate()) t->cache.population -= 5000;
		expect(off == before && count() > before, fmt::format("bigger towns build more stops, unless it is turned off ({}, {}, {})", before, off, count()));
		expect(MakeTileScreenshot(own, 800, 500, "ug_townstop"), "screenshot");

		_stress = std::move(new_stress);
		_stress->file = std::move(file);
		_stress->ok = ok;
		_stress->ticks_left = ticks;
		_stress_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchStressTest(); });
		return true;
	}

	if (argv.size() > 1 && argv[1] == "mine") {
		/* Mineral deposits mined by an underground station, and ventilation shafts. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID a = comp->index;
		comp->money = INT64_MAX / 4;
		_settings_game.order.selectgoods = false;
		Backup<CompanyID> cur_company(_current_company, a);
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};

		uint coal = 0, ore = 0;
		std::vector<TileIndex> deposits;
		for (TileIndex t : Map::IterateAll()) {
			if (!IsUndergroundTile(t) || !IsTileType(t, TileType::Rock) || IsRockExcavated(t)) continue;
			const RockDeposit d = GetRockDeposit(t);
			if (d == RockDeposit::Coal) coal++;
			if (d == RockDeposit::Ore) ore++;
			if (d != RockDeposit::None) deposits.push_back(t);
		}
		expect(coal > 0 && ore > 0, fmt::format("the new map has deposits: {} coal tiles, {} ore tiles", coal, ore));

		/* An underground station two tiles from a deposit mines it. */
		Station *mine = nullptr;
		TileIndex deposit = INVALID_TILE;
		for (TileIndex d : deposits) {
			if (TileX(d) + 6 >= Map::SizeX()) continue;
			const TileIndex at = TileAddXY(d, 2, 0);
			if (Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at, RAILTYPE_RAIL, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Failed()) continue;
			UpdateSignalsInBuffer();
			mine = Station::GetByTile(at);
			deposit = d;
			break;
		}
		expect(mine != nullptr, "underground station next to a deposit");
		if (mine != nullptr) {
			const CargoType cargo = GetRockDepositCargo(GetRockDeposit(deposit));
			expect(IsValidCargoType(cargo), fmt::format("the deposit gives cargo {}", IsValidCargoType(cargo) ? static_cast<int>(cargo) : -1));
			for (int i = 0; i < 20; i++) _tile_type_procs[TileType::Rock]->tile_loop_proc(deposit);
			const uint got = mine->goods[cargo].HasData() ? mine->goods[cargo].GetData().cargo.TotalCount() : 0;
			expect(got > 0, fmt::format("the station got {} from 20 tile loops of the deposit", got));
		}

		/* Ventilation. */
		const TileIndex probe = mine != nullptr ? mine->xy : (deposits.empty() ? INVALID_TILE : deposits.front());
		if (probe != INVALID_TILE) {
			expect(!IsVentilated(probe), "no fresh air underground without a shaft");
			expect(IsVentilated(TileOnLayer(probe, MAP_LAYER_SURFACE)), "the surface always has fresh air");
			/* A shaft 5 tiles away on clear land. */
			TileIndex shaft = INVALID_TILE;
			for (int dx = 5; dx >= -5 && shaft == INVALID_TILE; dx -= 10) {
				for (int dy = -5; dy <= 5; dy++) {
					const TileIndex t = TileAddXY(TileOnLayer(probe, MAP_LAYER_SURFACE), dx, dy);
					if (!IsTileType(t, TileType::Clear)) continue;
					if (Command<Commands::BuildVentShaft>::Do(DoCommandFlag::Execute, t).Succeeded()) { shaft = t; break; }
				}
			}
			expect(shaft != INVALID_TILE, "ventilation shaft on clear land 5 tiles away");
			if (shaft != INVALID_TILE) {
				expect(IsTileType(shaft, TileType::Object) && IsVentShaft(shaft), "the shaft stands on bought land");
				expect(IsVentilated(probe), "now there is fresh air underground");
				expect(Command<Commands::BuildVentShaft>::Do({}, shaft).Failed(), "no second shaft on the same tile");
				Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, shaft);
				expect(!IsVentShaft(shaft) && !IsVentilated(probe), "clearing the land takes the shaft away");
				Command<Commands::BuildVentShaft>::Do(DoCommandFlag::Execute, shaft);
				expect(IsVentShaft(shaft), "shaft built again, to save it");
			}
		}

		/* Steam and diesel trains slow down without fresh air. */
		if (mine != nullptr) {
			const TileIndex depot = TileAddXY(mine->xy, 1, 0);
			if (check("underground depot for the speed check", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, RAILTYPE_RAIL, DiagDirection::SW))) {
				EngineID engine = EngineID::Invalid();
				for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
					if (!e->IsEnabled() || !e->company_avail.Test(a) || e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon) continue;
					if (!e->VehInfo<RailVehicleInfo>().railtypes.Test(RAILTYPE_RAIL)) continue;
					engine = e->index;
					break;
				}
				auto [cost, vid, rc, rm, cc] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, engine, true, INVALID_CARGO, ClientID::Invalid);
				if (check("engine for the speed check", cost)) {
					const Vehicle *v = Vehicle::Get(vid);
					const bool needs = NeedsVentilation(v);
					const TileIndex dark = TileAddXY(mine->xy, 0, 0);
					const int limit = LimitSpeedForVentilation(v, dark, 100);
					expect(needs, "a steam or diesel engine needs fresh air");
					expect(limit == (IsVentilated(dark) ? 100 : 50), fmt::format("speed limit underground: {} of 100 ({})", limit, IsVentilated(dark) ? "with fresh air" : "no fresh air"));
					expect(LimitSpeedForVentilation(v, TileOnLayer(dark, MAP_LAYER_SURFACE), 100) == 100, "full speed on the surface");
				}
			}
		}
		cur_company.Restore();

		const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		expect(saved, "saved the game as ug_test.sav");
		log(fmt::format("RESULT {}: mine test", ok ? "PASS" : "FAIL"));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "toll") {
		/* Toll booths: a bus of another company pays and drives around when the fee is high; private traffic between two towns pays. */
		Company *comp_a = DoStartupNewCompany(false);
		Company *comp_b = DoStartupNewCompany(false);
		if (comp_a == nullptr || comp_b == nullptr) {
			log("FAIL no companies to build with");
			return true;
		}
		const CompanyID a = comp_a->index;
		const CompanyID b = comp_b->index;
		comp_a->money = INT64_MAX / 4;
		comp_b->money = INT64_MAX / 4;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};

		/* A flat, empty place of 20 by 5 tiles. */
		TileIndex base = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 30) continue;
			auto [slope0, z0] = GetTileSlopeZ(tile);
			if (slope0 != SLOPE_FLAT) continue;
			bool flat = true;
			for (int x = 0; x < 20 && flat; x++) {
				for (int y = 0; y < 5 && flat; y++) {
					TileIndex t = TileAddXY(tile, x, y);
					auto [s2, z2] = GetTileSlopeZ(t);
					flat = s2 == SLOPE_FLAT && z2 == z0 && IsTileType(t, TileType::Clear);
				}
			}
			if (flat) { base = tile; break; }
		}
		if (base == INVALID_TILE) {
			log("FAIL no flat place for the toll test");
			return true;
		}
		auto at = [&](int x, int y) { return TileAddXY(base, x, y); };
		auto road = [&](CompanyID c, int x, int y, RoadBits bits, TownID town = TownID::Invalid()) {
			Backup<CompanyID> cur_company(_current_company, c);
			CommandCost r = Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(x, y), bits, ROADTYPE_ROAD, DisallowedRoadDirections{}, town);
			cur_company.Restore();
			return r.Succeeded();
		};
		auto as = [&](CompanyID c, auto &&f) {
			Backup<CompanyID> cur_company(_current_company, c);
			CommandCost r = f();
			cur_company.Restore();
			return r;
		};

		/* Private traffic: town road of one town, company road with the booth, town road of another town. */
		std::vector<Town *> towns;
		for (Town *t : Town::Iterate()) towns.push_back(t);
		std::sort(towns.begin(), towns.end(), [](const Town *x, const Town *y) { return x->cache.population > y->cache.population; });
		if (towns.size() < 2) {
			log("FAIL needs two towns");
			return true;
		}
		Town *t1 = towns[0];
		Town *t2 = towns[1];
		bool built = true;
		for (int x : {1, 2}) built &= road(OWNER_TOWN, x, 4, ROAD_X, t1->index);
		for (int x = 3; x <= 11; x++) built &= road(a, x, 4, ROAD_X);
		for (int x : {12, 13}) built &= road(OWNER_TOWN, x, 4, ROAD_X, t2->index);
		expect(built, "roads of two towns joined by a company road");

		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do({}, at(1, 4)); }).Failed(), "no toll booth on a town road");
		expect(as(b, [&] { return Command<Commands::BuildTollBooth>::Do({}, at(7, 4)); }).Failed(), "no toll booth on the road of another company");
		CommandCost booth_cost = as(a, [&] { return Command<Commands::BuildTollBooth>::Do(DoCommandFlag::Execute, at(7, 4)); });
		expect(booth_cost.Succeeded(), fmt::format("toll booth on the company road (cost {})", booth_cost.GetCost()));
		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do({}, at(7, 4)); }).Failed(), "no second toll booth on the same tile");

		const uint32_t p1 = t1->cache.population, p2 = t2->cache.population;
		TollTraffic traffic = GetTollTraffic(at(7, 4));
		const bool sides = (traffic.population_a == p1 && traffic.population_b == p2) || (traffic.population_a == p2 && traffic.population_b == p1);
		expect(sides, fmt::format("the booth sees both towns, {} and {} inhabitants (saw {} and {})", p1, p2, traffic.population_a, traffic.population_b));

		/* Pretend that the towns are at both ends of the road, and let their cars out. */
		const TollBooth *tb = GetTollBooth(at(7, 4));
		struct Month {
			uint64_t cars; ///< Cars between the towns.
			uint32_t paid; ///< Cars that paid at the booth.
			Money income; ///< What they paid.
			uint64_t bypass; ///< Cars that did not pass the booth.
		};
		auto month_of_cars = [&](uint8_t fee_level) {
			as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(7, 4), TollFeeKind::Cars, fee_level); });
			const TileIndex xy1 = t1->xy, xy2 = t2->xy;
			t1->xy = at(1, 4);
			t2->xy = at(13, 4);
			/* Bigger towns would jam the short road, and then people also drive around it because it is slow. */
			const uint32_t pop1 = t1->cache.population, pop2 = t2->cache.population;
			t1->cache.population = std::min<uint32_t>(pop1, 2500);
			t2->cache.population = std::min<uint32_t>(pop2, 2500);
			_private_car_stats = {};
			for (int x = 1; x <= 13; x++) {
				for (int y : {3, 4}) _road_traffic.erase(at(x, y));
			}
			UpdateBusyRoads();
			const uint32_t paid = tb->cars_this_year;
			const Money money = comp_a->money;
			SimulateTownCars(t1->index);
			SimulateTownCars(t2->index);
			t1->xy = xy1;
			t2->xy = xy2;
			t1->cache.population = pop1;
			t2->cache.population = pop2;
			return Month{_private_car_stats.cars, tb->cars_this_year - paid, comp_a->money - money, _private_car_stats.cars - (tb->cars_this_year - paid)};
		};
		/* The months of the test may all be a January, and a booth remembers only two years. */
		_toll_test_old_income = 0;
		auto month_loop = [&] {
			if (TimerGameEconomy::month == 0) {
				for (const auto &[tile, booth] : _toll_booths) {
					if (booth.owner == a) _toll_test_old_income += booth.car_income_last_year;
				}
			}
			TollMonthlyLoop();
		};
		const Month free_month = month_of_cars(0);
		const Month normal = month_of_cars(TOLL_DEFAULT_LEVEL);
		const Month twice = month_of_cars(TOLL_DEFAULT_LEVEL * 2);
		const Month dear = month_of_cars(TOLL_PRIVATE_TRAFFIC_ZERO_LEVEL);
		expect(free_month.cars > 0 && free_month.paid == 0 && free_month.income == 0, fmt::format("without a fee {} cars drive between the towns and nobody pays", free_month.cars));
		expect(normal.cars > 0 && normal.paid == normal.cars && normal.income == GetTollFee(TOLL_DEFAULT_LEVEL) * normal.paid, fmt::format("a month at the normal fee: {} cars paid {}", normal.paid, normal.income));
		expect(twice.paid < normal.paid && twice.income > normal.income, fmt::format("twice the normal fee: fewer cars ({}) but more money ({})", twice.paid, twice.income));
		expect(dear.cars == 0 && dear.income == 0, "nobody drives at four times the normal fee");
		{
			/* Who may make a junction in the middle of the road. */
			const RoadJoining before = _gameplay_options.road_joining;
			const RoadType rt = GetRoadTypeRoad(at(8, 4));
			auto join = [&](RoadJoining joining, bool town, CompanyID company, TileIndex tile, RoadBits bits) {
				_gameplay_options.road_joining = joining;
				Backup<CompanyID> cur(_current_company, town ? OWNER_TOWN : company);
				const bool done = Command<Commands::BuildRoad>::Do({}, tile, bits, rt, {}, town ? t1->index : TownID::Invalid()).Succeeded();
				cur.Restore();
				return done;
			};
			const RoadBits side{RoadBit::NW};
			expect(!join(RoadJoining::Nobody, true, a, at(8, 4), side) && !join(RoadJoining::Companies, true, a, at(8, 4), side) && join(RoadJoining::Everybody, true, a, at(8, 4), side), "towns join company roads only when everybody may");
			expect(!join(RoadJoining::Nobody, false, b, at(8, 4), side) && join(RoadJoining::Companies, false, b, at(8, 4), side) && join(RoadJoining::Everybody, false, b, at(8, 4), side), "other companies join a road unless only its owner may");
			expect(join(RoadJoining::Nobody, false, a, at(8, 4), side), "the owner always makes junctions on its own road");
			_gameplay_options.road_joining = before;
		}
		{
			/* A free road next to it, two tiles longer. */
			bool side_road = road(a, 4, 4, RoadBits{RoadBit::NW}) && road(a, 10, 4, RoadBits{RoadBit::NW});
			side_road &= road(a, 4, 3, RoadBits{RoadBit::SE, RoadBit::SW}) && road(a, 10, 3, RoadBits{RoadBit::SE, RoadBit::NE});
			for (int x = 5; x <= 9; x++) side_road &= road(a, x, 3, ROAD_X);
			const Month cheap = month_of_cars(1);
			const Month bypassed = month_of_cars(TOLL_DEFAULT_LEVEL);
			expect(side_road && cheap.paid == cheap.cars && cheap.cars > 0 && cheap.bypass == 0, fmt::format("a low fee is worth not driving around: {} of {} cars pay", cheap.paid, cheap.cars));
			expect(bypassed.paid == 0 && bypassed.cars > 0 && bypassed.bypass == bypassed.cars, fmt::format("at the normal fee {} of {} cars take the free road next to it", bypassed.bypass, bypassed.cars));
			const Month split = month_of_cars(3);
			expect(split.paid > 0 && split.bypass > 0, fmt::format("in between, {} cars in a hurry pay and {} with time drive around", split.paid, split.bypass));
			/* One way: closed against the cars of one town. */
			for (int x = 4; x <= 10; x++) as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, at(x, 3)); });
			for (int x : {4, 10}) {
				as(a, [&] { return Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, at(x, 4)); });
				side_road &= road(a, x, 4, ROAD_X);
			}
			SetDisallowedRoadDirections(at(6, 4), DisallowedRoadDirection::Southbound);
			const Month one_way = month_of_cars(TOLL_DEFAULT_LEVEL);
			SetDisallowedRoadDirections(at(6, 4), {});
			expect(side_road && one_way.paid > 0 && one_way.paid < normal.paid, fmt::format("on a one way road only one town gets through: {} cars", one_way.paid));
		}

		tb = GetTollBooth(at(7, 4));
		month_loop();
		month_of_cars(TOLL_DEFAULT_LEVEL);
		const uint32_t cars = tb->cars_this_month;
		month_loop();
		tb = GetTollBooth(at(7, 4));
		expect(tb != nullptr && cars > 0 && tb->cars_last_month == cars && tb->cars_this_month == 0, fmt::format("the window of the booth shows the {} cars of last month", cars));
		expect(GetRoadTraffic(at(7, 4)) >= cars && _road_traffic[at(7, 4)].cars_last_month >= cars, fmt::format("the traffic map counts the cars at the booth: {} a month", GetRoadTraffic(at(7, 4))));
		expect(tb != nullptr && HasBit(tb->history_valid, LAST_MONTH) && tb->history[LAST_MONTH].paid == cars && tb->history[LAST_MONTH].traffic >= cars,
			fmt::format("the traffic graph of the booth recorded the month: {} vehicles, {} paid", tb != nullptr ? tb->history[LAST_MONTH].traffic : 0, tb != nullptr ? tb->history[LAST_MONTH].paid : 0));
		SimulateAllPrivateCars();
		{
			/* Private cars inside the towns, on every road and not only at booths. */
			const bool centre_road = GetAnyRoadBits(t1->xy, RoadTramType::Road).Any();
			expect(!centre_road || GetRoadTraffic(t1->xy) > 0, fmt::format("private cars drive in the centre of the biggest town: {} a month", GetRoadTraffic(t1->xy)));
			uint town_tiles = 0;
			for (const auto &[t, rt] : _road_traffic) {
				if (rt.this_month > 0 && IsTileType(t, TileType::Road) && GetRoadOwner(t, RoadTramType::Road) == OWNER_TOWN) town_tiles++;
			}
			expect(town_tiles >= 10, fmt::format("private cars on {} town road tiles", town_tiles));
			log(fmt::format("INFO between the towns: {} cars a month on the company road at the start", GetRoadTraffic(at(4, 4))));
		}
		{
			/* Jams: lots of traffic slows road vehicles down. */
			const TileIndex jam = at(9, 4);
			const RoadTraffic saved = _road_traffic.contains(jam) ? _road_traffic[jam] : RoadTraffic{};
			_road_traffic[jam] = RoadTraffic{};
			UpdateBusyRoads();
			_road_traffic[jam].this_month = 50;
			UpdateBusyRoads();
			const int free = LimitSpeedForTraffic(jam, 100);
			_road_traffic[jam].this_month = ROAD_JAM_TRAFFIC;
			UpdateBusyRoads();
			const int jammed = LimitSpeedForTraffic(jam, 100);
			_road_traffic[jam].this_month = ROAD_HEAVY_JAM_TRAFFIC;
			UpdateBusyRoads();
			const int heavy = LimitSpeedForTraffic(jam, 100);
			_road_traffic[jam] = saved;
			if (saved.this_month == 0 && saved.last_month == 0) _road_traffic.erase(jam);
			UpdateBusyRoads();
			expect(free == 100 && jammed == 75 && heavy == 50, fmt::format("jams: 50 vehicles a month full speed ({}), {} at 3/4 ({}), {} at half ({})", free, ROAD_JAM_TRAFFIC, jammed, ROAD_HEAVY_JAM_TRAFFIC, heavy));
		}
		{
			uint32_t busiest = 0;
			for (const auto &[t, rt] : _road_traffic) busiest = std::max({busiest, rt.this_month, rt.last_month});
			log(fmt::format("INFO {} road tiles with traffic, the busiest has {} vehicles a month", _road_traffic.size(), busiest));
		}

		/* Fees per kind of vehicle and the opinion of the town. */
		expect(tb != nullptr && tb->GetLevel(TollFeeKind::Cars) == 10 && tb->GetLevel(TollFeeKind::Buses) == 10 && tb->GetLevel(TollFeeKind::Trucks) == 20, "a new booth: normal fee for cars and buses, twice that for trucks");
		expect(as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(7, 4), TollFeeKind::Trucks, 30); }).Succeeded() && tb->GetLevel(TollFeeKind::Trucks) == 30 && tb->GetLevel(TollFeeKind::Cars) == 10, "the truck fee changes alone");
		expect(GetTollTownRatingChange(*tb) == 0, "one and a half times the normal fee does not annoy the town");
		as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(7, 4), TollFeeKind::Cars, 40); });
		expect(GetTollTownRatingChange(*tb) == -50, fmt::format("four times the normal car fee: the rating drops {} a month", -GetTollTownRatingChange(*tb)));
		if (Town *opinion_town = GetTollTown(at(7, 4)); opinion_town != nullptr) {
			const int rating_before = opinion_town->ratings[a];
			const bool had = opinion_town->have_ratings.Test(a);
			month_loop();
			const int rating_after = opinion_town->ratings[a];
			expect(rating_after == std::max(had ? rating_before - 50 : RATING_INITIAL - 50, RATING_VERYPOOR) || (!had && rating_after < RATING_INITIAL), fmt::format("the town {} lowers the rating: {} to {}", opinion_town->index, had ? rating_before : RATING_INITIAL, rating_after));
		} else {
			log("INFO no town close enough to the booth for an opinion");
		}
		as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(7, 4), TollFeeKind::Cars, 10); });
		as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(7, 4), TollFeeKind::Trucks, 20); });

		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do(DoCommandFlag::Execute, at(5, 4)); }).Succeeded(), "a second toll booth on the same road");
		traffic = GetTollTraffic(at(7, 4));
		const Month two_booths = month_of_cars(TOLL_DEFAULT_LEVEL);
		expect(traffic.other_booths == 1 && two_booths.paid == two_booths.cars && two_booths.income == GetTollFee(TOLL_DEFAULT_LEVEL) * two_booths.paid * 2 && two_booths.paid == twice.paid,
			fmt::format("the {} cars pay at both booths, and as many stay at home as with twice the fee", two_booths.paid));
		expect(as(b, [&] { return Command<Commands::RemoveTollBooth>::Do({}, at(5, 4)); }).Failed(), "another company cannot remove the booth");
		if (const TollBooth *second = GetTollBooth(at(5, 4)); second != nullptr) _toll_test_old_income += second->car_income_this_year + second->car_income_last_year;
		expect(as(a, [&] { return Command<Commands::RemoveTollBooth>::Do(DoCommandFlag::Execute, at(5, 4)); }).Succeeded() && GetTollBooth(at(5, 4)) == nullptr, "the company removes its second booth");
		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do(DoCommandFlag::Execute, at(10, 4)); }).Succeeded(), "a booth to bulldoze");
		{
			Backup<CompanyID> cur_company(_current_company, a);
			auto [removed, money] = Command<Commands::RemoveRoadLong>::Do(DoCommandFlag::Execute, at(10, 4), at(10, 4), ROADTYPE_ROAD, Axis::X, false, false);
			cur_company.Restore();
			expect(removed.Succeeded() && GetTollBooth(at(10, 4)) == nullptr, "taking the road away takes the booth away too");
		}

		/* Bus line: stops of company B at both ends, the road of company A in between with a booth and a bypass. */
		built = true;
		for (int x : {1, 2}) built &= road(b, x, 0, ROAD_X);
		for (int x = 3; x <= 15; x++) built &= road(a, x, 0, ROAD_X);
		for (int x : {16, 17, 18}) built &= road(b, x, 0, ROAD_X);
		for (int x : {6, 12}) {
			built &= road(a, x, 0, RoadBits{RoadBit::SE});
			built &= road(a, x, 1, ROAD_Y);
			built &= road(a, x, 2, RoadBits{RoadBit::NW});
		}
		for (int x = 6; x <= 12; x++) built &= road(a, x, 2, ROAD_X);
		expect(built, "bus line with a bypass around the booth");
		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do({}, at(6, 0)); }).Failed(), "no toll booth on a junction");
		expect(as(a, [&] { return Command<Commands::BuildTollBooth>::Do(DoCommandFlag::Execute, at(9, 0)); }).Succeeded(), "toll booth between the junctions");
		/* The bypass is about 4 tiles longer: with the normal fee (worth 10 tiles) the bus would drive around, so start with a low fee. */
		expect(as(a, [&] { return Command<Commands::SetTollFee>::Do(DoCommandFlag::Execute, at(9, 0), TollFeeKind::All, 2); }).Succeeded(), "low fee (20% of normal) on the bus line");

		Backup<CompanyID> cur_company(_current_company, b);
		const EngineID engine = FindRoadEngine(b, ROADTYPE_ROAD);
		if (engine == EngineID::Invalid()) {
			cur_company.Restore();
			log("FAIL no road vehicle to build");
			return true;
		}
		const bool bus = IsCargoInClass(Engine::Get(engine)->GetDefaultCargoType(), CargoClass::Passengers);
		const RoadStopType stop_type = bus ? RoadStopType::Bus : RoadStopType::Truck;
		ok &= check("depot of the other company", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, at(0, 0), ROADTYPE_ROAD, DiagDirection::SW));
		ok &= check("stop at one end", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(2, 0), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
		ok &= check("stop at the other end", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(17, 0), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), engine, true, INVALID_CARGO, ClientID::Invalid);
		ok &= check("road vehicle of the other company", build_cost);
		if (build_cost.Succeeded()) {
			Order o1; o1.MakeGoToStation(GetStationIndex(at(2, 0))); o1.SetStopLocation(OrderStopLocation::FarEnd);
			Order o2; o2.MakeGoToStation(GetStationIndex(at(17, 0))); o2.SetStopLocation(OrderStopLocation::FarEnd);
			ok &= check("order to one end", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 0, o1));
			ok &= check("order to the other end", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 1, o2));
			ok &= check("start the road vehicle", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
			expect(Command<Commands::AddReturnOrders>::Do({}, vehicle).Failed(), "no way back to add with only two orders");
		}

		/* Return trip button: orders 1, 2, 3 become 1, 2, 3, 2. */
		for (int x : {15, 16, 17}) Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(x, 3), ROAD_X, ROADTYPE_ROAD, DisallowedRoadDirections{}, TownID::Invalid());
		ok &= check("third stop", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(16, 3), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
		auto [cost2, vehicle2, rc2, rm2, cc2] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), engine, true, INVALID_CARGO, ClientID::Invalid);
		if (check("second road vehicle for the return trip button", cost2)) {
			const StationID s1 = GetStationIndex(at(2, 0)), s2 = GetStationIndex(at(17, 0)), s3 = GetStationIndex(at(16, 3));
			int n = 0;
			for (StationID st : {s1, s2, s3}) {
				Order o; o.MakeGoToStation(st); o.SetStopLocation(OrderStopLocation::FarEnd);
				Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle2, n++, o);
			}
			CommandCost back = Command<Commands::AddReturnOrders>::Do(DoCommandFlag::Execute, vehicle2);
			const Vehicle *v2 = Vehicle::Get(vehicle2);
			std::string list;
			for (VehicleOrderID i = 0; i < v2->GetNumOrders(); i++) list += fmt::format(" {}", v2->GetOrder(i)->GetDestination().ToStationID() == s1 ? 1 : v2->GetOrder(i)->GetDestination().ToStationID() == s2 ? 2 : 3);
			expect(back.Succeeded() && list == " 1 2 3 2", fmt::format("return trip button: the orders are now{}", list));
			CommandCost back2 = Command<Commands::AddReturnOrders>::Do(DoCommandFlag::Execute, vehicle2);
			list.clear();
			for (VehicleOrderID i = 0; i < v2->GetNumOrders(); i++) list += fmt::format(" {}", v2->GetOrder(i)->GetDestination().ToStationID() == s1 ? 1 : v2->GetOrder(i)->GetDestination().ToStationID() == s2 ? 2 : 3);
			expect(back2.Succeeded() && list == " 1 2 3 2 3 2", fmt::format("pressing it again on 1 2 3 2 gives{}", list));
			CommandCost rev = Command<Commands::ReverseOrders>::Do(DoCommandFlag::Execute, vehicle2);
			list.clear();
			for (VehicleOrderID i = 0; i < v2->GetNumOrders(); i++) list += fmt::format(" {}", v2->GetOrder(i)->GetDestination().ToStationID() == s1 ? 1 : v2->GetOrder(i)->GetDestination().ToStationID() == s2 ? 2 : 3);
			expect(rev.Succeeded() && list == " 2 3 2 3 2 1", fmt::format("reverse button on 1 2 3 2 3 2 gives{}", list));
			Command<Commands::CloneOrder>::Do(DoCommandFlag::Execute, CO_SHARE, vehicle2, vehicle);
			expect(Command<Commands::ReverseOrders>::Do({}, vehicle2).Failed(), "shared orders can't be reversed");
			Command<Commands::CloneOrder>::Do(DoCommandFlag::Execute, CO_UNSHARE, vehicle2, VehicleID::Invalid());
			Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute, vehicle2, false, false, ClientID::Invalid);
		}

		/* Common stations: a stop of company A that company B may use and extend once A makes it common. */
		StationID common = StationID::Invalid();
		TileIndex stop_a = INVALID_TILE, stop_b = INVALID_TILE;
		VehicleID guest = VehicleID::Invalid();
		TileIndex base2 = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 30) continue;
			auto [slope0, z0] = GetTileSlopeZ(tile);
			if (slope0 != SLOPE_FLAT) continue;
			bool flat = true;
			for (int x = 0; x < 7 && flat; x++) {
				for (int y = 0; y < 4 && flat; y++) {
					TileIndex t = TileAddXY(tile, x, y);
					auto [s2, z2] = GetTileSlopeZ(t);
					flat = s2 == SLOPE_FLAT && z2 == z0 && IsTileType(t, TileType::Clear);
				}
			}
			if (flat) { base2 = tile; break; }
		}
		if (base2 == INVALID_TILE) {
			expect(false, "a flat place for the common station");
		} else {
			/* Same layout as before, moved to the second place: x 14..19 becomes 0..5, y 8..10 becomes 0..2. */
			auto at = [&](int x, int y) { return TileAddXY(base2, x - 14, y - 8); };
			auto road = [&](CompanyID c, int x, int y, RoadBits bits) {
				Backup<CompanyID> cc(_current_company, c);
				CommandCost r = Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(x, y), bits, ROADTYPE_ROAD, DisallowedRoadDirections{}, TownID::Invalid());
				cc.Restore();
				return r.Succeeded();
			};
			bool loop = true;
			for (int x = 15; x <= 18; x++) loop &= road(b, x, 8, ROAD_X);
			loop &= road(b, 14, 8, RoadBits{RoadBit::SW, RoadBit::SE});
			loop &= road(b, 14, 9, ROAD_Y);
			loop &= road(b, 14, 10, RoadBits{RoadBit::NW, RoadBit::SW});
			for (int x = 15; x <= 18; x++) loop &= road(a, x, 10, ROAD_X);
			expect(loop, "roads for the common station: company B above, company A below");
			ok &= check("depot of company B for the common station", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, at(19, 8), ROADTYPE_ROAD, DiagDirection::NE));
			ok &= check("stop of company B", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(16, 8), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
			expect(as(a, [&] { return Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(16, 10), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false); }).Succeeded(), "stop of company A");
			common = GetStationIndex(at(16, 10));
			auto [cost3, vehicle3, rc3, rm3, cc3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(19, 8), engine, true, INVALID_CARGO, ClientID::Invalid);
			if (check("road vehicle of company B for the common station", cost3)) {
				stop_a = at(16, 10);
				stop_b = at(17, 10);
				guest = vehicle3;
				Order own; own.MakeGoToStation(GetStationIndex(at(16, 8))); own.SetStopLocation(OrderStopLocation::FarEnd);
				Order other; other.MakeGoToStation(common); other.SetStopLocation(OrderStopLocation::FarEnd);
				ok &= check("order to its own stop", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle3, 0, own));
				expect(Command<Commands::InsertOrder>::Do({}, vehicle3, 1, other).Failed(), "no order to a private stop of company A");
				expect(Command<Commands::BuildRoadStop>::Do({}, at(17, 10), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, common, false).Failed(), "company B can't extend the private stop of company A");
				expect(Command<Commands::SetStationShared>::Do({}, common, true).Failed(), "company B can't make the stop of company A common");
				expect(as(a, [&] { return Command<Commands::SetStationShared>::Do(DoCommandFlag::Execute, common, true); }).Succeeded() && Station::Get(common)->shared, "company A makes its stop common");
				ok &= check("now company B may send its vehicle there", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle3, 1, other));
				CommandCost extend = Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(17, 10), 1, 1, stop_type, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, common, false);
				const bool is_station = IsTileType(at(17, 10), TileType::Station);
				expect(extend.Succeeded() && is_station && GetStationIndex(at(17, 10)) == common && GetTileOwner(at(17, 10)) == a,
					fmt::format("company B extends the common stop; the new part belongs to the station of company A (build: {}, station {} owner {}, common {} owner {})",
						extend.Succeeded() ? "ok" : GetString(extend.GetErrorMessage()), is_station ? GetStationIndex(at(17, 10)).base() : 9999, is_station ? GetTileOwner(at(17, 10)).base() : 99, common.base(), a.base()));
				CommandCost remove = Command<Commands::RemoveRoadStop>::Do({}, at(16, 10), 1, 1, stop_type, false);
				expect(remove.Failed(), fmt::format("company B can't remove parts of the common stop (current company {}, tile owner {})", _current_company.base(), GetTileOwner(at(16, 10)).base()));
				{
					/* Stops reserved for whoever built them. */
					auto reserve = [&](CompanyID c, TileIndex t, bool on, DoCommandFlags flags = DoCommandFlag::Execute) {
						return as(c, [&] { return Command<Commands::SetRoadStopReserved>::Do(flags, common, t, 1, 1, on); }).Succeeded();
					};
					expect(!reserve(b, at(16, 10), true) && !reserve(a, at(17, 10), true), "nobody reserves a stop another company built");
					expect(reserve(b, at(17, 10), true) && !CanCompanyUseRoadStop(at(17, 10), a) && CanCompanyUseRoadStop(at(17, 10), b), "company B reserves its stop in the station of company A, which can't use it");
					expect(reserve(b, at(17, 10), false) && CanCompanyUseRoadStop(at(17, 10), a), "company B opens it again");
					expect(Command<Commands::RemoveRoadStop>::Do({}, at(17, 10), 1, 1, stop_type, false).Succeeded(), "company B may remove the stop it built");
					expect(reserve(a, at(16, 10), true) && Command<Commands::InsertOrder>::Do({}, vehicle3, 2, other).Succeeded(), "with one stop reserved for company A, company B still has its own");
					as(a, [&] { return Command<Commands::SetRoadStopReserved>::Do(DoCommandFlag::Execute, common, TileIndex{}, 0, 0, true); });
					RoadStop *mine = RoadStop::GetByTile(at(17, 10), stop_type);
					expect(!mine->reserved && mine->builder == b, "reserving all stops of company A leaves that of company B alone");
					mine->builder = a;
					mine->reserved = true;
					expect(Command<Commands::InsertOrder>::Do({}, vehicle3, 2, other).Failed(), "no orders to a station with all stops reserved for others");
					mine->builder = b;
					mine->reserved = false;
					expect(as(b, [&] { return Command<Commands::SetStationFee>::Do({}, common, 5); }).Failed() && as(a, [&] { return Command<Commands::SetStationFee>::Do({}, common, STATION_FEE_MAX_LEVEL + 1); }).Failed(), "company B can't change the fee of the station, and it has a limit");
					expect(as(a, [&] { return Command<Commands::SetStationFee>::Do(DoCommandFlag::Execute, common, 15); }).Succeeded() && GetStationFeeFor(Station::Get(common), b, VehicleType::Road) == GetStationFee(15, VehicleType::Road) && GetStationFeeFor(Station::Get(common), a, VehicleType::Road) == 0, fmt::format("one and a half times the normal fee is {} for each stop, nothing for the owner", GetStationFee(15, VehicleType::Road)));
				}
				CommandCost priv = as(a, [&] { return Command<Commands::SetStationShared>::Do(DoCommandFlag::Execute, common, false); });
				CommandCost order_after = Command<Commands::InsertOrder>::Do({}, vehicle3, 2, other);
				expect(priv.Succeeded() && order_after.Failed(), fmt::format("private again: no new orders of company B (private {}, order {})", priv.Succeeded(), order_after.Succeeded()));
				as(a, [&] { return Command<Commands::SetStationShared>::Do(DoCommandFlag::Execute, common, true); });
				ok &= check("start the vehicle to the common stop", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle3, false));
			}
		}
		cur_company.Restore();
		if (!ok) log("FAIL some checks of the toll test failed");

		_toll_test = std::make_unique<TollTestState>();
		_toll_test->file = std::move(file);
		_toll_test->booth = at(9, 0);
		_toll_test->owner = a;
		_toll_test->bus = vehicle;
		_toll_test->common_station = common;
		_toll_test->stop_a = stop_a;
		_toll_test->stop_b = stop_b;
		_toll_test->guest = guest;
		_toll_test->stop_type = stop_type;
		_toll_test->ok = ok;
		_toll_test->phase_ticks = static_cast<int>(std::max<uint>(ticks, 1500));
		_toll_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchTollTest(); });
		_toll_test->Log(fmt::format("INFO watching the road vehicle for 3 phases of {} ticks", _toll_test->phase_ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "gameplay") {
		/* Deep stations and escalators, upkeep, water leaks and a town asking for a metro. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID company = comp->index;
		comp->money = INT64_MAX / 4;
		Backup<CompanyID> cur_company(_current_company, company);
		const RailType rt = RAILTYPE_RAIL;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};

		/* The biggest town. */
		Town *town = nullptr;
		for (Town *t : Town::Iterate()) if (town == nullptr || t->cache.population > town->cache.population) town = t;
		if (town == nullptr) {
			log("FAIL no town");
			return true;
		}
		log(fmt::format("INFO town {} with {} inhabitants", town->index, town->cache.population));

		/* The town asks for a metro, when it is big enough. */
		if (town->cache.population >= TOWN_METRO_MIN_POPULATION) {
			town->metro_state = TownMetroState::None;
			for (int i = 0; i < 400 && town->metro_state == TownMetroState::None; i++) UndergroundMonthlyLoop();
			expect(town->metro_state == TownMetroState::Requested, "the big town asked for a metro");
		} else {
			log("INFO the biggest town is too small to ask for a metro by itself; asking for it");
		}
		town->metro_state = TownMetroState::Requested;

		/* An underground station six levels below the town centre. */
		Station *st = nullptr;
		int depth = 0;
		for (int r = 0; r < 8 && st == nullptr; r++) {
			for (int dx = -r; dx <= r && st == nullptr; dx++) {
				for (int dy = -r; dy <= r && st == nullptr; dy++) {
					const TileIndex o = TileAddWrap(town->xy, dx, dy);
					if (o == INVALID_TILE || DistanceFromEdge(o) < 6) continue;
					int z = INT_MAX;
					for (int i = 0; i < 3; i++) z = std::min(z, GetTileZ(TileAddXY(o, i, 0)));
					const int level = std::max(z - 6, Map::BottomLevel());
					const TileIndex ug = TileOnLayer(o, GetLevelLayer(level));
					if (Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, ug, rt, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Failed()) continue;
					st = Station::GetByTile(ug);
					depth = GetTileZ(o) - level;
				}
			}
		}
		if (st == nullptr) {
			log("FAIL could not build an underground station near the town");
			return true;
		}
		expect(GetStationDepth(st) == depth, fmt::format("the station is {} levels deep (expected {})", GetStationDepth(st), depth));
		const int penalty = GetStationDepthPenalty(st);
		expect(penalty == std::min(depth * STATION_DEPTH_PENALTY_PER_LEVEL, STATION_DEPTH_PENALTY_MAX), fmt::format("passengers take {} rating points off for the depth", penalty));

		/* Escalators: priced by depth, cut the penalty, only once. */
		CommandCost esc = Command<Commands::BuildStationEscalators>::Do(DoCommandFlag::Execute, st->index);
		expect(esc.Succeeded() && esc.GetCost() == _price[Price::ClearRocks] * 20 * depth, fmt::format("escalators cost {} (expected {})", esc.Succeeded() ? esc.GetCost() : Money{-1}, _price[Price::ClearRocks] * 20 * depth));
		expect(st->escalators && GetStationDepthPenalty(st) == penalty / ESCALATOR_PENALTY_DIVISOR, fmt::format("with escalators the penalty drops to {}", GetStationDepthPenalty(st)));
		expect(Command<Commands::BuildStationEscalators>::Do({}, st->index).Failed(), "escalators cannot be installed twice");

		/* No escalators on the surface. */
		for (TileIndex t = TileXY(10, 10); t < Map::Size(); t++) {
			if (!IsTileType(t, TileType::Clear) || GetTileSlope(t) != SLOPE_FLAT || DistanceFromEdge(t) < 4) continue;
			if (Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, t, rt, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Failed()) continue;
			expect(Command<Commands::BuildStationEscalators>::Do({}, GetStationIndex(t)).Failed(), "a surface station cannot get escalators");
			break;
		}

		/* Upkeep: charged every month for everything underground, dearer the deeper. */
		{
			Money expected = 0;
			for (TileIndex t : Map::IterateUnderground()) {
				if ((IsTileType(t, TileType::Station) || IsTileType(t, TileType::Railway)) && GetTileOwner(t) == company) expected += GetUndergroundMaintenanceCost(t);
			}
			const Money before = comp->money;
			const uint leaks = _underground_leak_count;
			UndergroundMonthlyLoop();
			const Money paid = before - comp->money;
			expect(expected > 0 && (paid == expected || _underground_leak_count != leaks), fmt::format("monthly upkeep of the underground: paid {} (expected {})", paid, expected));
		}

		/* The town gets its metro once the station is served, and pays a bonus. */
		{
			for (const CargoSpec *cs : CargoSpec::Iterate()) {
				if (!cs->IsValid() || !IsCargoInClass(cs->Index(), CargoClass::Passengers)) continue;
				GoodsEntry &ge = st->goods[cs->Index()];
				ge.status.Set(GoodsEntry::State::Rating);
				ge.last_age = 0;
			}
			const int rating_before = town->ratings[company];
			const Money before = comp->money;
			UndergroundMonthlyLoop();
			expect(town->metro_state == TownMetroState::Opened, "serving the station opens the town's metro");
			expect(comp->money > before && town->ratings[company] > rating_before, fmt::format("the town paid a bonus (money {} -> {}) and its rating went up ({} -> {})", before, comp->money, rating_before, town->ratings[company]));
		}

		/* Water leaks: only into tunnels close below water. */
		{
			TileIndex sea = INVALID_TILE;
			for (uint y = 6; y + 10 < Map::SizeY() && sea == INVALID_TILE; y++) {
				for (uint x = 6; x + 26 < Map::SizeX() && sea == INVALID_TILE; x++) {
					bool all = true;
					for (int i = 0; i < 20 && all; i++) for (int j = 0; j < 4 && all; j += 3) {
						const TileIndex t = TileXY(x + i, y + j);
						all = IsTileType(t, TileType::Water) && GetTileZ(t) == 0;
					}
					if (all) sea = TileXY(x, y);
				}
			}
			if (sea == INVALID_TILE) {
				log("INFO no open sea for the leak test");
			} else {
				const TileIndex deep_a = TileOnLayer(sea, GetLevelLayer(-5));
				const TileIndex deep_b = TileOnLayer(TileAddXY(sea, 19, 0), GetLevelLayer(-5));
				expect(Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, deep_b, deep_a, rt, Track::X, false, false).Succeeded(), "rails five levels below the sea");
				uint leaks = _underground_leak_count;
				for (int i = 0; i < 200; i++) UndergroundMonthlyLoop();
				expect(_underground_leak_count == leaks, fmt::format("no leaks deep below the sea in 200 months ({})", _underground_leak_count - leaks));

				const TileIndex shallow_a = TileOnLayer(TileAddXY(sea, 0, 3), GetLevelLayer(-2));
				const TileIndex shallow_b = TileOnLayer(TileAddXY(sea, 19, 3), GetLevelLayer(-2));
				CommandCost shallow = Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, shallow_b, shallow_a, rt, Track::X, false, false);
				expect(shallow.Succeeded(), "rails two levels below the sea");
				const Money before = comp->money;
				leaks = _underground_leak_count;
				for (int i = 0; i < 200 && _underground_leak_count == leaks; i++) UndergroundMonthlyLoop();
				expect(_underground_leak_count > leaks && comp->money < before, fmt::format("water leaked into the shallow tunnel ({} leaks)", _underground_leak_count - leaks));
			}
		}

		cur_company.Restore();
		log(fmt::format("RESULT {}: gameplay test", ok ? "PASS" : "FAIL"));
		file.reset();
		_exit_game = true;
		return true;
	}

	if (argv.size() > 1 && argv[1] == "stress") {
		/* Everything at once on a high level inside a hill, a middle level and the deepest level. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		Company::Get(company)->money = INT64_MAX / 4;
		Backup<CompanyID> cur_company(_current_company, company);
		RailType rt = RAILTYPE_RAIL;
		const RoadType road = ROADTYPE_ROAD;
		bool ok = true;
		log(fmt::format("INFO map {}x{}, {} layers: levels {} to {}", Map::SizeX(), Map::SizeY(), Map::LayerCount(), Map::TopLevel(), Map::BottomLevel()));

		constexpr int W = 13, H = 12;
		std::vector<TileIndex> used;
		auto area_min_z = [&](TileIndex o) {
			int m = INT_MAX;
			/* Under water a level of rock must be left: count water one level lower. */
			for (int x = 0; x < W; x++) for (int y = 0; y < H; y++) {
				const TileIndex t = TileAddXY(o, x, y);
				m = std::min(m, GetTileZ(t) - (IsTileType(t, TileType::Water) ? 1 : 0));
			}
			return m;
		};
		auto free_origin = [&](TileIndex o) {
			if (DistanceFromEdge(o) < 4 || TileX(o) + W + 4 >= Map::SizeX() || TileY(o) + H + 4 >= Map::SizeY()) return false;
			for (TileIndex u : used) if (Delta(TileX(u), TileX(o)) < W + 4 && Delta(TileY(u), TileY(o)) < H + 4) return false;
			return true;
		};
		/* The highest area, then any areas for the middle and the deepest levels. */
		TileIndex high = INVALID_TILE;
		int high_z = -1;
		/* Look at fewer places on big maps, or the search takes minutes. */
		const uint scan_step = std::max(3u, Map::SizeX() / 85);
		for (uint y = 4; y + H + 4 < Map::SizeY(); y += scan_step) {
			for (uint x = 4; x + W + 4 < Map::SizeX(); x += scan_step) {
				TileIndex o = TileXY(x, y);
				int z = area_min_z(o);
				if (z > high_z) { high_z = z; high = o; }
			}
		}
		struct Site { TileIndex origin; int level; std::string name; };
		std::vector<Site> sites;
		if (high != INVALID_TILE && high_z >= 2) {
			sites.push_back({high, high_z - 1, "high level inside a hill"});
			used.push_back(high);
		} else {
			log("INFO no hill high enough for the high level");
		}
		const int mid_level = ((high_z >= 2 ? high_z - 1 : 0) + Map::BottomLevel()) / 2;
		for (int want : {mid_level, Map::BottomLevel()}) {
			bool found = false;
			for (uint y = 8; y + H + 4 < Map::SizeY() && !found; y += scan_step + 2) {
				for (uint x = 8; x + W + 4 < Map::SizeX(); x += scan_step + 2) {
					TileIndex o = TileXY(x, y);
					if (!free_origin(o) || area_min_z(o) <= want + 1) continue; // Room for the ramp up, one level higher.
					sites.push_back({o, want, want == Map::BottomLevel() ? "deepest level" : "middle level"});
					used.push_back(o);
					found = true;
					break;
				}
			}
		}

		/* Electrified rails when the company may build them. */
		if (HasRailTypeAvail(company, RAILTYPE_ELECTRIC)) rt = RAILTYPE_ELECTRIC;
		log(fmt::format("INFO building with {} rails", rt == RAILTYPE_ELECTRIC ? "electrified" : "normal"));

		auto new_stress = std::make_unique<StressTestState>();
		for (const Site &site : sites) {
			const uint layer = GetLevelLayer(site.level);
			auto at = [&](int x, int y) { return TileOnLayer(TileAddXY(site.origin, x, y), layer); };
			const std::string where = fmt::format("{} (level {}, tile Y {})", site.name, site.level, TileY(at(0, 0)));
			log(fmt::format("INFO == {} at {}x{}", where, TileX(site.origin), TileY(site.origin)));
			auto c = [&](std::string_view what, const CommandCost &cost) {
				bool r = check(fmt::format("{}: {}", site.name, what), cost);
				ok &= r;
				return r;
			};

			/* Main line: depot, path signal, station, waypoint, path signal, depot. */
			c("depot west", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, 0), rt, DiagDirection::SW));
			c("main line", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(11, 0), at(1, 0), rt, Track::X, false, false));
			c("depot east", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(12, 0), rt, DiagDirection::NE));
			c("station", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(4, 0), rt, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false));
			c("waypoint", Command<Commands::BuildRailWaypoint>::Do(DoCommandFlag::Execute, at(9, 0), Axis::X, 1, 1, STAT_CLASS_WAYP, 0, StationID::Invalid(), false));
			c("path signal", Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, at(2, 0), Track::X, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Path, 0, 0));
			c("block signal", Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, at(11, 0), Track::X, SignalType::Block, SignalVariant::Semaphore, false, false, false, SignalType::Block, SignalType::Path, 0, 0));
			/* Curves, a junction and a crossing. */
			c("curves", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(2, 2), rt, Track::Upper, false));
			c("opposite curve", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(2, 2), rt, Track::Lower, false));
			c("junction", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(5, 2), at(4, 2), rt, Track::X, false, false));
			c("junction branch", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(4, 2), rt, Track::Left, false));
			c("crossing", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(5, 2), rt, Track::Y, false));
			/* A bridge over another rail. */
			c("rail under the bridge", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(6, 5), at(6, 3), rt, Track::Y, false, false));
			c("bridge", Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute, at(9, 4), at(3, 4), TransportType::Rail, 0, rt, INVALID_ROADTYPE));
			c("rails to the bridge", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(2, 4), at(1, 4), rt, Track::X, false, false));
			/* A road with a depot at each end and a drive-through bus stop. */
			bool road_ok = true;
			for (int x = 1; x <= 10; x++) road_ok &= Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(x, 7), ROAD_X, road, DisallowedRoadDirections{}, TownID::Invalid()).Succeeded();
			log(fmt::format("{} {}: road", road_ok ? "OK  " : "FAIL", site.name));
			ok &= road_ok;
			c("road depot west", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, at(0, 7), road, DiagDirection::SW));
			c("road depot east", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, at(11, 7), road, DiagDirection::NE));
			c("bus stop", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(5, 7), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, road, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
			/* A ramp down and a ramp up, where there is a level for them. */
			c("rails to the ramp down", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(3, 9), at(1, 9), rt, Track::X, false, false));
			CommandCost down = Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, at(4, 9), rt, DiagDirection::Invalid);
			if (site.level == Map::BottomLevel()) {
				log(fmt::format("{} {}: a ramp down from the deepest level is refused", down.Failed() ? "OK  " : "FAIL", site.name));
				ok &= down.Failed();
			} else {
				c("ramp down", down);
			}
			c("rails to the ramp up", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(8, 11), at(6, 11), rt, Track::X, false, false));
			TileIndex up_start;
			DiagDirection up_dir;
			CommandCost up = FindLayerRampUp(at(9, 11), up_start, up_dir, TransportType::Rail, RoadTramType::Road);
			if (up.Succeeded()) up = Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, up_start, rt, up_dir);
			log(fmt::format("{} {}: ramp up{}", up.Succeeded() || site.level == sites[0].level ? "OK  " : "FAIL", site.name, up.Succeeded() ? "" : fmt::format(" refused: {}", GetString(up.GetErrorMessage()))));
			if (site.level != sites[0].level) ok &= up.Succeeded();
			/* Dig out a small cavern with the dig tool: only rock is dug, and only once. */
			{
				const Money expected = GetExcavationCost(at(11, 9)) + GetExcavationCost(at(12, 9)) + GetExcavationCost(at(11, 10)) + GetExcavationCost(at(12, 10));
				CommandCost dig = Command<Commands::DigUnderground>::Do(DoCommandFlag::Execute, at(12, 10), at(11, 9), false);
				const bool dug = dig.Succeeded() && IsTileType(at(11, 9), TileType::Rock) && IsRockExcavated(at(11, 9)) && IsRockExcavated(at(12, 10));
				log(fmt::format("{} {}: dig out a 2x2 cavern for {} (expected {})", dug && dig.GetCost() == expected ? "OK  " : "FAIL", site.name, dig.Succeeded() ? dig.GetCost() : -1, expected));
				ok &= dug && dig.GetCost() == expected;
				CommandCost again = Command<Commands::DigUnderground>::Do({}, at(12, 10), at(11, 9), false);
				log(fmt::format("{} {}: digging it again finds nothing to dig", again.Failed() ? "OK  " : "FAIL", site.name));
				ok &= again.Failed();
				CommandCost keep = Command<Commands::DigUnderground>::Do(DoCommandFlag::Execute, at(1, 0), at(12, 0), false);
				log(fmt::format("{} {}: digging over the main line leaves it alone", IsRailDepotTile(at(0, 0)) && IsTileType(at(5, 0), TileType::Station) && keep.Failed() ? "OK  " : "FAIL", site.name));
				ok &= keep.Failed();
			}
			UpdateSignalsInBuffer();

			/* A train between the station and the waypoint, and a bus to the bus stop. */
			auto [tcost, train, t1, t2, t3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
			if (c("train", tcost)) {
				const StationID station = GetStationIndex(at(4, 0));
				const StationID waypoint = GetStationIndex(at(9, 0));
				Order a; a.MakeGoToStation(station);
				Order b; b.MakeGoToWaypoint(waypoint);
				c("train order station", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, train, 0, a));
				c("train order waypoint", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, train, 1, b));
				c("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, train, false));
				new_stress->vehicles.push_back({train, fmt::format("train on the {}", site.name), {station, waypoint}, {}});
			}
			auto [bcost, bus, b1, b2, b3] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 7), FindRoadEngine(company, road), true, INVALID_CARGO, ClientID::Invalid);
			if (c("bus", bcost)) {
				const StationID stop = GetStationIndex(at(5, 7));
				Order a; a.MakeGoToStation(stop);
				a.SetStopLocation(OrderStopLocation::FarEnd); // Only trains choose where to stop.
				c("bus order", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, bus, 0, a));
				c("start bus", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, bus, false));
				new_stress->vehicles.push_back({bus, fmt::format("bus on the {}", site.name), {stop}, {}});
			}
			UpdateSignalsInBuffer();
			MakeTileScreenshot(at(6, 5), 800, 500, fmt::format("ug_stress_{}", sites.size() > 0 ? &site - &sites[0] : 0));
			{
				const TileIndex surface = TileOnLayer(at(5, 0), MAP_LAYER_SURFACE);
				const bool seen = GetUndergroundXrayTracks(surface) != 0;
				log(fmt::format("{} {}: from the surface the line below is seen ({} layers stored there)", seen ? "OK  " : "FAIL", site.name, Map::StoredLayersBelow(surface).size()));
				ok &= seen;
				MakeTileScreenshot(surface, 800, 500, fmt::format("ug_stress_xray_{}", &site - &sites[0]));
				_underground_see_through = true;
				MakeTileScreenshot(surface, 800, 500, fmt::format("ug_stress_faded_{}", &site - &sites[0]));
				_underground_see_through = false;
			}
		}
		/* Digging costs more deeper down, and three times as much below water, where a level of rock must be left. */
		{
			if (sites.size() >= 3) {
				const TileIndex surface = sites[0].origin;
				const int z = GetTileZ(surface);
				const Money shallow = GetExcavationCost(TileOnLayer(surface, GetLevelLayer(z - 1)));
				const Money deep = GetExcavationCost(TileOnLayer(surface, GetLevelLayer(z - 9)));
				log(fmt::format("{} digging 8 levels deeper costs more ({} at depth 1, {} at depth 9)", deep > shallow ? "OK  " : "FAIL", shallow, deep));
				ok &= deep > shallow;
			}
			TileIndex sea = INVALID_TILE;
			for (TileIndex t : Map::Iterate()) {
				if (DistanceFromEdge(t) > 4 && IsTileType(t, TileType::Water) && IsSea(t) && GetTileZ(t) == 0) { sea = t; break; }
			}
			if (sea == INVALID_TILE) {
				log("INFO no sea on this map for the water checks");
			} else {
				CommandCost right_below = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(sea, GetLevelLayer(-1)));
				log(fmt::format("{} digging right below the sea is refused: {}", right_below.Failed() ? "OK  " : "FAIL", right_below.Failed() ? GetString(right_below.GetErrorMessage()) : ""));
				ok &= right_below.Failed();
				const TileIndex below = TileOnLayer(sea, GetLevelLayer(-2));
				CommandCost one_rock = Command<Commands::LandscapeClear>::Do({}, below);
				log(fmt::format("{} digging below the sea with a level of rock left is allowed, for {}", one_rock.Succeeded() ? "OK  " : "FAIL", one_rock.Succeeded() ? one_rock.GetCost() : -1));
				ok &= one_rock.Succeeded() && IsUnderWater(below);
			}
		}
		cur_company.Restore();
		if (sites.size() < 3) {
			log(fmt::format("FAIL only {} of 3 sites found", sites.size()));
			ok = false;
		}

		new_stress->file = std::move(file);
		new_stress->ticks_left = ticks;
		new_stress->ok = ok;
		_stress = std::move(new_stress);
		_stress_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchStressTest(); });
		_stress->Log(fmt::format("INFO watching {} vehicles for {} ticks", _stress->vehicles.size(), ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "autotunnel") {
		/* The automatic tunnel: a straight line of flat land, a depot at both ends, and a train from one to the other. */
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
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 10000000);
		const RailType rt = RAILTYPE_RAIL;
		static constexpr int LENGTH = 24; ///< Tiles from the west depot to the east depot.
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			const int z = GetTileZ(tile);
			if (z < 4) continue;
			bool good = true;
			for (int x = 0; x < LENGTH && good; x++) {
				const TileIndex t = TileAddXY(tile, x, 0);
				auto [tileh, tz] = GetTileSlopeZ(t);
				good = tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no straight line of flat land");
			cur_company.Restore();
			return true;
		}
		auto at = [&](int x) { return TileAddXY(origin, x, 0); };
		const TileIndex a = at(1), b = at(LENGTH - 2);
		log(fmt::format("INFO automatic tunnel from {}x{} to {}x{} at height {}", TileX(a), TileY(a), TileX(b), TileY(b), GetTileZ(a)));
		bool ok = true;
		CommandCost bent = Command<Commands::BuildAutoTunnel>::Do({}, a, TileAddXY(a, 6, 3), rt, 2);
		log(fmt::format("{} not in a straight line: {}", bent.Failed() ? "OK  " : "FAIL", bent.Failed() ? GetString(bent.GetErrorMessage()) : ""));
		ok &= bent.Failed();
		CommandCost short_one = Command<Commands::BuildAutoTunnel>::Do({}, a, at(6), rt, 2);
		log(fmt::format("{} six tiles are too short for two levels down and up: {}", short_one.Failed() ? "OK  " : "FAIL", short_one.Failed() ? GetString(short_one.GetErrorMessage()) : ""));
		ok &= short_one.Failed();
		CommandCost estimate = Command<Commands::BuildAutoTunnel>::Do({}, a, b, rt, 2);
		ok &= check("the whole tunnel can be built", estimate);
		CommandCost built = Command<Commands::BuildAutoTunnel>::Do(DoCommandFlag::Execute, a, b, rt, 2);
		ok &= check("build the automatic tunnel", built);
		log(fmt::format("{} it costs what the test said ({} and {})", built.GetCost() == estimate.GetCost() ? "OK  " : "FAIL", estimate.GetCost(), built.GetCost()));
		ok &= built.GetCost() == estimate.GetCost();
		const int z = GetTileZ(a);
		const uint bottom = GetLevelLayer(z - 2);
		const bool shape = IsTileType(a, TileType::TunnelBridge) && IsTileType(b, TileType::TunnelBridge)
			&& IsTileType(TileOnLayer(at(4), bottom), TileType::TunnelBridge) && IsTileType(TileOnLayer(at(5), bottom), TileType::Railway)
			&& IsTileType(TileOnLayer(at(LENGTH / 2), bottom), TileType::Railway) && IsTileType(TileOnLayer(at(LENGTH - 5), bottom), TileType::TunnelBridge);
		log(fmt::format("{} entrances at both ends, two ramps down to level {}, rail at the bottom and two ramps up", shape ? "OK  " : "FAIL", z - 2));
		ok &= shape;
		CommandCost again = Command<Commands::BuildAutoTunnel>::Do({}, a, b, rt, 2);
		log(fmt::format("{} the same tunnel can't be built twice", again.Failed() ? "OK  " : "FAIL"));
		ok &= again.Failed();
		ok &= check("depot at the west end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW));
		ok &= check("depot at the east end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(LENGTH - 1), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();
		log(fmt::format("{} screenshot of the tunnel", MakeTileScreenshot(TileOnLayer(at(LENGTH / 2), bottom), 640, 400, "ug_autotunnel") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the automatic tunnel failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = false;
		_test->need_layer_changes = true;
		_test->must_reach = at(LENGTH - 1);
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "sharedtracks") {
		/* Shared tracks: one company builds an automatic tunnel, another one puts a depot at both ends and runs a train through it. */
		CompanyID owner_id = _local_company;
		if (!Company::IsValidID(owner_id)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			owner_id = c->index;
		}
		Company *guest = DoStartupNewCompany(false);
		if (guest == nullptr) {
			log("FAIL no second company");
			return true;
		}
		const CompanyID guest_id = guest->index;
		Company::Get(owner_id)->money = std::max<Money>(Company::Get(owner_id)->money, 10000000);
		guest->money = std::max<Money>(guest->money, 10000000);
		const RailType rt = RAILTYPE_RAIL;
		static constexpr int LENGTH = 24;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			const int z = GetTileZ(tile);
			if (z < 4) continue;
			bool good = true;
			for (int x = 0; x < LENGTH && good; x++) {
				const TileIndex t = TileAddXY(tile, x, 0);
				auto [tileh, tz] = GetTileSlopeZ(t);
				good = tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no straight line of flat land");
			return true;
		}
		auto at = [&](int x) { return TileAddXY(origin, x, 0); };
		bool ok = true;
		{
			Backup<CompanyID> cur_company(_current_company, owner_id);
			ok &= check("the owner builds an automatic tunnel", Command<Commands::BuildAutoTunnel>::Do(DoCommandFlag::Execute, at(1), at(LENGTH - 2), rt, 2));
			ok &= check("the tracks start private", CommandCost(Company::Get(owner_id)->open_tracks ? CMD_ERROR : CommandCost()));
			CommandCost too_high = Command<Commands::SetOpenTracks>::Do({}, true, TRACK_FEE_MAX_LEVEL + 1);
			log(fmt::format("{} a fee above the highest level is refused", too_high.Failed() ? "OK  " : "FAIL"));
			ok &= too_high.Failed();
			UpdateSignalsInBuffer();
			cur_company.Restore();
		}
		VehicleID vehicle = VehicleID::Invalid();
		{
			Backup<CompanyID> cur_company(_current_company, guest_id);
			ok &= check("the other company builds a depot at the west end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW));
			ok &= check("the other company builds a depot at the east end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(LENGTH - 1), rt, DiagDirection::NE));
			UpdateSignalsInBuffer();
			auto [build_cost, v, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), FindTrainEngine(guest_id, rt), true, INVALID_CARGO, ClientID::Invalid);
			if (!check("the other company builds a train", build_cost)) {
				cur_company.Restore();
				return true;
			}
			vehicle = v;
			check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
			UpdateSignalsInBuffer();
			cur_company.Restore();
		}
		/* Fee charging by hand: the guest pays, the owner earns. */
		{
			const Money fee = GetTrackFee(10);
			log(fmt::format("{} the normal fee per tile is {}", fee > 0 ? "OK  " : "FAIL", fee));
			ok &= fee > 0;
		}
		if (!ok) log("FAIL some checks of the shared tracks failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = false;
		_test->need_layer_changes = true;
		_test->must_reach = at(LENGTH - 1);
		_test->save_when_done = true;
		_test->share_owner = owner_id;
		_test->share_open_at = 400;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the other company's train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "platforms") {
		/*
		 * Platforms of a common station: company B adds one to the station of company A and its train stops there, and
		 * at the platform of A. The owner's train uses the same platform from the other side, so signals must see both.
		 */
		Company *comp_a = DoStartupNewCompany(false);
		Company *comp_b = DoStartupNewCompany(false);
		if (comp_a == nullptr || comp_b == nullptr) {
			log("FAIL no companies to build with");
			return true;
		}
		const CompanyID a = comp_a->index;
		const CompanyID b = comp_b->index;
		comp_a->money = 100000000;
		comp_b->money = 100000000;
		static bool ok;
		static std::optional<FileHandle> out;
		static uint left, stops_common, stops_own, stops_a;
		static VehicleID train_a, train_b;
		static StationID common, own_a, own_b;
		static bool was_common, was_own, was_a;
		ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		auto as = [&](CompanyID c, auto &&f) {
			Backup<CompanyID> cur_company(_current_company, c);
			CommandCost r = f();
			UpdateSignalsInBuffer();
			cur_company.Restore();
			return r;
		};
		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 44) continue;
			const int z = GetTileZ(tile);
			bool good = z >= 1;
			for (int x = 0; x < 34 && good; x++) for (int y = 0; y < 2 && good; y++) {
				auto [tileh, tz] = GetTileSlopeZ(TileAddXY(tile, x, y));
				good = tileh == SLOPE_FLAT && tz == z && IsTileType(TileAddXY(tile, x, y), TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no flat land");
			return true;
		}
		/* West to east: depot of B, station of B, tracks of B, the common station, tracks of A, station of A, depot of A. */
		auto at = [&](int x, int y = 0) { return TileAddXY(origin, x, y); };
		auto station = [&](CompanyID c, TileIndex t, StationID join) {
			return as(c, [&] { return Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, t, rt, Axis::X, 1, 4, STAT_CLASS_DFLT, 0, join, true); });
		};
		auto rail = [&](CompanyID c, int from, int to) {
			for (int x = from; x <= to; x++) expect(as(c, [&] { return Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(x), rt, Track::X, false); }).Succeeded(), fmt::format("rail {}", x));
		};
		auto signal = [&](CompanyID c, int x, SignalType type, bool twice) {
			CommandCost r = as(c, [&] { return Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, at(x), Track::X, type, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Block, twice ? 1 : 0, 0); });
			expect(r.Succeeded(), fmt::format("signal {}", x));
		};
		expect(station(a, at(15, 1), NEW_STATION).Succeeded(), "A builds a station");
		common = GetStationIndex(at(15, 1));
		expect(station(b, at(15), common).Failed(), "B cannot extend it while it is private");
		expect(as(a, [&] { return Command<Commands::SetStationShared>::Do(DoCommandFlag::Execute, common, true); }).Succeeded(), "A makes it common");
		expect(station(b, at(15), common).Succeeded(), "B adds a platform to it");
		expect(IsRailStationTile(at(15)) && GetStationIndex(at(15)) == common, "the platform belongs to the common station");
		expect(station(b, at(2), NEW_STATION).Succeeded(), "B builds its own station");
		own_b = GetStationIndex(at(2));
		expect(station(a, at(28), NEW_STATION).Succeeded(), "A builds another station");
		own_a = GetStationIndex(at(28));
		rail(b, 1, 1); rail(b, 6, 14); rail(a, 19, 27); rail(a, 32, 32);
		const bool path_signals = argv.size() > 3;
		signal(b, 13, path_signals ? SignalType::Path : SignalType::Block, path_signals);
		signal(a, 20, path_signals ? SignalType::Path : SignalType::Block, path_signals);
		expect(as(b, [&] { return Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW); }).Succeeded(), "depot of B");
		expect(as(a, [&] { return Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(33), rt, DiagDirection::NE); }).Succeeded(), "depot of A");
		auto train = [&](CompanyID c, TileIndex depot, StationID first, StationID second) {
			VehicleID id = VehicleID::Invalid();
			expect(as(c, [&] {
				auto [cost, v, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, FindTrainEngine(c, rt), true, INVALID_CARGO, ClientID::Invalid);
				id = v;
				return cost;
			}).Succeeded(), "train");
			for (VehicleOrderID n = 0; n < 2; n++) {
				Order order;
				order.MakeGoToStation(n == 0 ? first : second);
				order.SetStopLocation(OrderStopLocation::FarEnd);
				CommandCost r = as(c, [&] { return Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, id, n, order); });
				expect(r.Succeeded(), fmt::format("order {} of company {}", n + 1, c));
			}
			expect(as(c, [&] { return Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, id, false); }).Succeeded(), "start");
			return id;
		};
		train_b = train(b, at(0), common, own_b);
		train_a = train(a, at(33), common, own_a);
		left = ticks;
		stops_common = stops_own = stops_a = 0;
		was_common = was_own = was_a = false;
		out = std::move(file);
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) {
			if (left == 0) return;
			left--;
			auto say = [](bool good, const std::string &what) {
				fmt::print(*out, "{} {}\n", good ? "OK  " : "FAIL", what);
				fflush(*out);
				ok &= good;
			};
			const Train *tb = Train::GetIfValid(train_b);
			const Train *ta = Train::GetIfValid(train_a);
			const bool crashed = ta == nullptr || tb == nullptr || ta->vehstatus.Test(VehState::Crashed) || tb->vehstatus.Test(VehState::Crashed);
			if (!crashed) {
				auto count = [](const Train *t, StationID st, bool &was, uint &n) {
					const bool now = t->current_order.IsType(OT_LOADING) && t->last_station_visited == st;
					if (now && !was) n++;
					was = now;
				};
				count(tb, common, was_common, stops_common);
				count(tb, own_b, was_own, stops_own);
				count(ta, common, was_a, stops_a);
			}
			if (!crashed && left > 0) return;
			left = 0;
			say(!crashed, "the trains did not crash");
			say(stops_common >= 2 && stops_own >= 2, fmt::format("the train of B stopped {} times at the common station and {} at its own", stops_common, stops_own));
			say(stops_a >= 2, fmt::format("the train of A stopped {} times at the common station", stops_a));
			fmt::print(*out, "RESULT {}: platforms test\n", ok ? "PASS" : "FAIL");
			out.reset();
			_exit_game = true;
		});
		return true;
	}

	if (argv.size() > 1 && argv[1] == "tunnelsignals") {
		/* Trains going round and round over a bridge and through a tunnel with signals: there has to be more than one in each. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID company = comp->index;
		comp->money = 100000000;
		static bool ok;
		static std::optional<FileHandle> out;
		static uint left, most_bridge, most_tunnel, closest, lowest;
		static std::vector<VehicleID> trains;
		static std::map<VehicleID, uint> visits;
		static std::map<VehicleID, bool> was_loading;
		static TileIndex bridge, tunnel;
		ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		Backup<CompanyID> cur_company(_current_company, company);
		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		int tries = 0;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 45 || GetTileZ(tile) < 2) continue;
			bool good = true;
			for (int y = 0; y < 11 && good; y++) for (int x = 0; x < 36 && good; x++) {
				const TileIndex t = TileAddXY(tile, x, y);
				good = (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && Delta(GetTileZ(t), GetTileZ(tile)) < 3;
			}
			if (!good) continue;
			std::get<0>(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute, TileAddXY(tile, 36, 11), tile, false, LevelMode::Level));
			for (int y = 0; y < 11 && good; y++) for (int x = 0; x < 36 && good; x++) good = GetTileSlope(TileAddXY(tile, x, y)) == SLOPE_FLAT;
			if (good) { origin = TileAddXY(tile, 1, 2); break; }
			if (++tries > 50) break;
		}
		if (origin == INVALID_TILE) {
			log("FAIL no land");
			return true;
		}
		for (Town *t : Town::Iterate()) t->ratings[company] = RATING_MAXIMUM; // The trees that were felled.
		auto at = [&](int x, int y) { return TileAddXY(origin, x, y); };
		auto rail = [&](int x, int y, Track track) { expect(Command<Commands::BuildRail>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, at(x, y), rt, track, false).Succeeded(), fmt::format("rail {} {}", x, y)); };
		std::get<0>(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute, at(22, 7), at(14, 4), false, LevelMode::Raise));
		expect(Command<Commands::BuildTunnel>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, at(22, 5), TransportType::Rail, rt, INVALID_ROADTYPE).Succeeded(), "a tunnel");
		expect(Command<Commands::BuildBridge>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, at(26, 0), at(10, 0), TransportType::Rail, 0, rt, INVALID_ROADTYPE).Succeeded(), "a bridge");
		bridge = at(10, 0);
		tunnel = at(22, 5);
		if (!IsTunnelTile(tunnel) || !IsBridgeTile(bridge)) {
			log("RESULT FAIL: signals in tunnels");
			return true;
		}
		const TileIndex tunnel_end = GetOtherTunnelEnd(tunnel);
		expect(TileX(tunnel_end) == TileX(at(13, 5)), "the tunnel goes through the hill");
		expect(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(7, -1), rt, DiagDirection::SE).Succeeded(), "depot");
		{
			auto cc = Command<Commands::BuildRailStation>::Do(DoCommandFlags{DoCommandFlag::Execute, DoCommandFlag::Auto}, at(28, 0), rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, NEW_STATION, true);
			ok &= check("a station", cc);
			if (cc.Failed()) {
				log(fmt::format("RESULT FAIL: signals in tunnels, slope {} {} types {} {}", static_cast<uint>(GetTileSlope(at(28, 0))), static_cast<uint>(GetTileSlope(at(29, 0))), to_underlying(GetTileType(at(28, 0))), to_underlying(GetTileType(at(29, 0)))));
				return true;
			}
		}
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(7, 5), rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "another station");
		for (int x : {6, 7, 8, 9, 27, 30}) rail(x, 0, Track::X);
		for (int x : {6, 9, 10, 11, 12, 23, 24, 25, 26, 27, 28, 29, 30}) rail(x, 5, Track::X);
		for (int y = 1; y < 5; y++) { rail(5, y, Track::Y); rail(31, y, Track::Y); }
		rail(5, 0, Track::Lower);
		rail(31, 0, Track::Right);
		rail(5, 5, Track::Left);
		rail(31, 5, Track::Upper);
		rail(7, 0, Track::Left);
		auto signal = [&](TileIndex tile, Track track, uint sides) {
			for (uint cycles = 0; cycles < 3; cycles++) {
				Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, tile, track, SignalType::PathOneWay, SignalVariant::Electric, false, false, false, SignalType::PathOneWay, SignalType::PathOneWay, 0, 0);
				if (GetPresentSignals(tile) == sides) return;
			}
			expect(false, "signal the right way");
		};
		signal(at(27, 0), Track::X, SignalAlongTrackdir(Trackdir::X_SW));
		signal(at(30, 0), Track::X, SignalAlongTrackdir(Trackdir::X_SW));
		signal(at(26, 5), Track::X, SignalAlongTrackdir(Trackdir::X_NE));
		signal(at(9, 5), Track::X, SignalAlongTrackdir(Trackdir::X_NE));
		signal(at(6, 5), Track::X, SignalAlongTrackdir(Trackdir::X_NE));
		signal(at(6, 0), Track::X, SignalAlongTrackdir(Trackdir::X_SW));
		auto build_signals = [&](TileIndex tile) { return Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, tile, Track::X, SignalType::PathOneWay, SignalVariant::Electric, false, false, false, SignalType::PathOneWay, SignalType::PathOneWay, 0, 0); };
		expect(build_signals(bridge).Succeeded() && IsTunnelBridgeSignalEntrance(bridge) && IsTunnelBridgeSignalExit(GetOtherBridgeEnd(bridge)), "signals on the bridge");
		expect(build_signals(tunnel_end).Succeeded() && IsTunnelBridgeSignalEntrance(tunnel_end), "signals in the tunnel");
		expect(build_signals(tunnel_end).Succeeded() && IsTunnelBridgeSignalEntrance(tunnel) && IsTunnelBridgeSignalExit(tunnel_end), "another click turns them around");
		expect(Command<Commands::RemoveSignal>::Do(DoCommandFlag::Execute, bridge, Track::X).Succeeded() && !HasTunnelBridgeSignals(bridge) && !HasTunnelBridgeSignals(GetOtherBridgeEnd(bridge)), "they can be removed");
		expect(build_signals(bridge).Succeeded(), "and put back");
		UpdateSignalsInBuffer();

		EngineID wagon = EngineID::Invalid();
		for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
			if (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon && e->GetDisplayDefaultCapacity() > 0 && IsEngineBuildable(e->index, VehicleType::Train, company) && e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) {
				wagon = e->index;
				break;
			}
		}
		auto build = [&](EngineID engine) {
			auto [ret, id, rc, rm, cc] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(7, -1), engine, false, INVALID_CARGO, ClientID::Invalid);
			expect(ret.Succeeded(), "vehicle bought");
			return id;
		};
		trains.clear();
		visits.clear();
		was_loading.clear();
		for (int i = 0; i < 6; i++) {
			const VehicleID train = build(FindTrainEngine(company, rt));
			for (int j = 0; j < 2; j++) expect(Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, build(wagon), train, false).Succeeded(), "wagon");
			for (VehicleOrderID n = 0; n < 2; n++) {
				Order order;
				order.MakeGoToStation(GetStationIndex(n == 0 ? at(28, 0) : at(7, 5)));
				order.SetStopLocation(OrderStopLocation::FarEnd);
				expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, train, n, order).Succeeded(), "order");
			}
			expect(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, train, false).Succeeded(), "start");
			trains.push_back(train);
		}
		UpdateSignalsInBuffer();
		cur_company.Restore();
		ScrollMainWindowToTile(at(19, 3), true);
		left = ticks;
		most_bridge = most_tunnel = 0;
		closest = UINT_MAX;
		out = std::move(file);
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) {
			if (left == 0) return;
			left--;
			auto say = [](bool good, const std::string &what) {
				fmt::print(*out, "{} {}\n", good ? "OK  " : "FAIL", what);
				fflush(*out);
				ok &= good;
			};
			bool crashed = false;
			std::set<VehicleID> on_bridge, in_tunnel;
			for (VehicleID id : trains) {
				const Train *t = Train::GetIfValid(id);
				if (t == nullptr || t->vehstatus.Test(VehState::Crashed)) {
					crashed = true;
					continue;
				}
				for (const Train *u = t; u != nullptr; u = u->Next()) {
					if (u->track != Track::Wormhole) continue;
					if (u->tile == bridge) on_bridge.insert(id);
					if (u->tile == tunnel) in_tunnel.insert(id);
				}
				const bool loading = t->current_order.IsType(OT_LOADING);
				if (loading && !was_loading[id]) visits[id]++;
				was_loading[id] = loading;
			}
			/* One of them stops inside for a while: the others have to wait behind it. */
			static VehicleID sleeper;
			static uint sleep_until;
			if (visits[trains.front()] == 0) sleeper = VehicleID::Invalid();
			if (sleeper == VehicleID::Invalid() && left < 9000 && !in_tunnel.empty()) {
				sleeper = *in_tunnel.begin();
				sleep_until = left - 2000;
				Vehicle::Get(sleeper)->vehstatus.Set(VehState::Stopped);
			} else if (sleeper != VehicleID::Invalid() && left == sleep_until) {
				Vehicle::Get(sleeper)->vehstatus.Reset(VehState::Stopped);
			}
			most_bridge = std::max<uint>(most_bridge, static_cast<uint>(on_bridge.size()));
			most_tunnel = std::max<uint>(most_tunnel, static_cast<uint>(in_tunnel.size()));
			if (left % 2000 == 0 || crashed) {
				for (VehicleID id : trains) {
					const Train *t = Train::GetIfValid(id);
					if (t == nullptr) continue;
					fmt::print(*out, "INFO left {}: train {} at {}x{} track {} speed {} stuck {} visits {}\n", left, id, t->x_pos / 16, t->y_pos / 16, t->track.base(), t->cur_speed, t->flags.Test(VehicleRailFlag::Stuck), visits[id]);
				}
				fflush(*out);
			}
			if (!crashed && left > 0) return;
			left = 0;
			lowest = UINT_MAX;
			for (VehicleID id : trains) lowest = std::min(lowest, visits[id]);
			say(!crashed, "the trains did not crash");
			say(most_bridge >= 2, fmt::format("{} trains at once on the bridge", most_bridge));
			say(most_tunnel >= 2, fmt::format("{} trains at once in the tunnel", most_tunnel));
			say(lowest >= 3, fmt::format("every train reached {} stations", lowest));
			fmt::print(*out, "RESULT {}: signals in tunnels\n", ok ? "PASS" : "FAIL");
			out.reset();
			_exit_game = true;
		});
		return true;
	}

	if (argv.size() > 1 && argv[1] == "signalrules") {
		/* Two ways to the same station. The short one is closed for freight, so the freight train goes round and the other one straight on. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID company = comp->index;
		comp->money = 100000000;
		static bool ok;
		static std::optional<FileHandle> out;
		static uint left;
		static std::array<VehicleID, 2> trains;
		static std::array<std::array<uint, 2>, 2> passed; ///< For each train, times on each way.
		static std::array<TileIndex, 2> last;
		static TileIndex short_way, long_way;
		ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		if (_local_company != company) SetLocalCompany(company);
		Backup<CompanyID> cur_company(_current_company, company);
		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 34) continue;
			bool good = true;
			for (int y = 0; y < 3 && good; y++) for (int x = 0; x < 20 && good; x++) {
				const TileIndex t = TileAddXY(tile, x, y);
				good = GetTileSlope(t) == SLOPE_FLAT && GetTileZ(t) == GetTileZ(tile) && IsTileType(t, TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("RESULT FAIL: no flat land");
			return true;
		}
		auto at = [&](int x, int y) { return TileAddXY(origin, x, y); };
		auto rail = [&](int x, int y, Track track) { expect(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(x, y), rt, track, false).Succeeded(), fmt::format("rail {} {}", x, y)); };
		expect(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, 0), rt, DiagDirection::SW).Succeeded(), "depot");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(16, 0), rt, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "station");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(1, 0), rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "station by the depot");
		for (int x = 3; x < 16; x++) rail(x, 0, Track::X);
		for (int x = 6; x < 12; x++) rail(x, 1, Track::X);
		rail(5, 0, Track::Right);
		rail(5, 1, Track::Left);
		rail(12, 1, Track::Upper);
		rail(12, 0, Track::Lower);
		short_way = at(9, 0);
		long_way = at(9, 1);
		/* A normal path signal can be passed from behind, so the trains come back by either way. */
		for (TileIndex tile : {short_way, long_way}) {
			for (uint cycles = 0; cycles < 3 && GetPresentSignals(tile) != SignalAlongTrackdir(Trackdir::X_SW); cycles++) {
				Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, tile, Track::X, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Path, SignalType::Path, 0, 0);
			}
		}
		auto rule = [&](SignalRuleAction action, uint8_t index, SignalRuleEffect effect, bool negate, SignalRuleCondition condition, uint32_t value) {
			return Command<Commands::SetSignalRule>::Do(DoCommandFlag::Execute, short_way, Track::X, action, index, effect, negate, condition, value).Succeeded();
		};
		expect(!Command<Commands::SetSignalRule>::Do(DoCommandFlag::Execute, at(8, 0), Track::X, SignalRuleAction::Add, 0, SignalRuleEffect::Forbid, false, SignalRuleCondition::Freight, 0).Succeeded(), "no rules without a signal");
		expect(!rule(SignalRuleAction::Add, 0, SignalRuleEffect::Forbid, false, SignalRuleCondition::NextStation, 60000), "no rule about a station that does not exist");
		expect(rule(SignalRuleAction::Add, 0, SignalRuleEffect::Avoid, true, SignalRuleCondition::Length, 1), "a rule about the length");
		expect(rule(SignalRuleAction::Add, 0, SignalRuleEffect::Forbid, false, SignalRuleCondition::Freight, 0), "a rule about freight");
		expect(rule(SignalRuleAction::Remove, 0, SignalRuleEffect::Forbid, false, SignalRuleCondition::Freight, 0) && GetSignalRules(short_way, Track::X)->size() == 1 && GetSignalRules(short_way, Track::X)->front().condition == SignalRuleCondition::Freight, "the first one is removed");

		auto buy = [&](EngineID engine) {
			auto [ret, id, rc, rm, cc] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), engine, false, INVALID_CARGO, ClientID::Invalid);
			expect(ret.Succeeded(), "vehicle bought");
			return id;
		};
		for (int freight = 0; freight < 2; freight++) {
			EngineID wagon = EngineID::Invalid();
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (e->VehInfo<RailVehicleInfo>().railveh_type != RailVehicleType::Wagon || e->GetDisplayDefaultCapacity() == 0 || !IsEngineBuildable(e->index, VehicleType::Train, company) || !e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) continue;
				if (IsCargoInClass(e->GetDefaultCargoType(), {CargoClass::Passengers, CargoClass::Mail}) == (freight == 0)) { wagon = e->index; break; }
			}
			trains[freight] = buy(FindTrainEngine(company, rt));
			expect(Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, buy(wagon), trains[freight], false).Succeeded(), "wagon");
			for (VehicleOrderID n = 0; n < 2; n++) {
				Order order;
				order.MakeGoToStation(GetStationIndex(n == 0 ? at(16, 0) : at(1, 0)));
				order.SetStopLocation(OrderStopLocation::FarEnd);
				expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, trains[freight], n, order).Succeeded(), "order");
			}
		}
		ScrollMainWindowToTile(short_way, true);
		ShowSignalRulesWindow(short_way, Track::X);
		if (Window *w = ShowBuildRailToolbar(rt); w != nullptr) w->OnClick({}, WID_RAT_BUILD_SIGNALS, 1);
		expect(GetSignalRulePenalty(Train::Get(trains[0]), short_way, Trackdir::X_SW) == 0, "passengers may pass");
		expect(GetSignalRulePenalty(Train::Get(trains[1]), short_way, Trackdir::X_SW) == SIGNAL_RULE_FORBIDDEN, "freight may not");
		expect(GetSignalRulePenalty(Train::Get(trains[1]), short_way, Trackdir::X_NE) == 0, "from behind the signal says nothing");
		expect(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, trains[0], false).Succeeded(), "start");
		UpdateSignalsInBuffer();
		cur_company.Restore();
		left = ticks;
		passed = {};
		last = {INVALID_TILE, INVALID_TILE};
		out = std::move(file);
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) {
			if (left == 0) return;
			left--;
			auto say = [](bool good, const std::string &what) {
				fmt::print(*out, "{} {}\n", good ? "OK  " : "FAIL", what);
				fflush(*out);
				ok &= good;
			};
			for (int i = 0; i < 2; i++) {
				const Train *t = Train::Get(trains[i]);
				if (t->tile != last[i] && t->direction == Direction::SW) {
					/* Just before the signals, as the second train has to wait there. */
					if (t->tile == TileAddXY(short_way, -2, 0)) passed[i][0]++;
					if (t->tile == TileAddXY(long_way, -2, 0)) passed[i][1]++;
				}
				last[i] = t->tile;
			}
			/* One after the other: there is a single track at the ends. */
			Train *first = Train::Get(trains[0]);
			if (passed[0][0] + passed[0][1] >= 1 && !first->vehstatus.Test(VehState::Stopped) && first->tile != last[1] && first->current_order.IsType(OT_LOADING) && passed[1][0] + passed[1][1] == 0) {
				/* The passenger train disappears once it has shown its way. */
				Backup<CompanyID> cur(_current_company, first->owner);
				first->vehstatus.Set(VehState::Stopped);
				first->cur_speed = 0;
				_signal_rules.begin()->second.push_back({SignalRuleEffect::Avoid, false, SignalRuleCondition::Cargo, first->Next()->cargo_type});
				Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, trains[1], false);
				cur.Restore();
			}
			if (left > 0 && passed[1][0] + passed[1][1] == 0) return;
			left = 0;
			say(passed[0][0] >= 1 && passed[0][1] == 0, fmt::format("passengers went {} times straight on and {} round", passed[0][0], passed[0][1]));
			say(passed[1][0] == 0 && passed[1][1] >= 1, fmt::format("freight went {} times straight on and {} round", passed[1][0], passed[1][1]));
			Backup<CompanyID> cur(_current_company, Train::Get(trains[0])->owner);
			Command<Commands::RemoveSignal>::Do(DoCommandFlag::Execute, short_way, Track::X);
			UpdateSignalsInBuffer();
			cur.Restore();
			say(_signal_rules.empty(), "the rules go away with the signal");
			fmt::print(*out, "RESULT {}: rules of signals\n", ok ? "PASS" : "FAIL");
			out.reset();
			_exit_game = true;
		});
		return true;
	}

	/* Go as fast as possible, also with a window. */
	if (argv.size() > 1 && argv[1] == "fast") {
		if (_game_speed == 100) ChangeGameSpeed(true);
		return true;
	}

	/* Compare the pictures of vehicles that are remembered with new ones, until the game is closed. */
	if (argv.size() > 1 && argv[1] == "departures") {
		_test_departures = true;
		return true;
	}
	/* A month of private cars on the map of now: what they do to the roads, and how long it takes to work out. */
	if (argv.size() > 1 && argv[1] == "roadlinks") {
		/* Who joined something to the roads of each company? */
		std::map<std::pair<Owner, Owner>, std::pair<uint, TileIndex>> links;
		for (TileIndex t : Map::IterateAll()) {
			if (!IsNormalRoadTile(t) || !HasTileRoadType(t, RoadTramType::Road)) continue;
			const Owner owner = GetRoadOwner(t, RoadTramType::Road);
			const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
			if (!Company::IsValidID(owner) || bits.Count() < 3) continue;
			for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
				if (!bits.Any(DiagDirToRoadBits(d))) continue;
				const TileIndex n = TileAddByDiagDir(t, d);
				if (!IsValidTile(n) || !Map::IsStored(n) || !IsNormalRoadTile(n) || !HasTileRoadType(n, RoadTramType::Road)) continue;
				auto &[count, last] = links[{owner, GetRoadOwner(n, RoadTramType::Road)}];
				count++;
				last = n;
			}
		}
		for (const auto &[owners, l] : links) {
			log(fmt::format("INFO junctions of company {}{}: {} times next to a road of {}, the last at {}x{}", owners.first, owners.first == _local_company ? " (the player)" : "",
				l.first, owners.second == OWNER_TOWN ? "a town" : owners.second == OWNER_NONE ? "nobody" : fmt::format("company {}", owners.second), TileX(l.second), TileY(l.second)));
		}
		/* Short links between two roads of the player. */
		for (TileIndex t : Map::IterateAll()) {
			if (!IsNormalRoadTile(t) || !HasTileRoadType(t, RoadTramType::Road)) continue;
			const RoadBits bits = GetRoadBits(t, RoadTramType::Road);
			for (DiagDirection d : {DiagDirection::NE, DiagDirection::NW}) {
				if (bits != (DiagDirToRoadBits(d) | DiagDirToRoadBits(ReverseDiagDir(d)))) continue;
				bool both = true;
				for (DiagDirection e : {d, ReverseDiagDir(d)}) {
					const TileIndex n = TileAddByDiagDir(t, e);
					both &= IsValidTile(n) && Map::IsStored(n) && IsNormalRoadTile(n) && HasTileRoadType(n, RoadTramType::Road) && GetRoadOwner(n, RoadTramType::Road) == _local_company && GetRoadBits(n, RoadTramType::Road).Count() >= 3;
				}
				if (both) log(fmt::format("INFO link between two roads of the player at {}x{}: owner {}", TileX(t), TileY(t), GetRoadOwner(t, RoadTramType::Road)));
			}
		}
		log(fmt::format("INFO towns may build roads: {}, {} towns", _settings_game.economy.allow_town_roads, Town::GetNumItems()));
		return true;
	}
	if (argv.size() > 1 && argv[1] == "cars") {
		auto show = [&](std::string_view name, double ms) {
			uint jam = 0, heavy = 0;
			uint64_t sum = 0;
			uint32_t busiest = 0;
			for (const auto &[t, rt] : _road_traffic) {
				if (rt.this_month >= ROAD_HEAVY_JAM_TRAFFIC) heavy++; else if (rt.this_month >= ROAD_JAM_TRAFFIC) jam++;
				sum += rt.this_month;
				busiest = std::max(busiest, rt.this_month);
			}
			log(fmt::format("INFO {}: {:.0f} ms, {} road tiles with cars, {} with a jam and {} with a heavy one, the busiest {}, {} car tiles", name, ms, _road_traffic.size(), jam, heavy, busiest, sum));
		};
		const RoadTrafficMap before = _road_traffic;
		uint jam = 0, heavy = 0;
		for (const auto &[t, rt] : before) {
			if (rt.last_month >= ROAD_HEAVY_JAM_TRAFFIC) heavy++; else if (rt.last_month >= ROAD_JAM_TRAFFIC) jam++;
		}
		log(fmt::format("INFO in the game: {} road tiles with traffic, {} with a jam and {} with a heavy one", before.size(), jam, heavy));
		/* Without what the month has so far, only with the last one, as on the first day of a month. */
		for (auto &[t, rt] : _road_traffic) rt.this_month = 0;
		UpdateBusyRoads();
		uint used = 0;
		std::map<TileIndex, std::pair<uint32_t, Money>> paid;
		for (const auto &[tile, tb] : _toll_booths) paid[tile] = {tb.cars_this_year, tb.car_income_this_year};
		_private_car_stats = {};
		double worst = 0;
		const auto t0 = std::chrono::steady_clock::now();
		for (size_t i = 0; i < Town::GetPoolSize(); i++) {
			const auto t1 = std::chrono::steady_clock::now();
			SimulateTownCars(static_cast<TownID>(static_cast<uint16_t>(i)));
			worst = std::max(worst, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count());
		}
		show("now", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
		const PrivateCarStats &ps = _private_car_stats;
		log(fmt::format("INFO now: {} trips and {} without a way, {} cars, {} searches of {} tiles, the slowest town {:.1f} ms", ps.trips, ps.unreachable, ps.cars, ps.searches, ps.nodes / std::max(ps.searches, 1U), worst));
		Money income = 0;
		uint64_t payers = 0;
		for (const auto &[tile, tb] : _toll_booths) {
			const uint32_t n = tb.cars_this_year - paid[tile].first;
			if (n > 0) used++;
			payers += n;
			income += tb.car_income_this_year - paid[tile].second;
		}
		log(fmt::format("INFO {} booths, now: {} with cars, {} cars, {} a month", _toll_booths.size(), used, payers, income));
		return true;
	}
	if (argv.size() > 1 && argv[1] == "pictures") {
		_vehicle_picture_stats.check = true;
		return true;
	}

	if (argv.size() > 1 && argv[1] == "signalstate") {
		/* What is there of signals in tunnels and rules, to compare before saving and after loading. */
		uint ends = 0;
		uint64_t sum = 0;
		for (TileIndex tile{0}; tile < Map::TotalSize(); ++tile) {
			if (!IsTileType(tile, TileType::TunnelBridge) || !HasTunnelBridgeSignals(tile)) continue;
			ends++;
			sum = sum * 31 + tile.base() * 4 + (IsTunnelBridgeSignalEntrance(tile) ? 1 : 0) + (IsTunnelBridgeSignalExit(tile) ? 2 : 0);
		}
		uint rules = 0;
		for (const auto &[key, list] : _signal_rules) {
			for (const SignalRule &rule : list) {
				rules++;
				sum = sum * 31 + to_underlying(rule.effect) * 1000 + to_underlying(rule.condition) * 10 + rule.value + (rule.negate ? 1 : 0);
			}
		}
		log(fmt::format("STATE {} ends with signals, {} rules in {} signals, sum {}", ends, rules, _signal_rules.size(), sum));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "parts") {
		/* A train longer than the platform of the first station loads in parts, driving through and when it turns around there. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID company = comp->index;
		comp->money = 100000000;
		static bool ok;
		static std::optional<FileHandle> out;
		static uint left, visits, stops, good_visits;
		static VehicleID train;
		static StationID first;
		static CargoType carried;
		static bool was_loading, stopped_ahead;
		static uint moved_stops;
		ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		Backup<CompanyID> cur_company(_current_company, company);
		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 34) continue;
			const int z = GetTileZ(tile);
			bool good = z >= 1;
			for (int x = 0; x < 28 && good; x++) {
				auto [tileh, tz] = GetTileSlopeZ(TileAddXY(tile, x, 0));
				good = tileh == SLOPE_FLAT && tz == z && IsTileType(TileAddXY(tile, x, 0), TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no flat land");
			return true;
		}
		auto at = [&](int x) { return TileAddXY(origin, x, 0); };
		expect(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW).Succeeded(), "depot");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(8), rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "a short station");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(20), rt, Axis::X, 1, 7, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "a long station");
		for (int x = 1; x < 20; x++) if (x < 8 || x > 9) expect(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(x), rt, Track::X, false).Succeeded(), "rail");
		UpdateSignalsInBuffer();
		first = GetStationIndex(at(8));
		auto build = [&](EngineID engine) {
			auto [ret, id, rc, rm, cc] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), engine, true, INVALID_CARGO, ClientID::Invalid);
			expect(ret.Succeeded(), "vehicle bought");
			return id;
		};
		train = build(FindTrainEngine(company, rt));
		EngineID wagon = EngineID::Invalid();
		for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
			if (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon && e->GetDisplayDefaultCapacity() > 0 && IsEngineBuildable(e->index, VehicleType::Train, company) && e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) {
				wagon = e->index;
				break;
			}
		}
		for (int i = 0; i < 10; i++) expect(Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, build(wagon), train, false).Succeeded(), "wagon");
		carried = Train::Get(train)->Last()->cargo_type;
		log(fmt::format("INFO the train is {} long, the platform {}", Train::Get(train)->gcache.cached_total_length, 2 * TILE_SIZE));
		for (VehicleOrderID n = 0; n < 2; n++) {
			Order order;
			order.MakeGoToStation(n == 0 ? first : GetStationIndex(at(20)));
			order.SetStopLocation(n == 0 ? OrderStopLocation::InParts : OrderStopLocation::FarEnd);
			order.SetUnloadType(n == 0 ? OrderUnloadType::NoUnload : OrderUnloadType::Unload);
			if (n == 1) order.SetLoadType(OrderLoadType::NoLoad);
			expect(Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, train, n, order).Succeeded(), "order");
		}
		expect(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, train, false).Succeeded(), "start");
		UpdateSignalsInBuffer();
		cur_company.Restore();
		left = ticks;
		visits = stops = good_visits = moved_stops = 0;
		was_loading = stopped_ahead = false;
		out = std::move(file);
		_ai_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) {
			if (left == 0) return;
			left--;
			auto say = [](bool good, const std::string &what) {
				fmt::print(*out, "{} {}\n", good ? "OK  " : "FAIL", what);
				fflush(*out);
				ok &= good;
			};
			const Train *t = Train::GetIfValid(train);
			const bool crashed = t == nullptr || t->vehstatus.Test(VehState::Crashed);
			if (!crashed && left % 500 == 0) {
				const Train *f = t->GetMovingFront();
				fmt::print(*out, "INFO left {}, x {}, track {}, speed {}, status {}, order {} to {}, flags {}, part {}-{} distance {}\n", left, TileX(f->tile), f->track.base(), t->cur_speed, t->vehstatus.base(), to_underlying(t->current_order.GetType()), t->current_order.GetDestination().base(), t->flags.base(), t->part_begin, t->part_end, t->part_distance);
				fflush(*out);
			}
			if (!crashed) {
				auto &goods = Station::Get(first)->goods[carried].GetOrCreateData();
				if (goods.cargo.TotalCount() < 1000 && CargoPacket::CanAllocateItem()) goods.cargo.Append(CargoPacket::Create(first, 1000, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
				const bool loading = t->current_order.IsType(OT_LOADING) && t->last_station_visited == first;
				if (loading && !was_loading) {
					stops++;
					if (!IsRailStationTile(t->GetMovingFront()->tile)) moved_stops++;
					fmt::print(*out, "INFO stop {} at part {}-{}, front at x {}\n", stops, t->part_begin, t->part_end, TileX(t->GetMovingFront()->tile));
				}
				if (!loading && was_loading && !t->LoadsInParts()) {
					visits++;
					uint full = 0, wagons = 0;
					for (const Vehicle *u = t; u != nullptr; u = u->Next()) {
						if (u->cargo_cap == 0 || u->cargo_type != carried) continue;
						wagons++;
						if (u->cargo.StoredCount() == u->cargo_cap) full++;
					}
					say(full == wagons, fmt::format("visit {}: {} of {} wagons are full", visits, full, wagons));
				}
				was_loading = loading;
			}
			if (!crashed && left > 0 && visits < 3) return;
			left = 0;
			say(!crashed, "the train did not crash");
			say(visits >= 2, fmt::format("at least two visits: {}", visits));
			say(moved_stops >= 2, fmt::format("it stopped {} times with the front past the platform", moved_stops));
			fmt::print(*out, "RESULT {}: parts test\n", ok ? "PASS" : "FAIL");
			out.reset();
			_exit_game = true;
		});
		return true;
	}

	if (argv.size() > 1 && argv[1] == "orders") {
		/* Longer years, and conditional orders about the next station. */
		Company *comp = DoStartupNewCompany(false);
		if (comp == nullptr) {
			log("FAIL no company to build with");
			return true;
		}
		const CompanyID company = comp->index;
		comp->money = 100000000;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		Backup<CompanyID> cur_company(_current_company, company);

		auto set_year = [](uint16_t minutes) { return Command<Commands::SetGameplayOptions>::Do(DoCommandFlag::Execute, GameplayOption::YearLength, minutes); };
		auto pass = [](uint days, bool economy) {
			for (uint i = 0; i < days * Ticks::DAY_TICKS; i++) {
				if (economy) TimerManager<TimerGameEconomy>::Elapsed(TimerGameEconomy::TElapsed{1});
				TimerManager<TimerGameCalendar>::Elapsed(TimerGameCalendar::TElapsed{1});
			}
		};
		expect(set_year(5).Failed() && set_year(20000).Failed(), "years shorter than normal or longer than a week are refused");
		for (auto [minutes, days] : {std::pair<uint16_t, int>{12, 24}, {24, 12}, {48, 6}, {96, 3}, {0, 0}}) {
			expect(set_year(minutes).Succeeded(), fmt::format("a year of {} minutes", minutes));
			const auto calendar = TimerGameCalendar::date;
			const auto economy = TimerGameEconomy::date;
			pass(24, true);
			const int passed = (TimerGameCalendar::date - calendar).base();
			expect(std::abs(passed - days) <= 1 && (TimerGameEconomy::date - economy).base() == 24, fmt::format("24 days of the accounts are {} of the calendar, about {} expected", passed, days));
		}
		expect(set_year(24).Succeeded() && GetShownDate(TimerGameEconomy::date + 100).base() == TimerGameCalendar::date.base() + 50, "a deadline in 100 days is shown 50 days later in the calendar");
		expect(set_year(12).Succeeded(), "back to normal years");

		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 34) continue;
			const int z = GetTileZ(tile);
			bool good = z >= 1;
			for (int x = 0; x < 20 && good; x++) for (int y = 0; y < 4 && good; y++) {
				auto [tileh, tz] = GetTileSlopeZ(TileAddXY(tile, x, y));
				good = tileh == SLOPE_FLAT && tz == z && IsTileType(TileAddXY(tile, x, y), TileType::Clear);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no flat land");
			return true;
		}
		auto at = [&](int x, int y = 0) { return TileAddXY(origin, x, y); };
		expect(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW).Succeeded(), "depot");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(4), rt, Axis::X, 3, 4, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "a station of three platforms");
		expect(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(14), rt, Axis::X, 1, 4, STAT_CLASS_DFLT, 0, NEW_STATION, true).Succeeded(), "another station");
		Station *st = Station::GetByTile(at(4));
		auto [cost, train, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		expect(cost.Succeeded(), "train");
		if (cost.Succeeded()) {
			EngineID wagon = EngineID::Invalid();
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (e->VehInfo<RailVehicleInfo>().railveh_type == RailVehicleType::Wagon && e->GetDisplayDefaultCapacity() > 0 && IsEngineBuildable(e->index, VehicleType::Train, company) && e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) {
					wagon = e->index;
					break;
				}
			}
			expect(std::get<0>(Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), wagon, true, INVALID_CARGO, ClientID::Invalid)).Succeeded(), "wagon");
			Train *t = Train::Get(train);
			for (Train *w : Train::Iterate()) if (w->IsFreeWagon()) { Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, w->index, train, false); break; }
			CargoType cargo = INVALID_CARGO;
			for (const Vehicle *u = t; u != nullptr; u = u->Next()) if (u->cargo_cap > 0) cargo = u->cargo_type;
			expect(cargo != INVALID_CARGO, "the train carries something");
			auto insert = [&](VehicleOrderID n, const Order &order) { return Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, train, n, order).Succeeded(); };
			Order go;
			go.MakeGoToStation(st->index);
			go.SetStopLocation(OrderStopLocation::FarEnd);
			expect(insert(0, go), "go to the first station");
			go.MakeGoToStation(GetStationIndex(at(14)));
			go.SetStopLocation(OrderStopLocation::FarEnd);
			expect(insert(1, go), "go to the second station");
			Order cond;
			cond.MakeConditional(1);
			cond.SetConditionVariable(OrderConditionVariable::FreePlatforms);
			cond.SetConditionComparator(OrderConditionComparator::LessThan);
			cond.SetConditionValue(2);
			expect(insert(0, cond), "skip the first station with less than two free platforms");
			auto jumps = [&] { return ProcessConditionalOrder(t->GetOrder(0), t) != INVALID_VEH_ORDER_ID; };
			expect(!jumps(), "three free platforms: no jump");
			SetRailStationReservation(at(4, 1), true);
			expect(!jumps(), "two free platforms: no jump");
			SetRailStationReservation(at(6, 2), true);
			expect(jumps(), "one free platform: jump");
			SetRailStationReservation(at(4, 1), false);
			SetRailStationReservation(at(6, 2), false);
			expect(Command<Commands::ModifyOrder>::Do(DoCommandFlag::Execute, train, 0, MOF_COND_VARIABLE, to_underlying(OrderConditionVariable::WaitingCargo)).Succeeded(), "the condition looks at the waiting cargo");
			expect(Command<Commands::ModifyOrder>::Do(DoCommandFlag::Execute, train, 0, MOF_COND_VALUE, 200).Succeeded() && t->GetOrder(0)->GetConditionValue() == 200, "less than 200 waiting");
			expect(jumps(), "nothing waits: jump");
			expect(CargoPacket::CanAllocateItem(2), "room for cargo");
			st->goods[cargo].GetOrCreateData().cargo.Append(CargoPacket::Create(st->index, 250, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
			expect(!jumps(), "250 wait: no jump");
			CargoType other_cargo{0};
			while (other_cargo == cargo) ++other_cargo;
			st->goods[cargo].GetData().cargo.Truncate();
			st->goods[other_cargo].GetOrCreateData().cargo.Append(CargoPacket::Create(st->index, 250, Source{Source::Invalid, SourceType::Industry}), StationID::Invalid());
			expect(jumps(), "only another cargo waits: jump");

			/* A model train: the group changes to it in the depot, and a train without the right engine changes its front. */
			auto build = [&](EngineID engine) {
				auto [ret, id, rc, rm, cc] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), engine, true, INVALID_CARGO, ClientID::Invalid);
				expect(ret.Succeeded(), "vehicle bought");
				return id;
			};
			auto wagons = [](const Train *front) {
				uint n = 0;
				for (const Train *u = front; u != nullptr; u = u->GetNextUnit()) if (u->IsWagon()) n++;
				return n;
			};
			auto join = [&](VehicleID wagon_id, VehicleID front) { return Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute, wagon_id, front, false).Succeeded(); };
			const EngineID engine = t->engine_type;
			EngineID other_engine = engine;
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (e->index != engine && e->VehInfo<RailVehicleInfo>().railveh_type != RailVehicleType::Wagon && IsEngineBuildable(e->index, VehicleType::Train, company) && e->VehInfo<RailVehicleInfo>().railtypes.Test(rt)) other_engine = e->index;
			}
			const VehicleID model = build(other_engine);
			for (int i = 0; i < 3; i++) expect(join(build(wagon), model), "wagon of the model");
			auto [group_cost, group] = Command<Commands::CreateGroup>::Do(DoCommandFlag::Execute, VehicleType::Train, GroupID::Invalid());
			expect(group_cost.Succeeded(), "group");
			std::ignore = Command<Commands::AddVehicleToGroup>::Do(DoCommandFlag::Execute, group, train, false, VehicleListIdentifier{});
			expect(TrainFitsModel(t), "no model yet");
			expect(Command<Commands::SetGroupModel>::Do(DoCommandFlag::Execute, group, model).Succeeded() && GetTrainModel(group)->size() == 4, "a model of an engine and three wagons");
			expect(!TrainFitsModel(t) && TrainAwaitsModel(t), "the train awaits the model");
			const uint wagons_before = wagons(t);
			const EngineID front_before = t->engine_type;
			const uint vehicles_before = static_cast<uint>(Vehicle::GetNumItems());
			const CommandCost test_run = Command<Commands::AutoreplaceVehicle>::Do({}, train);
			expect(test_run.Succeeded() && Vehicle::GetNumItems() == vehicles_before && Train::Get(train)->engine_type == front_before && wagons(Train::Get(train)) == wagons_before, "asking the price changes nothing");
			const CommandCost real_run = Command<Commands::AutoreplaceVehicle>::Do(DoCommandFlag::Execute, train);
			expect(real_run.Succeeded() && real_run.GetCost() == test_run.GetCost(), fmt::format("the change costs {}, asked {}", real_run.GetCost(), test_run.GetCost()));
			Train *changed = nullptr;
			for (Train *u : Train::Iterate()) if (u->IsFrontEngine() && u->group_id == group) changed = u;
			expect(changed != nullptr && TrainFitsModel(changed) && changed->engine_type == other_engine && wagons(changed) == 3 && changed->GetNumOrders() == 3, "the train is like the model and kept its orders");
			expect(changed != nullptr && Command<Commands::AutoreplaceVehicle>::Do(DoCommandFlag::Execute, changed->index).GetErrorMessage() == STR_ERROR_AUTOREPLACE_NOTHING_TO_DO, "and is not changed again");
			/* The other way: fewer wagons, the front stays. */
			const VehicleID small = build(other_engine);
			expect(join(build(wagon), small) && Command<Commands::SetGroupModel>::Do(DoCommandFlag::Execute, group, small).Succeeded(), "a smaller model");
			const VehicleID front_id = changed->index;
			const CommandCost smaller = Command<Commands::AutoreplaceVehicle>::Do(DoCommandFlag::Execute, front_id);
			expect(smaller.Succeeded() && Train::IsValidID(front_id) && wagons(Train::Get(front_id)) == 1 && smaller.GetCost() <= 0, fmt::format("two wagons sold for {}, the front is the same", -smaller.GetCost()));
			const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
			expect(saved, "saved");
		}
		cur_company.Restore();
		log(fmt::format("RESULT {}: orders test", ok ? "PASS" : "FAIL"));
		file.reset();
		_exit_game = true;
		return true;
	}

	if (argv.size() > 1 && argv[1] == "copypaste") {
		/* Copy and paste: rail, a signal, a depot, road and a ramp on the surface, copied and built again on a level underground. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 10000000);
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		const RailType rt = RAILTYPE_RAIL;
		static constexpr int W = 8;
		static constexpr int H = 8;
		TileIndex origin = INVALID_TILE;
		int z = 0;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			z = GetTileZ(tile);
			if (z < 4) continue;
			bool good = true;
			for (int y = 0; y < H && good; y++) {
				for (int x = 0; x < W && good; x++) {
					const TileIndex t = TileAddXY(tile, x, y);
					auto [tileh, tz] = GetTileSlopeZ(t);
					good = tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear);
				}
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no flat land of 8x8 tiles");
			return true;
		}
		auto at = [&](int x, int y) { return TileAddXY(origin, x, y); };
		Backup<CompanyID> cur_company(_current_company, company);
		ok &= check("rail along X", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(5, 2), at(0, 2), rt, Track::X, false, false));
		ok &= check("a signal on the rail", Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, at(2, 2), Track::X, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Path, 0, 0));
		ok &= check("a depot at the end of the rail", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(6, 2), rt, DiagDirection::NE));
		ok &= check("road", Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(1, 4), ROAD_X, ROADTYPE_ROAD, DisallowedRoadDirections{}, TownID::Invalid()));
		ok &= check("more road", Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(2, 4), ROAD_X, ROADTYPE_ROAD, DisallowedRoadDirections{}, TownID::Invalid()));
		ok &= check("a ramp down", Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, at(3, 6), rt, DiagDirection::SW));
		UpdateSignalsInBuffer();

		const SectionClipboard clip = CopySection(at(0, 2), at(6, 6));
		size_t kinds[10] = {};
		for (const SectionPiece &p : clip.pieces) kinds[to_underlying(p.kind)]++;
		expect(clip.width == 7 && clip.height == 5, fmt::format("the copied area is 7x5 tiles: {}x{}", clip.width, clip.height));
		expect(kinds[to_underlying(SectionPieceKind::Rail)] == 6, fmt::format("6 rail pieces copied: {}", kinds[to_underlying(SectionPieceKind::Rail)]));
		expect(kinds[to_underlying(SectionPieceKind::Signal)] == 1, fmt::format("1 signal copied: {}", kinds[to_underlying(SectionPieceKind::Signal)]));
		expect(kinds[to_underlying(SectionPieceKind::RailDepot)] == 1, "the depot is copied");
		expect(kinds[to_underlying(SectionPieceKind::Road)] == 2, fmt::format("2 road pieces copied: {}", kinds[to_underlying(SectionPieceKind::Road)]));
		expect(kinds[to_underlying(SectionPieceKind::RailRamp)] == 1, "the ramp is copied");
		expect(clip.pieces.back().kind == SectionPieceKind::Signal, "signals are built last, after their rail");
		expect(CopySection(at(0, 0), at(1, 1)).Empty(), "an area without constructions copies nothing");

		/* Three levels below the surface: room for the ramp to go one more level down. */
		const uint layer = GetLevelLayer(z - 3);
		const TileIndex north = TileOnLayer(at(0, 2), layer);
		const SectionPasteResult estimate = EstimatePasteSection(clip, north);
		log(fmt::format("INFO estimate underground: {} pieces can be built, {} cannot, cost {}", estimate.built, estimate.failed, estimate.cost));
		expect(estimate.failed == 0 && estimate.built == clip.pieces.size(), "every piece can be built underground");
		expect(estimate.cost > 0, "building underground costs money");
		const SectionPasteResult pasted = PasteSection(clip, north, true);
		UpdateSignalsInBuffer();
		expect(pasted.built == clip.pieces.size() && pasted.failed == 0, fmt::format("pasted underground: {} built, {} failed", pasted.built, pasted.failed));

		auto under = [&](int x, int y) { return TileOnLayer(at(x, y), layer); };
		expect(IsPlainRailTile(under(4, 2)) && HasTrack(under(4, 2), Track::X), "the rail is there underground");
		expect(IsPlainRailTile(under(2, 2)) && HasSignalOnTrack(under(2, 2), Track::X) && GetSignalType(under(2, 2), Track::X) == SignalType::Path
				&& (GetPresentSignals(under(2, 2)) & SignalOnTrack(Track::X)) == (GetPresentSignals(at(2, 2)) & SignalOnTrack(Track::X)), "the signal is there underground, same type and direction");
		expect(IsRailDepotTile(under(6, 2)) && GetRailDepotDirection(under(6, 2)) == DiagDirection::NE, "the depot is there underground, facing the same way");
		expect(IsNormalRoadTile(under(1, 4)) && GetRoadBits(under(1, 4), RoadTramType::Road) == ROAD_X, "the road is there underground");
		expect(IsLayerTunnelTile(under(3, 6)) && !IsLayerTunnelLowerEnd(under(3, 6)) && GetTunnelBridgeDirection(under(3, 6)) == DiagDirection::SW, "the ramp is there underground, going down the same way");

		const SectionPasteResult again = EstimatePasteSection(clip, north);
		expect(again.failed >= 8, fmt::format("pasting on itself again builds nearly nothing: {} of {} refused", again.failed, clip.pieces.size()));
		const SectionPasteResult edge = EstimatePasteSection(clip, TileOnLayer(TileXY(Map::MaxX() - 3, 5), layer));
		expect(edge.failed > 0, fmt::format("pasting over the edge of the map leaves pieces out: {} refused", edge.failed));

		/* Turning: four turns give the same section back; one turn pasted beside the first copy. */
		SectionClipboard turned = clip;
		for (int i = 0; i < 4; i++) RotateSection(turned);
		bool same = turned.width == clip.width && turned.height == clip.height && turned.pieces.size() == clip.pieces.size();
		for (size_t i = 0; same && i < clip.pieces.size(); i++) {
			const SectionPiece &a = clip.pieces[i];
			const SectionPiece &b = turned.pieces[i];
			same = a.dx == b.dx && a.dy == b.dy && a.track == b.track && a.direction == b.direction && a.road_bits == b.road_bits && a.signals == b.signals;
		}
		expect(same, "four turns give the copied section back as it was");
		turned = clip;
		RotateSection(turned);
		expect(turned.width == 5 && turned.height == 7, fmt::format("one turn makes the area 5x7 tiles: {}x{}", turned.width, turned.height));
		const TileIndex north2 = TileOnLayer(at(0, 2) + TileDiffXY(10, 0), layer);
		const SectionPasteResult turned_estimate = EstimatePasteSection(turned, north2);
		log(fmt::format("INFO estimate turned: {} pieces can be built, {} cannot", turned_estimate.built, turned_estimate.failed));
		const SectionPasteResult turned_pasted = PasteSection(turned, north2, true);
		UpdateSignalsInBuffer();
		expect(turned_pasted.built == turned.pieces.size() && turned_pasted.failed == 0, fmt::format("pasted turned: {} built, {} failed", turned_pasted.built, turned_pasted.failed));
		auto rot = [&](int x, int y) { return TileOnLayer(TileAddXY(TileOnLayer(north2, MAP_LAYER_SURFACE), x, y), layer); };
		/* (dx, dy) of the copy goes to (4 - dy, dx) after one turn; the copy starts at row 2 of the land. */
		expect(IsPlainRailTile(rot(4, 4)) && HasTrack(rot(4, 4), Track::Y), "the turned rail runs along Y");
		expect(IsPlainRailTile(rot(4, 2)) && HasSignalOnTrack(rot(4, 2), Track::Y) && GetSignalType(rot(4, 2), Track::Y) == SignalType::Path
				&& HasSignalOnTrackdir(rot(4, 2), Trackdir::Y_NW) == HasSignalOnTrackdir(at(2, 2), Trackdir::X_NE)
				&& HasSignalOnTrackdir(rot(4, 2), Trackdir::Y_SE) == HasSignalOnTrackdir(at(2, 2), Trackdir::X_SW), "the turned signal faces the turned way");
		expect(IsRailDepotTile(rot(4, 6)) && GetRailDepotDirection(rot(4, 6)) == DiagDirection::NW, "the turned depot faces north-west");
		expect(IsNormalRoadTile(rot(2, 1)) && GetRoadBits(rot(2, 1), RoadTramType::Road) == ROAD_Y, "the turned road runs along Y");
		expect(IsLayerTunnelTile(rot(0, 3)) && !IsLayerTunnelLowerEnd(rot(0, 3)) && GetTunnelBridgeDirection(rot(0, 3)) == DiagDirection::SE, "the turned ramp goes down south-east");
		cur_company.Restore();

		const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		expect(saved, "saved the game as ug_test.sav");
		log(fmt::format("RESULT {}: copy and paste test", ok ? "PASS" : "FAIL"));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "features") {
		/* The construction and gameplay features: copy with stations and bridges, mirror, templates, undo, plan, contracts, events, track wear, jams and the frequency of a line. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		if (_local_company != company) SetLocalCompany(company);
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 50000000);
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		const RailType rt = RAILTYPE_RAIL;
		static constexpr int W = 16;
		static constexpr int H = 14;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			const int z = GetTileZ(tile);
			bool good = true;
			for (int y = 0; y < H && good; y++) {
				for (int x = 0; x < W && good; x++) {
					const TileIndex t = TileAddXY(tile, x, y);
					auto [tileh, tz] = GetTileSlopeZ(t);
					good = tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear) && !IsBridgeAbove(t);
				}
			}
			if (good) { origin = tile; break; }
		}
		Backup<CompanyID> cur_company(_current_company, company);
		Company::Get(company)->clear_limit = UINT32_MAX;
		Company::Get(company)->terraform_limit = UINT32_MAX;
		if (origin == INVALID_TILE) {
			/* Make it: clear land without water or buildings, levelled. */
			int attempts = 0;
			for (TileIndex tile : Map::Iterate()) {
				if (DistanceFromEdge(tile) < 16 || TileX(tile) % 8 != 0) continue;
				bool good = true;
				for (int y = 0; y < H + 2 && good; y++) {
					for (int x = 0; x < W + 2 && good; x++) {
						const TileIndex t = TileAddXY(tile, x - 1, y - 1);
						good = (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && !IsBridgeAbove(t);
					}
				}
				if (!good) continue;
				if (++attempts > 40) break;
				const CommandCost clear = std::get<0>(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute, TileAddXY(tile, W, H), TileAddXY(tile, -1, -1), false));
				const CommandCost level = std::get<0>(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute, TileAddXY(tile, W, H), TileAddXY(tile, -1, -1), false, LevelMode::Level));
				bool flat = true;
				std::string why;
				const int z = GetTileZ(tile);
				for (int y = 0; y < H && flat; y++) {
					for (int x = 0; x < W && flat; x++) {
						const TileIndex t = TileAddXY(tile, x, y);
						auto [tileh, tz] = GetTileSlopeZ(t);
						flat = tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear);
						if (!flat) why = fmt::format("{}x{} slope {} z {}/{} type {}", x, y, tileh, tz, z, GetTileType(t));
					}
				}
				log(fmt::format("INFO levelling at {}x{}: {} / {} {}", TileX(tile), TileY(tile), clear.Succeeded() ? "ok" : GetString(clear.GetErrorMessage()), level.Succeeded() ? "ok" : GetString(level.GetErrorMessage()), why));
				if (flat) { origin = tile; break; }
			}
		}
		if (origin == INVALID_TILE) {
			log("FAIL no flat land of 16x14 tiles");
			return true;
		}
		log(fmt::format("INFO land at {}x{}", TileX(origin), TileY(origin)));
		/* The levelling made the towns angry: make them happy again. */
		for (Town *t : Town::Iterate()) {
			t->ratings[company] = RATING_MAXIMUM;
			t->have_ratings.Set(company);
		}
		auto at = [&](int x, int y) { return TileAddXY(origin, x, y); };

		/* 1. Copy a station, a bus stop, a bridge and a curve; mirror it; save and load it as a template. */
		ok &= check("rail station of 3 tiles", Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, at(1, 1), rt, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false));
		ok &= check("rail next to the station", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(7, 1), at(4, 1), rt, Track::X, false, false));
		ok &= check("a curve", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(6, 2), rt, Track::Upper, false));
		ok &= check("road", Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, at(1, 3), ROAD_X, ROADTYPE_ROAD, DisallowedRoadDirections{}, TownID::Invalid()));
		ok &= check("a bus stop on the road", Command<Commands::BuildRoadStop>::Do(DoCommandFlag::Execute, at(1, 3), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false));
		ok &= check("a rail bridge", Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute, at(5, 5), at(1, 5), TransportType::Rail, 0, rt, INVALID_ROADTYPE));
		const SectionClipboard clip = CopySection(at(0, 0), at(7, 6));
		size_t kinds[10] = {};
		for (const SectionPiece &p : clip.pieces) kinds[to_underlying(p.kind)]++;
		expect(kinds[to_underlying(SectionPieceKind::RailStation)] == 3, fmt::format("3 station tiles copied: {}", kinds[to_underlying(SectionPieceKind::RailStation)]));
		expect(kinds[to_underlying(SectionPieceKind::RoadStop)] == 1, "the bus stop is copied");
		expect(kinds[to_underlying(SectionPieceKind::Bridge)] == 1, "the bridge is copied once");
		SectionClipboard twice = clip;
		MirrorSection(twice);
		MirrorSection(twice);
		bool same = twice.pieces.size() == clip.pieces.size();
		for (size_t i = 0; same && i < clip.pieces.size(); i++) {
			const SectionPiece &a = clip.pieces[i];
			const SectionPiece &b = twice.pieces[i];
			same = a.dx == b.dx && a.dy == b.dy && a.track == b.track && a.direction == b.direction && a.road_bits == b.road_bits && a.length == b.length;
		}
		expect(same, "mirroring twice gives the section back");
		SectionClipboard mirrored = clip;
		MirrorSection(mirrored);
		const SectionPasteResult mp = PasteSection(mirrored, at(8, 0), true);
		expect(mp.failed == 0, fmt::format("pasted mirrored: {} built, {} failed", mp.built, mp.failed));
		expect(IsRailStationTile(at(12, 1)) && IsRailStationTile(at(14, 1)) && GetStationIndex(at(12, 1)) == GetStationIndex(at(14, 1)) && GetStationIndex(at(12, 1)) != GetStationIndex(at(1, 1)),
				"the mirrored station is one new station of 3 tiles");
		expect(IsPlainRailTile(at(9, 2)) && HasTrack(at(9, 2), Track::Left), "the mirrored curve goes the other way");
		expect(IsDriveThroughStopTile(at(14, 3)), "the mirrored bus stop is there");
		expect(IsBridgeTile(at(14, 5)) && IsBridgeTile(at(10, 5)) && GetOtherBridgeEnd(at(14, 5)) == at(10, 5), "the mirrored bridge is there");
		const std::string template_name = "prueba automatica";
		expect(SaveSectionTemplate(clip, template_name), "the section is saved as a template");
		const std::vector<std::string> names = ListSectionTemplates();
		expect(std::ranges::find(names, template_name) != names.end(), fmt::format("the template is in the list ({} templates)", names.size()));
		SectionClipboard loaded;
		expect(LoadSectionTemplate(template_name, loaded), "the template is loaded again");
		same = loaded.width == clip.width && loaded.height == clip.height && loaded.pieces.size() == clip.pieces.size();
		for (size_t i = 0; same && i < clip.pieces.size(); i++) {
			const SectionPiece &a = clip.pieces[i];
			const SectionPiece &b = loaded.pieces[i];
			same = a.kind == b.kind && a.dx == b.dx && a.dy == b.dy && a.track == b.track && a.direction == b.direction && a.road_bits == b.road_bits
				&& a.railtype == b.railtype && a.roadtype == b.roadtype && a.signals == b.signals && a.bridge_type == b.bridge_type && a.length == b.length && a.drive_through == b.drive_through;
		}
		expect(same, "the loaded template is the same as the saved section");
		std::error_code ec;
		std::filesystem::remove(OTTD2FS(GetSectionTemplateDir() + template_name + ".txt"), ec);

		/* 2. Undo: only what the command built goes, and most of the money comes back. */
		ok &= check("rail built before, not undone", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, at(2, 9), rt, Track::X, false));
		const uint undo_before = GetUndoCount();
		Command<Commands::BuildRailLong>::Post(at(5, 8), at(0, 8), rt, Track::X, false, false);
		Command<Commands::BuildRailLong>::Post(at(5, 9), at(0, 9), rt, Track::X, false, false);
		expect(IsPlainRailTile(at(4, 8)) && IsPlainRailTile(at(4, 9)), "two rails built by the player");
		expect(GetUndoCount() == undo_before + 2, fmt::format("two things can be undone: {}", GetUndoCount() - undo_before));
		const Money before_undo = Company::Get(company)->money;
		Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
		expect(!IsPlainRailTile(at(4, 9)) && IsPlainRailTile(at(2, 9)) && IsPlainRailTile(at(4, 8)), "undo removes the last rail, but not the rail that was there before");
		expect(Company::Get(company)->money > before_undo, fmt::format("undo gives money back: {} more", Company::Get(company)->money - before_undo));
		Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
		expect(!IsPlainRailTile(at(4, 8)), "undo again removes the first rail");
		{
			ok &= check("rail to copy", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(3, 11), at(0, 11), rt, Track::X, false, false));
			const SectionClipboard row = CopySection(at(0, 11), at(3, 11));
			const uint count = GetUndoCount();
			{
				UndoGroup group;
				PasteSection(row, at(0, 12));
			}
			expect(IsPlainRailTile(at(3, 12)) && GetUndoCount() == count + 1, "a paste is one thing to undo");
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			expect(!IsPlainRailTile(at(0, 12)) && !IsPlainRailTile(at(3, 12)) && IsPlainRailTile(at(3, 11)), "undoing the paste removes all of it, and only it");
		}
		{
			/* Rail over a road: the level crossing can be built over, copied, looked at by a toll booth and undone. */
			const TileIndex crossing = at(4, 8);
			ok &= check("road to cross", Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, crossing, ROAD_Y, ROADTYPE_ROAD, {}, TownID::Invalid()));
			Command<Commands::BuildRailLong>::Post(at(5, 8), at(0, 8), rt, Track::X, false, false);
			expect(IsLevelCrossingTile(crossing), "the rail crosses the road");
			Command<Commands::BuildRailLong>::Post(at(5, 8), at(0, 8), rt, Track::X, false, false);
			expect(!CopySection(crossing, crossing).Empty(), "a crossing can be copied");
			GetTollTraffic(crossing);
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			expect(IsNormalRoadTile(crossing) && GetRoadBits(crossing, RoadTramType::Road) == ROAD_Y && !IsPlainRailTile(at(2, 8)), "undo takes the rail away and leaves the road");
			ok &= check("clear the road", Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, crossing));
		}

		/* 3. The plan: rail goes into the plan for free, and is built later. */
		SetBuildPlanMode(true);
		const Money before_plan = Company::Get(company)->money;
		Command<Commands::BuildRailLong>::Post(at(14, 10), at(9, 10), rt, Track::X, false, false);
		expect(!IsPlainRailTile(at(10, 10)) && GetBuildPlanPieces(company) == 6 && Company::Get(company)->money == before_plan, fmt::format("in plan mode the rail is planned, not built: {} pieces", GetBuildPlanPieces(company)));
		expect(GetPlanTile(at(10, 10)) != nullptr && GetPlanTile(at(10, 10))->tracks.Test(Track::X), "the plan has the rail");
		SetBuildPlanMode(false);
		const PlanBuildResult plan_estimate = EstimateBuildPlan(company);
		expect(plan_estimate.built == 6 && plan_estimate.cost > 0, fmt::format("the plan can be built: {} pieces for {}", plan_estimate.built, plan_estimate.cost));
		const PlanBuildResult plan_built = BuildThePlan(company, true);
		expect(plan_built.built == 6 && IsPlainRailTile(at(10, 10)) && GetBuildPlanPieces(company) == 0, "the plan is built and empty");

		/* 3b. The plan with everything else: station, depot, signal, road with a bus stop, bridge and ramp. */
		if (Station *near_station = Station::GetIfValid(GetStationIndex(at(1, 1))); near_station != nullptr && near_station->town != nullptr) near_station->town->ratings[company] = RATING_MAXIMUM;
		SetBuildPlanMode(true);
		const Money before_objects = Company::Get(company)->money;
		const uint undo_objects = GetUndoCount();
		auto plan_station = [&](TileIndex tile, uint8_t length) {
			Command<Commands::BuildRailStation>::Post(tile, rt, Axis::X, 1, length, STAT_CLASS_DFLT, 0, StationID::Invalid(), false);
		};
		auto plan_signal = [&]() {
			Command<Commands::BuildSignal>::Post(at(6, 8), Track::X, SignalType::Block, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Block, 0, 0);
		};
		Command<Commands::BuildRailLong>::Post(at(9, 8), at(4, 8), rt, Track::X, false, false);
		plan_station(at(10, 8), 3);
		expect(_build_plan_objects.size() == 1 && GetPlanMarks(at(11, 8)) != nullptr, "a station goes into the plan");
		plan_station(at(10, 8), 3);
		expect(_build_plan_objects.empty() && GetPlanMarks(at(11, 8)) == nullptr, "planning the same station again takes it away");
		plan_station(at(11, 8), 2);
		plan_station(at(10, 8), 3);
		expect(_build_plan_objects.size() == 1, "another station on the same tiles replaces the first");
		Command<Commands::BuildRailDepot>::Post(at(13, 8), rt, DiagDirection::NE);
		plan_signal();
		expect(_build_plan_objects.size() == 3, fmt::format("station, depot and signal on planned rail: {}", _build_plan_objects.size()));
		plan_signal();
		plan_signal();
		expect(_build_plan_objects.size() == 3, "a signal turns twice");
		plan_signal();
		expect(_build_plan_objects.size() == 2, "and then goes away");
		plan_signal();
		Command<Commands::BuildRoadLong>::Post(at(9, 12), at(5, 12), ROADTYPE_ROAD, Axis::X, DisallowedRoadDirections{}, false, true, false);
		Command<Commands::BuildRoadStop>::Post(at(7, 12), 1, 1, RoadStopType::Bus, true, DiagDirection::NE, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false);
		Command<Commands::BuildBridge>::Post(at(6, 7), at(2, 7), TransportType::Rail, 0, rt, INVALID_ROADTYPE);
		Command<Commands::BuildRailLong>::Post(at(6, 13), at(4, 13), rt, Track::X, false, false);
		Command<Commands::BuildLayerTunnel>::Post(at(7, 13), rt, DiagDirection::Invalid);
		expect(_build_plan_objects.size() == 6, fmt::format("bus stop, bridge and a ramp after planned rail: {}", _build_plan_objects.size()));
		expect(Company::Get(company)->money == before_objects && GetUndoCount() == undo_objects && !IsRailStationTile(at(10, 8)) && !IsLayerTunnelTile(at(7, 13)), "nothing is built and nothing is paid");
		/* Demolishing in the plan mode takes pieces out of the plan, but not what is built. */
		Command<Commands::ClearArea>::Post(at(3, 7), at(1, 7), false);
		expect(_build_plan_objects.size() == 5 && GetPlanMarks(at(4, 7)) == nullptr, "the demolish tool takes the bridge out of the plan");
		Command<Commands::BuildBridge>::Post(at(6, 7), at(2, 7), TransportType::Rail, 0, rt, INVALID_ROADTYPE);
		SetBuildPlanMode(false);
		const PlanBuildResult objects_estimate = EstimateBuildPlan(company);
		log(fmt::format("INFO plan with everything: {} can be built, {} cannot, cost {}", objects_estimate.built, objects_estimate.failed, objects_estimate.cost));
		const PlanBuildResult objects_built = BuildThePlan(company, true);
		for (const PlanObject &o : _build_plan_objects) log(fmt::format("INFO still planned: kind {}", to_underlying(o.kind)));
		expect(objects_built.failed == 0 && _build_plan_objects.empty() && GetBuildPlanPieces(company) == 0, fmt::format("all of the plan is built: {} built, {} failed", objects_built.built, objects_built.failed));
		expect(IsRailStationTile(at(10, 8)) && IsRailStationTile(at(12, 8)) && IsRailDepotTile(at(13, 8)), "the planned station and depot are there");
		expect(IsPlainRailTile(at(6, 8)) && HasSignals(at(6, 8)) && HasSignalOnTrack(at(6, 8), Track::X), "the planned signal is there");
		expect(IsDriveThroughStopTile(at(7, 12)) && IsBridgeTile(at(2, 7)) && GetOtherBridgeEnd(at(2, 7)) == at(6, 7), "the planned bus stop and bridge are there");
		expect(IsLayerTunnelTile(at(7, 13)) && GetTunnelBridgeDirection(at(7, 13)) == DiagDirection::SW, "the planned ramp goes down from the planned rail");

		/* 4. Track wear. */
		_track_wear.erase(at(10, 10));
		for (int i = 0; i < 3; i++) NoteTrackPass(at(10, 10));
		expect(_track_wear[at(10, 10)] == 3 && GetTrackWearSpeedPercent(at(10, 10)) == 100, "three trains wear the rail a little");
		_track_wear[at(10, 10)] = TRACK_WEAR_WORN;
		expect(GetTrackWearSpeedPercent(at(10, 10)) == 75, "worn rail: 3/4 of the speed");
		_track_wear[at(10, 10)] = TRACK_WEAR_VERY_WORN;
		expect(GetTrackWearSpeedPercent(at(10, 10)) == 50 && CountWornTracks(company) >= 1, "very worn rail: half the speed");
		const CommandCost renew = Command<Commands::RenewTrack>::Do(DoCommandFlag::Execute, at(14, 10), at(9, 10));
		ok &= check("renew the rail", renew);
		expect(GetTrackWearSpeedPercent(at(10, 10)) == 100 && renew.GetCost() > 0, "renewed rail: full speed again");
		expect(Command<Commands::RenewTrack>::Do({}, at(14, 10), at(9, 10)).Failed(), "nothing to renew a second time");

		/* 4b. Automatic renewal: the most worn first, within the budget. */
		extern void TrackWearMonthlyLoop();
		const std::map<TileIndex, uint16_t> old_wear = _track_wear;
		_track_wear.clear();
		for (int x = 9; x <= 14; x++) _track_wear[at(x, 10)] = static_cast<uint16_t>(TRACK_WEAR_VERY_WORN + x);
		_track_wear[at(0, 11)] = TRACK_WEAR_VERY_WORN / 5;
		const TrackWearSummary wear = GetTrackWearSummary(company, 45);
		expect(wear.tiles == 7 && wear.due == 6 && wear.very_worn == 6 && wear.worst == at(14, 10) && wear.due_cost > 0, fmt::format("7 tiles with wear, 6 to renew for {}", wear.due_cost));
		TrackWearMonthlyLoop();
		expect(_track_wear.size() == 7, "nothing is renewed while it is off");
		const Money third = wear.due_cost / 3 + 2;
		ok &= check("turn on the automatic renewal", Command<Commands::SetTrackRenewal>::Do(DoCommandFlag::Execute, true, static_cast<uint8_t>(45), third));
		const Money before_renewal = Company::Get(company)->money;
		TrackWearMonthlyLoop();
		const TrackRenewal renewal = GetTrackRenewal(company);
		expect(renewal.renewed_last_month >= 1 && renewal.renewed_last_month < 6 && renewal.spent_last_month <= third && before_renewal - Company::Get(company)->money == renewal.spent_last_month,
				fmt::format("a budget of {} renews {} tiles for {}", third, renewal.renewed_last_month, renewal.spent_last_month));
		expect(!_track_wear.contains(at(14, 10)) && _track_wear.contains(at(9, 10)), "the most worn goes first");
		expect(Command<Commands::SetTrackRenewal>::Do({}, true, static_cast<uint8_t>(5), third).Failed(), "renewing from 5% is not allowed");
		const std::vector<Problem> problems = CollectProblems(company);
		for (const Problem &p : problems) log(fmt::format("INFO alert: {}", p.text));
		expect(std::ranges::any_of(problems, [](const Problem &p) { return p.kind == ProblemKind::TrackWorn && p.tile != INVALID_TILE; }), "the worn rail is in the list of alerts");
		ok &= check("renew all worn rail", Command<Commands::RenewAllTrack>::Do(DoCommandFlag::Execute, static_cast<uint8_t>(45)));
		expect(_track_wear.size() == 1 && Command<Commands::RenewAllTrack>::Do({}, static_cast<uint8_t>(45)).Failed(), "all worn rail is renewed, the rest stays");
		expect(std::ranges::none_of(CollectProblems(company), [](const Problem &p) { return p.kind == ProblemKind::TrackWorn; }), "and the alert goes away");
		_track_wear = old_wear;

		/* 5. Contracts. */
		const Station *st = IsTileType(at(1, 1), TileType::Station) ? Station::GetByTile(at(1, 1)) : nullptr;
		CargoType passengers = INVALID_CARGO;
		for (const CargoSpec *cs : CargoSpec::Iterate()) {
			if (cs->IsValid() && IsCargoInClass(cs->Index(), CargoClass::Passengers)) { passengers = cs->Index(); break; }
		}
		if (st != nullptr && st->town != nullptr && IsValidCargoType(passengers)) {
			Contract c;
			c.id = _next_contract_id++;
			c.kind = ContractKind::TownDelivery;
			c.town = st->town->index;
			c.cargo = passengers;
			c.goal = 100;
			c.reward = 50000;
			c.offer_end = TimerGameEconomy::date + 90;
			_contracts.push_back(c);
			log(fmt::format("INFO contract: {}", GetContractText(c)));
			ok &= check("accept the contract", Command<Commands::AcceptContract>::Do(DoCommandFlag::Execute, c.id));
			const Money before_contract = Company::Get(company)->money;
			NoteContractTownDelivery(company, passengers, st->index, 60);
			auto it = std::ranges::find_if(_contracts, [&](const Contract &o) { return o.id == c.id; });
			expect(it != _contracts.end() && it->progress == 60 && it->company == company, "60 of 100 passengers delivered");
			NoteContractTownDelivery(company, passengers, st->index, 50);
			it = std::ranges::find_if(_contracts, [&](const Contract &o) { return o.id == c.id; });
			expect(it == _contracts.end() && Company::Get(company)->money - before_contract == 50000, fmt::format("the contract is done and pays its reward: {}", Company::Get(company)->money - before_contract));
		} else {
			expect(false, "a station of a town for the contract");
		}

		/* 6. Events, and new contracts and events over the months. */
		const Town *town = st != nullptr ? st->town : nullptr;
		const Industry *industry = nullptr;
		for (const Industry *i : Industry::Iterate()) { industry = i; break; }
		if (town != nullptr && industry != nullptr) {
			_game_events.clear();
			_game_events.push_back({GameEventKind::Festival, town->index, IndustryID::Invalid(), TimerGameEconomy::date, TimerGameEconomy::date + 30});
			_game_events.push_back({GameEventKind::Strike, TownID::Invalid(), industry->index, TimerGameEconomy::date, TimerGameEconomy::date + 30});
			expect(GetTownEventPercent(town->index) == 200, "a festival doubles the passengers of the town");
			expect(GetIndustryEventPercent(industry->index) == 0, "a strike stops the industry");
			for (GameEvent &e : _game_events) e.end = TimerGameEconomy::date;
			_gameplay_options.events = false;
			GameplayMonthlyLoop();
			expect(_game_events.empty(), "events end when their time is over");
			_gameplay_options.events = true;
		}
		uint started = 0;
		size_t offered = 0;
		for (int month = 0; month < 36; month++) {
			const size_t events_before = _game_events.size();
			GameplayMonthlyLoop();
			if (_game_events.size() > events_before) started++;
			offered = std::max(offered, _contracts.size());
		}
		expect(started > 0, fmt::format("random events start over three years: {}", started));
		expect(offered > 0, fmt::format("towns and industries offer contracts: up to {} at the same time", offered));
		for (const Contract &c : _contracts) log(fmt::format("INFO offered: {}, reward {}", GetContractText(c), c.reward));

		/* 7. Jams: the days counted this month are shown next month. */
		_jam_this_month[at(10, 10)] = 12;
		GameplayMonthlyLoop();
		expect(GetJamDays(at(10, 10)) == 12, "the jam of last month is on the map");

		/* 8. The frequency of a line: one train between the two stations, a vehicle every 10 days needs two. */
		ok &= check("depot at the end of the mirrored station", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(15, 1), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(15, 1), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (check("build a train", build_cost)) {
			Order order_a, order_b;
			order_a.MakeGoToStation(GetStationIndex(at(1, 1)));
			order_b.MakeGoToStation(GetStationIndex(at(12, 1)));
			check("order to the first station", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 0, order_a));
			check("order to the second station", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 1, order_b));
			check("travel time to the first station", Command<Commands::ChangeTimetable>::Do(DoCommandFlag::Execute, vehicle, 0, MTF_TRAVEL_TIME, static_cast<uint16_t>(Ticks::DAY_TICKS * 10)));
			check("travel time to the second station", Command<Commands::ChangeTimetable>::Do(DoCommandFlag::Execute, vehicle, 1, MTF_TRAVEL_TIME, static_cast<uint16_t>(Ticks::DAY_TICKS * 10)));
			const Vehicle *v = Vehicle::Get(vehicle);
			ok &= check("a vehicle every 10 days", Command<Commands::SetLineTargetInterval>::Do(DoCommandFlag::Execute, vehicle, 10));
			expect(GetLineTargetVehicles(v->orders) == 2, fmt::format("a round trip of 20 days needs 2 vehicles: {}", GetLineTargetVehicles(v->orders)));
			LinesMonthlyLoop();
			expect(v->orders->GetNumVehicles() == 2, fmt::format("a vehicle is added to the line: {}", v->orders->GetNumVehicles()));
			ok &= check("a vehicle every 30 days", Command<Commands::SetLineTargetInterval>::Do(DoCommandFlag::Execute, vehicle, 30));
			LinesMonthlyLoop();
			expect(_line_vehicles_to_sell.size() == 1, fmt::format("one vehicle goes to be sold: {}", _line_vehicles_to_sell.size()));

			/* Scheduled departures. */
			auto set_departures = [&](VehicleOrderID index, uint16_t interval, uint16_t offset) { return Command<Commands::SetDepartures>::Do(DoCommandFlag::Execute, vehicle, index, interval, offset); };
			expect(set_departures(0, 5, 5).Failed() && set_departures(9, 5, 0).Failed() && set_departures(0, LINE_TARGET_MAX_DAYS + 1, 0).Failed(), "a shift as long as the interval, a missing order and a long interval are refused");
			{
				Backup<CompanyID> other(_current_company, CompanyID{14});
				expect(set_departures(0, 5, 0).Failed(), "another company can't set the departures");
				other.Restore();
			}
			ok &= check("a departure every 5 days, shifted by 2", set_departures(0, 5, 2));
			Vehicle *w = Vehicle::Get(vehicle);
			Order *o = w->orders->GetOrderAt(0);
			const uint64_t saved_counter = TimerGameTick::counter;
			const Order saved_order = w->current_order;
			const StationID saved_visited = w->last_station_visited;
			const VehicleOrderID saved_index = w->cur_real_order_index;
			const uint64_t slot = (100 * 5 + 2) * Ticks::DAY_TICKS;
			w->cur_real_order_index = 0;
			w->current_order.MakeLoading(true);
			w->last_station_visited = o->GetDestination().ToStationID();
			auto holds = [&](uint64_t tick) { TimerGameTick::counter = tick; return LineHoldsVehicle(w); };
			expect(holds(slot - 1) && !holds(slot) && !holds(slot + 60) && holds(slot + 5 * Ticks::DAY_TICKS / 4 + 1), "a vehicle waits for the departure, leaves at it or a little late, and waits for the next when it is too late");
			TimerGameTick::counter = slot + 3;
			LineVehicleDeparted(w);
			expect(o->last_departure_slot == slot && holds(slot + 4) && holds(slot + 5 * Ticks::DAY_TICKS - 1) && !holds(slot + 5 * Ticks::DAY_TICKS), "only one vehicle leaves at each departure");
			expect(GetDepartureVehicles(w->orders, *o) == 4, fmt::format("a round trip of 20 days needs 4 vehicles for a departure every 5 days: {}", GetDepartureVehicles(w->orders, *o)));
			w->last_station_visited = w->orders->GetOrderAt(1)->GetDestination().ToStationID();
			expect(!holds(slot + 4), "other stations of the line are not affected");
			TimerGameTick::counter = saved_counter;
			w->current_order = saved_order;
			w->last_station_visited = saved_visited;
			w->cur_real_order_index = saved_index;
			ok &= check("no more schedule", set_departures(0, 0, 0));
			expect(!o->HasDepartures(), "the schedule is gone");
			ok &= check("a schedule kept for the saved game", set_departures(1, 7, 3));
			w->orders->GetOrderAt(1)->last_departure_slot = 3 * Ticks::DAY_TICKS;
		} else {
			ok = false;
		}

		/* 9. The metro map: the line of the trains between two stations. */
		for (bool schematic : {true, false}) {
			const MetroMap metro = BuildMetroMap(company, {}, schematic);
			expect(metro.lines.size() == 1 && metro.stops.size() == 2 && metro.lines[0].edges.size() == 1 && metro.lines[0].vehicles == 2,
					fmt::format("metro map: {} line, {} stations, {} vehicles", metro.lines.size(), metro.stops.size(), metro.lines.empty() ? 0 : metro.lines[0].vehicles));
			expect(metro.stops.size() == 2 && (metro.stops[0].x != metro.stops[1].x || metro.stops[0].y != metro.stops[1].y), "the stations are on different places of the map");
		}
		expect(BuildMetroMap(company, {false, true, false}, true).lines.empty(), "without trains the metro map is empty");

		/* 10. The tutorial sees what the player builds. */
		ResetTutorial();
		expect(!IsTutorialStepDone(TutorialStep::SurfaceRail) && !IsTutorialStepDone(TutorialStep::Entrance), "the tutorial starts with nothing done");
		Command<Commands::BuildRailLong>::Post(at(3, 9), at(3, 9), rt, Track::X, false, false);
		expect(IsTutorialStepDone(TutorialStep::SurfaceRail) && !IsTutorialStepDone(TutorialStep::UndergroundRail), "the tutorial sees the rail");
		const TileIndex below = GetOtherTunnelBridgeEnd(at(7, 13));
		Command<Commands::BuildRailLong>::Post(TileAddByDiagDir(below, DiagDirection::SW), TileAddByDiagDir(below, DiagDirection::SW), rt, Track::X, false, false);
		expect(IsTutorialStepDone(TutorialStep::UndergroundRail), "and the rail underground");
		ResetTutorial();

		/* Something planned, for the test of loading. */
		SetBuildPlanMode(true);
		plan_station(at(9, 11), 3);
		Command<Commands::BuildRailDepot>::Post(at(12, 11), rt, DiagDirection::NE);
		SetBuildPlanMode(false);
		expect(_build_plan_objects.size() == 2, "a station and a depot stay planned in the saved game");
		cur_company.Restore();

		const bool saved = SaveOrLoad("ug_test.sav", SaveLoadOperation::Save, DetailedFileType::GameFile, Subdirectory::Save, false) == SaveLoadResult::Ok;
		expect(saved, "saved the game as ug_test.sav");
		log(fmt::format("RESULT {}: features test", ok ? "PASS" : "FAIL"));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "viaduct") {
		/* The automatic viaduct: a straight line of flat land with a rail across it, a viaduct over it all, and a train over the viaduct. */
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
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 10000000);
		const RailType rt = RAILTYPE_RAIL;
		static constexpr int LENGTH = 24;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			const int z = GetTileZ(tile);
			if (z < 1) continue;
			bool good = true;
			auto flat = [&](int x, int y) {
				const TileIndex t = TileAddXY(tile, x, y);
				auto [tileh, tz] = GetTileSlopeZ(t);
				return tileh == SLOPE_FLAT && tz == z && IsTileType(t, TileType::Clear) && !IsBridgeAbove(t);
			};
			for (int x = 0; x < LENGTH && good; x++) good = flat(x, 0);
			/* Beside the line: the rail across it, the depot and the test tile. */
			for (int x : {5, 10, 12, 14}) {
				for (int y = -2; y <= 2 && good; y++) good = flat(x, y);
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no straight strip of flat land");
			cur_company.Restore();
			return true;
		}
		auto at = [&](int x, int y = 0) { return TileAddXY(origin, x, y); };
		const int z = GetTileZ(origin);
		const uint air = GetLevelLayer(z + 1);
		log(fmt::format("INFO viaduct from {}x{} to {}x{} at height {}", TileX(at(1)), TileY(at(1)), TileX(at(LENGTH - 2)), TileY(at(LENGTH - 2)), z));
		bool ok = true;
		auto expect_fail = [&](const std::string &what, const CommandCost &cost, StringID error) {
			const bool good = cost.Failed() && (error == INVALID_STRING_ID || cost.GetErrorMessage() == error);
			log(fmt::format("{} {}: {}", good ? "OK  " : "FAIL", what, cost.Failed() ? GetString(cost.GetErrorMessage()) : "it was allowed"));
			ok &= good;
		};

		/* A rail across the line on the ground: the viaduct passes over it. */
		ok &= check("rail across the line, on the ground", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(10, 2), at(10, -2), rt, Track::Y, false, false));
		/* A depot beside the line: nothing may stand above it. */
		ok &= check("depot beside the line", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(14, 2), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();

		/* The rules for building in the air. */
		expect_fail("rail on the level of the ground itself is not in the air", Command<Commands::BuildRailLong>::Do({}, TileOnLayer(at(5, 2), GetLevelLayer(z)), TileOnLayer(at(5, 2), GetLevelLayer(z)), rt, Track::X, false, false), INVALID_STRING_ID);
		expect_fail("rail too high above the ground for pillars", Command<Commands::BuildRailLong>::Do({}, TileOnLayer(at(5, 2), GetLevelLayer(z + 1 + _settings_game.construction.max_bridge_height)), TileOnLayer(at(5, 2), GetLevelLayer(z + 1 + _settings_game.construction.max_bridge_height)), rt, Track::X, false, false), STR_ERROR_ELEVATED_TOO_HIGH);
		expect_fail("rail in the air above a depot", Command<Commands::BuildRailLong>::Do({}, TileOnLayer(at(14, 2), air), TileOnLayer(at(14, 2), air), rt, Track::X, false, false), STR_ERROR_ELEVATED_NOTHING_TO_STAND_ON);
		{
			CommandCost one = Command<Commands::BuildRailLong>::Do({}, TileOnLayer(at(5, 2), air), TileOnLayer(at(5, 2), air), rt, Track::X, false, false);
			ok &= check("one rail in the air, one level above flat land, can be built", one);
			log(fmt::format("{} it costs more than a rail on the ground (pillars): {}", one.GetCost() > RailBuildCost(rt) ? "OK  " : "FAIL", one.GetCost()));
		}

		/* The automatic viaduct. */
		expect_fail("a viaduct not in a straight line", Command<Commands::BuildAutoViaduct>::Do({}, at(1), at(8, 2), rt, 0), STR_ERROR_AUTO_TUNNEL_NOT_STRAIGHT);
		expect_fail("a viaduct of three tiles is too short", Command<Commands::BuildAutoViaduct>::Do({}, at(1), at(3), rt, 0), STR_ERROR_AUTO_TUNNEL_TOO_SHORT);
		CommandCost estimate = Command<Commands::BuildAutoViaduct>::Do({}, at(1), at(LENGTH - 2), rt, 0);
		ok &= check("the whole viaduct can be built", estimate);
		CommandCost built = Command<Commands::BuildAutoViaduct>::Do(DoCommandFlag::Execute, at(1), at(LENGTH - 2), rt, 0);
		ok &= check("build the automatic viaduct", built);
		log(fmt::format("{} it costs what the test said ({} and {})", built.GetCost() == estimate.GetCost() ? "OK  " : "FAIL", estimate.GetCost(), built.GetCost()));
		ok &= built.GetCost() == estimate.GetCost();
		const bool shape = IsLayerTunnelTile(at(1)) && IsLayerTunnelLowerEnd(at(1)) && IsLayerTunnelTile(TileOnLayer(at(2), air))
			&& IsTileType(TileOnLayer(at(3), air), TileType::Railway) && IsTileType(TileOnLayer(at(LENGTH / 2), air), TileType::Railway)
			&& IsLayerTunnelTile(TileOnLayer(at(LENGTH - 3), air)) && IsLayerTunnelTile(at(LENGTH - 2)) && IsLayerTunnelLowerEnd(at(LENGTH - 2))
			&& IsElevatedRampEnd(at(1)) && IsElevatedRampEnd(TileOnLayer(at(2), air)) && !IsSunkLayerTunnelEnd(TileOnLayer(at(2), air));
		log(fmt::format("{} ramp ends on the ground at both ends, rail on pillars one level up in between", shape ? "OK  " : "FAIL"));
		ok &= shape;
		const bool above = IsElevatedAbove(at(10)) && !IsElevatedAbove(at(10, 2)) && GetElevatedPixelRise(at(10)) > 0;
		log(fmt::format("{} the rail across the line is below the viaduct; the viaduct is seen from the surface", above ? "OK  " : "FAIL"));
		ok &= above;

		/* Nothing may be put under it, nor may the ground rise into it. */
		expect_fail("a depot under the viaduct", Command<Commands::BuildRailDepot>::Do({}, at(12), rt, DiagDirection::NE), STR_ERROR_ELEVATED_IN_THE_WAY);
		expect_fail("raising the ground under the viaduct", std::get<0>(Command<Commands::TerraformLand>::Do({}, at(12), SLOPE_N, true)), STR_ERROR_ELEVATED_IN_THE_WAY);
		CommandCost again = Command<Commands::BuildAutoViaduct>::Do({}, at(1), at(LENGTH - 2), rt, 0);
		log(fmt::format("{} the same viaduct can't be built twice", again.Failed() ? "OK  " : "FAIL"));
		ok &= again.Failed();

		/* A train over it. */
		ok &= check("depot at the west end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0), rt, DiagDirection::SW));
		ok &= check("depot at the east end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(LENGTH - 1), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();
		log(fmt::format("{} screenshot of the viaduct from the surface", MakeTileScreenshot(at(LENGTH / 2), 800, 500, "ug_viaduct") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot of the viaduct level", MakeTileScreenshot(TileOnLayer(at(LENGTH / 2), air), 800, 500, "ug_viaduct_level") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the viaduct failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = false;
		_test->need_layer_changes = true;
		_test->must_reach = at(LENGTH - 1);
		_test->save_when_done = true;
		_test->viaduct = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "tenders") {
		extern void RunTenderTest(std::optional<FileHandle> &&file);
		RunTenderTest(std::move(file));
		return true;
	}

	if (argv.size() > 1 && (argv[1] == "towngrowth" || argv[1] == "towngrowthstate")) {
		extern void RunTownGrowthTest(std::optional<FileHandle> &&file, bool state);
		RunTownGrowthTest(std::move(file), argv[1] == "towngrowthstate");
		return true;
	}

	if (argv.size() > 3 && argv[1] == "townyears") {
		extern void RunTownYearsTest(std::optional<FileHandle> &&file, uint half_years, bool option);
		RunTownYearsTest(std::move(file), ParseInteger<uint>(argv[2]).value_or(4), argv[3] == "on");
		return true;
	}

	if (argv.size() > 1 && argv[1] == "companies") {
		extern void RunCompaniesTest(std::optional<FileHandle> &&file);
		RunCompaniesTest(std::move(file));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "owners") {
		extern void RunOwnersTest(std::optional<FileHandle> &&file);
		RunOwnersTest(std::move(file));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "challenges") {
		extern void RunChallengeTest(std::optional<FileHandle> &&file);
		RunChallengeTest(std::move(file));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "challengestate") {
		for (const auto &[c, ch] : _challenges) log(fmt::format("INFO company {}: {}, counted {}, since {}", c, GetChallengeText(ch.kind, ch.town), ch.counted, ch.start.base()));
		for (const auto &[key, medal] : _challenge_medals) log(fmt::format("INFO company {}: medal {} of {}", key.first, to_underlying(medal), to_underlying(key.second)));
		log(_challenges.empty() ? "RESULT FAIL: no challenge" : "RESULT PASS: challenge state");
		return true;
	}

	if (argv.size() > 1 && argv[1] == "tenderstate") {
		for (const Contract &c : _contracts) {
			if (c.IsTender()) log(fmt::format("INFO {}, price {}, company {}, bids {} and {}", GetContractText(c), c.reward, c.company, c.bids[0], c.bids[1]));
		}
		return true;
	}

	if (argv.size() > 1 && argv[1] == "highway") {
		extern void RunHighwayTest(std::optional<FileHandle> &&file);
		RunHighwayTest(std::move(file));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "autoroute") {
		/* A viaduct and a tunnel with curves, found between two points, with the preview, undo and redo, and a train over the viaduct. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		AutoRestoreBackup local_company(_local_company, company);
		Backup<CompanyID> cur_company(_current_company, company);
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 100000000);
		const RailType rt = RAILTYPE_RAIL;
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		auto open_flat = [](TileIndex t) { return IsValidTile(t) && GetTileSlope(t) == SLOPE_FLAT && GetTileZ(t) >= 1 && (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && !IsBridgeAbove(t); };
		/* Tiles for a depot behind both ends of a route. */
		auto depots = [](const std::vector<TileIndex> &points, const AutoRoute &route, bool viaduct) {
			const uint n = std::abs(route.level - static_cast<int>(GetTileZ(points.front())));
			DiagDirection out = route.pieces[0].first.direction, in = route.pieces[n].first.direction;
			if (!viaduct) { out = ReverseDiagDir(out); in = ReverseDiagDir(in); }
			return std::array<std::pair<TileIndex, DiagDirection>, 2>{{{TileAddByDiagDir(points.front(), out), ReverseDiagDir(out)}, {TileAddByDiagDir(points.back(), in), ReverseDiagDir(in)}}};
		};

		std::vector<TileIndex> up, down;
		double slowest = 0;
		uint searches = 0;
		for (TileIndex tile : Map::Iterate()) {
			if (!up.empty() && !down.empty()) break;
			if (DistanceFromEdge(tile) < 40 || TileX(tile) % 7 != 0 || TileY(tile) % 7 != 0 || !open_flat(tile)) continue;
			const TileIndex end = TileAddXY(tile, 19, 11);
			if (!open_flat(end)) continue;
			for (bool viaduct : {true, false}) {
				auto &points = viaduct ? up : down;
				if (!points.empty() || (!viaduct && !up.empty() && DistanceManhattan(up.front(), tile) < 60)) continue;
				const std::vector<TileIndex> p{tile, end};
				const auto t0 = std::chrono::steady_clock::now();
				const AutoRoute route = FindAutoRoute(p, rt, viaduct, false);
				slowest = std::max(slowest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
				searches++;
				if (route.pieces.empty() || route.curves < 2) continue;
				bool free = true;
				for (const auto &[t, d] : depots(p, route, viaduct)) free &= open_flat(t);
				if (free) points = p;
			}
		}
		log(fmt::format("INFO {} searches, the slowest took {:.1f} ms", searches, slowest));
		expect(!up.empty() && !down.empty(), "found places for a viaduct and a tunnel");
		if (up.empty() || down.empty()) {
			log("RESULT FAIL: no place");
			cur_company.Restore();
			return true;
		}

		VehicleID vehicle = VehicleID::Invalid();
		TileIndex reach = INVALID_TILE;
		for (bool viaduct : {false, true}) {
			const std::string name = viaduct ? "viaduct" : "tunnel";
			const std::vector<TileIndex> &points = viaduct ? up : down;
			const AutoRoute route = FindAutoRoute(points, rt, viaduct, false);
			const SectionPasteResult estimate = EstimatePieces(route.pieces);
			log(fmt::format("INFO {} at level {}: {} pieces, {} curved, cost {}", name, route.level, route.pieces.size(), route.curves, estimate.cost));
			expect(estimate.failed == 0, "each piece can be built");
			SetViewLayer(MAP_LAYER_SURFACE);
			BuildGhost ghost;
			AddGhostPieces(ghost, route.pieces, std::vector<bool>(route.pieces.size(), true));
			SetBuildGhost(std::move(ghost));
			MakeTileScreenshot(TileAddXY(points.front(), 9, 5), 900, 560, "ug_autoroute_preview_" + name);
			ClearBuildGhost();

			auto count_built = [&] {
				uint built = 0;
				for (const auto &[p, t] : route.pieces) {
					built += p.kind == SectionPieceKind::RailRamp ? IsLayerTunnelTile(t) : (IsPlainRailTile(t) && HasTrack(t, p.track));
				}
				return built;
			};
			const uint undo = GetUndoCount();
			const Money before = Company::Get(company)->money;
			AutoRouteClick(points.front(), rt, viaduct);
			AutoRouteClick(points.back(), rt, viaduct);
			expect(count_built() == 0, "marking the points builds nothing");
			AutoRouteClick(points.back(), rt, viaduct);
			expect(count_built() == route.pieces.size(), fmt::format("clicking the last point again builds all of it: {}", count_built()));
			expect(before - Company::Get(company)->money == estimate.cost, "it costs what the preview said");
			expect(GetUndoCount() == undo + 1, "it is one thing to undo");
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			expect(count_built() == 0 && GetRedoCount() == 1, "undo removes all of it, and it can be redone");
			expect(RedoBuild() && count_built() == route.pieces.size() && GetRedoCount() == 0 && GetUndoCount() == undo + 1, "redo builds all of it again");
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			expect(count_built() == 0 && RedoBuild() && count_built() == route.pieces.size(), "undo and redo work once more");

			TileIndex first = INVALID_TILE;
			for (const auto &[t, d] : depots(points, route, viaduct)) {
				ok &= check("depot behind an end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, t, rt, d));
				if (first == INVALID_TILE) first = t; else reach = t;
			}
			UpdateSignalsInBuffer();
			if (viaduct) {
				auto [build_cost, v, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, first, FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
				ok &= check("build train", build_cost);
				vehicle = v;
				if (build_cost.Succeeded()) check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
				UpdateSignalsInBuffer();
			}
			MakeTileScreenshot(TileAddXY(points.front(), 9, 5), 900, 560, "ug_autoroute_" + name);
		}

		/* The way of the second search must keep clear of what was built. */
		const AutoRoute again = FindAutoRoute(up, rt, true, false);
		expect(again.pieces.empty(), "no second viaduct from the same points");

		/* A point in between. */
		{
			const std::vector<TileIndex> &points = down;
			TileIndex via = INVALID_TILE;
			AutoRoute bent;
			/* Beside the tunnel that is there, wherever both ends are flat. */
			for (int side = -20; side <= 20 && bent.pieces.empty(); side++) {
				if (abs(side) < 3) continue;
				via = TileAddXY(points.front(), 4, side - 6);
				bent = FindAutoRoute({TileAddXY(points.front(), 0, side), via, TileAddXY(points.back(), 0, side)}, rt, false, false);
			}
			const bool passes = std::ranges::any_of(bent.pieces, [&](const PlacedPiece &p) { return TileOnLayer(p.second, MAP_LAYER_SURFACE) == via; });
			expect(!bent.pieces.empty() && passes, "a way through a point in between passes it");
		}

		/* Redo is forgotten after building something else. */
		{
			TileIndex a = INVALID_TILE;
			for (TileIndex t : Map::Iterate()) {
				if (DistanceFromEdge(t) > 5 && open_flat(t) && open_flat(TileAddXY(t, 1, 0)) && open_flat(TileAddXY(t, 2, 0)) && open_flat(TileAddXY(t, 3, 0))) { a = t; break; }
			}
			Command<Commands::BuildRailLong>::Post(TileAddXY(a, 1, 0), a, rt, Track::X, false, false);
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			expect(GetRedoCount() == 1, "a rail to redo");
			Command<Commands::BuildRail>::Post(TileAddXY(a, 3, 0), rt, Track::X, false);
			expect(GetRedoCount() == 0 && !IsPlainRailTile(a), "building something else forgets it");

			/* The preview of pasting: the piece over the rail that is there does not fit. */
			const SectionClipboard clip = CopySection(TileAddXY(a, 3, 0), TileAddXY(a, 3, 0));
			std::vector<bool> fits;
			std::vector<PlacedPiece> pieces = PlaceSection(clip, TileAddXY(a, 1, 0));
			for (const PlacedPiece &p : PlaceSection(clip, TileAddXY(a, 3, 0))) pieces.push_back(p);
			const SectionPasteResult r = EstimatePieces(pieces, &fits);
			expect(r.built == 1 && r.failed == 1 && fits.size() == 2 && fits[0] && !fits[1], "the preview tells which piece fits");
			BuildGhost ghost;
			AddGhostPieces(ghost, pieces, fits);
			SetBuildGhost(std::move(ghost));
			const GhostMark *good = GetBuildGhost(TileAddXY(a, 1, 0)), *bad = GetBuildGhost(TileAddXY(a, 3, 0));
			expect(good != nullptr && good->ok && bad != nullptr && !bad->ok, "blue and red marks on the map");
			MakeTileScreenshot(TileAddXY(a, 2, 0), 300, 200, "ug_paste_preview");
			ClearBuildGhost();
		}
		cur_company.Restore();
		if (!ok) log("FAIL some checks of the automatic routes failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = false;
		_test->need_layer_changes = true;
		_test->must_reach = reach;
		_test->save_when_done = true;
		_test->viaduct = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "curvebridge") {
		/* A bridge on pillars with two curves and two heights, its ramps built with the normal rail toolbar, and a train over it. */
		CompanyID company = _local_company;
		if (!Company::IsValidID(company)) {
			Company *c = DoStartupNewCompany(false);
			if (c == nullptr) {
				log("FAIL no company to build with");
				return true;
			}
			company = c->index;
		}
		AutoRestoreBackup local_company(_local_company, company);
		Backup<CompanyID> cur_company(_current_company, company);
		Company::Get(company)->money = std::max<Money>(Company::Get(company)->money, 10000000);
		const RailType rt = RAILTYPE_RAIL;
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 20) continue;
			const int z = GetTileZ(tile);
			if (z < 1) continue;
			bool good = true;
			for (int x = 0; x < 15 && good; x++) {
				for (int y = 0; y < 10 && good; y++) {
					const TileIndex t = TileAddXY(tile, x, y);
					auto [tileh, tz] = GetTileSlopeZ(t);
					good = tileh == SLOPE_FLAT && tz == z && (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && !IsBridgeAbove(t);
				}
			}
			if (good) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no field of flat land");
			cur_company.Restore();
			return true;
		}
		const int z = GetTileZ(origin);
		auto at = [&](int x, int y, int up = 0) { return TileOnLayer(TileAddXY(origin, x, y), up == 0 ? static_cast<uint>(MAP_LAYER_SURFACE) : GetLevelLayer(z + up)); };
		bool ok = true;
		auto expect = [&](bool good, const std::string &what) {
			log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
			ok &= good;
		};
		auto rail = [&](const std::string &what, TileIndex from, TileIndex to, Track track) {
			ok &= check(what, Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, to, from, rt, track, false, false));
			UpdateSignalsInBuffer();
		};
		/* Use a ramp button of the toolbar, as a player does. */
		auto ramp = [&](const std::string &what, bool up, TileIndex lower, TileIndex upper) {
			const TileIndex clicked = up ? lower : upper;
			SetViewLayer(GetTileLayer(clicked));
			Window *w = ShowBuildRailToolbar(rt);
			if (w == nullptr) {
				expect(false, "open the rail toolbar");
				return;
			}
			w->OnClick({}, up ? WID_RAT_RAMP_UP : WID_RAT_RAMP_DOWN, 1);
			w->OnPlacePresize({}, clicked);
			w->OnPlaceObject({}, clicked);
			expect(IsLayerTunnelTile(lower) && IsLayerTunnelTile(upper) && GetOtherTunnelEnd(lower) == upper, what);
			expect(_view_layer == GetTileLayer(up ? upper : lower), "the view goes to where the ramp comes out");
			expect(w->IsWidgetLowered(WID_RAT_AUTORAIL), "the rail tool is ready");
		};

		rail("rail on the ground below the bridge", at(8, 1), at(10, 1), Track::X);
		ok &= check("depot at the start", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, 0), rt, DiagDirection::SW));
		rail("rail to the first ramp", at(1, 0), at(1, 0), Track::X);
		ramp("ramp up from the ground to one level", true, at(2, 0), at(3, 0, 1));
		rail("rail at one level", at(4, 0, 1), at(4, 0, 1), Track::X);
		ramp("ramp up to two levels", true, at(5, 0, 1), at(6, 0, 2));
		rail("rail at two levels", at(7, 0, 2), at(8, 0, 2), Track::X);
		rail("first curve, in the air", at(9, 0, 2), at(9, 0, 2), Track::Right);
		rail("rail after the curve, over the rail on the ground", at(9, 1, 2), at(9, 2, 2), Track::Y);
		ramp("ramp down to one level", false, at(9, 4, 1), at(9, 3, 2));
		rail("rail at one level again", at(9, 5, 1), at(9, 5, 1), Track::Y);
		rail("second curve, in the air", at(9, 6, 1), at(9, 6, 1), Track::Left);
		rail("rail after the second curve", at(10, 6, 1), at(10, 6, 1), Track::X);
		ramp("ramp down to the ground", false, at(12, 6), at(11, 6, 1));
		rail("rail on the ground", at(13, 6), at(13, 6), Track::X);
		/* Points on every level, so the way to the end is searched in parts that change level. */
		rail("branch on the ground", at(1, 0), at(1, 0), Track::Right);
		rail("branch at two levels", at(7, 0, 2), at(7, 0, 2), Track::Right);
		rail("branch at one level", at(10, 6, 1), at(10, 6, 1), Track::Right);
		rail("branch at the end", at(13, 6), at(13, 6), Track::Right);
		ok &= check("depot at the end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(14, 6), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();

		/* Signals on the viaduct with the signal tool, from the view of the surface. */
		SetViewLayer(MAP_LAYER_SURFACE);
		if (Window *w = ShowBuildRailToolbar(rt), *main = GetMainWindow(); w != nullptr && main != nullptr && main->viewport != nullptr) {
			const Point old_cursor = _cursor.pos;
			ScrollMainWindowToTile(at(8, 0), true);
			UpdateViewportPosition(main, 0);
			_thd.size = {static_cast<int>(TILE_SIZE), static_cast<int>(TILE_SIZE)}; // Without a mouse nothing was selected yet.
			auto point = [&](TileIndex t) { // Put the cursor on a tile, where it is seen.
				const int level = GetTileLayer(t) == MAP_LAYER_SURFACE ? GetTileZ(t) : GetLayerLevel(GetTileLayer(t));
				const Point p = RemapCoords(TileX(t) * TILE_SIZE + 8, TileLayerY(t) * TILE_SIZE + 8, level * TILE_HEIGHT);
				_cursor.pos = {UnScaleByZoom(p.x - main->viewport->virtual_left, main->viewport->zoom) + main->viewport->left, UnScaleByZoom(p.y - main->viewport->virtual_top, main->viewport->zoom) + main->viewport->top};
			};
			auto use = [&](TileIndex from, TileIndex to) {
				point(from);
				w->OnPlaceObject({}, at(8, 3));
				point(to);
				w->OnPlaceMouseUp(VPM_SIGNALDIRS, DDSP_BUILD_SIGNALS, {}, at(8, 3), at(8, 3));
			};
			auto signal = [&](TileIndex t, Track track) { return IsPlainRailTile(t) && HasSignalOnTrack(t, track); };
			w->OnClick({}, WID_RAT_BUILD_SIGNALS, 1);
			point(at(8, 0, 2));
			for (Window *other = FindWindowFromPt(_cursor.pos.x, _cursor.pos.y); other != nullptr && other != main; other = FindWindowFromPt(_cursor.pos.x, _cursor.pos.y)) {
				if (other == w) {
					w->left = w->top = 0;
					if (FindWindowFromPt(_cursor.pos.x, _cursor.pos.y) == w) break;
				} else {
					other->Close();
				}
			}
			log(fmt::format("INFO cursor at {}x{}, view {}x{}", _cursor.pos.x, _cursor.pos.y, main->viewport->width, main->viewport->height));
			expect(FindWindowFromPt(_cursor.pos.x, _cursor.pos.y) == main, "the bridge is in sight");
			use(at(8, 0, 2), at(8, 0, 2));
			expect(signal(at(8, 0, 2), Track::X), "a click puts a signal on the viaduct, seen from the surface");
			use(at(9, 1, 2), at(9, 2, 2));
			expect(signal(at(9, 1, 2), Track::Y), "dragging puts signals on the viaduct");
			w->OnClick({}, WID_RAT_REMOVE, 1);
			use(at(8, 0, 2), at(8, 0, 2));
			expect(!signal(at(8, 0, 2), Track::X), "a click with the remove button takes it away");
			use(at(9, 1, 2), at(9, 2, 2));
			expect(!signal(at(9, 1, 2), Track::Y) && !signal(at(9, 2, 2), Track::Y), "dragging takes them away");
			_cursor.pos = old_cursor;
			ResetObjectToPlace();
		} else {
			expect(false, "open the rail toolbar for the signals");
		}
		expect(Command<Commands::BuildSignal>::Do(DoCommandFlag::Execute, at(2, 0), Track::X, SignalType::Block, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Block, 0, 0).Succeeded() && IsTunnelBridgeSignalEntrance(at(2, 0)), "a ramp takes signals too");
		expect(Command<Commands::RemoveSignal>::Do(DoCommandFlag::Execute, at(2, 0), Track::X).Succeeded() && !HasTunnelBridgeSignals(at(2, 0)), "and lets them go");
		UpdateSignalsInBuffer();

		/* The same with the road toolbar. */
		SetViewLayer(MAP_LAYER_SURFACE);
		ok &= check("road to a ramp", Command<Commands::BuildRoadLong>::Do(DoCommandFlag::Execute, at(2, 8), at(0, 8), ROADTYPE_ROAD, Axis::X, {}, false, true, false));
		if (Window *w = ShowBuildRoadToolbar(ROADTYPE_ROAD); w != nullptr) {
			TileIndex ramp_start;
			DiagDirection ramp_dir;
			ok &= check("a road ramp up fits here", FindLayerRampUp(at(3, 8), ramp_start, ramp_dir, TransportType::Road, RoadTramType::Road, DiagDirection::Invalid));
			if (IsValidTile(ramp_start)) ok &= check("and can be built", Command<Commands::BuildLayerRoadTunnel>::Do(DoCommandFlag::Auto, ramp_start, ROADTYPE_ROAD, ramp_dir));
			w->OnClick({}, WID_ROT_RAMP_UP, 1);
			w->OnPlacePresize({}, at(3, 8));
			w->OnPlaceObject({}, at(3, 8));
			expect(IsLayerTunnelTile(at(3, 8)) && GetTunnelBridgeTransportType(at(3, 8)) == TransportType::Road && _view_layer == GetLevelLayer(z + 1) && GetRoadBits(at(2, 8), RoadTramType::Road) == ROAD_X, "road ramp up with the road toolbar");

			/* The level buttons: the surface is between the air and the ground. */
			SetViewLayer(MAP_LAYER_SURFACE);
			ScrollMainWindowToTile(at(7, 5), true);
			const int ground = GetTileZ(GetMainViewCentreTile());
			w->OnClick({}, WID_ROT_LEVEL_UP, 1);
			expect(_view_layer != MAP_LAYER_SURFACE && GetLayerLevel(_view_layer) == ground + 1, "level up from the surface goes to the air");
			w->OnClick({}, WID_ROT_LEVEL_DOWN, 1);
			expect(_view_layer == MAP_LAYER_SURFACE, "level down from the air goes to the surface");
			w->OnClick({}, WID_ROT_LEVEL_DOWN, 1);
			expect(_view_layer != MAP_LAYER_SURFACE && GetLayerLevel(_view_layer) == ground - 1, "level down from the surface goes underground");
			w->OnClick({}, WID_ROT_LEVEL_UP, 1);
			expect(_view_layer == MAP_LAYER_SURFACE, "level up from underground goes to the surface");
		} else {
			expect(false, "open the road toolbar");
		}

		/* The levels window opened without a company must work once there is one. */
		CloseWindowById(WindowClass::UndergroundLayers, 0);
		_local_company = COMPANY_SPECTATOR;
		ShowUndergroundLayersWindow();
		if (Window *w = FindWindowById(WindowClass::UndergroundLayers, 0); w != nullptr) {
			w->OnInvalidateData(0, true);
			expect(w->IsWidgetDisabled(WID_UL_AUTO_VIADUCT), "a spectator can't use the building buttons");
			_local_company = company;
			w->OnInvalidateData(0, true);
			expect(!w->IsWidgetDisabled(WID_UL_AUTO_VIADUCT) && !w->IsWidgetDisabled(WID_UL_RAIL) && !w->IsWidgetDisabled(WID_UL_VENT), "with a company the building buttons work again");
		} else {
			expect(false, "open the levels window");
		}
		_local_company = company;
		ResetObjectToPlace();

		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		Order to_end;
		to_end.MakeGoToDepot(GetDepotIndex(at(14, 6)), OrderDepotTypeFlag::PartOfOrders, OrderNonStopFlags{});
		ok &= check("order to the depot at the end", Command<Commands::InsertOrder>::Do(DoCommandFlag::Execute, vehicle, 0, to_end));
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();
		log(fmt::format("{} screenshot of the bridge from the surface", MakeTileScreenshot(at(8, 3), 1000, 600, "ug_curvebridge") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot of the bridge on its level", MakeTileScreenshot(at(8, 3, 1), 1000, 600, "ug_curvebridge_level") ? "OK  " : "FAIL"));
		for (uint8_t style : {1, 2}) {
			Company::Get(company)->settings.viaduct_style = style;
			log(fmt::format("{} screenshot of style {}", MakeTileScreenshot(at(8, 3), 1000, 600, fmt::format("ug_curvebridge_style{}", style)) ? "OK  " : "FAIL", style));
		}
		Company::Get(company)->settings.viaduct_style = 0;
		if (!ok) log("FAIL some checks of the curved bridge failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = false;
		_test->need_layer_changes = true;
		_test->must_reach = at(14, 6);
		_test->save_when_done = true;
		_test->viaduct = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "bridge") {
		/* A cavern underground: a rail bridge over another rail on the same level, a depot at both ends. */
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
		bool ok = true;

		/* Eleven by five tiles of dry land, at least height 3. */
		TileIndex origin = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 16) continue;
			bool high = true;
			for (int x = 0; x < 11 && high; x++) {
				for (int y = -2; y <= 2 && high; y++) {
					TileIndex t = TileAddXY(tile, x, y);
					high = GetTileZ(t) >= 3 && !IsTileType(t, TileType::Water);
				}
			}
			if (high) { origin = tile; break; }
		}
		if (origin == INVALID_TILE) {
			log("FAIL no high ground for a cavern");
			cur_company.Restore();
			return true;
		}
		int min_z = INT_MAX;
		for (int x = 0; x < 11; x++) {
			for (int y = -2; y <= 2; y++) min_z = std::min(min_z, GetTileZ(TileAddXY(origin, x, y)));
		}
		const int level = min_z - 2;
		const uint layer = GetLevelLayer(level);
		auto at = [&](int x, int y) { return TileOnLayer(TileAddXY(origin, x, y), layer); };
		log(fmt::format("INFO cavern at {}x{}, level {}", TileX(origin), TileY(origin), level));

		ok &= check("build a rail across the cavern", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(5, -2), at(5, 2), rt, Track::Y, false, false));
		ok &= check("build depot at the west end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, 0), rt, DiagDirection::SW));
		ok &= check("build rails to the bridge", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(1, 0), at(2, 0), rt, Track::X, false, false));
		const size_t pages_before = Map::CountUndergroundPages();
		CommandCost bridge = Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute, at(7, 0), at(3, 0), TransportType::Rail, 0, rt, INVALID_ROADTYPE);
		ok &= check("build a rail bridge over the other rail", bridge);
		if (bridge.Failed()) {
			cur_company.Restore();
			return true;
		}
		const bool middle_ok = IsBridgeAbove(at(4, 0)) && IsBridgeAbove(at(5, 0)) && IsTileType(at(5, 0), TileType::Railway) && IsTileType(at(4, 0), TileType::Rock) && IsRockExcavated(at(4, 0));
		log(fmt::format("{} the rock under the bridge was dug out and the crossing rail stays below it ({} pages before, {} after)", middle_ok ? "OK  " : "FAIL", pages_before, Map::CountUndergroundPages()));
		ok &= middle_ok;
		ok &= check("build rails after the bridge", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(8, 0), at(9, 0), rt, Track::X, false, false));
		ok &= check("build depot at the east end", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(10, 0), rt, DiagDirection::NE));
		UpdateSignalsInBuffer();

		CommandCost over = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(at(4, 0), layer - 1));
		log(fmt::format("{} digging right above the bridge is refused: {}", over.Failed() ? "OK  " : "FAIL", over.Failed() ? GetString(over.GetErrorMessage()) : ""));
		ok &= over.Failed();
		CommandCost under_rail = Command<Commands::BuildRail>::Do({}, at(4, 0), rt, Track::Y, false);
		log(fmt::format("{} a rail under the bridge deck is allowed", under_rail.Succeeded() ? "OK  " : "FAIL"));
		ok &= under_rail.Succeeded();

		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, 0), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();
		log(fmt::format("{} screenshot of the cavern", MakeTileScreenshot(at(5, 0), 640, 400, "ug_bridge") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the bridge test failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = true;
		_test->need_layer_changes = false;
		_test->must_reach = at(9, 0);
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "road") {
		/* A road ramp from flat land down one level, an underground road and depot, and a bus driving through. */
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
		/* 'underground_test road <ticks> tram' does the same with tram tracks and a tram. */
		const bool tram = argv.size() > 3 && argv[3] == "tram";
		RoadType rt = ROADTYPE_ROAD;
		if (tram) {
			rt = INVALID_ROADTYPE;
			/* The track type of the first tram the company can buy. */
			for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
				const RoadType t = e->VehInfo<RoadVehicleInfo>().roadtype;
				if (RoadTypeIsTram(t) && IsEngineBuildable(e->index, VehicleType::Road, company) && HasRoadTypeAvail(company, t)) { rt = t; break; }
			}
			if (rt == INVALID_ROADTYPE) {
				for (const auto &c : _grfconfig) log(fmt::format("INFO NewGRF loaded: {}", c->filename));
				for (const Engine *e : Engine::IterateType(VehicleType::Road)) {
					if (RoadTypeIsTram(e->VehInfo<RoadVehicleInfo>().roadtype)) log(fmt::format("INFO tram engine {} intro {} buildable {}", e->index, e->intro_date, IsEngineBuildable(e->index, VehicleType::Road, company)));
				}
				log("FAIL no tram track type: load a NewGRF with trams");
				cur_company.Restore();
				return true;
			}
			log(fmt::format("INFO testing with tram tracks (road type {})", rt));
		}
		bool ok = true;

		TileIndex entrance = INVALID_TILE;
		DiagDirection dir = DiagDirection::NE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 12) continue;
			auto [slope, z] = GetTileSlopeZ(tile);
			if (slope != SLOPE_FLAT || z < 2 || !IsTileType(tile, TileType::Clear)) continue;
			for (DiagDirection d : {DiagDirection::NE, DiagDirection::SE}) {
				bool flat = true;
				for (int i = -4; i <= 6 && flat; i++) {
					TileIndex t = TileAdd(tile, TileOffsByDiagDir(d) * i);
					auto [s2, z2] = GetTileSlopeZ(t);
					flat = s2 == SLOPE_FLAT && z2 == z && IsTileType(t, TileType::Clear);
				}
				if (flat) { entrance = tile; dir = d; break; }
			}
			if (entrance != INVALID_TILE) break;
		}
		if (entrance == INVALID_TILE) {
			log("FAIL no flat place for a road entrance");
			cur_company.Restore();
			return true;
		}
		const DiagDirection back = ReverseDiagDir(dir);
		const Axis axis = DiagDirToAxis(dir);
		auto along = [&](TileIndex from, int i) { return TileAdd(from, TileOffsByDiagDir(dir) * i); };
		auto build_road = [&](TileIndex from, int first, int last) {
			CommandCost total(ExpensesType::Construction);
			for (int i = first; i <= last; i++) {
				CommandCost c = Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, along(from, i), AxisToRoadBits(axis), rt, DisallowedRoadDirections{}, TownID::Invalid());
				if (c.Failed()) return c;
				total.AddCost(c.GetCost());
			}
			return total;
		};

		CommandCost no_road = Command<Commands::BuildLayerRoadTunnel>::Do({}, entrance, rt, DiagDirection::Invalid);
		log(fmt::format("{} a road entrance without a road to it is refused: {}", no_road.Failed() ? "OK  " : "FAIL", no_road.Failed() ? GetString(no_road.GetErrorMessage()) : ""));
		ok &= no_road.Failed();

		ok &= check("build surface road to the entrance", build_road(entrance, -4, -1));
		if (!check("build road entrance on flat land", Command<Commands::BuildLayerRoadTunnel>::Do(DoCommandFlag::Execute, entrance, rt, DiagDirection::Invalid))) {
			cur_company.Restore();
			return true;
		}
		const TileIndex exit = GetOtherTunnelEnd(entrance);
		const bool exit_ok = IsTileType(exit, TileType::TunnelBridge) && GetTunnelBridgeTransportType(exit) == TransportType::Road && exit == TileOnLayer(along(entrance, 1), GetTileLayer(exit));
		log(fmt::format("{} the road ramp comes out on level {}", exit_ok ? "OK  " : "FAIL", GetLayerLevel(GetTileLayer(exit))));
		ok &= exit_ok;

		ok &= check("build road underground", build_road(exit, 1, 3));
		const TileIndex depot = along(exit, 4);
		ok &= check("build road depot underground", Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, depot, rt, back));

		/* A ramp going up from the underground road would follow the road too. */
		TileIndex start;
		DiagDirection ramp_dir;
		CommandCost up = FindLayerRampUp(TileOnLayer(along(entrance, -5), GetTileLayer(exit)), start, ramp_dir, TransportType::Road, GetRoadTramType(rt));
		log(fmt::format("{} a road ramp up needs a road leading to it: {}", up.Failed() ? "OK  " : "FAIL", up.Failed() ? GetString(up.GetErrorMessage()) : ""));
		ok &= up.Failed();

		EngineID engine = FindRoadEngine(company, rt);
		if (engine == EngineID::Invalid()) {
			log("FAIL no road vehicle to build");
			cur_company.Restore();
			return true;
		}
		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, engine, true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build road vehicle", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start road vehicle", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		cur_company.Restore();
		log(fmt::format("{} screenshot of the road entrance", MakeTileScreenshot(entrance, 640, 400, tram ? "ug_tram_entrance" : "ug_road_entrance") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot of the road underground", MakeTileScreenshot(along(exit, 2), 640, 400, tram ? "ug_tram_below" : "ug_road_below") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the road test failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the road vehicle for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "slopes") {
		/* Ramps going up underground, chained like stairs over three levels, a depot at both ends. */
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
		bool ok = true;
		/* Ten tiles in a row of dry land; the stairs go up to just below the lowest of them. */
		TileIndex first = INVALID_TILE;
		DiagDirection dir = DiagDirection::NE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 14) continue;
			for (DiagDirection d : {DiagDirection::SW, DiagDirection::SE}) {
				bool high = true;
				for (int i = 0; i < 10 && high; i++) {
					TileIndex t = TileAdd(tile, TileOffsByDiagDir(d) * i);
					high = GetTileZ(t) >= 2 && !IsTileType(t, TileType::Water);
				}
				if (high) { first = tile; dir = d; break; }
			}
			if (first != INVALID_TILE) break;
		}
		if (first == INVALID_TILE) {
			log("FAIL no high ground for underground stairs");
			cur_company.Restore();
			return true;
		}
		int min_z = INT_MAX;
		for (int i = 0; i < 10; i++) min_z = std::min(min_z, GetTileZ(TileAdd(first, TileOffsByDiagDir(dir) * i)));
		const int low = min_z - 3;
		auto at = [&](int i, int level) { return TileOnLayer(TileAdd(first, TileOffsByDiagDir(dir) * i), GetLevelLayer(level)); };
		const Track track = DiagDirToDiagTrack(dir);
		const DiagDirection back = ReverseDiagDir(dir);
		log(fmt::format("INFO stairs from {}x{} going {}, ground at height {}", TileX(first), TileY(first), to_underlying(dir), GetTileZ(first)));

		ok &= check(fmt::format("build depot on level {}", low), Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(0, low), rt, dir));
		ok &= check(fmt::format("build rails on level {}", low), Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(1, low), at(2, low), rt, track, false, false));

		TileIndex start;
		DiagDirection ramp_dir;
		CommandCost none = FindLayerRampUp(at(5, low), start, ramp_dir);
		log(fmt::format("{} a ramp up with no rail to it is refused", none.Failed() ? "OK  " : "FAIL"));
		ok &= none.Failed();
		CommandCost surface_up = FindLayerRampUp(TileOnLayer(first, MAP_LAYER_SURFACE), start, ramp_dir);
		log(fmt::format("{} a ramp up from the surface is refused", surface_up.Failed() ? "OK  " : "FAIL"));
		ok &= surface_up.Failed();

		for (int step = 0; step < 2; step++) {
			const int level = low + step;
			const TileIndex lower = at(3 + 2 * step, level);
			CommandCost found = FindLayerRampUp(lower, start, ramp_dir);
			const bool where_ok = found.Succeeded() && start == at(4 + 2 * step, level + 1) && ramp_dir == back;
			log(fmt::format("{} ramp up from level {}: it starts on the next tile, one level up", where_ok ? "OK  " : "FAIL", level));
			ok &= where_ok;
			if (!where_ok) break;
			ok &= check(fmt::format("build ramp from level {} up to level {}", level, level + 1), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, start, rt, ramp_dir));
			UpdateSignalsInBuffer();
			const bool ends_ok = IsTileType(lower, TileType::TunnelBridge) && GetOtherTunnelEnd(start) == lower;
			log(fmt::format("{} its lower end is the clicked tile", ends_ok ? "OK  " : "FAIL"));
			ok &= ends_ok;
		}
		ok &= check(fmt::format("build rails on level {}", low + 2), Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, at(7, low + 2), at(8, low + 2), rt, track, false, false));
		ok &= check(fmt::format("build depot on level {}", low + 2), Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, at(9, low + 2), rt, back));
		UpdateSignalsInBuffer();

		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, at(0, low), FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();
		log(fmt::format("{} screenshot of the stairs", MakeTileScreenshot(at(5, low + 1), 640, 400, "ug_slopes") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the slopes test failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->underground_only = true;
		_test->min_layers = 3;
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "levels") {
		/* Height levels: an entrance from flat land, the rules for room underground, and storage only where dug. */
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
		bool ok = true;

		log(fmt::format("INFO {} layers: surface and levels {} to {}", Map::LayerCount(), Map::TopLevel(), Map::BottomLevel()));
		const size_t pages_at_start = Map::CountUndergroundPages();

		/* Looking does not store anything: read a whole level and take pictures of it. */
		const uint look_layer = GetLevelLayer(-5);
		uint rock = 0;
		for (uint y = 0; y < Map::SizeY(); y++) {
			for (uint x = 0; x < Map::SizeX(); x++) rock += IsTileType(TileOnLayer(TileXY(x, y), look_layer), TileType::Rock) ? 1 : 0;
		}
		MakeLayerMinimapScreenshot(look_layer, "ug_levels_minimap");
		const size_t pages_after_look = Map::CountUndergroundPages();
		log(fmt::format("{} reading level -5 ({} rock tiles) and drawing its minimap stores nothing ({} pages before, {} after)",
				pages_after_look == pages_at_start ? "OK  " : "FAIL", rock, pages_at_start, pages_after_look));
		ok &= pages_after_look == pages_at_start;

		/* Stations on the deepest level: their coordinates are beyond 16 bits, the station search must cope. */
		{
			const uint deep_layer = Map::DeepestLayer();
			const TileIndex a = TileOnLayer(TileXY(Map::SizeX() / 2, Map::SizeY() / 2), deep_layer);
			const TileIndex b = TileOnLayer(TileXY(Map::SizeX() / 2, Map::SizeY() / 2 + 1), deep_layer);
			const bool built_a = Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, a, rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
			const bool built_b = Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute, b, rt, Axis::X, 1, 2, STAT_CLASS_DFLT, 0, StationID::Invalid(), false).Succeeded();
			const bool joined = built_a && built_b && GetStationIndex(a) == GetStationIndex(b);
			log(fmt::format("{} stations on the deepest level (tile Y {}): built {} and {}, the second joined the first: {}",
					built_a && built_b && joined ? "OK  " : "FAIL", TileY(a), built_a, built_b, joined));
			ok &= built_a && built_b && joined;
			Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, a);
			Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, TileAddXY(a, 1, 0));
			Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, b);
			Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, TileAddXY(b, 1, 0));
		}

		/* A flat place with flat land around it for an entrance, rails and a depot. */
		TileIndex entrance = INVALID_TILE;
		DiagDirection dir = DiagDirection::NE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 12) continue;
			auto [slope, z] = GetTileSlopeZ(tile);
			if (slope != SLOPE_FLAT || z < 2 || !IsTileType(tile, TileType::Clear)) continue;
			for (DiagDirection d : {DiagDirection::NE, DiagDirection::SE}) {
				bool flat = true;
				for (int i = -3; i <= 7 && flat; i++) {
					TileIndex t = TileAdd(tile, TileOffsByDiagDir(d) * i);
					auto [s2, z2] = GetTileSlopeZ(t);
					flat = s2 == SLOPE_FLAT && z2 == z && IsTileType(t, TileType::Clear);
				}
				if (flat) { entrance = tile; dir = d; break; }
			}
			if (entrance != INVALID_TILE) break;
		}
		if (entrance == INVALID_TILE) {
			log("FAIL no flat place for an entrance");
			cur_company.Restore();
			return true;
		}
		const int ground = GetTileZ(entrance);
		const Track track = DiagDirToDiagTrack(dir);
		const DiagDirection back = ReverseDiagDir(dir);

		CommandCost no_rail = Command<Commands::BuildLayerTunnel>::Do({}, entrance, rt, DiagDirection::Invalid);
		log(fmt::format("{} an entrance on flat land without a rail to it is refused", no_rail.Failed() ? "OK  " : "FAIL"));
		ok &= no_rail.Failed();

		TileIndex s1 = TileAddByDiagDir(entrance, back);
		TileIndex s3 = TileAddByDiagDir(TileAddByDiagDir(s1, back), back);
		ok &= check("build surface rails to the entrance", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, s3, s1, rt, track, false, false));
		ok &= check(fmt::format("build entrance on flat land at {}x{} (height {})", TileX(entrance), TileY(entrance), ground), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, entrance, rt, DiagDirection::Invalid));
		UpdateSignalsInBuffer();
		const TileIndex exit = GetOtherTunnelEnd(entrance);
		const uint layer = GetTileLayer(exit);
		const bool exit_ok = GetLayerLevel(layer) == ground - 1 && exit == TileOnLayer(TileAddByDiagDir(entrance, dir), layer);
		log(fmt::format("{} it goes down to level {}, one below the ground", exit_ok ? "OK  " : "FAIL", GetLayerLevel(layer)));
		ok &= exit_ok;
		log(fmt::format("{} the entrance on flat land is sunk", IsSunkLayerTunnelEnd(entrance) ? "OK  " : "FAIL"));
		ok &= IsSunkLayerTunnelEnd(entrance);

		CommandCost below = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(entrance, layer));
		log(fmt::format("{} digging where the trains go down is refused: {}", below.Failed() ? "OK  " : "FAIL", below.Failed() ? GetString(below.GetErrorMessage()) : ""));
		ok &= below.Failed();

		/* Rails, a depot, and the rules above and below them. */
		TileIndex u1 = TileAddByDiagDir(exit, dir);
		TileIndex u3 = TileAddByDiagDir(TileAddByDiagDir(u1, dir), dir);
		TileIndex depot = TileAddByDiagDir(u3, dir);
		ok &= check("build rails underground", Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, u3, u1, rt, track, false, false));
		ok &= check("build depot underground", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, rt, back));
		UpdateSignalsInBuffer();

		CommandCost air = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(u1, GetLevelLayer(ground)));
		log(fmt::format("{} digging at the height of the ground is refused: {}", air.Failed() ? "OK  " : "FAIL", air.Failed() ? GetString(air.GetErrorMessage()) : ""));
		ok &= air.Failed();
		CommandCost close_below = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(u1, layer + 1));
		log(fmt::format("{} digging right below a tunnel is refused: {}", close_below.Failed() ? "OK  " : "FAIL", close_below.Failed() ? GetString(close_below.GetErrorMessage()) : ""));
		ok &= close_below.Failed();
		CommandCost cross = Command<Commands::BuildRail>::Do({}, TileOnLayer(u1, layer + 2), rt, AxisToTrack(OtherAxis(DiagDirToAxis(dir))), false);
		log(fmt::format("{} a crossing rail two levels below is allowed", cross.Succeeded() ? "OK  " : "FAIL"));
		ok &= cross.Succeeded();
		TileIndex above = TileOnLayer(TileAddByDiagDir(u1, dir), MAP_LAYER_SURFACE);
		CommandCost lower = std::get<0>(Command<Commands::TerraformLand>::Do({}, above, SLOPE_ELEVATED, false));
		const bool lower_ok = lower.Failed() && lower.GetErrorMessage() == STR_ERROR_EXCAVATION_WOULD_DAMAGE;
		log(fmt::format("{} lowering the land above the tunnel is refused: {}", lower_ok ? "OK  " : "FAIL", lower.Failed() ? GetString(lower.GetErrorMessage()) : "it was allowed"));
		ok &= lower_ok;

		{
			const auto near = FindBuiltLayersNear(entrance, 8);
			const auto far = FindBuiltLayersNear(TileXY(Map::MaxX() - 1, Map::MaxY() - 1), std::max(Map::SizeX(), Map::SizeY()));
			const auto nothing = FindBuiltLayersNear(TileXY(Map::MaxX() - 1, Map::MaxY() - 1), 4);
			const bool found_ok = near.contains(layer) && far.contains(layer) && nothing.empty() && GetTileLayer(near.at(layer)) == layer;
			log(fmt::format("{} levels with constructions: {} near the entrance, {} on the whole map, {} in an empty corner", found_ok ? "OK  " : "FAIL", near.size(), far.size(), nothing.size()));
			ok &= found_ok;
		}
		const size_t pages = Map::CountUndergroundPages();
		log(fmt::format("INFO underground pages stored: {} ({} KiB)", pages, pages * UNDERGROUND_PAGE_SIZE * UNDERGROUND_PAGE_SIZE * 12 / 1024));

		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();

		log(fmt::format("{} screenshot of the entrance", MakeTileScreenshot(entrance, 640, 400, "ug_levels_entrance") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot below it", MakeTileScreenshot(u1, 640, 400, "ug_levels_below") ? "OK  " : "FAIL"));
		if (!ok) log("FAIL some checks of the levels test failed");

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (argv.size() > 1 && argv[1] == "deep") {
		/* Surface -> layer 1 -> layer 2: two ramps in a row, a depot on layer 2. */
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

		/* Optionally ask for a ramp direction: 0 = NE, 1 = SE, 2 = SW, 3 = NW. */
		int wanted_dir = -1;
		if (argv.size() > 3) {
			auto value = ParseInteger<uint>(argv[3]);
			if (value.has_value() && *value < 4) wanted_dir = *value;
		}
		TileIndex ramp = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) {
			if (DistanceFromEdge(tile) < 10) continue;
			if (GetTileSlope(tile) == SLOPE_FLAT) continue;
			if (Command<Commands::BuildLayerTunnel>::Do({}, tile, rt, DiagDirection::Invalid).Failed()) continue;
			const TileIndex exit_found = _build_tunnel_endtile;
			DiagDirection d = GetInclinedSlopeDirection(GetTileSlope(tile));
			if (wanted_dir >= 0 && to_underlying(d) != wanted_dir) continue;
			TileIndex back1 = TileAddByDiagDir(tile, ReverseDiagDir(d));
			if (Command<Commands::BuildRail>::Do({}, back1, rt, DiagDirToDiagTrack(d), false).Failed()) continue;
			/* First level: exit, one rail, second ramp entrance and the tile below it; next level: exit and three tiles. */
			TileIndex b1 = exit_found;
			bool room = true;
			TileIndex t = b1;
			for (int i = 0; i < 3 && room; i++, t = TileAddByDiagDir(t, d)) room = CanDigAt(t);
			t = TileOnLayer(TileAddByDiagDir(b1, d), GetTileLayer(b1) + 1);
			for (int i = 0; i < 6 && room; i++, t = TileAddByDiagDir(t, d)) room = CanDigAt(t);
			if (room) {
				ramp = tile;
				break;
			}
		}
		if (ramp == INVALID_TILE) {
			log("FAIL no place found for the deep test");
			cur_company.Restore();
			return true;
		}
		DiagDirection dir = GetInclinedSlopeDirection(GetTileSlope(ramp));
		Track track = DiagDirToDiagTrack(dir);

		check(fmt::format("build ramp surface -> layer 1 at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt, DiagDirection::Invalid));
		UpdateSignalsInBuffer();
		TileIndex b1 = GetOtherTunnelEnd(ramp);
		const uint l1 = GetTileLayer(b1);
		const uint l2 = l1 + 1;
		const bool level_ok = GetLayerLevel(l1) == static_cast<int>(GetTileZ(ramp));
		log(fmt::format("{} first ramp goes into the hill at level {} (foot of the slope at height {})", level_ok ? "OK  " : "FAIL", GetLayerLevel(l1), GetTileZ(ramp)));
		check("build surface rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, TileAddByDiagDir(ramp, ReverseDiagDir(dir)), rt, track, false));
		UpdateSignalsInBuffer();

		TileIndex r1 = TileAddByDiagDir(b1, dir);
		TileIndex c = TileAddByDiagDir(r1, dir);
		CommandCost no_rail = Command<Commands::BuildLayerTunnel>::Do({}, TileAddByDiagDir(c, dir), rt, DiagDirection::Invalid);
		log(fmt::format("{} a ramp underground without a rail next to it is refused", no_rail.Failed() ? "OK  " : "FAIL"));
		check("build layer 1 rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, r1, rt, track, false));
		UpdateSignalsInBuffer();
		{
			/* What the GUI preview does: a test run tells where the ramp would come out. */

			CommandCost preview = Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Auto, c, rt, DiagDirection::Invalid);
			TileIndex expected = TileAddByDiagDir(TileOnLayer(c, l2), dir);
			bool preview_ok = preview.Succeeded() && _build_tunnel_endtile == expected;
			log(fmt::format("{} preview: exit at {}x{} on level {}", preview_ok ? "OK  " : "FAIL",
					TileX(_build_tunnel_endtile), TileLayerY(_build_tunnel_endtile), GetLayerLevel(GetTileLayer(_build_tunnel_endtile))));
			log(fmt::format("INFO preview text: {}", GetString(STR_LAYER_RAMP_PREVIEW, GetLayerLevel(GetTileLayer(_build_tunnel_endtile)), preview.GetCost())));
		}
		check("build ramp layer 1 -> layer 2 (direction from the rail)", Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, c, rt, DiagDirection::Invalid));
		UpdateSignalsInBuffer();
		bool second_ok = IsLayerTunnelTile(c) && GetTunnelBridgeDirection(c) == dir;
		TileIndex e = second_ok ? GetOtherTunnelEnd(c) : INVALID_TILE;
		second_ok = second_ok && GetTileLayer(e) == l2 && GetOtherTunnelEnd(e) == c && IsLayerTunnelLowerEnd(e) && !IsLayerTunnelLowerEnd(c);
		log(fmt::format("{} second ramp goes the same way and ends one level lower, on level {}", second_ok ? "OK  " : "FAIL", second_ok ? GetLayerLevel(GetTileLayer(e)) : 0));
		if (!second_ok) {
			cur_company.Restore();
			return true;
		}
		CommandCost dig = Command<Commands::LandscapeClear>::Do({}, TileOnLayer(c, l2));
		log(fmt::format("{} digging one level below the second ramp entrance is refused", dig.Failed() ? "OK  " : "FAIL"));
		{
			/* A preview where the ramp cannot be built explains why. */
			CommandCost blocked = Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Auto, TileAddByDiagDir(c, ReverseDiagDir(dir)), rt, ReverseDiagDir(dir));
			log(fmt::format("{} preview over the existing ramp is refused: {}", blocked.Failed() ? "OK  " : "FAIL", blocked.Failed() ? GetString(STR_LAYER_RAMP_PREVIEW_ERROR, blocked.GetErrorMessage()) : std::string{}));
		}

		TileIndex e1 = TileAddByDiagDir(e, dir);
		TileIndex e2 = TileAddByDiagDir(e1, dir);
		TileIndex depot = TileAddByDiagDir(e2, dir);
		check("build layer 2 rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, e1, rt, track, false));
		check("build layer 2 rail", Command<Commands::BuildRail>::Do(DoCommandFlag::Execute, e2, rt, track, false));
		check("build layer 2 depot", Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute, depot, rt, ReverseDiagDir(dir)));
		UpdateSignalsInBuffer();

		/* The deepest layer has nothing below it. */
		CommandCost deepest = Command<Commands::BuildLayerTunnel>::Do({}, TileOnLayer(e2, Map::DeepestLayer()), rt, dir);
		log(fmt::format("{} a ramp down from the deepest layer is refused", deepest.Failed() ? "OK  " : "FAIL"));

		auto [build_cost, vehicle, refit_capacity, refit_mail, cargo_capacities] = Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute, depot, FindTrainEngine(company, rt), true, INVALID_CARGO, ClientID::Invalid);
		if (!check("build train", build_cost)) {
			cur_company.Restore();
			return true;
		}
		check("start train", Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, vehicle, false));
		UpdateSignalsInBuffer();
		cur_company.Restore();

		log(fmt::format("{} screenshot of layer 1", MakeTileScreenshot(r1, 640, 400, "ug_deep_layer1") ? "OK  " : "FAIL"));
		log(fmt::format("{} screenshot of layer 2", MakeTileScreenshot(e1, 640, 400, "ug_deep_layer2") ? "OK  " : "FAIL"));

		_test = std::make_unique<UndergroundTestState>();
		_test->file = std::move(file);
		_test->vehicle = vehicle;
		_test->ticks_left = ticks;
		_test->require_deep = true;
		_test->sunk_ramp = c;
		_test->save_when_done = true;
		_test_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchUndergroundTest(); });
		_test->Log(fmt::format("INFO watching the train for {} ticks", ticks));
		return true;
	}

	if (verify) {
		/* Check what was built by an earlier run, after saving and loading the game. */
		{
			uint deposit_tiles = 0;
			for (TileIndex t : Map::IterateAll()) {
				if (IsUndergroundTile(t) && IsTileType(t, TileType::Rock) && !IsRockExcavated(t) && GetRockDeposit(t) != RockDeposit::None) deposit_tiles++;
			}
			log(fmt::format("INFO after loading: {} deposit tiles, {} ventilation shafts", deposit_tiles, _vent_shafts.size()));
			{
				int common_stations = 0;
				for (const Station *st : Station::Iterate()) common_stations += st->shared ? 1 : 0;
				log(fmt::format("INFO after loading: {} common stations", common_stations));
				int town_stops = 0, joined = 0;
				bool sound = true;
				for (const Station *st : Station::Iterate()) {
					if (st->town_stop) {
						town_stops++;
						sound &= st->shared && st->owner == OWNER_NONE;
					}
					if (const Station *to = Station::GetIfValid(st->transfer_station); to != nullptr && to->town_stop) joined++;
				}
				log(fmt::format("{} after loading: {} town stops, {} stations joined to one", sound ? "INFO" : "FAIL", town_stops, joined));
			}
			log(fmt::format("INFO after loading: {} places with passengers on the passenger map", _passenger_traffic.size()));
			log(fmt::format("INFO after loading: statistics of {} lines, {} vehicle marks, {} milestones, {} companies with cargo income, {} stations with income",
				_line_stats.size(), _vehicle_profit_marks.size(), _milestones.size(), _cargo_income.size(), _station_income.size()));
			log(fmt::format("INFO after loading: milestones known of {} companies and {} towns (of {} towns)", _company_milestones.size(), _town_milestones.size(), Town::GetNumItems()));
			{
				for (const OrderList *ol : OrderList::Iterate()) {
					for (const Order &o : ol->GetOrders()) {
						if (o.HasDepartures()) log(fmt::format("INFO after loading: a departure every {} days, shifted by {}, the last at tick {}", o.departure_interval, o.departure_offset, o.last_departure_slot));
					}
				}
				uint targets = 0;
				for (const OrderList *ol : OrderList::Iterate()) targets += ol->target_interval > 0 ? 1 : 0;
				log(fmt::format("INFO after loading: {} contracts, {} events, {} worn tiles, {} jam tiles, {} vehicles to sell, {} plan tiles, {} lines with a frequency, options {}/{}/{}",
					_contracts.size(), _game_events.size(), _track_wear.size(), _jam_last_month.size(), _line_vehicles_to_sell.size(), _build_plan.size(), targets,
					_gameplay_options.events, _gameplay_options.track_wear, _gameplay_options.alerts));
			}
			log(fmt::format("INFO after loading: {} planned constructions, {} companies with automatic renewal", _build_plan_objects.size(), _track_renewal.size()));
			for (const PlanObject &o : _build_plan_objects) log(fmt::format("INFO after loading: planned kind {} of company {}", to_underlying(o.kind), o.company));
			if (!_build_plan_objects.empty()) {
				const PlanBuildResult estimate = EstimateBuildPlan(_build_plan_objects.front().company);
				log(fmt::format("INFO after loading: {} pieces of the plan can be built, {} cannot", estimate.built, estimate.failed));
			}
			log(fmt::format("INFO after loading: {} road tiles with traffic, population history {} on the map last month (valid {})",
				_road_traffic.size(), _world_population_history[LAST_MONTH].population, HasBit(_world_population_valid, LAST_MONTH)));
			for (const OrderList *ol : OrderList::Iterate()) {
				if (ol->spread || ol->auto_add) log(fmt::format("INFO after loading: line of {} vehicles, spread {}, adds {}, {} added, {} cargo last month", ol->GetNumVehicles(), ol->spread, ol->auto_add, ol->auto_added, ol->delivered_last_month));
			}
			for (const Company *c : Company::Iterate()) {
				if (c->open_tracks || c->track_fees_this_year > 0) log(fmt::format("INFO after loading: company {} open tracks {}, fee level {}, track fees {} this year", c->index, c->open_tracks, c->track_fee_level, c->track_fees_this_year));
			}
			for (const auto &[tile, booth] : _toll_booths) {
				log(fmt::format("INFO after loading: toll booth traffic graph, last month {} vehicles and {} paid (valid {})",
					booth.history[LAST_MONTH].traffic, booth.history[LAST_MONTH].paid, HasBit(booth.history_valid, LAST_MONTH)));
				std::string months;
				for (uint i = 0; i < 6; i++) months += fmt::format(" [{}:{}/{}{}]", i, booth.history[i].traffic, booth.history[i].paid, HasBit(booth.history_valid, i) ? "" : " invalid");
				log(fmt::format("INFO toll booth {}x{} history:{}", TileX(tile), TileY(tile), months));
			}
		}
		for (const Station *st : Station::Iterate()) {
			if (st->escalators) log(fmt::format("INFO escalators after loading in station {}", st->index));
			if (st->transfer_station == StationID::Invalid()) continue;
			const Station *other = Station::GetIfValid(st->transfer_station);
			log(fmt::format("INFO transfer walkway after loading: station {} to {}, both ways={}", st->index, st->transfer_station, other != nullptr && other->transfer_station == st->index));
		}
		for (const auto &[tile, tb] : _toll_booths) {
			log(fmt::format("INFO toll booth after loading at {}x{}: owner {}, fee level {}, {} vehicles paid {}, {} cars paid {}, works={}", TileX(tile), TileY(tile), tb.owner, tb.fee_level,
					tb.vehicles_this_year, tb.vehicle_income_this_year, tb.cars_this_year, tb.car_income_this_year, HasValidTollBooth(tile)));
		}
		uint layer_tunnels = 0;
		uint underground_rails = 0;
		uint underground_stations = 0;
		for (TileIndex tile : Map::IterateAll()) {
			if (IsLayerTunnelTile(tile)) layer_tunnels++;
			if (!IsUndergroundTile(tile)) continue;
			if (IsTileType(tile, TileType::Railway)) underground_rails++;
			if (IsTileType(tile, TileType::Station)) underground_stations++;
		}
		for (const Company *c : Company::Iterate()) log(fmt::format("{} after loading: company {} has viaduct style {}", c->settings.viaduct_style == 2 ? "OK  " : "FAIL", c->index, c->settings.viaduct_style));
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
		_test->Log(fmt::format("{} game is not paused after loading (pause state {:x})", _pause_mode.None() ? "OK  " : "FAIL", _pause_mode.base()));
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
	if (!check(fmt::format("build ramp at {}x{}", TileX(ramp), TileY(ramp)), Command<Commands::BuildLayerTunnel>::Do(DoCommandFlag::Execute, ramp, rt, DiagDirection::Invalid))) {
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

/** A ug_view request waiting for a game to be running. */
struct PendingView {
	uint layer;
	uint x, y;
	int wait; ///< Checks left before applying, so a game that is still loading is not caught early.
	std::string action; ///< Afterwards: "rail" picks the rail tool, "ramp" builds an entrance as a player would.
};
static std::optional<PendingView> _pending_view;

/** Apply a waiting ug_view request once a game (not the menu) has been running for a little while. */
static const IntervalTimer<TimerWindow> _pending_view_interval = {std::chrono::milliseconds(500), [](auto) {
	if (!_pending_view.has_value()) return;
	if (_game_mode != GameMode::Normal) {
		_pending_view->wait = 4;
		return;
	}
	if (--_pending_view->wait > 0) return;
	const PendingView v = *_pending_view;
	_pending_view.reset();
	if (v.layer >= Map::LayerCount()) return;
	SetViewLayer(v.layer);
	if (v.x < Map::SizeX() && v.y < Map::SizeY()) ScrollMainWindowToTile(TileOnLayer(TileXY(v.x, v.y), v.layer), true);
	if (v.action == "rail") {
		Window *w = ShowBuildRailToolbar(_last_built_railtype);
		if (w != nullptr && !w->IsWidgetLowered(WID_RAT_AUTORAIL)) w->OnClick({}, WID_RAT_AUTORAIL, 1);
	} else if (v.action == "follow") {
		for (const Train *t : Train::Iterate()) {
			if (!t->IsFrontEngine()) continue;
			GetMainWindow()->viewport->follow_vehicle = t->index;
			break;
		}
	} else if (v.action.starts_with("cars")) {
		/* The busiest road with private cars: of a town, or on a bridge (b), on another level (e) or of a company (c). */
		SimulateAllPrivateCars();
		const char kind = v.action.size() > 4 ? v.action[4] : ' ';
		if (kind == 'e') {
			/* A road up to a viaduct, around a corner there, and another one that goes down again. */
			TileIndex base = INVALID_TILE;
			for (TileIndex tile : Map::Iterate()) {
				if (DistanceFromEdge(tile) < 30) continue;
				bool flat = true;
				for (int x = 0; x < 15 && flat; x++) {
					for (int y = 0; y < 5 && flat; y++) {
						auto [slope, z] = GetTileSlopeZ(TileAddXY(tile, x, y));
						flat = slope == SLOPE_FLAT && z == GetTileZ(tile) && IsTileType(TileAddXY(tile, x, y), TileType::Clear);
					}
				}
				if (flat) { base = tile; break; }
			}
			if (base != INVALID_TILE) {
				auto file = FileHandle::Open(_personal_dir + "cars_scene.txt", "w");
				AutoRestoreBackup cur_company(_current_company, _local_company);
				Company::Get(_local_company)->money += 100000000;
				auto at = [&](int x, int y, uint layer = MAP_LAYER_SURFACE) { return TileOnLayer(TileAddXY(base, x, y), layer); };
				auto done = [&](std::string_view what, const CommandCost &c) { fmt::print(*file, "{}: {}\n", what, c.Succeeded() ? "ok" : GetString(c.GetErrorMessage())); };
				auto road = [&](TileIndex tile, RoadBits bits) { done("road", Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute, tile, bits, ROADTYPE_ROAD, {}, TownID::Invalid())); };
				for (int x = 0; x < 3; x++) road(at(x, 0), ROAD_X);
				TileIndex start;
				DiagDirection dir;
				done("ramp up fits", FindLayerRampUp(at(3, 0), start, dir, TransportType::Road, RoadTramType::Road, DiagDirection::Invalid));
				done("ramp up", Command<Commands::BuildLayerRoadTunnel>::Do(DoCommandFlag::Execute, start, ROADTYPE_ROAD, dir));
				const uint air = GetLevelLayer(GetTileZ(base) + 1);
				for (int x = 5; x < 8; x++) road(at(x, 0, air), ROAD_X);
				road(at(8, 0, air), RoadBits{RoadBit::NE, RoadBit::SE});
				for (int y = 1; y < 4; y++) road(at(8, y, air), ROAD_Y);
				road(at(8, 4, air), RoadBits{RoadBit::NW, RoadBit::SW});
				road(at(9, 4, air), ROAD_X);
				done("ramp down", Command<Commands::BuildLayerRoadTunnel>::Do(DoCommandFlag::Execute, at(10, 4, air), ROADTYPE_ROAD, DiagDirection::Invalid));
				for (int x = 12; x < 15; x++) road(at(x, 4), ROAD_X);
				for (int x : {0, 1, 2}) CountPrivateCars(at(x, 0), 400);
				for (int x : {12, 13, 14}) CountPrivateCars(at(x, 4), 400);
				CountPrivateCars(at(3, 0), 400);
				CountPrivateCars(at(11, 4), 400);
			}
		}
		if (kind == 'e' || kind == 'u') {
			/* Few games have busy roads on other levels: pretend that all of them are. */
			for (TileIndex t : Map::IterateUnderground()) {
				if (GetAnyRoadBits(t, RoadTramType::Road).Any() && IsAirTile(t) == (kind == 'e')) CountPrivateCars(t, 400 + t.base() % 100);
			}
		}
		TileIndex best = INVALID_TILE;
		uint32_t most = 0;
		for (const auto &[t, rt] : _road_traffic) {
			const bool other_level = GetTileLayer(t) != MAP_LAYER_SURFACE;
			if (kind == 'e' ? !other_level || !IsAirTile(t) : kind == 'u' ? !other_level || IsAirTile(t) : other_level) continue;
			if (kind == 'b' && !IsBridgeTile(t)) continue;
			if (kind == 'c' && (!IsNormalRoadTile(t) || GetRoadOwner(t, RoadTramType::Road) == OWNER_TOWN)) continue;
			if (rt.cars_this_month > most) {
				best = t;
				most = rt.cars_this_month;
			}
		}
		if (best != INVALID_TILE && kind == 'u') SetViewLayer(GetTileLayer(best));
		if (best != INVALID_TILE) ScrollMainWindowToTile(kind == 'u' ? best : TileOnLayer(best, MAP_LAYER_SURFACE), true);
		if (v.action.size() > 5 && v.action[5] == '+') DoZoomInOutWindow(ZOOM_IN, GetMainWindow());
		if (v.action.size() > 5 && v.action[5] == '-') DoZoomInOutWindow(ZOOM_OUT, GetMainWindow());
	} else if (v.action == "fullmap") {
		ShowFullMap();
	} else if (v.action == "traffic") {
		ShowSmallMap();
		Window *w = FindWindowById(WindowClass::SmallMap, 0);
		if (w != nullptr) w->OnClick({}, WID_SM_TRAFFIC, 1);
	} else if (v.action == "passengers") {
		ShowSmallMap();
		Window *w = FindWindowById(WindowClass::SmallMap, 0);
		if (w != nullptr) w->OnClick({}, WID_SM_PASSENGERS, 1);
	} else if (v.action == "report") {
		ShowAnnualReport(_local_company);
	} else if (v.action == "stats" || v.action == "statsincome" || v.action == "statsunder" || v.action == "milestones" || v.action == "linegraph" || v.action == "profitmap" || v.action == "saturation") {
		if (v.action == "profitmap" || v.action == "saturation") {
			ShowSmallMap();
			Window *w = FindWindowById(WindowClass::SmallMap, 0);
			if (w != nullptr) w->OnClick({}, v.action == "profitmap" ? WID_SM_PROFIT : WID_SM_SATURATION, 1);
		} else {
			ShowStatisticsWindow();
			Window *w = FindWindowById(WindowClass::Statistics, 0);
			WidgetID button = WID_GS_COMPANIES;
			if (v.action == "statsincome") button = WID_GS_INCOME;
			if (v.action == "statsunder") button = WID_GS_UNDERGROUND;
			if (v.action == "milestones") button = WID_GS_MILESTONES;
			if (v.action == "linegraph") button = WID_GS_LINES;
			if (w != nullptr) w->OnClick({}, button, 1);
		}
	} else if (v.action == "linesold") {
		/* Sell the vehicles of the first line while its windows are open, and let smoke take their numbers. */
		auto file = FileHandle::Open(_personal_dir + "linesold.txt", "w");
		auto log = [&file]<typename... Args>(fmt::format_string<Args...> text, Args &&... args) {
			if (!file.has_value()) return;
			fmt::print(*file, "{}\n", fmt::format(text, std::forward<Args>(args)...));
			fflush(*file);
		};
		log("start");
		ShowLinesWindow(_local_company);
		ShowLineProfitGraph();
		Window *lines = FindWindowById(WindowClass::Lines, _local_company);
		if (lines != nullptr) {
			const Rect r = lines->GetWidget<NWidgetBase>(WID_LN_LIST)->GetCurrentRect();
			lines->OnClick({r.left + 5, r.top + 5}, WID_LN_LIST, 1);
		}
		const std::vector<LineRow> rows = CollectLines(_local_company);
		log("the windows are open");
		for (const LineRow &row : rows) {
			delete Vehicle::Get(row.first);
			log("sold {}", row.first);
			for (uint i = 0; i < 100 && !Vehicle::IsValidID(row.first); i++) CreateEffectVehicleAbove(v.x * TILE_SIZE, v.y * TILE_SIZE, 0, EV_BULLDOZER);
			log("number {} is now used by something else: {}", row.first, Vehicle::IsValidID(row.first));
		}
		/* Use the windows before they had a chance to refresh. */
		if (lines != nullptr) {
			for (WidgetID b : {WID_LN_VEHICLES, WID_LN_ORDERS, WID_LN_GRAPH}) {
				log("click on button {}", b);
				lines->OnClick({}, b, 1);
			}
		}
		log("{} lines before, {} after", rows.size(), CollectLines(_local_company).size());
	} else if (v.action == "population") {
		ShowPopulationGraph();
	} else if (v.action.starts_with("chart")) {
		/* chart<style>[c][z]: the population graph with made up numbers; c compares, z zooms in. The mouse is over it. */
		uint n = 0;
		for (Town *t : Town::Iterate()) {
			for (uint i = 0; i < t->population_history.size(); i++) t->population_history[i].population = static_cast<uint32_t>(400 + (n * 397) % 2900 + 350 * std::sin(i * 0.5 + n) + (30.0 - i) * (n % 5) * 20);
			t->population_valid = ~0ULL;
			t->cache.population = 4000 - std::min(3900U, n * 10);
			n++;
		}
		ShowPopulationGraph();
		Window *w = FindWindowById(WindowClass::PopulationGraph, 0);
		if (w != nullptr) {
			const NWidgetBase *list = w->GetWidget<NWidgetBase>(WID_GRAPH_MATRIX);
			const int row = list->resize_y;
			for (int i = 0; i < 6; i++) w->OnClick({static_cast<int>(list->pos_x) + 5, static_cast<int>(list->pos_y) + i * row + row / 2}, WID_GRAPH_MATRIX, 1);
			w->OnDropdownSelect(WID_GRAPH_STYLE, v.action[5] - '0', 0);
			if (v.action.find('c', 6) != std::string::npos) w->OnClick({}, WID_GRAPH_COMPARE, 1);
			/* The place of the mouse is only known once the graph has been drawn. */
			static std::unique_ptr<IntervalTimer<TimerWindow>> mouse_timer;
			const bool zoom = v.action.find('z', 6) != std::string::npos;
			mouse_timer = std::make_unique<IntervalTimer<TimerWindow>>(std::chrono::seconds(2), [zoom, zoomed = false](auto) mutable {
				Window *w = FindWindowById(WindowClass::PopulationGraph, 0);
				if (w == nullptr) return;
				const NWidgetBase *graph = w->GetWidget<NWidgetBase>(WID_GRAPH_GRAPH);
				w->OnMouseOver({static_cast<int>(graph->pos_x + graph->current_x / 2), static_cast<int>(graph->pos_y + graph->current_y / 2)}, WID_GRAPH_GRAPH);
				if (zoom && !zoomed) for (int i = 0; i < 3; i++) w->OnMouseWheel(-1, WID_GRAPH_GRAPH);
				zoomed = true;
			});
			w->SetDirty();
		}
	} else if (v.action == "rivals") {
		for (uint i = 2; i <= 6; i += 2) StartRival(i, 2);
		ShowRivalsWindow();
	} else if (v.action == "connections") {
		uint n = 1;
		for (const Company *c : Company::Iterate()) {
			if (c->index == _local_company) continue;
			_connections[{_local_company, c->index}] = {1234 * n, 890, 5678 * n, 4321};
			_connections[{c->index, _local_company}] = {321 * n, 55, 1500 * n, 250};
			n++;
		}
		ShowConnectionsWindow(_local_company);
	} else if (v.action == "concessions") {
		/* Some of the stations of the player are open and earn money. */
		uint n = 0;
		for (Station *st : Station::Iterate()) {
			if (st->owner != _local_company || st->town_stop || n >= 5) continue;
			n++;
			st->shared = true;
			st->visits_this_year = 120 * n;
			st->visits_last_year = 100 * n;
			st->visit_income_this_year = 960 * n;
			st->visit_income_last_year = 800 * n;
		}
		Company *c = Company::Get(_local_company);
		c->yearly_expenses[0][ExpensesType::StationFeeRevenue] = -14400;
		c->yearly_expenses[1][ExpensesType::StationFeeRevenue] = -12000;
		c->yearly_expenses[0][ExpensesType::TollRevenue] = -5230;
		c->yearly_expenses[0][ExpensesType::StationFeeCosts] = 1240;
		n = 1;
		for (const Company *other : Company::Iterate()) if (other->index != _local_company) _infra_accounts[{_local_company, other->index}] = {1500 * n++, 900};
		ShowConcessionsWindow(_local_company);
		ShowCompanyFinances(_local_company);
		if (Window *w = FindWindowById(WindowClass::Finances, _local_company); w != nullptr) {
			w->left = 5;
			w->top = 40;
		}
		if (Window *w = FindWindowById(WindowClass::Concessions, _local_company); w != nullptr) {
			w->left = 480;
			w->top = 40;
		}
	} else if (v.action == "reserved") {
		/* The window that builds stops, and a station with a reserved one. */
		Window *bar = ShowBuildRoadToolbar(ROADTYPE_ROAD);
		if (bar != nullptr) bar->OnClick({}, WID_ROT_BUS_STATION, 1);
		if (Window *w = FindWindowByClass(WindowClass::BuildBusStation); w != nullptr) w->OnClick({}, WID_BROS_FOR_ME, 1);
		for (const RoadStop *rs : RoadStop::Iterate()) {
			if (rs->GetBuilder() != _local_company) continue;
			const Station *st = Station::GetByTile(rs->xy);
			Command<Commands::SetRoadStopReserved>::Post(st->index, rs->xy, 1, 1, true);
			ShowStationViewWindow(st->index);
			ShowLandInfo(rs->xy);
			ScrollMainWindowToTile(rs->xy, true);
			break;
		}
	} else if (v.action == "fares") {
		/* Of the company with the most lines. */
		CompanyID most = _local_company;
		size_t lines = 0;
		for (const Company *c : Company::Iterate()) {
			if (const size_t n = CollectLines(c->index).size(); n > lines) {
				lines = n;
				most = c->index;
			}
		}
		ShowFaresWindow(most);
	} else if (v.action == "league") {
		ShowPerformanceLeagueTable();
	} else if (v.action == "flowlegend") {
		ShowLinkGraphLegend();
	} else if (v.action == "aidebug") {
		ShowScriptDebugWindow();
	} else if (v.action == "companygraph") {
		ShowCompanyValueGraph();
		if (Window *w = FindWindowByClass(WindowClass::CompanyValueGraph); w != nullptr) w->OnClick({}, WID_GRAPH_KEY_BUTTON, 1);
	} else if (v.action == "ratings") {
		ShowPerformanceRatingDetail();
	} else if (v.action == "challenges") {
		ShowChallengesWindow();
	} else if (v.action == "towngrowth") {
		const Town *biggest = nullptr;
		for (const Town *t : Town::Iterate()) if (biggest == nullptr || t->cache.population > biggest->cache.population) biggest = t;
		ShowTownGrowthWindow(biggest->index);
		ShowTownViewWindow(biggest->index);
	} else if (v.action == "contracts") {
		ShowContractsWindow();
	} else if (v.action == "waiting") {
		/* Of the company with the most lines, so it also shows something in the game of a computer player. */
		CompanyID most = _local_company;
		size_t lines = 0;
		for (const Company *c : Company::Iterate()) {
			if (const size_t n = CollectLines(c->index).size(); n > lines) {
				lines = n;
				most = c->index;
			}
		}
		ShowLineWaitingWindow(most);
	} else if (v.action == "metro") {
		ShowMetroMapWindow(_local_company);
	} else if (v.action == "menunet" || v.action == "menugraphs" || v.action == "menumap") {
		if (Window *w = FindWindowById(WindowClass::MainToolbar, 0); w != nullptr) w->OnClick({}, v.action == "menunet" ? WID_TN_NETWORK : v.action == "menugraphs" ? WID_TN_GRAPHS : WID_TN_SMALL_MAP, 1);
	} else if (v.action == "menupick") {
		/* An entry of the network in the map menu, as shown when the toolbar is split. */
		if (Window *w = FindWindowById(WindowClass::MainToolbar, 0); w != nullptr) w->OnDropdownSelect(WID_TN_SMALL_MAP, 107, 0);
	} else if (v.action == "metroreal" || v.action == "metrozoom") {
		ShowMetroMapWindow(_local_company);
		if (Window *w = FindWindowById(WindowClass::MetroMap, _local_company); w != nullptr) {
			if (v.action == "metroreal") w->OnClick({}, WID_MM_SCHEMATIC, 1);
			_cursor.pos = {w->left + 200, w->top + 500};
			for (int i = 0; v.action == "metrozoom" && i < 3; i++) w->OnMouseWheel(-1, WID_MM_MAP);
		}
	} else if (v.action == "modoptions") {
		ShowContractsWindow();
		ShowModOptionsWindow();
	} else if (v.action == "alerts") {
		ShowAlertsWindow();
		ShowTrackMaintenanceWindow();
	} else if (v.action == "tutorial") {
		ShowUndergroundTutorialWindow();
	} else if (v.action == "jams") {
		ShowSmallMap();
		Window *w = FindWindowById(WindowClass::SmallMap, 0);
		if (w != nullptr) w->OnClick({}, WID_SM_JAMS, 1);
	} else if (v.action == "plan") {
		/* A small plan around the middle of the view, to see the blue ghosts. */
		const TileIndex centre = TileXY(v.x, v.y);
		for (int i = -4; i <= 4; i++) {
			const TileIndex t = TileAddXY(centre, i, 2);
			if (t != INVALID_TILE) AddPlanRail(_local_company, t, Track::X, RAILTYPE_RAIL);
			const TileIndex r = TileAddXY(centre, 3, i);
			if (r != INVALID_TILE) AddPlanRoad(_local_company, r, ROAD_Y, ROADTYPE_ROAD);
		}
		SetBuildPlanMode(true);
		Command<Commands::BuildRailStation>::Post(TileAddXY(centre, 5, 2), RAILTYPE_RAIL, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false);
		Command<Commands::BuildRailDepot>::Post(TileAddXY(centre, 8, 2), RAILTYPE_RAIL, DiagDirection::NE);
		Command<Commands::BuildSignal>::Post(TileAddXY(centre, 0, 2), Track::X, SignalType::Block, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Block, 0, 0);
		Command<Commands::BuildRoadStop>::Post(TileAddXY(centre, 3, -1), 1, 1, RoadStopType::Bus, true, DiagDirection::NW, ROADTYPE_ROAD, ROADSTOP_CLASS_DFLT, 0, StationID::Invalid(), false);
		Command<Commands::BuildBridge>::Post(TileAddXY(centre, 0, -1), TileAddXY(centre, -4, -1), TransportType::Rail, 0, RAILTYPE_RAIL, INVALID_ROADTYPE);
		ShowUndergroundLayersWindow();
		MarkWholeScreenDirty();
	} else if (v.action == "allwindows") {
		/* Open every window of the mod once, so a broken window shows up as a crash in the test. */
		for (const Company *c : Company::Iterate()) ShowLinesWindow(c->index);
		for (const Company *c : Company::Iterate()) ShowAnnualReport(c->index);
		for (const Town *t : Town::Iterate()) {
			ShowTownDestinations(t->index);
			break;
		}
		{
			ShowSmallMap();
			Window *sm = FindWindowById(WindowClass::SmallMap, 0);
			if (sm != nullptr) sm->OnClick({}, WID_SM_PASSENGERS, 1);
		}
		for (const Company *c : Company::Iterate()) ShowCompanyInfrastructure(c->index);
		ShowUndergroundLayersWindow();
		ShowUndergroundWorksWindow();
		ShowUndergroundSectionWindow();
		ShowPopulationGraph();
		for (const Company *c : Company::Iterate()) ShowMetroMapWindow(c->index);
		ShowAlertsWindow();
		ShowTrackMaintenanceWindow();
		ShowUndergroundTutorialWindow();
		ShowContractsWindow();
		ShowStatisticsWindow();
		if (Window *st = FindWindowById(WindowClass::Statistics, 0); st != nullptr) {
			for (WidgetID b : {WID_GS_LINES, WID_GS_COMPANIES, WID_GS_INCOME, WID_GS_UNDERGROUND, WID_GS_MILESTONES}) st->OnClick({}, b, 1);
		}
		{
			Window *sm = FindWindowById(WindowClass::SmallMap, 0);
			if (sm != nullptr) sm->OnClick({}, WID_SM_PROFIT, 1);
			if (sm != nullptr) sm->OnClick({}, WID_SM_SATURATION, 1);
			if (sm != nullptr) sm->OnClick({}, WID_SM_JAMS, 1);
		}
		for (const auto &[tile, booth] : _toll_booths) {
			ShowTollBoothWindow(tile);
			ShowTollGraph(tile);
			break;
		}
		for (const Station *st : Station::Iterate()) {
			if (st->shared || st->transfer_station != StationID::Invalid()) ShowStationViewWindow(st->index);
		}
		for (const Vehicle *veh : Vehicle::Iterate()) {
			if (veh->IsPrimaryVehicle() && veh->GetNumOrders() > 0) {
				ShowOrdersWindow(veh);
				break;
			}
		}
	} else if (v.action == "timetable") {
		for (OrderList *ol : OrderList::Iterate()) {
			const Vehicle *veh = ol->GetFirstSharedVehicle();
			if (veh == nullptr || ol->GetNumVehicles() < 3 || GetLineRoundTrip(ol) <= 0 || GetLineFirstStationOrder(ol) != 0) continue;
			ol->GetOrderAt(0)->departure_interval = 5;
			ol->GetOrderAt(0)->departure_offset = 2;
			SetLocalCompany(veh->owner);
			ShowTimetableWindow(veh);
			if (Window *w = FindWindowById(WindowClass::VehicleTimetable, veh->index); w != nullptr) {
				const NWidgetBase *panel = w->GetWidget<NWidgetBase>(WID_VT_TIMETABLE_PANEL);
				w->GetScrollbar(WID_VT_SCROLLBAR)->SetCount(veh->GetNumOrders() * 2); // As drawing the window does.
				w->OnClick({static_cast<int>(panel->pos_x) + 40, static_cast<int>(panel->pos_y) + 6}, WID_VT_TIMETABLE_PANEL, 1);
				w->SetDirty();
			}
			break;
		}
	} else if (v.action == "tollgraph") {
		for (const auto &[tile, booth] : _toll_booths) {
			if (booth.history[LAST_MONTH].traffic == 0) continue;
			ShowTollBoothWindow(tile);
			ShowTollGraph(tile);
			break;
		}
	} else if (v.action == "road") {
		ShowBuildRoadToolbar(ROADTYPE_ROAD);
	} else if (v.action == "tabview") {
		ShowUndergroundLayersButton(WID_UL_GHOSTS);
	} else if (v.action == "tabbuild") {
		ShowUndergroundLayersButton(WID_UL_RAIL);
	} else if (v.action == "tabcopy") {
		ShowUndergroundLayersButton(WID_UL_COPY);
	} else if (v.action == "tabplan") {
		SetBuildPlanMode(true);
		ShowUndergroundLayersButton(WID_UL_PLAN_MODE);
	} else if (v.action == "section") {
		ShowUndergroundSectionWindow();
	} else if (v.action == "dig") {
		ShowUndergroundLayersButton(WID_UL_DIG);
		Window *w = FindWindowById(WindowClass::UndergroundLayers, 0);
		if (w != nullptr) {
			w->OnInvalidateData(0, true); // The level just changed: enable the button first.
			w->OnClick({}, WID_UL_DIG, 1);
		}
	} else if (v.action == "ramp") {
		const TileIndex tile = FindRampLocation(_last_built_railtype, 3);
		if (tile == INVALID_TILE) return;
		ScrollMainWindowToTile(tile, true);
		Command<Commands::BuildLayerTunnel>::Post(STR_ERROR_CAN_T_BUILD_TUNNEL_HERE, CcBuildRailTunnel, tile, _last_built_railtype, DiagDirection::Invalid);
	}
}};

/**
 * Console command to look at a layer, for checking the interface: ug_view <layer> [<x> <y>].
 * The view changes once a game has been running for two seconds, so it also works from the
 * game start script, which runs before a loaded game is set up.
 * @param argv The arguments.
 * @return True when the command was understood.
 */
bool ConUndergroundView(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Show a map layer: 'ug_view <layer> [<x> <y>]'.");
		return true;
	}
	auto layer = ParseInteger<uint>(argv[1]);
	if (!layer.has_value()) return false;
	uint x = UINT_MAX, y = UINT_MAX;
	if (argv.size() >= 4) {
		x = ParseInteger<uint>(argv[2]).value_or(UINT_MAX);
		y = ParseInteger<uint>(argv[3]).value_or(UINT_MAX);
	}
	_pending_view = PendingView{*layer, x, y, 4, argv.size() >= 5 ? std::string(argv[4]) : std::string()};
	return true;
}

/** State of the network check: fingerprints of the game written at fixed ticks. */
struct NetCheckState {
	std::string role; ///< Name of this process in the file name.
	uint64_t first; ///< First tick to fingerprint.
	uint64_t step; ///< Ticks between fingerprints.
	uint64_t last; ///< Last tick to fingerprint; quit afterwards.
	bool ai = false; ///< Start the example AI once the game runs on the server.
	std::optional<FileHandle> file; ///< Output file.
};
static std::unique_ptr<NetCheckState> _net_check; ///< The running network check, if any.
static std::unique_ptr<IntervalTimer<TimerGameTick>> _net_check_timer; ///< Timer of the network check.

/** FNV-1a hash of some bytes. */
static void NetHash(uint64_t &h, uint64_t value)
{
	for (int i = 0; i < 8; i++) {
		h ^= (value >> (i * 8)) & 0xFF;
		h *= 0x100000001B3ULL;
	}
}

/** Per tick check of the network test: fingerprint the game state at the chosen ticks. */
static void WatchNetCheck()
{
	if (_net_check == nullptr) return;
	NetCheckState &nc = *_net_check;
	if (nc.ai && _network_server) {
		nc.ai = false;
		IConsoleCmdExec("start_ai MetroDemo");
	}
	uint64_t tick = TimerGameTick::counter;
	/* The server stays a little longer so its clients write their last fingerprint first. */
	if (tick >= nc.last + (_network_server ? 300 : 1)) {
		_net_check.reset();
		_exit_game = true;
		return;
	}
	if (tick < nc.first || tick > nc.last || (tick - nc.first) % nc.step != 0) return;

	uint64_t h = 0xCBF29CE484222325ULL;
	uint ug_tiles = 0;
	for (TileIndex t : Map::IterateAll()) {
		bool ug = IsUndergroundTile(t);
		/* Untouched rock is the same everywhere, whether or not its page is allocated on this side. */
		if (ug && IsTileType(t, TileType::Rock) && !IsRockExcavated(t) && !IsBridgeAbove(t)) continue;
		if (ug) ug_tiles++;
		Tile tile(t);
		NetHash(h, t.base());
		NetHash(h, tile.type() | (tile.height() << 8) | (tile.m1() << 16) | (uint64_t{tile.m2()} << 24) | (uint64_t{tile.m3()} << 40) | (uint64_t{tile.m4()} << 48));
		NetHash(h, tile.m5() | (tile.m6() << 8) | (tile.m7() << 16) | (uint64_t{tile.m8()} << 24) | (uint64_t{tile.m9()} << 40));
	}
	uint vehicles = 0, ug_vehicles = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		vehicles++;
		if (IsUndergroundTile(v->tile)) ug_vehicles++;
		NetHash(h, v->index.base() | (uint64_t{to_underlying(v->type)} << 32) | (uint64_t{v->owner.base()} << 40));
		NetHash(h, v->tile.base() | (uint64_t{static_cast<uint32_t>(v->z_pos)} << 32));
		NetHash(h, static_cast<uint32_t>(v->x_pos) | (uint64_t{static_cast<uint32_t>(v->y_pos)} << 32));
		NetHash(h, to_underlying(v->direction) | (uint64_t{v->cur_speed} << 8) | (uint64_t{v->progress} << 24));
	}
	for (const Company *c : Company::Iterate()) NetHash(h, c->index.base() ^ static_cast<uint64_t>(c->money.base()));
	/* What the fork keeps apart from the map. */
	for (const auto &[tile, wear] : _track_wear) NetHash(h, tile.base() | (uint64_t{wear} << 32));
	for (const auto &[tile, days] : _jam_this_month) NetHash(h, tile.base() | (uint64_t{days} << 32));
	for (const auto &[company, r] : _track_renewal) NetHash(h, company.base() | (uint64_t{r.enabled} << 8) | (uint64_t{r.percent} << 16) | (static_cast<uint64_t>(r.budget.base()) << 24));
	for (const Contract &c : _contracts) NetHash(h, c.id | (uint64_t{c.company.base()} << 32) | (uint64_t{c.progress} << 40));
	for (const GameEvent &e : _game_events) NetHash(h, to_underlying(e.kind) | (uint64_t{e.town.base()} << 8) | (uint64_t{e.industry.base()} << 24));
	for (const OrderList *ol : OrderList::Iterate()) NetHash(h, ol->index.base() | (uint64_t{ol->spread} << 32) | (uint64_t{ol->auto_add} << 33) | (uint64_t{ol->target_interval} << 34) | (uint64_t{ol->fare} << 50));
	for (const OrderList *ol : OrderList::Iterate()) for (const Order &o : ol->GetOrders()) NetHash(h, o.departure_interval | (uint64_t{o.departure_offset} << 16) | (o.last_departure_slot << 32));
	for (const Station *st : Station::Iterate()) NetHash(h, st->index.base() | (uint64_t{st->fare_appeal} << 32));
	for (VehicleID v : _line_vehicles_to_sell) NetHash(h, v.base());
	for (const auto &[tile, booth] : _toll_booths) NetHash(h, tile.base() | (static_cast<uint64_t>(booth.vehicle_income_this_year.base()) << 32));
	for (const auto &[tile, booth] : _toll_booths) NetHash(h, booth.cars_this_month | (static_cast<uint64_t>(booth.car_income_this_year.base()) << 32));
	/* The order of this map differs between computers, so add it up. */
	uint64_t traffic = 0;
	for (const auto &[tile, rt] : _road_traffic) {
		uint64_t one = 0xCBF29CE484222325ULL;
		NetHash(one, tile.base() | (uint64_t{rt.this_month} << 32));
		NetHash(one, rt.last_month | (uint64_t{rt.cars_this_month} << 32));
		NetHash(one, rt.cars_last_month);
		traffic += one;
	}
	NetHash(h, traffic);

	std::string line = fmt::format("tick {} hash {:016x} underground_tiles {} vehicles {} underground_vehicles {}", tick, h, ug_tiles, vehicles, ug_vehicles);
	IConsolePrint(CC_DEFAULT, line);
	if (nc.file.has_value()) {
		fmt::print(*nc.file, "{}\n", line);
		fflush(*nc.file);
	}
}

/**
 * Network check of the underground: write fingerprints of the whole game, underground included, at fixed ticks.
 * Run it on a server and its clients and compare the files.
 * @copydoc IConsoleCmdProc
 */
bool ConUndergroundNetCheck(std::span<std::string_view> argv)
{
	if (argv.size() < 4) {
		IConsolePrint(CC_HELP, "Write fingerprints of the game at fixed ticks. Usage: 'ug_netcheck <first tick> <step> <last tick> [ai]'.");
		return true;
	}
	auto first = ParseInteger<uint64_t>(argv[1]);
	auto step = ParseInteger<uint64_t>(argv[2]);
	auto last = ParseInteger<uint64_t>(argv[3]);
	if (!first.has_value() || !step.has_value() || !last.has_value() || *step == 0) return false;

	if (_net_check != nullptr) return true; // Already running; the start scripts may call it twice.
	_net_check = std::make_unique<NetCheckState>();
	_net_check->role = _network_server ? std::string("server") : fmt::format("client_{}", std::chrono::steady_clock::now().time_since_epoch().count() % 1000000);
	_net_check->first = *first;
	_net_check->step = *step;
	_net_check->last = *last;
	_net_check->ai = argv.size() > 4 && argv[4] == "ai";
	_net_check->file = FileHandle::Open(_personal_dir + "ug_net_" + _net_check->role + ".txt", "w");
	_net_check_timer = std::make_unique<IntervalTimer<TimerGameTick>>(TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](uint) { WatchNetCheck(); });
	IConsolePrint(CC_DEFAULT, fmt::format("Network check as {}: ticks {} to {} every {}", _net_check->role, *first, *last, *step));
	return true;
}
