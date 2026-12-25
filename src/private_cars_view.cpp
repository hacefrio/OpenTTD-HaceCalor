/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file private_cars_view.cpp Pictures of private cars on the roads that are being looked at.
 * They are not part of the game: nothing in the game depends on them, so they may differ between players.
 */

#include "stdafx.h"
#include "private_cars.h"
#include "bridge_map.h"
#include "core/random_func.hpp"
#include "elevated.h"
#include "landscape.h"
#include "map_func.h"
#include "road_map.h"
#include "road_toll.h"
#include "settings_type.h"
#include "sprite.h"
#include "station_map.h"
#include "tile_cmd.h"
#include "tunnel_map.h"
#include "tunnelbridge.h"
#include "tunnelbridge_map.h"
#include "vehicle_base.h"
#include "vehicle_func.h"
#include "viewport_func.h"
#include "viewport_type.h"
#include "window_func.h"
#include "window_gui.h"
#include "openttd.h"
#include "timer/timer.h"
#include "timer/timer_window.h"

#include "table/sprites.h"

#include "safeguards.h"

static constexpr uint VIEW_CARS_MAX[] = {0, 80, 200}; ///< Most cars drawn, for each value of the setting.
static constexpr uint VIEW_CARS_DENSITY[] = {1, 1200, 500}; ///< So many cars a month make one drawn car on a tile.
static constexpr int VIEW_CARS_MARGIN = 3 * TILE_SIZE; ///< How far out of sight cars still drive, in units of the world.
static constexpr float CAR_GAP = 7.0F; ///< Distance between two cars in a queue.
static constexpr uint CAR_PATIENCE = 900; ///< Ticks a car waits before it is given up.

/** A car on the screen. */
struct ViewCar {
	TileIndex tile; ///< The road tile it is on.
	DiagDirection in; ///< Direction it came in with.
	DiagDirection out; ///< Direction it leaves with.
	float pos = 0; ///< How far it is on the tile, or on the bridge.
	float length = TILE_SIZE; ///< How long its way over the tile is.
	bool span = false; ///< It is on a bridge or in a tunnel.
	bool hidden = false; ///< It is in a tunnel.
	bool blocked = false; ///< Something is in its way.
	uint waited = 0; ///< Ticks without moving.
	uint8_t van = 0; ///< Kind of car.
	Colours colour = Colours::Blue; ///< Its colour.
	Direction dir = Direction::N; ///< Where it looks to.
	float x = 0; ///< Place in the shown world.
	float y = 0; ///< Place in the shown world.
	int z = 0; ///< Place in the shown world.
	Rect drawn{}; ///< Part of the view it covers.
};

/** A tile in or near the view with private traffic. */
struct CarPlace {
	TileIndex tile; ///< The tile.
	uint total; ///< Cars of this tile and all the ones before it.
	bool visible; ///< On the screen, and not only close to it.
};

static std::vector<ViewCar> _view_cars; ///< The cars.
static std::vector<CarPlace> _car_places; ///< Where cars may appear.
static uint _view_car_steps = 0; ///< Ticks of the game since the cars moved.
static uint _view_car_clock = 0; ///< Counts moves, to spread work.
static uint _view_car_target = 0; ///< How many cars there should be.
static bool _view_car_fill = true; ///< The view is new: fill it at once.
static Rect _view_car_area{}; ///< The view the places are of.
static uint _view_car_layer = 0; ///< The layer the places are of.

/** A tick of the game has passed: cars only drive while the game runs. */
void CountViewCarTick()
{
	_view_car_steps++;
}

/** Forget all cars, because another map comes. */
void ResetViewCars()
{
	_view_cars.clear();
	_car_places.clear();
	_view_car_target = 0;
	_view_car_steps = 0;
	_view_car_fill = true;
}

/** How many cars are drawn now, for tests. */
uint GetViewCarCount()
{
	return static_cast<uint>(_view_cars.size());
}

/** The private cars a month on a tile. */
static uint32_t GetPrivateCarsOn(TileIndex tile)
{
	auto it = _road_traffic.find(tile);
	return it == _road_traffic.end() ? 0 : std::max(it->second.cars_last_month, it->second.cars_this_month);
}

/** Is a tile part of what the main view shows? */
static bool IsShownTile(TileIndex tile)
{
	const uint layer = GetTileLayer(tile);
	if (layer == _view_layer) return true;
	return _view_layer == MAP_LAYER_SURFACE && IsElevatedTileUsed(tile) && IsAirTile(tile);
}

