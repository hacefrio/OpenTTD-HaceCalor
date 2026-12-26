/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file underground_soak_test.cpp Tests of the interface of the underground fork: windows while things disappear, playing in a network, and speed. */

#include "stdafx.h"
#include "concessions.h"
#include "build_plan.h"
#include "command_func.h"
#include "company_base.h"
#include "company_cmd.h"
#include "company_func.h"
#include "company_gui.h"
#include "console_func.h"
#include "core/backup_type.hpp"
#include "core/random_func.hpp"
#include "core/string_consumer.hpp"
#include "depot_map.h"
#include "engine_base.h"
#include "fileio_func.h"
#include "game_stats.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "gfx_func.h"
#include "graph_gui.h"
#include "group_cmd.h"
#include "group_gui.h"
#include "gui.h"
#include "industry.h"
#include "landscape_cmd.h"
#include "lines.h"
#include "metro_map.h"
#include "network/network.h"
#include "openttd.h"
#include "order_backup.h"
#include "order_cmd.h"
#include "passenger_map.h"
#include "rail_cmd.h"
#include "rail_map.h"
#include "road_toll.h"
#include "rock_map.h"
#include "section_copy.h"
#include "signal_func.h"
#include "signal_rules.h"
#include "smallmap_gui.h"
#include "station_base.h"
#include "station_cmd.h"
#include "strings_func.h"
#include "timer/timer.h"
#include "timer/timer_game_economy.h"
#include "timer/timer_game_tick.h"
#include "timer/timer_window.h"
#include "town.h"
#include "town_destinations.h"
#include "train.h"
#include "tunnelbridge_cmd.h"
#include "underground_draw.h"
#include "underground_economy.h"
#include "underground_tutorial.h"
#include "undo.h"
#include "vehicle_cmd.h"
#include "vehicle_func.h"
#include "vehicle_gui.h"
#include "timetable.h"
#include "station_func.h"
#include "tilehighlight_func.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "widgets/game_stats_widget.h"

#include "table/strings.h"

#include <chrono>
#include <thread>

#include "fares.h"
#include "safeguards.h"

/** The log of a test: a file in the personal folder, written at once so a crash does not lose it. */
struct SoakLog {
	std::optional<FileHandle> file;

	explicit SoakLog(const std::string &name) : file(FileHandle::Open(_personal_dir + name, "w")) {}

	void operator()(const std::string &text)
	{
		IConsolePrint(CC_DEFAULT, text);
		if (!this->file.has_value()) return;
		fmt::print(*this->file, "{}\n", text);
		fflush(*this->file);
	}
};

/** Windows of the fork, and windows of the game it changed. */
static constexpr WindowClass _soak_classes[] = {
	WindowClass::Lines, WindowClass::AnnualReport, WindowClass::LineProfitGraph, WindowClass::MetroMap, WindowClass::LineWaiting, WindowClass::Rivals, WindowClass::Challenges, WindowClass::TownGrowth, WindowClass::Connections, WindowClass::Fares, WindowClass::Alerts,
	WindowClass::TrackMaintenance, WindowClass::Contracts, WindowClass::StatsPanel, WindowClass::Milestones, WindowClass::Statistics,
	WindowClass::TollBooth, WindowClass::TollGraph, WindowClass::UndergroundLayers, WindowClass::UndergroundWorks,
	WindowClass::UndergroundSection, WindowClass::UndergroundTutorial, WindowClass::SmallMap, WindowClass::StationView,
	WindowClass::VehicleOrders, WindowClass::VehicleView, WindowClass::TownView, WindowClass::CompanyInfrastructure,
	WindowClass::SignalRules, WindowClass::TrainList, WindowClass::RoadVehicleList,
};

/** Show the rules of the first signal of the company, and give it one more. */
static void OpenSoakSignalRules()
{
	for (TileIndex t : Map::IterateAll()) {
		if (!IsTileType(t, TileType::Railway) || !HasSignals(t) || GetTileOwner(t) != _local_company) continue;
		for (Track track : GetTrackBits(t)) {
			if (!HasSignalOnTrack(t, track)) continue;
			ShowSignalRulesWindow(t, track);
			Backup<CompanyID> cur(_current_company, _local_company);
			for (const Station *st : Station::Iterate()) {
				Command<Commands::SetSignalRule>::Do(DoCommandFlag::Execute, t, track, SignalRuleAction::Add, 0, SignalRuleEffect::Avoid, false, SignalRuleCondition::NextStation, st->index.base());
				break;
			}
			for (const Group *g : Group::Iterate()) {
				if (g->owner == _local_company && g->vehicle_type == VehicleType::Train) Command<Commands::SetSignalRule>::Do(DoCommandFlag::Execute, t, track, SignalRuleAction::Add, 0, SignalRuleEffect::Avoid, true, SignalRuleCondition::Group, g->index.base());
			}
			cur.Restore();
			return;
		}
	}
}

