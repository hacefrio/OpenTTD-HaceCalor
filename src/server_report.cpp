/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file server_report.cpp The game side of the backoffice, the web page to manage a server.
 *
 * A server exchanges files with the backoffice in the folder "backoffice" of the personal folder, when that
 * folder exists. There is no network port for it, so only programs on the same computer can use it.
 * - status.json: what is going on now, every two seconds;
 * - report.json: companies, towns and lines, every month;
 * - maps/: a picture of the map, every month;
 * - commands/: orders of the backoffice, one file each, that the game removes;
 * - replies/: how each order went.
 * Nothing of this changes the game, except for the orders.
 */

#include "stdafx.h"
#include "3rdparty/nlohmann/json.hpp"
#include "bridge_map.h"
#include "clear_map.h"
#include "command_func.h"
#include "company_base.h"
#include "console_func.h"
#include "core/string_consumer.hpp"
#include "fileio_func.h"
#include "fileio_type.h"
#include "framerate_type.h"
#include "game_stats.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "house.h"
#include "industry.h"
#include "lines.h"
#include "map_func.h"
#include "network/network.h"
#include "network/network_base.h"
#include "network/network_func.h"
#include "network/network_server.h"
#include "openttd.h"
#include "progress.h"
#include "rail_map.h"
#include "rev.h"
#include "road_map.h"
#include "rock_map.h"
#include "settings_func.h"
#include "settings_type.h"
#include "station_base.h"
#include "station_map.h"
#include "string_func.h"
#include "strings_func.h"
#include "thread.h"
#include "timer/timer.h"
#include "timer/timer_game_calendar.h"
#include "timer/timer_game_economy.h"
#include "timer/timer_game_tick.h"
#include "timer/timer_window.h"
#include "town.h"
#include "town_growth.h"
#include "town_map.h"
#include "tunnelbridge_map.h"
#include "vehicle_base.h"

#include <filesystem>

#include "table/strings.h"

#include "safeguards.h"

/** Red, green and blue of each company colour, on the map and on the page. */
static constexpr uint32_t COMPANY_RGB[] = {
	0x3B5BA5, 0x7FA06B, 0xD98BA0, 0xE8C33A, 0xD23B32, 0x5FA8D3, 0x4FB04A, 0x2E6B35,
	0x2F6FE0, 0xE3D2A0, 0x8E7BB0, 0x8B45C4, 0xF08A24, 0x8C6239, 0x8C8C8C, 0xF5F5F5,
};
static_assert(std::size(COMPANY_RGB) == to_underlying(Colours::End));

/** Colours of the map picture, in order of importance: the small picture shows the most important one of each block. */
enum MapColour : uint8_t {
	MC_VOID, ///< Edge of the map.
	MC_WATER, ///< Water.
	MC_LAND, ///< Land, by its height.
	MC_LAND_END = MC_LAND + 16, ///< End of the land.
	MC_TREES = MC_LAND_END, ///< Trees.
	MC_FIELDS, ///< Fields of farms.
	MC_DESERT, ///< Desert.
	MC_SNOW, ///< Snow.
	MC_OBJECT, ///< Objects.
	MC_TOWN_ROAD, ///< Roads of towns and of nobody.
	MC_HOUSE_SMALL, ///< Houses.
	MC_HOUSE_MEDIUM, ///< Bigger buildings.
	MC_HOUSE_LARGE, ///< Towers.
	MC_INDUSTRY, ///< Industries.
	MC_STATION, ///< Stations of towns and of nobody.
	MC_COMPANY, ///< Constructions of companies: #MapWork for each colour.
	MC_END = MC_COMPANY + 4 * 16, ///< Number of colours.
};

/** Constructions of companies that look different on the map picture. */
enum class MapWork : uint8_t {
	Underground, ///< Anything under the ground.
	Road, ///< Roads.
	Rail, ///< Rails.
	Station, ///< Stations.
};