/** Can a car be drawn on a road tile? */
static bool IsViewCarTile(TileIndex tile)
{
	if (!GetAnyRoadBits(tile, RoadTramType::Road).Any()) return false;
	if (IsTileType(tile, TileType::Station)) return IsDriveThroughStopTile(tile);
	if (IsRoadDepotTile(tile)) return false;
	return !IsNormalRoadTile(tile) || !HasRoadWorks(tile);
}

/** The middle of the lane for a direction: the coordinate across the road. */
static float GetLane(DiagDirection d)
{
	const bool right = _settings_game.vehicle.road_side == RoadVehicleDrivingSide::Right;
	const bool low = (d == DiagDirection::NE || d == DiagDirection::SE) != right;
	return low ? 5.5F : 10.5F;
}

/** Step along an axis for a direction: negative to the NE and NW. */
static float GetSign(DiagDirection d)
{
	return (d == DiagDirection::NE || d == DiagDirection::NW) ? -1.0F : 1.0F;
}

/** Work out how far a car has to drive over its tile. */
static void SetCarLength(ViewCar &car)
{
	car.length = TILE_SIZE;
	if (car.span) {
		car.length = static_cast<float>((GetTunnelBridgeLength(car.tile, GetOtherTunnelBridgeEnd(car.tile)) + 2) * TILE_SIZE);
	} else if (car.in != car.out) {
		const float first = GetSign(car.in) > 0 ? GetLane(car.out) : TILE_SIZE - GetLane(car.out);
		const float second = GetSign(car.out) > 0 ? TILE_SIZE - GetLane(car.in) : GetLane(car.in);
		car.length = first + second;
	}
}

/** Work out where a car is in the shown world, and where it looks to. */
static void PlaceCar(ViewCar &car)
{
	float along = car.pos;
	float fx, fy;
	auto straight = [&](DiagDirection d, float from, float lane) {
		if (DiagDirToAxis(d) == Axis::X) {
			fx = from;
			fy = lane;
		} else {
			fx = lane;
			fy = from;
		}
	};
	car.dir = DiagDirToDir(car.in);
	if (car.in == car.out) {
		straight(car.in, GetSign(car.in) > 0 ? along : TILE_SIZE - along, GetLane(car.in));
	} else {
		const float first = GetSign(car.in) > 0 ? GetLane(car.out) : TILE_SIZE - GetLane(car.out);
		/* Cut the corner a bit. */
		static constexpr float CUT = 2.0F;
		if (along < first) {
			straight(car.in, GetSign(car.in) > 0 ? along : TILE_SIZE - along, GetLane(car.in));
		} else {
			straight(car.out, GetLane(car.in) + GetSign(car.out) * (along - first), GetLane(car.out));
			car.dir = DiagDirToDir(car.out);
		}
		if (std::abs(along - first) < CUT) {
			const float rest = (CUT - std::abs(along - first)) / 2;
			const DiagDirection to = along < first ? car.out : ReverseDiagDir(car.in);
			(DiagDirToAxis(to) == Axis::X ? fx : fy) += GetSign(to) * rest;
			/* In between two directions that are two steps apart. */
			const int a = to_underlying(DiagDirToDir(car.in)), b = to_underlying(DiagDirToDir(car.out));
			car.dir = static_cast<Direction>(((b - a + 8) % 8 == 2 ? a + 1 : a + 7) % 8);
		}
	}

	/* The height: of the tile below it, or of the bridge. */
	TileIndex below = car.tile;
	bool on_tile = true;
	car.hidden = false;
	if (car.span) {
		if (along >= car.length - TILE_SIZE) {
			below = GetOtherTunnelBridgeEnd(car.tile);
		} else if (along >= TILE_SIZE) {
			on_tile = false;
		}
		if (IsTunnel(car.tile)) car.hidden = along > TILE_SIZE / 2 && along < car.length - TILE_SIZE / 2;
	}
	const uint tile_y = _view_layer == MAP_LAYER_SURFACE ? TileLayerY(car.tile) : TileY(car.tile);
	car.x = TileX(car.tile) * TILE_SIZE + fx;
	car.y = tile_y * TILE_SIZE + fy;
	if (!on_tile) {
		car.z = IsBridge(car.tile) ? GetBridgePixelHeight(car.tile) : 0;
	} else {
		const uint in_x = Clamp(static_cast<int>(car.x) - static_cast<int>(TileX(below) * TILE_SIZE), 0, TILE_SIZE - 1);
		const uint below_y = _view_layer == MAP_LAYER_SURFACE ? TileLayerY(below) : TileY(below);
		const uint in_y = Clamp(static_cast<int>(car.y) - static_cast<int>(below_y * TILE_SIZE), 0, TILE_SIZE - 1);
		car.z = _tile_type_procs[GetTileType(below)]->get_slope_pixel_z_proc(below, TileX(below) * TILE_SIZE + in_x, TileY(below) * TILE_SIZE + in_y, true);
	}
	if (const uint layer = GetTileLayer(on_tile ? below : car.tile); layer != _view_layer) car.z += GetLayerLevel(layer) * static_cast<int>(TILE_HEIGHT);
}