/** Show the groups, one of them with a model train. */
static void OpenSoakGroups()
{
	Backup<CompanyID> cur(_current_company, _local_company);
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->owner != _local_company || v->type != VehicleType::Train) continue;
		if (Group::GetNumItems() > 30) break;
		auto [ret, group] = Command<Commands::CreateGroup>::Do(DoCommandFlag::Execute, VehicleType::Train, GroupID::Invalid());
		if (ret.Succeeded()) {
			Command<Commands::SetGroupModel>::Do(DoCommandFlag::Execute, group, v->index);
			ShowCompanyGroup(_local_company, VehicleType::Train, group);
		}
		break;
	}
	cur.Restore();
	ShowCompanyGroup(_local_company, VehicleType::Road);
}

/** Open the windows that are tested. */
static void OpenSoakWindows()
{
	const CompanyID me = _local_company;
	if (Company::IsValidID(me)) {
		ShowLinesWindow(me);
		ShowAnnualReport(me);
		ShowMetroMapWindow(me);
		ShowLineWaitingWindow(me);
		ShowCompanyInfrastructure(me);
		OpenSoakGroups();
		OpenSoakSignalRules();
	}
	ShowLineProfitGraph();
	ShowAlertsWindow();
	ShowTrackMaintenanceWindow();
	ShowContractsWindow();
	ShowModOptionsWindow();
	ShowRivalsWindow();
	ShowConnectionsWindow(_local_company);
	ShowFaresWindow(_local_company);
	ShowConcessionsWindow(_local_company);
	ShowCompanyFinances(_local_company);
	ShowStatisticsWindow();
	if (Window *w = FindWindowById(WindowClass::Statistics, 0); w != nullptr) {
		for (WidgetID b : {WID_GS_COMPANIES, WID_GS_INCOME, WID_GS_UNDERGROUND, WID_GS_MILESTONES}) w->OnClick({}, b, 1);
	}
	ShowUndergroundLayersWindow();
	ShowUndergroundWorksWindow();
	ShowUndergroundSectionWindow();
	ShowUndergroundTutorialWindow();
	ShowPopulationGraph();
	ShowSmallMap();
	for (const auto &[tile, booth] : _toll_booths) {
		ShowTollBoothWindow(tile);
		ShowTollGraph(tile);
	}
	uint count = 0;
	for (const Station *st : Station::Iterate()) {
		if (count++ < 4) ShowStationViewWindow(st->index);
	}
	count = 0;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (!v->IsPrimaryVehicle() || v->owner != me || count++ >= 4) continue;
		ShowVehicleViewWindow(v);
		if (count % 2 == 0) ShowTimetableWindow(v); else ShowOrdersWindow(v);
	}
	for (const Town *t : Town::Iterate()) {
		ShowTownViewWindow(t->index);
		ShowTownDestinations(t->index);
		break;
	}
}

/** The windows of the test that are open now. */
static std::vector<std::pair<WindowClass, WindowNumber>> GetSoakWindows()
{
	std::vector<std::pair<WindowClass, WindowNumber>> list;
	for (const Window *w : Window::IterateFromBack()) {
		if (std::ranges::find(_soak_classes, w->window_class) != std::end(_soak_classes)) list.emplace_back(w->window_class, w->window_number);
	}
	return list;
}

/** State of the test that makes things disappear under open windows. */
struct WindowSoak {
	SoakLog log{"underground_test.txt"};
	Randomizer random;
	uint rounds;
	uint round = 0;
	uint clicks = 0;
	uint removed = 0;
};
static std::unique_ptr<WindowSoak> _window_soak; ///< The running test.

