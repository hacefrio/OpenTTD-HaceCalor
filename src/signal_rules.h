/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file signal_rules.h Rules on signals about which trains may pass. */

#ifndef SIGNAL_RULES_H
#define SIGNAL_RULES_H

#include "command_type.h"
#include "tile_type.h"
#include "track_type.h"
#include <map>
#include <vector>

struct Train;

/** What a rule looks at. */
enum class SignalRuleCondition : uint8_t {
	Cargo, ///< Has wagons for this cargo.
	Freight, ///< Has wagons for something other than passengers and mail.
	Empty, ///< Has nothing on board.
	NextStation, ///< Goes to this station.
	Group, ///< Belongs to this group, or to one inside it.
	Length, ///< Is longer than this many tiles.
	MaxSpeed, ///< Can go faster than this.
	OtherCompany, ///< Belongs to another company than the track.
	End,
};

/** What happens to the trains that the rule is for. */
enum class SignalRuleEffect : uint8_t {
	Forbid, ///< They don't pass.
	Avoid, ///< They pass only when the other way is much longer.
	End,
};

/** What to do with the rules of a signal. */
enum class SignalRuleAction : uint8_t {
	Add, ///< Add one.
	Remove, ///< Remove one.
	Clear, ///< Remove all.
	End,
};

/** A rule of a signal. */
struct SignalRule {
	SignalRuleEffect effect = SignalRuleEffect::Forbid; ///< What it does.
	bool negate = false; ///< It is for the trains that do NOT meet the condition.
	SignalRuleCondition condition = SignalRuleCondition::Freight; ///< Which trains.
	uint32_t value = 0; ///< Cargo, station, group, tiles or speed.

	bool operator==(const SignalRule &) const = default;
};

static constexpr size_t MAX_SIGNAL_RULES = 8; ///< The most rules on one signal.
static constexpr int SIGNAL_RULE_FORBIDDEN = -1; ///< The train may not pass.
static constexpr int SIGNAL_RULE_AVOID_TILES = 100; ///< How much longer the way seems when it is to be avoided.

using SignalRuleMap = std::map<std::pair<TileIndex, uint8_t>, std::vector<SignalRule>>; ///< By tile and track.
extern SignalRuleMap _signal_rules;

const std::vector<SignalRule> *GetSignalRules(TileIndex tile, Track track);
bool HasSignalRulesFor(TileIndex tile, Trackdir trackdir);
int GetSignalRulePenalty(const Train *v, TileIndex tile, Trackdir trackdir);
void RemoveSignalRules(TileIndex tile, Track track);
void ShowSignalRulesWindow(TileIndex tile, Track track);

CommandCost CmdSetSignalRule(DoCommandFlags flags, TileIndex tile, Track track, SignalRuleAction action, uint8_t index, SignalRuleEffect effect, bool negate, SignalRuleCondition condition, uint32_t value);

DEF_CMD_TRAIT(Commands::SetSignalRule, CmdSetSignalRule, {}, CommandType::RouteManagement)

#endif /* SIGNAL_RULES_H */