/** The part of the view a car covers. */
static Rect GetCarRect(const ViewCar &car)
{
	const Point pt = RemapCoords(static_cast<int>(car.x), static_cast<int>(car.y), car.z);
	return {pt.x - 13 * static_cast<int>(ZOOM_BASE), pt.y - 12 * static_cast<int>(ZOOM_BASE), pt.x + 13 * static_cast<int>(ZOOM_BASE), pt.y + 8 * static_cast<int>(ZOOM_BASE)};
}

/** Draw the place of a car again. */
static void MarkCarDirty(const Rect &r)
{
	MarkAllViewportsDirty(r.left, r.top, r.right, r.bottom);
}

/**
 * Choose where a car leaves the tile it is on: mostly the way most cars take.
 * @param car The car, with its tile and its direction in.
 * @return False if there is no way.
 */
static bool ChooseWay(ViewCar &car)
{
	car.span = false;
	if (IsTileType(car.tile, TileType::TunnelBridge)) {
		/* Straight on: through, or out of it. */
		car.out = car.in;
		car.span = car.in == GetTunnelBridgeDirection(car.tile) && !IsLayerTunnelTile(car.tile);
		SetCarLength(car);
		return true;
	}
	std::array<uint32_t, 4> weight{};
	uint32_t total = 0;
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		if (d == ReverseDiagDir(car.in)) continue;
		const TileIndex n = GetCarExit(car.tile, d);
		if (n == INVALID_TILE || !IsViewCarTile(n)) continue;
		weight[to_underlying(d)] = GetPrivateCarsOn(n);
		total += weight[to_underlying(d)];
	}
	if (total == 0) return false;
	uint32_t choice = InteractiveRandomRange(total);
	for (DiagDirection d = DiagDirection::Begin; d < DiagDirection::End; d++) {
		if (choice < weight[to_underlying(d)]) {
			car.out = d;
			break;
		}
		choice -= weight[to_underlying(d)];
	}
	SetCarLength(car);
	return true;
}

/** The tile a car drives onto next, or #INVALID_TILE at the end of its way. */
static TileIndex GetNextCarTile(const ViewCar &car)
{
	if (IsTileType(car.tile, TileType::TunnelBridge)) {
		if (car.in == GetTunnelBridgeDirection(car.tile) && IsLayerTunnelTile(car.tile)) {
			const TileIndex other = GetOtherTunnelBridgeEnd(car.tile);
			return IsShownTile(other) ? other : INVALID_TILE;
		}
		if (car.span) {
			const TileIndex n = GetCarExit(GetOtherTunnelBridgeEnd(car.tile), car.out);
			return n != INVALID_TILE && IsViewCarTile(n) ? n : INVALID_TILE;
		}
	}
	const TileIndex n = GetCarExit(car.tile, car.out);
	return n != INVALID_TILE && IsViewCarTile(n) ? n : INVALID_TILE;
}