/** Click on every button of the open windows as a player could, with whatever they show now. */
static void ClickSoakWindows(WindowSoak &s, uint chance)
{
	for (const auto &[cls, number] : GetSoakWindows()) {
		for (WidgetID id = 0; id < 100; id++) {
			/* A click may close windows. */
			Window *w = FindWindowById(cls, number);
			if (w == nullptr) break;
			const NWidgetBase *nw = w->GetWidget<NWidgetBase>(id);
			if (nw == nullptr || nw->type == NWID_SELECTION || nw->current_x == 0 || nw->current_y == 0) continue;
			if (dynamic_cast<const NWidgetCore *>(nw) == nullptr || w->IsWidgetDisabled(id) || nw->type == NWID_VSCROLLBAR || nw->type == NWID_HSCROLLBAR) continue;
			if (s.random.Next(100) >= chance) continue;
			const Rect r = nw->GetCurrentRect();
			/* Mostly near the top, where lists have their rows. */
			const int height = s.random.Next(2) == 0 ? std::min(r.Height(), 60) : r.Height();
			const Point pt{r.left + static_cast<int>(s.random.Next(r.Width())), r.top + static_cast<int>(s.random.Next(height))};
			/* Only what the mouse can reach, so nothing that is hidden. */
			if (w->nested_root->GetWidgetFromPos(pt.x, pt.y) != nw) continue;
			if (s.log.file.has_value()) {
				fmt::print(*s.log.file, "click {} {} {}\n", to_underlying(cls), static_cast<int32_t>(number), id);
				fflush(*s.log.file);
			}
			w->OnClick(pt, id, 1 + s.random.Next(2));
			s.clicks++;
		}
	}
	CloseWindowByClass(WindowClass::ErrorMessage);
	CloseWindowByClass(WindowClass::DropdownMenu);
	CloseWindowByClass(WindowClass::QueryString);
	ResetObjectToPlace();
}

/** Pick one of the items of a pool. */
template <class T>
static T *PickItem(WindowSoak &s, auto &&filter)
{
	std::vector<T *> items;
	for (T *t : T::Iterate()) {
		if (filter(t)) items.push_back(t);
	}
	return items.empty() ? nullptr : items[s.random.Next(static_cast<uint32_t>(items.size()))];
}

/** Clear tiles as their owner. */
static void ClearAsOwner(TileIndex tile)
{
	if (!IsValidTile(tile) || IsTileType(tile, TileType::House) || IsTileType(tile, TileType::Industry)) return;
	const Owner owner = GetTileOwner(tile);
	Backup<CompanyID> cur(_current_company, Company::IsValidID(owner) ? owner : OWNER_WATER);
	Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile);
	UpdateSignalsInBuffer(); // As the game does after every command.
	cur.Restore();
}

/** Make something disappear. */
static void RemoveSomething(WindowSoak &s)
{
	auto front = [](const Vehicle *v) { return v->IsPrimaryVehicle(); };
	switch (s.random.Next(10)) {
		case 0:
		case 1:
			if (Vehicle *v = PickItem<Vehicle>(s, front); v != nullptr) {
				s.log(fmt::format("remove vehicle {}", v->index));
				delete v;
				s.removed++;
			}
			break;
		case 2:
			if (Vehicle *v = PickItem<Vehicle>(s, front); v != nullptr) {
				s.log(fmt::format("remove orders of vehicle {}", v->index));
				DeleteVehicleOrders(v);
			}
			break;
		case 3:
			if (Station *st = PickItem<Station>(s, [](const Station *) { return true; }); st != nullptr) {
				s.log(fmt::format("remove station {}", st->index));
				const StationID id = st->index;
				std::vector<TileIndex> tiles;
				for (TileIndex t : Map::IterateAll()) {
					if (IsTileType(t, TileType::Station) && GetStationIndex(t) == id) tiles.push_back(t);
				}
				/* No vehicles in the way. */
				for (Vehicle *v : Vehicle::Iterate()) {
					if (v->IsPrimaryVehicle() && std::ranges::any_of(tiles, [&](TileIndex t) { return DistanceManhattan(TileOnLayer(t, MAP_LAYER_SURFACE), TileOnLayer(v->tile, MAP_LAYER_SURFACE)) < 8; })) {
						delete v;
						break;
					}
				}
				for (TileIndex t : tiles) ClearAsOwner(t);
				s.removed++;
			}
			break;
		case 4:
			if (!_toll_booths.empty() && s.random.Next(4) == 0) {
				const TileIndex tile = _toll_booths.begin()->first;
				s.log(fmt::format("remove toll booth {}", tile));
				ClearAsOwner(tile);
				s.removed++;
			}
			break;
		case 5: {
			/* Whatever stands somewhere underground. */
			std::vector<TileIndex> tiles;
			for (TileIndex t : Map::IterateUnderground()) {
				if (!IsTileType(t, TileType::Rock)) tiles.push_back(t);
			}
			if (tiles.empty()) break;
			for (int i = 0; i < 5; i++) ClearAsOwner(tiles[s.random.Next(static_cast<uint32_t>(tiles.size()))]);
			s.log("remove underground tiles");
			s.removed++;
			break;
		}
		case 6:
			if (Industry *ind = PickItem<Industry>(s, [](const Industry *) { return true; }); ind != nullptr && s.random.Next(3) == 0) {
				s.log(fmt::format("remove industry {}", ind->index));
				delete ind;
				s.removed++;
			}
			break;
		case 7:
			if (!_contracts.empty()) {
				s.log("remove a contract");
				_contracts.erase(_contracts.begin() + s.random.Next(static_cast<uint32_t>(_contracts.size())));
			}
			break;
		case 8:
			if (Group *g = PickItem<Group>(s, [](const Group *g) { return g->owner == _local_company; }); g != nullptr) {
				s.log(fmt::format("remove group {}", g->index));
				Backup<CompanyID> cur(_current_company, _local_company);
				Command<Commands::DeleteGroup>::Do(DoCommandFlag::Execute, g->index);
				cur.Restore();
				s.removed++;
			}
			break;
		case 9:
			if (!_signal_rules.empty()) {
				const TileIndex tile = _signal_rules.begin()->first.first;
				s.log(fmt::format("remove the signal with rules at {}", tile));
				ClearAsOwner(tile);
				s.removed++;
			} else {
				ShowFullMap();
			}
			break;
	}
	UpdateSignalsInBuffer();
}