/** The palette of the map picture. */
static std::array<uint32_t, MC_END> GetMapPalette()
{
	std::array<uint32_t, MC_END> p{};
	auto mix = [](uint32_t a, uint32_t b, uint part, uint parts) {
		uint32_t r = 0;
		for (uint shift : {0, 8, 16}) r |= ((a >> shift & 0xFF) * (parts - part) + (b >> shift & 0xFF) * part) / parts << shift;
		return r;
	};
	p[MC_VOID] = 0x101418;
	p[MC_WATER] = 0x27455F;
	for (uint i = 0; i < 16; i++) p[MC_LAND + i] = i < 8 ? mix(0x3F5A36, 0x6E7A45, i, 7) : mix(0x6E7A45, 0xA39B86, i - 8, 7);
	p[MC_TREES] = 0x34502F;
	p[MC_FIELDS] = 0x7D7A3C;
	p[MC_DESERT] = 0xA8925A;
	p[MC_SNOW] = 0xC9D2D8;
	p[MC_OBJECT] = 0x7A7A72;
	p[MC_TOWN_ROAD] = 0x55585C;
	p[MC_HOUSE_SMALL] = 0xA58F7E;
	p[MC_HOUSE_MEDIUM] = 0xC9B29D;
	p[MC_HOUSE_LARGE] = 0xF0E4D4;
	p[MC_INDUSTRY] = 0x9A6B2F;
	p[MC_STATION] = 0xB8BCC0;
	for (uint c = 0; c < 16; c++) {
		const uint32_t rgb = COMPANY_RGB[c];
		p[MC_COMPANY + c * 4 + to_underlying(MapWork::Underground)] = mix(rgb, 0x101418, 1, 2);
		p[MC_COMPANY + c * 4 + to_underlying(MapWork::Road)] = mix(rgb, 0x55585C, 1, 4);
		p[MC_COMPANY + c * 4 + to_underlying(MapWork::Rail)] = rgb;
		p[MC_COMPANY + c * 4 + to_underlying(MapWork::Station)] = mix(rgb, 0xFFFFFF, 1, 2);
	}
	return p;
}

/**
 * How important a colour is in the small picture.
 * @param colour The colour.
 * @return More for what must not get lost.
 */
static uint GetMapColourRank(uint8_t colour)
{
	if (colour >= MC_COMPANY) return 200 + (colour - MC_COMPANY) % 4;
	return colour < MC_OBJECT ? 0 : colour;
}

/**
 * Colour of a construction of somebody.
 * @param owner Whose it is.
 * @param work What it is.
 * @param other Colour when it does not belong to a company.
 * @return The colour.
 */
static uint8_t GetWorkColour(Owner owner, MapWork work, uint8_t other)
{
	const Company *c = Company::GetIfValid(owner);
	return c == nullptr ? other : MC_COMPANY + (to_underlying(c->colour) & 15) * 4 + to_underlying(work);
}

/**
 * Colour of rails, roads, stations, bridges and tunnels.
 * @param t A tile on any layer.
 * @return The colour, or #MC_VOID when there is none of these.
 */
static uint8_t GetTransportColour(Tile t)
{
	auto road_owner = [&]() -> Owner {
		for (RoadTramType rtt : {RoadTramType::Road, RoadTramType::Tram}) {
			if (HasRoadTypeRoad(t) || rtt == RoadTramType::Tram) {
				if (GetRoadType(t, rtt) == INVALID_ROADTYPE) continue;
				const Owner o = GetRoadOwner(t, rtt);
				if (Company::IsValidID(o)) return o;
			}
		}
		return OWNER_TOWN;
	};
	switch (GetTileType(t)) {
		case TileType::Railway: return GetWorkColour(GetTileOwner(t), MapWork::Rail, MC_STATION);
		case TileType::Road:
			if (IsLevelCrossing(t)) return GetWorkColour(GetTileOwner(t), MapWork::Rail, MC_TOWN_ROAD);
			return GetWorkColour(road_owner(), MapWork::Road, MC_TOWN_ROAD);
		case TileType::Station:
			if (IsBuoy(t)) return MC_WATER;
			return GetWorkColour(GetTileOwner(t), MapWork::Station, MC_STATION);
		case TileType::TunnelBridge:
			switch (GetTunnelBridgeTransportType(t)) {
				case TransportType::Rail: return GetWorkColour(GetTileOwner(t), MapWork::Rail, MC_STATION);
				case TransportType::Road: return GetWorkColour(road_owner(), MapWork::Road, MC_TOWN_ROAD);
				default: return MC_WATER;
			}
		default: return MC_VOID;
	}
}

/**
 * Colour of a place on the map picture, seen from above.
 * @param t The surface tile.
 * @return The colour.
 */
