/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_tunnel.hpp Everything to query and build tunnels. */

#ifndef SCRIPT_TUNNEL_HPP
#define SCRIPT_TUNNEL_HPP

#include "script_vehicle.hpp"

/**
 * Class that handles all tunnel related functions.
 * @api ai game
 */
class ScriptTunnel : public ScriptObject {
public:
	/**
	 * All tunnel related errors.
	 *
	 * @see ScriptErrorType
	 */
	enum ErrorMessages {

		/** Base for bridge related errors */
		ERR_TUNNEL_BASE = ScriptError::ERR_CAT_TUNNEL << ScriptError::ERR_CAT_BIT_SIZE,

		/** Can't build tunnels on water */
		ERR_TUNNEL_CANNOT_BUILD_ON_WATER,            // [STR_ERROR_CAN_T_BUILD_ON_WATER]

		/** The start tile must slope either North, South, West or East */
		ERR_TUNNEL_START_SITE_UNSUITABLE,            // [STR_ERROR_SITE_UNSUITABLE_FOR_TUNNEL]

		/** Another tunnel is in the way */
		ERR_TUNNEL_ANOTHER_TUNNEL_IN_THE_WAY,        // [STR_ERROR_ANOTHER_TUNNEL_IN_THE_WAY]

		/** Unable to excavate land at the end to create the tunnel's exit */
		ERR_TUNNEL_END_SITE_UNSUITABLE,              // [STR_ERROR_UNABLE_TO_EXCAVATE_LAND]

		/** Underground there must be earth above the tile */
		ERR_TUNNEL_NO_GROUND_ABOVE,                  // [STR_ERROR_UNDERGROUND_NO_GROUND_ABOVE]

		/** Underground a level of rock must be left between tunnels */
		ERR_TUNNEL_TOO_CLOSE,                        // [STR_ERROR_UNDERGROUND_TOO_CLOSE]

		/** Below water a level of rock must be left */
		ERR_TUNNEL_WATER_ABOVE,                      // [STR_ERROR_UNDERGROUND_WATER_ABOVE]

		/** A ramp comes down on this tile */
		ERR_TUNNEL_RAMP_IN_THE_WAY,                  // [STR_ERROR_LAYER_TUNNEL_DESCENT_IN_THE_WAY]
	};

	/**
	 * Check whether the tile is an entrance to a tunnel.
	 * @param tile The tile to check.
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return True if and only if the tile is the beginning or end of a tunnel.
	 */
	static bool IsTunnelTile(TileIndex tile);

	/**
	 * Get the tile that exits on the other end of a (would be) tunnel starting
	 *  at tile. If there is no 'simple' inclined slope at the start tile,
	 *  this function will return ScriptMap::TILE_INVALID.
	 * @param tile The tile that is an entrance to a tunnel or the tile where you may want to build a tunnel.
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return The TileIndex that is the other end of the (would be) tunnel, or
	 *  ScriptMap::TILE_INVALID if no other end was found (can't build tunnel).
	 * @note Even if this function returns a valid tile, that is no guarantee
	 *  that building a tunnel will succeed. Use BuildTunnel in ScriptTestMode to
	 *  check whether a tunnel can actually be build.
	 */
	static TileIndex GetOtherTunnelEnd(TileIndex tile);

	/**
	 * Internal function to help BuildTunnel in case of road.
	 * @api -all
	 */
	static bool _BuildTunnelRoad1();

	/**
	 * Internal function to help BuildTunnel in case of road.
	 * @api -all
	 */
	static bool _BuildTunnelRoad2();

	/**
	 * Builds a tunnel starting at start. The direction of the tunnel depends
	 *  on the slope of the start tile. Tunnels can be created for either
	 *  rails or roads; use the appropriate ScriptVehicle::VehicleType.
	 * As an extra for road, this functions builds two half-pieces of road on
	 *  each end of the tunnel, making it easier for you to connect it to your
	 *  network.
	 * @param start Where to start the tunnel.
	 * @param vehicle_type The vehicle-type of tunnel to build.
	 * @pre ScriptMap::IsValidTile(start).
	 * @pre (vehicle_type == ScriptVehicle::VT_ROAD && ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType())) ||
	 *      (vehicle_type == ScriptVehicle::VT_RAIL && ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType())).
	 * @game @pre ScriptCompanyMode::IsValid() || vehicle_type == ScriptVehicle::VT_ROAD.
	 * @exception ScriptError::ERR_AREA_NOT_CLEAR
	 * @exception ScriptTunnel::ERR_TUNNEL_CANNOT_BUILD_ON_WATER
	 * @exception ScriptTunnel::ERR_TUNNEL_START_SITE_UNSUITABLE
	 * @exception ScriptTunnel::ERR_TUNNEL_ANOTHER_TUNNEL_IN_THE_WAY
	 * @exception ScriptTunnel::ERR_TUNNEL_END_SITE_UNSUITABLE
	 * @return Whether the tunnel has been/can be build or not.
	 * @note The slope of a tile can be determined by ScriptTile::GetSlope(TileIndex).
	 * @note No matter if the road pieces were build or not, if building the
	 *  tunnel succeeded, this function returns true.
	 * @game @note Building a tunnel as deity (ScriptCompanyMode::IsDeity()) results in a tunnel owned by towns.
	 */
	static bool BuildTunnel(ScriptVehicle::VehicleType vehicle_type, TileIndex start);