/** Draw everything with what the windows know now, before they hear about changes. */
static void DrawStaleWindows()
{
	MarkWholeScreenDirty();
	for (const Window *w : Window::IterateFromBack()) w->SetDirty();
	DrawDirtyBlocks();
}

/** One round at a time, between the game ticks as clicks of a player come. */
static const IntervalTimer<TimerWindow> _window_soak_interval = {std::chrono::milliseconds(20), [](auto) {
	/* Updating the windows below runs the timers again. */
	static bool busy = false;
	if (busy || _window_soak == nullptr || _game_mode != GameMode::Normal) return;
	AutoRestoreBackup busy_guard(busy, true);
	WindowSoak &s = *_window_soak;
	if (s.round >= s.rounds) {
		/* At the end the company itself. */
		s.log(fmt::format("INFO {} rounds, {} clicks, {} things removed", s.round, s.clicks, s.removed));
		OpenSoakWindows();
		const CompanyID me = _local_company;
		if (Company::IsValidID(me)) {
			s.log("remove the company");
			Command<Commands::CompanyControl>::Do(DoCommandFlag::Execute, CompanyCtrlAction::Delete, me, CompanyRemoveReason::Manual, ClientID::Invalid);
			_current_company = _local_company; // The game does this after its loop.
			DrawStaleWindows();
			ClickSoakWindows(s, 100);
			UpdateWindows();
			OpenSoakWindows();
			ClickSoakWindows(s, 100);
			UpdateWindows();
		}
		s.log("RESULT PASS: windows test");
		_window_soak.reset();
		_exit_game = true;
		return;
	}
	if (s.round % 5 == 0) {
		OpenSoakWindows();
		UpdateWindows();
	}
	s.round++;
	ClickSoakWindows(s, 30);
	for (uint i = s.random.Next(3); i > 0; i--) RemoveSomething(s);
	DrawStaleWindows();
	ClickSoakWindows(s, 50);
	UpdateWindows();
}};

/** Add vehicles by copying those there are. */
static uint CloneVehicles(uint count, bool share)
{
	std::vector<std::pair<const Vehicle *, TileIndex>> sources;
	for (TileIndex t : Map::IterateAll()) {
		if (!IsDepotTile(t) || GetTileOwner(t) != _local_company) continue;
		for (const Vehicle *v : Vehicle::Iterate()) {
			if (!v->IsPrimaryVehicle() || v->owner != _local_company) continue;
			if (std::get<0>(Command<Commands::CloneVehicle>::Do({}, t, v->index, share)).Succeeded()) {
				sources.emplace_back(v, t);
				break;
			}
		}
	}
	uint made = 0;
	for (uint i = 0; i < count && !sources.empty(); i++) {
		const auto &[v, tile] = sources[i % sources.size()];
		if (std::get<0>(Command<Commands::CloneVehicle>::Do(DoCommandFlag::Execute, tile, v->index, share)).Succeeded()) made++;
	}
	return made;
}

/** Windows test. @copydoc IConsoleCmdProc */
bool ConUndergroundWindowTest(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Remove things while windows show them. Usage: 'ug_windows <rounds> <seed>'.");
		return true;
	}
	_window_soak = std::make_unique<WindowSoak>();
	_window_soak->rounds = argv.size() > 1 ? ParseInteger<uint>(argv[1]).value_or(100) : 100;
	_window_soak->random.SetSeed(argv.size() > 2 ? ParseInteger<uint32_t>(argv[2]).value_or(1) : 1);
	return true;
}

/** State of the speed test. */
struct SpeedTest {
	SoakLog log{"ug_speed.txt"};
	uint vehicles;
	uint phase = 0;
	uint64_t tick_start = 0;
	uint64_t frames = 0;
	std::chrono::steady_clock::time_point start{};
	std::chrono::steady_clock::time_point last{};
	double worst = 0;
};
static std::unique_ptr<SpeedTest> _speed_test; ///< The running test.