static uint8_t GetPictureColour(TileIndex t)
{
	const TileType type = GetTileType(t);
	if (type == TileType::Void) return MC_VOID;

	/* What is built on the other levels: up in the air it hides the ground, below it is only seen where nothing else is. */
	uint8_t below = MC_VOID;
	if (Map::MayHaveLayers(t)) {
		const int ground = GetTileZ(t);
		for (uint16_t layer : Map::StoredLayersBelow(t)) {
			const TileIndex tile = TileOnLayer(t, layer);
			const uint8_t colour = GetTransportColour(tile);
			if (colour == MC_VOID) continue;
			if (GetLayerLevel(layer) >= ground) return colour;
			if (colour >= MC_COMPANY) below = MC_COMPANY + (colour - MC_COMPANY) / 4 * 4 + to_underlying(MapWork::Underground);
		}
	}
	if (IsBridgeAbove(t)) {
		const uint8_t colour = GetTransportColour(GetNorthernBridgeEnd(t));
		if (colour >= MC_COMPANY) return colour;
	}

	const uint8_t transport = GetTransportColour(t);
	if (transport != MC_VOID) return transport;
	if (type == TileType::House) {
		const uint population = HouseSpec::Get(GetHouseType(t))->population;
		return population < 40 ? MC_HOUSE_SMALL : population < 130 ? MC_HOUSE_MEDIUM : MC_HOUSE_LARGE;
	}
	if (type == TileType::Industry) return MC_INDUSTRY;
	if (below != MC_VOID) return below;
	switch (type) {
		case TileType::Water: return MC_WATER;
		case TileType::Trees: return MC_TREES;
		case TileType::Object: return MC_OBJECT;
		case TileType::Clear:
			if (IsSnowTile(t)) return MC_SNOW;
			if (IsClearGround(t, ClearGround::Fields)) return MC_FIELDS;
			if (IsClearGround(t, ClearGround::Desert)) return MC_DESERT;
			break;
		default: break;
	}
	return MC_LAND + std::min<uint>(TileHeight(t), 15);
}

/** Money as a plain number. */
static int64_t ToInt64(Money money)
{
	return money.base();
}

static std::string _backoffice_dir; ///< The folder of the backoffice, with a separator at the end; empty when it is not used.
static double _slowest_part = 0; ///< Most milliseconds the backoffice took of one tick.
static bool _want_map = false; ///< A picture of the map has to be made.
static bool _want_report = false; ///< The report has to be written.
static std::string _reported_game; ///< The game that was reported last.

/** A map picture that is being made, some rows every tick, so a big map does not hold up the game. */
struct MapPicture {
	uint width = 0; ///< Its width.
	uint height = 0; ///< Its height.
	uint next_row = 0; ///< First row that is not there yet.
	TimerGameCalendar::YearMonthDay date{}; ///< When it was started.
	uint block = 1; ///< Tiles across for one point of the small picture.
	uint small_width = 0; ///< Width of the small picture.
	std::vector<uint8_t> pixels; ///< The rows.
	std::vector<uint8_t> small; ///< The small picture; empty when the picture itself is small.
};
static std::optional<MapPicture> _map_picture; ///< The picture that is being made, if any.

/**
 * Write a file that is never seen half written.
 * @param path Its path.
 * @param parts What to write, one after another.
 */
static void WriteFileAtOnce(const std::string &path, std::initializer_list<std::string_view> parts)
{
	{
		auto f = FileHandle::Open(path + ".tmp", "wb");
		if (!f.has_value()) return;
		for (std::string_view part : parts) {
			if (fwrite(part.data(), 1, part.size(), *f) != part.size()) return;
		}
	}
	std::error_code error_code;
	std::filesystem::rename(OTTD2FS(path + ".tmp"), OTTD2FS(path), error_code);
}

/**
 * Write a file of the backoffice.
 * @param name Name in the folder of the backoffice.
 * @param parts What to write, one after another.
 */
static void WriteBackofficeFile(const std::string &name, std::initializer_list<std::string_view> parts)
{
	WriteFileAtOnce(_backoffice_dir + name, parts);
}

