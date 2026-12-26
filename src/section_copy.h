/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file section_copy.h Copy a piece of rail, road, signals, ramps, stations and bridges, and build it again somewhere else or on another level. */

#ifndef SECTION_COPY_H
#define SECTION_COPY_H

#include "tile_type.h"
#include "rail_type.h"
#include "road_type.h"
#include "track_type.h"
#include "signal_type.h"
#include "direction_type.h"
#include "economy_type.h"
#include "station_type.h"
#include "bridge_type.h"
#include "transport_type.h"
#include <string>
#include <vector>

/** What one piece of a copied section is. */
enum class SectionPieceKind : uint8_t {
	Rail, ///< One track of rail.
	Signal, ///< The signals on one track; built after the rail.
	RailDepot, ///< A train depot.
	Road, ///< Road or tram pieces.
	RoadDepot, ///< A road vehicle depot.
	RailRamp, ///< A rail ramp to the next level down, from its upper end.
	RoadRamp, ///< A road or tram ramp to the next level down, from its upper end.
	RailStation, ///< One tile of a rail station.
	RoadStop, ///< One tile of a bus or lorry stop.
	Bridge, ///< A bridge, from one of its ends.
};

/** One piece of a copied section, relative to the north corner of the section. */
struct SectionPiece {
	SectionPieceKind kind = SectionPieceKind::Rail; ///< What it is.
	uint16_t dx = 0; ///< Tiles from the north corner along X.
	uint16_t dy = 0; ///< Tiles from the north corner along Y.
	RailType railtype = INVALID_RAILTYPE; ///< Rail type of rail, depots and rail ramps.
	RoadType roadtype = INVALID_ROADTYPE; ///< Road or tram type of roads, depots and road ramps.
	Track track = Track::Invalid; ///< Track of rail and signals.
	RoadBits road_bits{}; ///< Road pieces.
	DisallowedRoadDirections one_way{}; ///< Directions of a road to close, or to open again when closed; not copied.
	DiagDirection direction = DiagDirection::Invalid; ///< Direction of depots and ramps.
	SignalType signal_type{}; ///< Type of the signals.
	SignalVariant signal_variant{}; ///< Electric or semaphore.
	uint8_t signals = 0; ///< Which signals of the track: the bits of GetPresentSignals.
	RoadStopType stop_type = RoadStopType::Bus; ///< Bus or lorry stop.
	bool drive_through = false; ///< Drive-through stop; its direction then only gives the axis.
	BridgeType bridge_type = 0; ///< Type of a bridge.
	uint16_t length = 0; ///< Tiles from this end of a bridge to the other end.
	TransportType transport = TransportType::Rail; ///< What a bridge carries.
};

/** A copied section: a rectangle of one level. */
struct SectionClipboard {
	uint16_t width = 0; ///< Size along X.
	uint16_t height = 0; ///< Size along Y.
	std::vector<SectionPiece> pieces; ///< The pieces, in the order to build them.

	bool Empty() const { return this->pieces.empty(); }
};

/** What pasting a section would do. */
struct SectionPasteResult {
	uint built = 0; ///< Pieces that were (or would be) built.
	uint failed = 0; ///< Pieces that could not be built.
	Money cost = 0; ///< Cost of the pieces that can be built.
};

using PlacedPiece = std::pair<SectionPiece, TileIndex>; ///< A piece and the tile it goes on.

extern SectionClipboard _section_clipboard;

SectionClipboard CopySection(TileIndex corner1, TileIndex corner2);
void RotateSection(SectionClipboard &clip);
void MirrorSection(SectionClipboard &clip);
bool SaveSectionTemplate(const SectionClipboard &clip, const std::string &name);
bool LoadSectionTemplate(const std::string &name, SectionClipboard &clip);
std::vector<std::string> ListSectionTemplates();
std::string GetSectionTemplateDir();
std::vector<PlacedPiece> PlaceSection(const SectionClipboard &clip, TileIndex north, uint *outside = nullptr);
SectionPasteResult EstimatePieces(const std::vector<PlacedPiece> &pieces, std::vector<bool> *buildable = nullptr);
SectionPasteResult BuildPieces(const std::vector<PlacedPiece> &pieces, bool at_once = false);
void BuildPiecesPatiently(const std::vector<PlacedPiece> &pieces);
SectionPasteResult EstimatePasteSection(const SectionClipboard &clip, TileIndex north);
SectionPasteResult PasteSection(const SectionClipboard &clip, TileIndex north, bool at_once = false);

#endif /* SECTION_COPY_H */