/** Time something, the best of three. */
static void TimeIt(SpeedTest &s, std::string_view name, auto &&what)
{
	double best = 1e9;
	for (int i = 0; i < 3; i++) {
		const auto t0 = std::chrono::steady_clock::now();
		what();
		best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
	}
	s.log(fmt::format("TIME {:<44} {:9.3f} ms", name, best));
}

/** Build a lot, and time what the fork does. */
static void PrepareSpeedTest(SpeedTest &s)
{
	for (const Company *first : Company::Iterate()) {
		if (!Company::IsValidID(_local_company)) SetLocalCompany(first->index);
	}
	Company *c = Company::GetIfValid(_local_company);
	if (c == nullptr) {
		s.log("RESULT FAIL: no company");
		_exit_game = true;
		return;
	}
	c->money = INT64_MAX / 4;
	c->clear_limit = UINT32_MAX;
	Backup<CompanyID> cur(_current_company, _local_company);
	_settings_game.vehicle.max_trains = _settings_game.vehicle.max_roadveh = 5000;
	uint rails = 0;
	for (int level = -2; level >= std::max(-10, Map::BottomLevel()); level -= 2) {
		const uint layer = GetLevelLayer(level);
		for (uint y = 20; y + 20 < Map::SizeY(); y += 5) {
			for (uint x = 20; x + 60 < Map::SizeX(); x += 44) {
				if (Command<Commands::BuildRailLong>::Do(DoCommandFlag::Execute, TileOnLayer(TileXY(x + 40, y), layer), TileOnLayer(TileXY(x, y), layer), RAILTYPE_RAIL, Track::X, false, false).Succeeded()) rails += 41;
			}
		}
		if (rails > 40000) break;
	}
	for (TileIndex t : Map::IterateUnderground()) {
		if (IsPlainRailTile(t)) _track_wear[t] = static_cast<uint16_t>(t.base() % 6000);
	}
	const uint own = CloneVehicles(s.vehicles / 2, false);
	const uint shared = CloneVehicles(s.vehicles / 2, true);
	uint started = 0;
	for (Vehicle *v : Vehicle::Iterate()) {
		if (v->IsPrimaryVehicle() && v->IsStoppedInDepot() && ++started <= 100) Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute, v->index, false);
	}
	cur.Restore();
	UpdateSignalsInBuffer();
	s.log(fmt::format("INFO map {}x{}, {} underground rails, {} worn tiles, {} vehicles alone and {} sharing orders", Map::SizeX(), Map::SizeY(), rails, _track_wear.size(), own, shared));

	const CompanyID me = _local_company;
	const TileIndex centre = TileXY(Map::SizeX() / 2, Map::SizeY() / 2);
	TimeIt(s, "FindBuiltLayersNear, 48 tiles", [&] { FindBuiltLayersNear(centre, 48); });
	TimeIt(s, "FindBuiltLayersNear, whole map", [&] { FindBuiltLayersNear(centre, std::max(Map::SizeX(), Map::SizeY())); });
	TimeIt(s, "CollectLines", [&] { CollectLines(me); });
	TimeIt(s, "CollectProblems", [&] { CollectProblems(me); });
	TimeIt(s, "BuildMetroMap", [&] { BuildMetroMap(me, {}, true); });
	TimeIt(s, "CollectLevelStats", [&] { CollectLevelStats(me); });
	TimeIt(s, "GetTrackWearSummary", [&] { GetTrackWearSummary(me, 50); });
	TimeIt(s, "monthly: statistics", [] { GameStatsMonthlyLoop(); });
	TimeIt(s, "monthly: contracts, events, wear, alerts", [] { GameplayMonthlyLoop(); });
	TimeIt(s, "monthly: lines", [] { LinesMonthlyLoop(); });
	TimeIt(s, "monthly: passengers", [] { PassengerTrafficMonthlyLoop(); });
	TimeIt(s, "monthly: road traffic", [] { RoadTrafficMonthlyLoop(); });
	TimeIt(s, "monthly: underground upkeep", [] { UndergroundMonthlyLoop(); });

	TimeIt(s, "works list, opening", [] {
		CloseWindowByClass(WindowClass::UndergroundWorks);
		ShowUndergroundWorksWindow();
	});
	/* The whole main view, on the surface and in the rock, with and without the surface seen through. */
	const uint old_layer = _view_layer;
	const bool old_see_through = _underground_see_through;
	auto time_view = [&](std::string_view name, uint layer, bool see_through) {
		SetViewLayer(layer);
		_underground_see_through = see_through;
		ScrollMainWindowToTile(TileOnLayer(centre, layer), true);
		for (int i = 0; i < 8; i++) {
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			UpdateWindows();
		}
		TimeIt(s, name, [] {
			MarkWholeScreenDirty();
			DrawDirtyBlocks();
		});
	};
	time_view("view: surface", MAP_LAYER_SURFACE, false);
	time_view("view: surface, see-through", MAP_LAYER_SURFACE, true);
	time_view("view: rock, level -2", GetLevelLayer(-2), false);
	time_view("view: rock, level -10", GetLevelLayer(std::max(-10, Map::BottomLevel())), false);
	_underground_see_through = old_see_through;
	SetViewLayer(old_layer);

	OpenSoakWindows();
	UpdateWindows();
	DrawDirtyBlocks();
	for (const auto &[cls, number] : GetSoakWindows()) {
		TimeIt(s, fmt::format("window {} {}: refresh and draw", to_underlying(cls), static_cast<int32_t>(number)), [&, cls = cls, number = number] {
			if (Window *w = FindWindowById(cls, number); w != nullptr) {
				w->OnInvalidateData(0, true);
				w->SetDirty();
				DrawDirtyBlocks();
			}
		});
	}
	CloseNonVitalWindows();
}