	/**
	 * Remove the tunnel whose entrance is located at tile.
	 * @param tile The tile that is an entrance to a tunnel.
	 * @pre ScriptMap::IsValidTile(tile) && IsTunnelTile(tile).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @exception ScriptError::ERR_OWNED_BY_ANOTHER_COMPANY
	 * @return Whether the tunnel has been/can be removed or not.
	 */
	static bool RemoveTunnel(TileIndex tile);

	/**
	 * Check whether a tile is underground. Underground tiles have their own
	 *  tile indices, one map of them per height level below the terrain;
	 *  use GetUndergroundTile to get them.
	 * @param tile The tile to check.
	 * @return True if and only if the tile is valid and underground.
	 */
	static bool IsUndergroundTile(TileIndex tile);

	/**
	 * Get the highest height level that can be dug underground.
	 * @return The height level.
	 */
	static SQInteger GetHighestUndergroundLevel();

	/**
	 * Get the lowest height level that can be dug underground; it is below sea level.
	 * @return The height level.
	 */
	static SQInteger GetLowestUndergroundLevel();

	/**
	 * Get the tile at a height level below (or, inside a hill, at the height of) a tile.
	 * @param tile Any tile; only its position on the map counts.
	 * @param level The height level, between GetLowestUndergroundLevel() and GetHighestUndergroundLevel().
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return The underground tile, or ScriptMap::TILE_INVALID when the level does not exist.
	 * @note Underground can only be built where the terrain is above the level: see CanBuildUnderground.
	 */
	static TileIndex GetUndergroundTile(TileIndex tile, SQInteger level);

	/**
	 * Get the surface tile above (or at) a tile.
	 * @param tile Any tile.
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return The surface tile at the same position.
	 */
	static TileIndex GetSurfaceTile(TileIndex tile);

	/**
	 * Get the height level of a tile: the level of an underground tile, or the
	 *  lowest height of a surface tile.
	 * @param tile The tile.
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return The height level.
	 */
	static SQInteger GetTileLevel(TileIndex tile);

	/**
	 * Check whether something can be built on an underground tile: there must
	 *  be earth above it (and a level of rock below water), the levels right
	 *  above and below must be unused, and no ramp may come down on it.
	 * @param tile The underground tile.
	 * @pre IsUndergroundTile(tile).
	 * @return True if and only if the rock there can be dug out and built on.
	 */
	static bool CanBuildUnderground(TileIndex tile);

	/**
	 * Get the price of digging out one underground tile. It is dearer deeper
	 *  below the surface, and three times as much under water.
	 * @param tile The underground tile.
	 * @pre IsUndergroundTile(tile).
	 * @return The price.
	 */
	static Money GetExcavationCost(TileIndex tile);

	/**
	 * Get what one construction costs in upkeep every month on an underground
	 *  tile: ventilation, and pumping under water. It is dearer deeper below
	 *  the surface.
	 * @param tile The tile.
	 * @pre ScriptMap::IsValidTile(tile).
	 * @return The upkeep per month; 0 on the surface.
	 */
	static Money GetMonthlyMaintenanceCost(TileIndex tile);

	/**
	 * Build a ramp one level down. On the surface, on a sloped tile, this is an
	 *  entrance into the hillside that follows the slope; on flat land or
	 *  underground the ramp follows the single rail or road that leads to the tile.
	 *  The ramp comes out one tile further, one level lower: use GetOtherTunnelEnd.
	 * @param vehicle_type The vehicle-type of the ramp to build: VT_RAIL or VT_ROAD.
	 * @param start The upper end of the ramp.
	 * @pre ScriptMap::IsValidTile(start).
	 * @pre (vehicle_type == ScriptVehicle::VT_ROAD && ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType())) ||
	 *      (vehicle_type == ScriptVehicle::VT_RAIL && ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType())).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return Whether the ramp has been/can be built or not.
	 */
	static bool BuildUndergroundRamp(ScriptVehicle::VehicleType vehicle_type, TileIndex start);

	/**
	 * Build a ramp one level up, from the tile after the end of an underground
	 *  rail or road. It comes out one level higher, on the surface when that is right above.
	 * @param vehicle_type The vehicle-type of the ramp to build: VT_RAIL or VT_ROAD.
	 * @param lower_tile The underground tile where the ramp starts going up.
	 * @pre IsUndergroundTile(lower_tile).
	 * @pre (vehicle_type == ScriptVehicle::VT_ROAD && ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType())) ||
	 *      (vehicle_type == ScriptVehicle::VT_RAIL && ScriptRail::IsRailTypeAvailable(ScriptRail::GetCurrentRailType())).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return Whether the ramp has been/can be built or not.
	 */
	static bool BuildUndergroundRampUp(ScriptVehicle::VehicleType vehicle_type, TileIndex lower_tile);

	/**
	 * Dig out the solid rock of a rectangle on one underground level, leaving a
	 *  cavern ready to build in. Constructions are left alone.
	 * @param tile One corner of the rectangle.
	 * @param other_tile The opposite corner.
	 * @pre IsUndergroundTile(tile) && IsUndergroundTile(other_tile).
	 * @pre GetTileLevel(tile) == GetTileLevel(other_tile).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return Whether any rock has been/can be dug out.
	 */
	static bool DigUnderground(TileIndex tile, TileIndex other_tile);
};

#endif /* SCRIPT_TUNNEL_HPP */