/** Text of JSON; names of players may hold anything, so wrong characters are replaced. */
static std::string JsonText(const nlohmann::json &json)
{
	return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

/** A date as text, year first. */
static std::string DateText(const TimerGameCalendar::YearMonthDay &ymd)
{
	return fmt::format("{:04}-{:02}-{:02}", ymd.year.base(), ymd.month + 1, ymd.day);
}

/**
 * Start a picture of the map.
 */
static void StartMapPicture()
{
	MapPicture &mp = _map_picture.emplace();
	mp.width = Map::SizeX();
	mp.height = Map::SizeY();
	mp.date = TimerGameCalendar::ConvertDateToYMD(TimerGameCalendar::date);
	mp.pixels.resize(Map::Size());
	mp.block = std::max(1U, CeilDiv(std::max(mp.width, mp.height), 1024));
	if (mp.block == 1) return;
	mp.small_width = CeilDiv(mp.width, mp.block);
	mp.small.assign(static_cast<size_t>(mp.small_width) * CeilDiv(mp.height, mp.block), MC_VOID);
}

/** Make some rows of the map picture, and write it when it is complete. */
static void ContinueMapPicture()
{
	MapPicture &mp = *_map_picture;
	if (mp.width != Map::SizeX() || mp.height != Map::SizeY()) {
		_map_picture.reset();
		return;
	}
	static const auto ranks = []() {
		std::array<uint, MC_END> r;
		for (uint i = 0; i < MC_END; i++) r[i] = GetMapColourRank(i);
		return r;
	}();
	/* About 64 thousand tiles every tick. */
	const uint rows = std::max(1U, (1U << 16) / mp.width);
	for (uint i = 0; i < rows && mp.next_row < mp.height; i++, mp.next_row++) {
		/* The x axis goes to the left, as on the screen. */
		const uint y = mp.next_row;
		uint8_t *row = mp.pixels.data() + static_cast<size_t>(y) * mp.width;
		for (uint x = 0; x < mp.width; x++) row[mp.width - 1 - x] = GetPictureColour(TileXY(x, y));
		if (mp.small.empty()) continue;

		/* The small picture has one point for each block, with its most important colour. */
		uint8_t *to = mp.small.data() + static_cast<size_t>(y / mp.block) * mp.small_width;
		for (uint x = 0; x < mp.width; x++) {
			uint8_t &best = to[x / mp.block];
			if ((x % mp.block == 0 && y % mp.block == 0) || ranks[row[x]] > ranks[best]) best = row[x];
		}
	}
	if (mp.next_row < mp.height) return;

	nlohmann::json head;
	head["game"] = _game_session_stats.savegame_id;
	head["date"] = DateText(mp.date);
	head["width"] = mp.width;
	head["height"] = mp.height;
	head["small_width"] = mp.small_width;
	head["small_height"] = mp.small.empty() ? 0 : static_cast<uint>(mp.small.size() / mp.small_width);
	head["palette"] = GetMapPalette();

	/* Writing many megabytes may take a while, so the game does not wait for it. */
	auto write = [](std::string path, std::string head, std::vector<uint8_t> pixels, std::vector<uint8_t> small) {
		auto as_text = [](const std::vector<uint8_t> &v) { return std::string_view(reinterpret_cast<const char *>(v.data()), v.size()); };
		WriteFileAtOnce(path, {head, "\n", as_text(pixels), as_text(small)});
	};
	StartNewThread(nullptr, "ottd:mappicture", std::move(write), _backoffice_dir + "maps" PATHSEP + DateText(mp.date) + ".raw", JsonText(head), std::move(mp.pixels), std::move(mp.small));
	_map_picture.reset();
}

/** Write what changes slowly: companies, towns, lines and milestones. */
static void WriteReport()
{
	nlohmann::json json;
	json["game"] = _game_session_stats.savegame_id;
	json["date"] = DateText(TimerGameCalendar::ConvertDateToYMD(TimerGameCalendar::date));
	const auto economy = TimerGameEconomy::ConvertDateToYMD(TimerGameEconomy::date);
	json["month"] = fmt::format("{:04}-{:02}", economy.year.base(), economy.month + 1);
	json["population"] = GetWorldPopulation();
	json["map"] = {{"width", Map::SizeX()}, {"height", Map::SizeY()}};

	struct Count {
		std::array<uint, 4> vehicles{};
		uint stations = 0;
	};
	std::map<CompanyID, Count> counts;
	for (const Vehicle *v : Vehicle::Iterate()) {
		if (v->IsPrimaryVehicle() && to_underlying(v->type) < 4) counts[v->owner].vehicles[to_underlying(v->type)]++;
	}
	for (const Station *st : Station::Iterate()) counts[st->owner].stations++;

	auto &companies = json["companies"] = nlohmann::json::array();
	auto &lines = json["lines"] = nlohmann::json::array();
	for (const Company *c : Company::Iterate()) {
		const Count &count = counts[c->index];
		const CompanyEconomyEntry &last = c->old_economy[0];
		companies.push_back({
			{"id", c->index.base()},
			{"name", GetString(STR_COMPANY_NAME, c->index)},
			{"rgb", fmt::format("{:06x}", COMPANY_RGB[to_underlying(c->colour) & 15])},
			{"ai", c->is_ai},
			{"founded", c->inaugurated_year.base()},
			{"money", ToInt64(c->money)},
			{"loan", ToInt64(c->current_loan)},
			{"value", c->num_valid_stat_ent > 0 ? ToInt64(last.company_value) : 0},
			{"income", ToInt64(last.income)},
			{"expenses", ToInt64(-last.expenses)},
			{"performance", last.performance_history},
			{"trains", count.vehicles[to_underlying(VehicleType::Train)]},
			{"road", count.vehicles[to_underlying(VehicleType::Road)]},
			{"ships", count.vehicles[to_underlying(VehicleType::Ship)]},
			{"aircraft", count.vehicles[to_underlying(VehicleType::Aircraft)]},
			{"stations", count.stations},
		});
		std::vector<LineRow> rows = CollectLines(c->index);
		std::ranges::sort(rows, std::greater{}, [](const LineRow &r) { return ToInt64(r.profit_this_year + r.profit_last_year); });
		if (rows.size() > 20) rows.resize(20);
		for (const LineRow &row : rows) {
			lines.push_back({
				{"company", c->index.base()},
				{"route", GetLineRouteText(row)},
				{"vehicles", row.vehicles},
				{"this_year", ToInt64(row.profit_this_year)},
				{"last_year", ToInt64(row.profit_last_year)},
			});
		}
	}

	std::vector<const Town *> biggest;
	for (const Town *t : Town::Iterate()) biggest.push_back(t);
	json["town_count"] = biggest.size();
	std::ranges::sort(biggest, std::greater{}, [](const Town *t) { return std::pair(t->cache.population, t->index.base()); });
	if (biggest.size() > 400) biggest.resize(400);
	auto &towns = json["towns"] = nlohmann::json::array();
	for (const Town *t : biggest) {
		towns.push_back({
			{"id", t->index.base()},
			{"name", GetString(STR_TOWN_NAME, t->index)},
			{"population", t->cache.population},
			{"rank", to_underlying(GetTownRank(t))},
			{"x", Map::MaxX() - TileX(t->xy)},
			{"y", TileY(t->xy)},
		});
	}

	auto &milestones = json["milestones"] = nlohmann::json::array();
	for (size_t i = _milestones.size() - std::min<size_t>(_milestones.size(), 100); i < _milestones.size(); i++) {
		milestones.push_back({{"date", DateText(TimerGameCalendar::ConvertDateToYMD(_milestones[i].date))}, {"text", GetMilestoneText(_milestones[i])}});
	}
	WriteBackofficeFile("report.json", {JsonText(json)});
}

/** Write what is going on now. */
static void WriteStatus()
{
	nlohmann::json json;
	json["version"] = _openttd_revision;
	json["playing"] = _game_mode == GameMode::Normal && !HasModalProgress();
	json["game"] = _game_session_stats.savegame_id;
	json["name"] = _settings_client.network.server_name;
	json["date"] = DateText(TimerGameCalendar::ConvertDateToYMD(TimerGameCalendar::date));
	json["paused"] = _pause_mode.Any();
	json["paused_by_admin"] = _pause_mode.Test(PauseMode::Normal);
	json["tick"] = TimerGameTick::counter;
	json["load"] = GetGameLoopLoad();
	json["slowest_part"] = _slowest_part;
	json["max_clients"] = _settings_client.network.max_clients;
	json["map"] = {{"width", Map::SizeX()}, {"height", Map::SizeY()}};
	json["options"] = {
		{"events", _gameplay_options.events},
		{"track_wear", _gameplay_options.track_wear},
		{"alerts", _gameplay_options.alerts},
		{"town_stops", _gameplay_options.town_stops},
		{"town_growth", _gameplay_options.town_growth},
		{"rival_road_vehicles", _gameplay_options.rival_road_vehicles},
		{"road_joining", to_underlying(_gameplay_options.road_joining)},
		{"year_length", _settings_game.economy.minutes_per_calendar_year},
		{"max_companies", _settings_client.network.max_companies},
		{"max_clients", _settings_client.network.max_clients},
	};
	auto &clients = json["clients"] = nlohmann::json::array();
	for (NetworkClientSocket *cs : NetworkClientSocket::Iterate()) {
		const NetworkClientInfo *ci = cs->GetInfo();
		if (ci == nullptr) continue;
		clients.push_back({
			{"id", to_underlying(ci->client_id)},
			{"name", ci->client_name},
			{"address", cs->GetClientIP()},
			{"company", Company::IsValidID(ci->client_playas) ? GetString(STR_COMPANY_NAME, ci->client_playas) : std::string{}},
		});
	}
	WriteBackofficeFile("status.json", {JsonText(json)});
}

/** Names of the options in the files. */
static constexpr std::pair<std::string_view, GameplayOption> OPTION_NAMES[] = {
	{"events", GameplayOption::Events},
	{"track_wear", GameplayOption::TrackWear},
	{"alerts", GameplayOption::Alerts},
	{"town_stops", GameplayOption::TownStops},
	{"town_growth", GameplayOption::TownGrowth},
	{"rival_road_vehicles", GameplayOption::RivalRoadVehicles},
	{"road_joining", GameplayOption::RoadJoining},
	{"year_length", GameplayOption::YearLength},
};
static_assert(std::size(OPTION_NAMES) == to_underlying(GameplayOption::End));

/**
 * Is this a name for a savegame, without anything that leads out of the folder or ends the console command?
 * @param name The name, without its extension.
 * @return True when it can be used.
 */
static bool IsSafeSaveName(std::string_view name)
{
	if (name.empty() || name.size() > 80 || name[0] == '.' || name[0] == ' ') return false;
	return std::ranges::all_of(name, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == ' ' || c == '-' || c == '_' || c == '.'; });
}

