/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file tunnel_map.h Map accessors for tunnels. */

#ifndef TUNNEL_MAP_H
#define TUNNEL_MAP_H

#include "rail_map.h"
#include "road_map.h"


/**
 * Is this a tunnel (entrance)?
 * @param t the tile that might be a tunnel
 * @pre IsTileType(t, TileType::TunnelBridge)
 * @return true if and only if this tile is a tunnel (entrance)
 */
inline bool IsTunnel(Tile t)
{
	assert(IsTileType(t, TileType::TunnelBridge));
	return !HasBit(t.m5(), 7);
}

/**
 * Is this a tunnel (entrance)?
 * @param t the tile that might be a tunnel
 * @return true if and only if this tile is a tunnel (entrance)
 */
inline bool IsTunnelTile(Tile t)
{
	return IsTileType(t, TileType::TunnelBridge) && IsTunnel(t);
}

/**
 * Is this tunnel a tunnel between map layers (a ramp from the surface to the underground)?
 * Such a tunnel has one end on the surface and the other end on the underground layer,
 * one tile further in the tunnel's direction.
 * @param t the tunnel tile
 * @pre IsTunnelTile(t)
 * @return true iff the tunnel connects two map layers.
 */
inline bool IsLayerTunnel(Tile t)
{
	assert(IsTunnelTile(t));
	return HasBit(t.m5(), 6);
}

/**
 * Is this tile a tunnel entrance of a tunnel between map layers?
 * @param t the tile
 * @return true iff the tile is an end of a tunnel between map layers.
 */
inline bool IsLayerTunnelTile(Tile t)
{
	return IsTunnelTile(t) && IsLayerTunnel(t);
}

/**
 * Is this end of a tunnel between map layers the lower end, on the deeper layer?
 * @param t the tunnel tile
 * @pre IsLayerTunnelTile(t)
 * @return true iff it is the lower end.
 */
inline bool IsLayerTunnelLowerEnd(Tile t)
{
	assert(IsLayerTunnelTile(t));
	return HasBit(t.m5(), 5);
}

/**
 * Mark a tunnel tile as an end of a tunnel between map layers.
 * @param t the tunnel tile
 * @param lower_end Whether this is the end on the deeper layer.
 * @param other_layer The layer of the other end.
 * @pre IsTunnelTile(t)
 */
inline void SetLayerTunnel(Tile t, bool lower_end, uint other_layer)
{
	assert(IsTunnelTile(t));
	SetBit(t.m5(), 6);
	AssignBit(t.m5(), 5, lower_end);
	t.m2() = static_cast<uint16_t>(other_layer);
}

/**
 * Get the layer of the other end of a tunnel between map layers.
 * @param t the tunnel tile
 * @pre IsLayerTunnelTile(t)
 * @return The layer of the other end.
 */
inline uint GetLayerTunnelOtherLayer(Tile t)
{
	assert(IsLayerTunnelTile(t));
	return t.m2();
}

bool IsAirTile(TileIndex tile);

/**
 * Is this the upper end of a ramp that goes down from flat ground (underground, or flat
 * surface land)? Such an entrance is sunk into the floor and vehicles descend into it.
 * @param t the tile
 * @return true iff the tile is a sunk ramp entrance.
 */
inline bool IsSunkLayerTunnelEnd(TileIndex t)
{
	if (!IsLayerTunnelTile(t) || IsLayerTunnelLowerEnd(t)) return false;
	/* Underground entrances are on flat rock; on the surface only those on flat land go down.
	 * Ramps up to elevated constructions are not sunk: their upper end is in the air. */
	if (IsUndergroundTile(t)) return !IsAirTile(t);
	return GetTileSlope(t) == SLOPE_FLAT;
}

int GetSunkLayerTunnelDepth(DiagDirection dir);

TileIndex GetOtherTunnelEnd(TileIndex);
bool IsTunnelInWay(TileIndex, int z);
bool IsTunnelInWayDir(TileIndex tile, int z, DiagDirection dir);

/**
 * Makes a road tunnel entrance
 * @param t the entrance of the tunnel
 * @param o the owner of the entrance
 * @param d the direction facing out of the tunnel
 * @param road_rt The road type used in the tunnel.
 * @param tram_rt The tram type used in the tunnel.
 */
inline void MakeRoadTunnel(Tile t, Owner o, DiagDirection d, RoadType road_rt, RoadType tram_rt)
{
	SetTileType(t, TileType::TunnelBridge);
	SetTileOwner(t, o);
	t.m2() = 0;
	t.m3() = 0;
	t.m4() = 0;
	t.m5() = to_underlying(TransportType::Road) << 2 | to_underlying(d);
	SB(t.m6(), 2, 6, 0);
	t.m7() = 0;
	t.m8() = 0;
	SetRoadOwner(t, RoadTramType::Road, o);
	if (o != OWNER_TOWN) SetRoadOwner(t, RoadTramType::Tram, o);
	SetRoadTypes(t, road_rt, tram_rt);
}

/**
 * Makes a rail tunnel entrance
 * @param t the entrance of the tunnel
 * @param o the owner of the entrance
 * @param d the direction facing out of the tunnel
 * @param r the rail type used in the tunnel
 */
inline void MakeRailTunnel(Tile t, Owner o, DiagDirection d, RailType r)
{
	SetTileType(t, TileType::TunnelBridge);
	SetTileOwner(t, o);
	t.m2() = 0;
	t.m3() = 0;
	t.m4() = 0;
	t.m5() = to_underlying(TransportType::Rail) << 2 | to_underlying(d);
	SB(t.m6(), 2, 6, 0);
	t.m7() = 0;
	t.m8() = 0;
	SetRailType(t, r);
}

#endif /* TUNNEL_MAP_H */