/** Measure the ticks, first without and then with the windows of the fork. */
static const IntervalTimer<TimerWindow> _speed_test_interval = {std::chrono::milliseconds(1), [](auto) {
	static bool busy = false;
	if (busy || _speed_test == nullptr || _game_mode != GameMode::Normal) return;
	AutoRestoreBackup busy_guard(busy, true);
	SpeedTest &s = *_speed_test;
	const auto now = std::chrono::steady_clock::now();
	static constexpr double SECONDS = 12;
	if (s.phase == 0) {
		PrepareSpeedTest(s);
	} else {
		s.worst = std::max(s.worst, std::chrono::duration<double, std::milli>(now - s.last).count());
		s.frames++;
		const double passed = std::chrono::duration<double>(now - s.start).count();
		s.last = now;
		if (passed < SECONDS) return;
		s.log(fmt::format("TICKS {}: {} ticks, {:.3f} ms each, worst wait {:.1f} ms", s.phase == 1 ? "windows closed" : "windows open  ",
				TimerGameTick::counter - s.tick_start, passed * 1000 / std::max<uint64_t>(1, TimerGameTick::counter - s.tick_start), s.worst));
		if (s.phase == 1) {
			OpenSoakWindows();
		} else {
			s.log("RESULT PASS: speed test");
			_speed_test.reset();
			_exit_game = true;
			return;
		}
	}
	s.phase++;
	s.worst = 0;
	s.frames = 0;
	s.tick_start = TimerGameTick::counter;
	s.start = s.last = std::chrono::steady_clock::now();
}};

/** Speed test. @copydoc IConsoleCmdProc */
bool ConUndergroundSpeedTest(std::span<std::string_view> argv)
{
	if (argv.empty()) {
		IConsolePrint(CC_HELP, "Time what the underground fork does in a big game. Usage: 'ug_speed <vehicles>'.");
		return true;
	}
	_speed_test = std::make_unique<SpeedTest>();
	_speed_test->vehicles = argv.size() > 1 ? ParseInteger<uint>(argv[1]).value_or(1000) : 1000;
	return true;
}

/** State of a player of the network test. */
struct NetPlay {
	SoakLog log;
	uint number;
	uint step = 0;
	int wait = 6; ///< Half seconds until the next step.
	bool ok = true;
	bool paused = false; ///< Whether the game was paused the last time.
	TileIndex origin = INVALID_TILE;
	SectionClipboard section{};
	uint planned = 0;
	uint32_t contract = 0;

	void Expect(bool good, const std::string &what)
	{
		this->ok &= good;
		this->log(fmt::format("{} {}", good ? "OK  " : "FAIL", what));
	}
};
static std::unique_ptr<NetPlay> _net_play; ///< The running player.

static constexpr uint NET_AREA_W = 14; ///< Size of the building site along X.
static constexpr uint NET_AREA_H = 13; ///< Size of the building site along Y.

/** Find flat free land; each player looks from another place. */
static TileIndex FindNetSite(uint number)
{
	const uint size = Map::Size();
	for (uint i = 0; i < size; i++) {
		const TileIndex o{(i + size / 3 * number) % size};
		if (TileX(o) < 4 || TileY(o) < 4 || TileX(o) + NET_AREA_W + 4 > Map::MaxX() || TileY(o) + NET_AREA_H + 4 > Map::MaxY()) continue;
		bool good = GetTileZ(o) >= 1;
		for (uint y = 0; y < NET_AREA_H && good; y++) {
			for (uint x = 0; x < NET_AREA_W && good; x++) {
				const TileIndex t = TileAddXY(o, x, y);
				good = (IsTileType(t, TileType::Clear) || IsTileType(t, TileType::Trees)) && GetTileSlope(t) == SLOPE_FLAT;
			}
		}
		if (good) return o;
	}
	return INVALID_TILE;
}