/**
 * Do what the backoffice asks for.
 * @param order The order.
 * @return Empty when it was done, or what is wrong.
 */
static std::string DoBackofficeOrder(const nlohmann::json &order)
{
	auto text = [&order](const char *key) -> std::string {
		auto it = order.find(key);
		return it != order.end() && it->is_string() ? it->get<std::string>() : std::string{};
	};
	auto number = [&order](const char *key) -> std::optional<uint32_t> {
		auto it = order.find(key);
		if (it == order.end() || !it->is_number_unsigned() || it->get<uint64_t>() > UINT32_MAX) return std::nullopt;
		return static_cast<uint32_t>(it->get<uint64_t>());
	};
	const std::string action = text("action");
	if (_game_mode != GameMode::Normal || HasModalProgress()) return "busy";

	if (action == "option") {
		const std::string name = text("name");
		const auto value = number("value");
		if (name == "max_companies" || name == "max_clients") {
			const bool companies = name == "max_companies";
			if (!value.has_value() || !IsInsideMM(*value, companies ? 1 : 2, (companies ? MAX_COMPANIES : MAX_CLIENTS) + 1)) return "wrong option";
			IConsoleSetSetting(fmt::format("network.{}", name), static_cast<int>(*value));
			return {};
		}
		const auto it = std::ranges::find(OPTION_NAMES, name, &std::pair<std::string_view, GameplayOption>::first);
		if (it == std::end(OPTION_NAMES) || !value.has_value() || *value > UINT16_MAX) return "wrong option";
		return Command<Commands::SetGameplayOptions>::Post(it->second, static_cast<uint16_t>(*value)) ? "" : "refused";
	}
	if (action == "pause" || action == "unpause") {
		IConsoleCmdExec(action);
		return {};
	}
	if (action == "say") {
		const std::string message = text("text");
		if (message.empty() || message.size() > 400) return "wrong message";
		NetworkServerSendChat(NetworkAction::ChatBroadcast, NetworkChatDestinationType::Broadcast, 0, StrMakeValid(message), ClientID::Server);
		return {};
	}
	if (action == "kick" || action == "ban") {
		const auto id = number("client");
		if (!id.has_value() || static_cast<ClientID>(*id) == ClientID::Server || NetworkClientInfo::GetByClientID(static_cast<ClientID>(*id)) == nullptr) return "no such player";
		NetworkServerKickOrBanIP(static_cast<ClientID>(*id), action == "ban", StrMakeValid(text("text").substr(0, 200)));
		return {};
	}
	if (action == "save" || action == "load") {
		const std::string name = text("name");
		if (!IsSafeSaveName(name)) return "wrong name";
		if (action == "load" && !FioCheckFileExists(name + ".sav", Subdirectory::Save)) return "no such savegame";
		IConsoleCmdExec(fmt::format("{} \"{}{}\"", action, name, action == "load" ? ".sav" : ""));
		if (action == "save" && !FioCheckFileExists(name + ".sav", Subdirectory::Save)) return "not saved";
		return {};
	}
	if (action == "newgame") {
		IConsoleCmdExec("newgame");
		return {};
	}
	if (action == "picture") {
		_want_map = true;
		_want_report = true;
		return {};
	}
	return "unknown order";
}