/** Is another car or a road vehicle just before a car? */
static bool IsCarBlocked(const ViewCar &car)
{
	if (car.hidden) return false;
	const DiagDirection heading = car.pos * 2 < car.length ? car.in : car.out;
	const bool along_x = DiagDirToAxis(heading) == Axis::X;
	auto ahead = [&](float x, float y, float gap) {
		const float along = (along_x ? x - car.x : y - car.y) * GetSign(heading);
		const float across = along_x ? y - car.y : x - car.x;
		return along > 0.5F && along < gap && std::abs(across) < 2.5F;
	};
	for (const ViewCar &other : _view_cars) {
		if (&other == &car || other.hidden || std::abs(other.z - car.z) > 4) continue;
		if (ahead(other.x, other.y, CAR_GAP) && other.dir != ReverseDir(car.dir)) return true;
	}
	/* The place of a vehicle is in the coordinates of its own layer. */
	const float layer_y = _view_layer == MAP_LAYER_SURFACE ? static_cast<float>(GetTileLayer(car.tile) * Map::SizeY() * TILE_SIZE) : 0.0F;
	auto vehicle_ahead = [&](TileIndex tile) {
		for (const Vehicle *v : VehiclesOnTile(tile)) {
			if (v->type != VehicleType::Road || v->vehstatus.Test(VehState::Hidden) || DirToDiagDir(v->direction) != heading) continue;
			if (ahead(static_cast<float>(v->x_pos), static_cast<float>(v->y_pos) - layer_y, CAR_GAP + 4)) return true;
		}
		return false;
	};
	if (car.span && car.pos > TILE_SIZE) return false;
	if (vehicle_ahead(car.tile)) return true;
	const TileIndex next = car.length - car.pos < CAR_GAP + 4 ? GetNextCarTile(car) : INVALID_TILE;
	return next != INVALID_TILE && vehicle_ahead(next);
}

/** Does the road below a car still allow what it is doing? */
static bool IsCarValid(const ViewCar &car)
{
	if (!Map::IsStored(car.tile) || !IsViewCarTile(car.tile) || !IsShownTile(car.tile)) return false;
	if (!IsTileType(car.tile, TileType::TunnelBridge)) return !car.span;
	return car.in == car.out && DiagDirToAxis(car.in) == DiagDirToAxis(GetTunnelBridgeDirection(car.tile));
}

/**
 * Let a car drive.
 * @param car The car.
 * @param steps Ticks since the last time.
 * @return False when it is gone.
 */
static bool MoveCar(ViewCar &car, uint steps)
{
	if (car.blocked) {
		car.waited += steps;
		return car.waited < CAR_PATIENCE;
	}

	/* 100 km/h is 200 units of speed, that take a car three quarters of a unit of the world each tick. */
	int speed = GetRoadOwner(car.tile, RoadTramType::Road) == OWNER_TOWN ? 100 : 180;
	if (const uint16_t limit = GetRoadTypeInfo(GetRoadTypeRoad(car.tile))->max_speed; limit != 0) speed = std::min<int>(speed, limit);
	car.pos += LimitSpeedForTraffic(car.tile, speed) * static_cast<float>(steps) / 256.0F;
	if (car.pos >= car.length) {
		const TileIndex next = GetNextCarTile(car);
		if (next == INVALID_TILE) return false;
		if (IsLevelCrossingTile(next) && IsCrossingBarred(next)) {
			car.pos = car.length - 0.1F;
			car.waited += steps;
			return car.waited < CAR_PATIENCE;
		}
		const ViewCar old = car;
		car.pos = std::min(car.pos - car.length, 4.0F);
		car.tile = next;
		car.in = old.out;
		/* What does not fit any more, like a changed road, ends the trip. */
		if (!IsShownTile(next) || !ChooseWay(car)) return false;
	}
	car.waited = 0;
	return true;
}

/** Forget all cars. */
static void RemoveViewCars()
{
	for (const ViewCar &car : _view_cars) MarkCarDirty(car.drawn);
	_view_cars.clear();
	_car_places.clear();
	_view_car_target = 0;
	_view_car_fill = true;
}