/** The train of the local company, if it has one. */
static const Vehicle *GetNetTrain()
{
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->IsPrimaryVehicle() && v->owner == _local_company) return v;
	}
	return nullptr;
}

/** Do the next thing a player would do, with the same functions the buttons use. */
static const IntervalTimer<TimerWindow> _net_play_interval = {std::chrono::milliseconds(500), [](auto) {
	if (_net_play == nullptr || _game_mode != GameMode::Normal || !Company::IsValidID(_local_company)) return;
	NetPlay &p = *_net_play;
	/* The server pauses while another player joins, and nobody can build then. */
	if (_pause_mode.Any()) {
		if (!p.paused) p.log(fmt::format("INFO paused at step {}, {} waits left", p.step, p.wait));
		p.paused = true;
		return;
	}
	p.paused = false;
	if (--p.wait > 0) return;
	auto at = [&](int x, int y) { return TileAddXY(p.origin, x, y); };
	auto copy = [&](int y, uint layer) { return CopySection(TileOnLayer(at(0, y), layer), TileOnLayer(at(10, y + 4), layer)); };
	const CompanyID me = _local_company;
	switch (p.step++) {
		case 0: {
			p.origin = FindNetSite(p.number);
			p.Expect(p.origin != INVALID_TILE, "found a building site");
			if (p.origin == INVALID_TILE) {
				p.step = 99;
				break;
			}
			SetBuildPlanMode(true);
			for (int y : {0, 2, 3, 4}) Command<Commands::BuildRailLong>::Post(at(9, y), at(1, y), RAILTYPE_RAIL, Track::X, false, false);
			Command<Commands::BuildRailDepot>::Post(at(0, 0), RAILTYPE_RAIL, DiagDirection::SW);
			Command<Commands::BuildRailDepot>::Post(at(10, 0), RAILTYPE_RAIL, DiagDirection::NE);
			for (int x : {2, 9}) Command<Commands::BuildSignal>::Post(at(x, 0), Track::X, SignalType::Block, SignalVariant::Electric, false, false, false, SignalType::Block, SignalType::Block, 0, 0);
			Command<Commands::BuildSignal>::Post(at(4, 2), Track::X, SignalType::Path, SignalVariant::Electric, false, false, false, SignalType::Path, SignalType::Path, 0, 0);
			Command<Commands::BuildRailStation>::Post(at(4, 0), RAILTYPE_RAIL, Axis::X, 1, 3, STAT_CLASS_DFLT, 0, StationID::Invalid(), false);
			SetBuildPlanMode(false);
			p.planned = GetBuildPlanPieces(me);
			p.Expect(p.planned == 42, fmt::format("planned {} pieces", p.planned));
			BuildThePlan(me);
			p.wait = 24;
			break;
		}
		case 1:
			p.Expect(GetBuildPlanPieces(me) == 0, fmt::format("the whole plan is built, {} pieces left", GetBuildPlanPieces(me)));
			p.section = copy(0, MAP_LAYER_SURFACE);
			p.Expect(p.section.pieces.size() >= 36, fmt::format("copied {} pieces", p.section.pieces.size()));
			PasteSection(p.section, at(0, 6));
			p.wait = 24;
			break;
		case 2: {
			const size_t count = copy(6, MAP_LAYER_SURFACE).pieces.size();
			p.Expect(count == p.section.pieces.size(), fmt::format("pasted {} of {} pieces", count, p.section.pieces.size()));
			EngineID engine = EngineID::Invalid();
			for (const Engine *e : Engine::IterateType(VehicleType::Train)) {
				if (e->company_avail.Test(me) && e->VehInfo<RailVehicleInfo>().railveh_type != RailVehicleType::Wagon && std::get<0>(Command<Commands::BuildVehicle>::Do({}, at(0, 0), e->index, true, INVALID_CARGO, ClientID::Invalid)).Succeeded()) {
					engine = e->index;
					break;
				}
			}
			p.Expect(engine != EngineID::Invalid(), "found a locomotive");
			Command<Commands::BuildVehicle>::Post(at(0, 0), engine, true, INVALID_CARGO, ClientID::Invalid);
			p.wait = 4;
			break;
		}
		case 3: {
			const Vehicle *v = GetNetTrain();
			p.Expect(v != nullptr, "bought a train");
			if (v == nullptr) break;
			for (int y : {0, 6}) {
				if (!IsTileType(at(5, y), TileType::Station)) continue;
				Order o;
				o.MakeGoToStation(GetStationIndex(at(5, y)));
				Command<Commands::InsertOrder>::Post(STR_NULL, v->tile, v->index, static_cast<VehicleOrderID>(0), o);
			}
			Command<Commands::StartStopVehicle>::Post(STR_NULL, v->tile, v->index, false);
			Command<Commands::SetTrackRenewal>::Post(true, 50, 10000);
			for (const Contract &c : _contracts) {
				if (c.company == CompanyID::Invalid()) p.contract = c.id;
			}
			if (p.contract != 0) Command<Commands::AcceptContract>::Post(p.contract);
			Command<Commands::UndoBuild>::Post(static_cast<uint8_t>(1));
			p.wait = 6;
			break;
		}
		case 4: {
			const Vehicle *v = GetNetTrain();
			if (v == nullptr || v->orders == nullptr) {
				p.Expect(false, "the train has orders");
				break;
			}
			Command<Commands::SetLineOptions>::Post(v->index, true, true);
			Command<Commands::SetLineTargetInterval>::Post(v->index, static_cast<uint16_t>(10));
			Command<Commands::SetLineFare>::Post(v->index, static_cast<uint16_t>(130));
			Command<Commands::SetDepartures>::Post(v->index, static_cast<VehicleOrderID>(0), static_cast<uint16_t>(6), static_cast<uint16_t>(1));
			Command<Commands::SetFare>::Post(static_cast<uint8_t>(0), static_cast<uint16_t>(90));
			p.Expect(GetTrackRenewal(me).enabled, "automatic renewal is on");
			const auto it = std::ranges::find(_contracts, p.contract, &Contract::id);
			if (p.contract == 0) {
				p.log("INFO no contract was offered");
			} else {
				p.log(fmt::format("INFO contract {} accepted by {}", p.contract, it == _contracts.end() ? CompanyID::Invalid() : it->company));
			}
			/* An entrance after the second line, and the section again underground. */
			Command<Commands::BuildLayerTunnel>::Post(at(10, 2), RAILTYPE_RAIL, DiagDirection::Invalid);
			PasteSection(p.section, TileOnLayer(p.origin, GetLevelLayer(GetTileZ(p.origin) - 3)));
			p.wait = 24;
			break;
		}
		case 5: {
			const Vehicle *v = GetNetTrain();
			p.Expect(v != nullptr && v->orders != nullptr && v->orders->spread && v->orders->auto_add && v->orders->target_interval == 10 && v->orders->GetOrderAt(0)->departure_interval == 6 && v->orders->GetOrderAt(0)->departure_offset == 1 && v->orders->fare == 130 && Company::Get(me)->fares[0] == 90, "the options of the line changed");
			const size_t count = copy(0, GetLevelLayer(GetTileZ(p.origin) - 3)).pieces.size();
			p.Expect(count == p.section.pieces.size(), fmt::format("pasted {} of {} pieces underground", count, p.section.pieces.size()));
			p.Expect(IsTutorialStepDone(TutorialStep::SurfaceRail), "the tutorial saw the rail");
			p.Expect(IsTutorialStepDone(TutorialStep::Entrance), "the tutorial saw the entrance");
			OpenSoakWindows();
			for (const Contract &c : _contracts) {
				if (p.contract == 0 && c.company == CompanyID::Invalid()) p.contract = c.id;
			}
			if (p.contract != 0) Command<Commands::AcceptContract>::Post(p.contract);
			p.wait = 10;
			break;
		}
		case 6: {
			const auto it = std::ranges::find(_contracts, p.contract, &Contract::id);
			p.log(p.contract == 0 ? std::string("INFO no contract was offered") : fmt::format("INFO contract {}: company {}, I am {}", p.contract, it == _contracts.end() ? CompanyID::Invalid() : it->company, me));
			break;
		}
		default:
			CloseNonVitalWindows();
			p.log(fmt::format("RESULT {}: network player", p.ok ? "PASS" : "FAIL"));
			_net_play.reset();
			break;
	}
}};

/** Player of the network test. @copydoc IConsoleCmdProc */
bool ConUndergroundNetPlay(std::span<std::string_view> argv)
{
	if (argv.size() < 2) {
		IConsolePrint(CC_HELP, "Play in a network game as a test. Usage: 'ug_netplay <player number>'.");
		return true;
	}
	if (_net_play != nullptr) return true;
	const uint number = ParseInteger<uint>(argv[1]).value_or(0);
	_net_play = std::make_unique<NetPlay>(SoakLog(fmt::format("ug_netplay_{}.txt", number)), number);
	return true;
}