/**
 * Look for orders of the backoffice and do them, oldest first.
 * @return True when there was any.
 */
static bool ReadOrders()
{
	std::vector<std::filesystem::path> files;
	std::error_code error_code;
	for (const auto &entry : std::filesystem::directory_iterator(OTTD2FS(_backoffice_dir + "commands"), error_code)) {
		if (entry.path().extension() == ".json") files.push_back(entry.path());
	}
	std::ranges::sort(files);
	for (const auto &path : files) {
		const std::string name = FS2OTTD(path.filename().native());
		size_t len = 0;
		std::unique_ptr<char[]> data = ReadFileToMem(_backoffice_dir + "commands" PATHSEP + name, len, 1 << 16);
		/* Remove it first: an order that ends the game must not come back with the next one. */
		if (!std::filesystem::remove(path, error_code) || data == nullptr) continue;
		const nlohmann::json order = nlohmann::json::parse(std::string_view(data.get(), len), nullptr, false);
		const std::string error = order.is_object() ? DoBackofficeOrder(order) : "not JSON";
		WriteBackofficeFile("replies" PATHSEP + name, {JsonText({{"ok", error.empty()}, {"error", error}})});
	}
	return !files.empty();
}

/** Do a part of the work of the month: the picture of the map and the report. */
static void DoMonthlyWork()
{
	if (_backoffice_dir.empty() || (!_map_picture.has_value() && !_want_map && !_want_report)) return;
	const auto start = std::chrono::steady_clock::now();
	if (_map_picture.has_value()) {
		ContinueMapPicture();
	} else if (_want_map) {
		_want_map = false;
		StartMapPicture();
	} else {
		_want_report = false;
		WriteReport();
	}
	_slowest_part = std::max(_slowest_part, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
}

/** Four times every second, also when the game is paused: the orders; and every two seconds what is going on. */
static const IntervalTimer<TimerWindow> _backoffice_interval = {std::chrono::milliseconds(250), [](auto) {
	static uint8_t rounds = 0;
	_backoffice_dir.clear();
	if (!_network_server) return;
	const std::string dir = _personal_dir + "backoffice" PATHSEP;
	std::error_code error_code;
	if (!std::filesystem::is_directory(OTTD2FS(dir + "commands"), error_code)) return;
	_backoffice_dir = dir;

	if (ReadOrders()) rounds = 0;
	if (_game_mode == GameMode::Normal && _reported_game != _game_session_stats.savegame_id) {
		_reported_game = _game_session_stats.savegame_id;
		_want_map = true;
		_want_report = true;
	}
	/* There are no ticks while the game is paused, and nobody to be held up either. */
	if (_game_mode == GameMode::Normal && !HasModalProgress() && _pause_mode.Any()) {
		for (int i = 0; i < 16; i++) DoMonthlyWork();
	}
	if (rounds == 0) WriteStatus();
	rounds = (rounds + 1) % 8;
}};

/** Every tick: the work of the month, that is spread so nobody notices it. */
static const IntervalTimer<TimerGameTick> _backoffice_tick = {TimerGameTick::TPeriod(TimerGameTick::Priority::None, 1), [](auto) {
	DoMonthlyWork();
}};

static const IntervalTimer<TimerGameCalendar> _backoffice_calendar_month = {{TimerGameCalendar::Trigger::Month, TimerGameCalendar::Priority::None}, [](auto) {
	_want_map = true;
}};

static const IntervalTimer<TimerGameEconomy> _backoffice_economy_month = {{TimerGameEconomy::Trigger::Month, TimerGameEconomy::Priority::None}, [](auto) {
	_want_report = true;
}};