/** Look where in the main view cars drive. */
static void FindCarPlaces(const Viewport &vp)
{
	_car_places.clear();
	uint total = 0;
	const int margin = 64 * ZOOM_BASE * VIEW_CARS_MARGIN / static_cast<int>(TILE_SIZE);
	auto look = [&](TileIndex tile, int level) {
		const uint32_t cars = GetPrivateCarsOn(tile);
		if (cars == 0 || !IsViewCarTile(tile)) return;
		const uint tile_y = _view_layer == MAP_LAYER_SURFACE ? TileLayerY(tile) : TileY(tile);
		const Point pt = RemapCoords(TileX(tile) * TILE_SIZE + 8, tile_y * TILE_SIZE + 8, GetTilePixelZ(tile) + level * static_cast<int>(TILE_HEIGHT));
		if (pt.x < vp.virtual_left - margin || pt.x > vp.virtual_left + vp.virtual_width + margin) return;
		if (pt.y < vp.virtual_top - margin || pt.y > vp.virtual_top + vp.virtual_height + margin) return;
		const bool visible = pt.x >= vp.virtual_left && pt.x < vp.virtual_left + vp.virtual_width && pt.y >= vp.virtual_top && pt.y < vp.virtual_top + vp.virtual_height;
		total += std::min(cars, ROAD_HEAVY_JAM_TRAFFIC);
		_car_places.push_back({tile, total, visible});
	};

	/* Rows and columns of tiles, as when the view is drawn; hills lift what is further down. */
	const Point upper_left = InverseRemapCoords(vp.virtual_left - margin, vp.virtual_top - margin);
	const Point lower_right = InverseRemapCoords(vp.virtual_left + vp.virtual_width + margin, vp.virtual_top + vp.virtual_height + margin);
	const int size = static_cast<int>(TILE_SIZE);
	const int left = (upper_left.y - upper_left.x) / size - 1, right = (lower_right.y - lower_right.x) / size + 1;
	const int top = (upper_left.x + upper_left.y) / size - 1, bottom = (lower_right.x + lower_right.y) / size + 1 + 2 * _settings_game.construction.map_height_limit * static_cast<int>(TILE_HEIGHT) / size;
	for (int row = top; row <= bottom; row++) {
		for (int column = left + ((row + left) & 1); column <= right; column += 2) {
			const int x = (row - column) / 2, y = (row + column) / 2;
			if (!IsInsideBS(x, 0, Map::SizeX()) || !IsInsideBS(y, ViewLayerTileOffsetY(), Map::SizeY())) continue;
			const TileIndex tile = TileXY(x, y);
			if (Map::IsStored(tile)) look(tile, 0);
			if (_view_layer != MAP_LAYER_SURFACE || !Map::MayHaveLayers(tile)) continue;
			for (uint16_t layer : Map::StoredLayersBelow(tile)) {
				const TileIndex above = TileOnLayer(tile, layer);
				if (IsShownTile(above)) look(above, GetLayerLevel(layer));
			}
		}
	}
	const uint setting = std::min<uint>(_settings_client.gui.private_cars_shown, 2);
	_view_car_target = std::min(total / VIEW_CARS_DENSITY[setting] + (total > 0 ? 1 : 0), VIEW_CARS_MAX[setting]);
}

/** Put a new car on one of the roads in the view, or just outside of it. */
static void AddViewCar()
{
	if (_car_places.empty()) return;
	const uint choice = InteractiveRandomRange(_car_places.back().total);
	const auto it = std::ranges::upper_bound(_car_places, choice, {}, &CarPlace::total);
	if (it == _car_places.end()) return;
	/* Do not let cars appear out of nothing before the eyes of the player too often. */
	if (it->visible && !_view_car_fill && InteractiveRandomRange(8) != 0) return;
	const TileIndex tile = it->tile;
	if (!Map::IsStored(tile) || !IsViewCarTile(tile) || !IsShownTile(tile)) return;

	ViewCar car{tile, DiagDirection::NE, DiagDirection::NE};
	if (IsTileType(tile, TileType::TunnelBridge)) {
		car.in = ReverseDiagDir(GetTunnelBridgeDirection(tile));
	} else {
		car.in = static_cast<DiagDirection>(InteractiveRandomRange(4));
		if (!GetAnyRoadBits(tile, RoadTramType::Road).Any(DiagDirToRoadBits(ReverseDiagDir(car.in)))) return;
		if (IsNormalRoadTile(tile) && GetDisallowedRoadDirections(tile).Any() && GetCarExit(tile, car.in) == INVALID_TILE) return;
	}
	if (!ChooseWay(car)) return;
	car.pos = static_cast<float>(InteractiveRandomRange(8));
	car.van = InteractiveRandomRange(5) == 0 ? 1 : 0;
	/* More of the quiet colours that cars have. */
	static constexpr Colours COLOURS[] = {Colours::Grey, Colours::Grey, Colours::White, Colours::White, Colours::White, Colours::Red, Colours::Red, Colours::DarkBlue, Colours::Blue, Colours::Cream, Colours::DarkGreen, Colours::Yellow, Colours::Orange, Colours::Mauve};
	car.colour = COLOURS[InteractiveRandomRange(static_cast<uint32_t>(std::size(COLOURS)))];
	PlaceCar(car);
	for (const ViewCar &other : _view_cars) {
		if (std::abs(other.x - car.x) < CAR_GAP && std::abs(other.y - car.y) < CAR_GAP) return;
	}
	car.drawn = GetCarRect(car);
	MarkCarDirty(car.drawn);
	_view_cars.push_back(car);
}

