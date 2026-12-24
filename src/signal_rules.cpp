/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file signal_rules.cpp Rules on signals about which trains may pass. */

#include "stdafx.h"
#include "cargotype.h"
#include "command_func.h"
#include "company_func.h"
#include "core/math_func.hpp"
#include "group.h"
#include "pathfinder/yapf/yapf_cache.h"
#include "rail_map.h"
#include "signal_rules.h"
#include "station_base.h"
#include "train.h"
#include "viewport_func.h"
#include "window_func.h"

#include "table/strings.h"

#include "safeguards.h"

SignalRuleMap _signal_rules; ///< The rules of all signals that have some.

/**
 * Get the rules of a signal.
 * @param tile Where it is.
 * @param track The track.
 * @return The rules, or nullptr when it has none.
 */
const std::vector<SignalRule> *GetSignalRules(TileIndex tile, Track track)
{
	const auto it = _signal_rules.find({tile, to_underlying(track)});
	return it == _signal_rules.end() ? nullptr : &it->second;
}

/**
 * Is there a signal with rules here, for trains in this direction?
 * @param tile The tile.
 * @param trackdir The direction.
 * @return true iff there is.
 */
bool HasSignalRulesFor(TileIndex tile, Trackdir trackdir)
{
	if (_signal_rules.empty() || !IsPlainRailTile(tile) || !HasSignalOnTrackdir(tile, trackdir)) return false;
	return GetSignalRules(tile, TrackdirToTrack(trackdir)) != nullptr;
}

/**
 * Does this train meet the condition of a rule?
 * @param v The train.
 * @param rule The rule.
 * @param tile Where the signal is.
 * @return true iff it does, without looking at whether the rule is the other way round.
 */
static bool MeetsCondition(const Train *v, const SignalRule &rule, TileIndex tile)
{
	auto any_wagon = [v](auto pred) {
		for (const Train *u = v; u != nullptr; u = u->Next()) {
			if (u->cargo_cap > 0 && pred(u)) return true;
		}
		return false;
	};

	switch (rule.condition) {
		case SignalRuleCondition::Cargo: return any_wagon([&](const Train *u) { return u->cargo_type == static_cast<CargoType>(rule.value); });
		case SignalRuleCondition::Freight: return any_wagon([](const Train *u) { return !IsCargoInClass(u->cargo_type, {CargoClass::Passengers, CargoClass::Mail}); });
		case SignalRuleCondition::Empty: return !any_wagon([](const Train *u) { return u->cargo.StoredCount() > 0; });
		case SignalRuleCondition::NextStation: return v->current_order.IsType(OT_GOTO_STATION) && v->current_order.GetDestination() == static_cast<StationID>(rule.value);
		case SignalRuleCondition::Group: return v->group_id == static_cast<GroupID>(rule.value) || (Group::IsValidID(v->group_id) && Group::IsValidID(rule.value) && GroupIsInGroup(v->group_id, static_cast<GroupID>(rule.value)));
		case SignalRuleCondition::Length: return CeilDiv(v->gcache.cached_total_length, TILE_SIZE) > rule.value;
		case SignalRuleCondition::MaxSpeed: return v->vcache.cached_max_speed > rule.value;
		case SignalRuleCondition::OtherCompany: return v->owner != GetTileOwner(tile);
		default: return false;
	}
}

/**
 * What do the rules of a signal say about a train?
 * @param v The train.
 * @param tile Where the signal is.
 * @param trackdir The direction of the train there.
 * @return How many tiles longer the way has to look, or SIGNAL_RULE_FORBIDDEN.
 */
int GetSignalRulePenalty(const Train *v, TileIndex tile, Trackdir trackdir)
{
	if (!HasSignalRulesFor(tile, trackdir)) return 0;
	int penalty = 0;
	for (const SignalRule &rule : *GetSignalRules(tile, TrackdirToTrack(trackdir))) {
		if (MeetsCondition(v, rule, tile) == rule.negate) continue;
		if (rule.effect == SignalRuleEffect::Forbid) return SIGNAL_RULE_FORBIDDEN;
		penalty += SIGNAL_RULE_AVOID_TILES;
	}
	return penalty;
}

/**
 * Forget the rules of a signal that is gone.
 * @param tile Where it was.
 * @param track The track.
 */
void RemoveSignalRules(TileIndex tile, Track track)
{
	if (_signal_rules.erase({tile, to_underlying(track)}) > 0) InvalidateWindowClassesData(WindowClass::SignalRules);
}

/**
 * Change the rules of a signal.
 * @param flags What to do.
 * @param tile Where the signal is.
 * @param track The track.
 * @param action What to do with the rules.
 * @param index Which rule to remove.
 * @param effect What the new rule does.
 * @param negate The new rule is for the trains that do not meet the condition.
 * @param condition Which trains the new rule is for.
 * @param value The cargo, station, group, length or speed.
 * @return The cost, or an error.
 */
CommandCost CmdSetSignalRule(DoCommandFlags flags, TileIndex tile, Track track, SignalRuleAction action, uint8_t index, SignalRuleEffect effect, bool negate, SignalRuleCondition condition, uint32_t value)
{
	if (!IsValidTile(tile) || !IsValidTrack(track) || action >= SignalRuleAction::End) return CMD_ERROR;
	if (!IsPlainRailTile(tile) || !HasTrack(tile, track) || !HasSignalOnTrack(tile, track)) return CommandCost(STR_ERROR_THERE_ARE_NO_SIGNALS);
	CommandCost ret = CheckTileOwnership(tile);
	if (ret.Failed()) return ret;

	const std::vector<SignalRule> *rules = GetSignalRules(tile, track);
	const size_t count = rules == nullptr ? 0 : rules->size();
	switch (action) {
		case SignalRuleAction::Add:
			if (effect >= SignalRuleEffect::End || condition >= SignalRuleCondition::End) return CMD_ERROR;
			if (count >= MAX_SIGNAL_RULES) return CommandCost(STR_ERROR_TOO_MANY_SIGNAL_RULES);
			switch (condition) {
				case SignalRuleCondition::Cargo:
					if (value >= NUM_CARGO || !CargoSpec::Get(value)->IsValid()) return CMD_ERROR;
					break;
				case SignalRuleCondition::NextStation:
					if (!Station::IsValidID(value)) return CMD_ERROR;
					break;
				case SignalRuleCondition::Group: {
					const Group *g = Group::GetIfValid(value);
					if (g == nullptr || g->owner != _current_company || g->vehicle_type != VehicleType::Train) return CMD_ERROR;
					break;
				}
				case SignalRuleCondition::Length:
				case SignalRuleCondition::MaxSpeed:
					if (value == 0 || value > UINT16_MAX) return CMD_ERROR;
					break;
				default:
					if (value != 0) return CMD_ERROR;
					break;
			}
			break;

		case SignalRuleAction::Remove:
			if (index >= count) return CMD_ERROR;
			break;

		default:
			break;
	}

	if (flags.Test(DoCommandFlag::Execute)) {
		std::vector<SignalRule> &list = _signal_rules[{tile, to_underlying(track)}];
		switch (action) {
			case SignalRuleAction::Add: list.push_back({effect, negate, condition, value}); break;
			case SignalRuleAction::Remove: list.erase(list.begin() + index); break;
			default: list.clear(); break;
		}
		if (list.empty()) _signal_rules.erase({tile, to_underlying(track)});

		YapfNotifyTrackLayoutChange(tile, track);
		MarkTileDirtyByTile(tile);
		InvalidateWindowClassesData(WindowClass::SignalRules);
	}
	return CommandCost();
}