/** Let the cars drive, as far as the game went on since the last time. */
static const IntervalTimer<TimerWindow> _view_cars_interval(std::chrono::milliseconds(27), [](auto) {
	const uint steps = std::min(_view_car_steps, 6U);
	_view_car_steps = 0;
	const Window *w = _game_mode == GameMode::Normal && _settings_client.gui.private_cars_shown != 0 ? GetMainWindow() : nullptr;
	if (w == nullptr || w->viewport == nullptr || w->viewport->zoom > ZoomLevel::Out2x) {
		if (!_view_cars.empty() || !_car_places.empty()) RemoveViewCars();
		return;
	}

	const Viewport &vp = *w->viewport;
	const Rect area{vp.virtual_left, vp.virtual_top, vp.virtual_left + vp.virtual_width, vp.virtual_top + vp.virtual_height};
	if (_view_car_layer != _view_layer || area.left > _view_car_area.right || area.right < _view_car_area.left || area.top > _view_car_area.bottom || area.bottom < _view_car_area.top) {
		RemoveViewCars();
		_view_car_layer = _view_layer;
	}
	/* Look again now and then, and when the view has moved a few tiles. */
	static constexpr int MOVED = 96 * ZOOM_BASE;
	if (_view_car_clock++ % 64 == 0 || _view_car_fill || std::abs(area.left - _view_car_area.left) > MOVED || std::abs(area.top - _view_car_area.top) > MOVED) {
		_view_car_area = area;
		FindCarPlaces(vp);
	}
	if (steps == 0 && !_view_car_fill) return;

	const int margin = 64 * ZOOM_BASE * (VIEW_CARS_MARGIN / static_cast<int>(TILE_SIZE) + 1);
	for (size_t i = 0; i < _view_cars.size();) {
		ViewCar &car = _view_cars[i];
		bool keep = IsCarValid(car);
		if (keep && (i + _view_car_clock) % 4 == 0) car.blocked = IsCarBlocked(car);
		keep = keep && MoveCar(car, steps);
		if (keep) {
			const bool was_hidden = car.hidden;
			PlaceCar(car);
			const Rect now = GetCarRect(car);
			if (now.left != car.drawn.left || now.top != car.drawn.top || was_hidden != car.hidden) {
				if (!was_hidden) MarkCarDirty(car.drawn);
				if (!car.hidden) MarkCarDirty(now);
				car.drawn = now;
			}
			keep = now.right > area.left - margin && now.left < area.right + margin && now.bottom > area.top - margin && now.top < area.bottom + margin;
		}
		if (keep) {
			i++;
		} else {
			MarkCarDirty(car.drawn);
			car = _view_cars.back();
			_view_cars.pop_back();
		}
	}

	if (_view_car_fill) {
		for (uint i = 0; i < _view_car_target * 4 && _view_cars.size() < _view_car_target; i++) AddViewCar();
		_view_car_fill = false;
	} else if (_view_cars.size() < _view_car_target) {
		AddViewCar();
	}
});

/**
 * Add the private cars to what is drawn.
 * @param dpi The part of the view being drawn.
 */
void ViewportAddPrivateCars(DrawPixelInfo *dpi)
{
	if (_view_cars.empty() || _view_car_layer != _view_layer) return;
	for (const ViewCar &car : _view_cars) {
		if (car.hidden) continue;
		if (car.drawn.right < dpi->left || car.drawn.left > dpi->left + dpi->width || car.drawn.bottom < dpi->top || car.drawn.top > dpi->top + dpi->height) continue;
		AddSortableSpriteToDraw(SPR_UG_CAR + car.van * 8 + to_underlying(car.dir), GetColourPalette(car.colour), static_cast<int>(car.x), static_cast<int>(car.y), car.z, {{-2, -2, 0}, {4, 4, 4}, {2, 2, 0}});
	}
}
