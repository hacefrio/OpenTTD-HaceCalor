/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file signal_rules_gui.cpp Window with the rules of a signal. */

#include "stdafx.h"
#include "cargotype.h"
#include "command_func.h"
#include "company_func.h"
#include "core/string_consumer.hpp"
#include "dropdown_func.h"
#include "dropdown_type.h"
#include "error.h"
#include "gfx_func.h"
#include "group.h"
#include "querystring_gui.h"
#include "signal_rules.h"
#include "station_base.h"
#include "strings_func.h"
#include "textbuf_gui.h"
#include "tile_map.h"
#include "viewport_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/signal_rules_widget.h"

#include "table/strings.h"

#include "safeguards.h"

static std::vector<SignalRule> _copied_signal_rules; ///< The rules copied from a signal.

/** Window with the rules of a signal. */
struct SignalRulesWindow : Window {
	TileIndex tile{}; ///< Where the signal is.
	Track track = Track::X; ///< Its track.
	SignalRule draft{}; ///< The rule that would be added.
	bool has_value = true; ///< The new rule has all it needs.
	int selected = -1; ///< The chosen rule.
	int line_height = 0; ///< Height of a line of the list.

	SignalRulesWindow(WindowDesc &desc, TileIndex tile, Track track) : Window(desc), tile(tile), track(track)
	{
		this->InitNested(0);
		this->owner = GetTileOwner(tile);
		this->UpdateButtons();
	}

	std::vector<SignalRule> Rules() const
	{
		const std::vector<SignalRule> *rules = GetSignalRules(this->tile, this->track);
		return rules == nullptr ? std::vector<SignalRule>{} : *rules;
	}

	static bool NeedsValue(SignalRuleCondition condition)
	{
		return condition == SignalRuleCondition::Cargo || condition == SignalRuleCondition::NextStation || condition == SignalRuleCondition::Group ||
				condition == SignalRuleCondition::Length || condition == SignalRuleCondition::MaxSpeed;
	}

	static std::string ValueName(const SignalRule &rule)
	{
		switch (rule.condition) {
			case SignalRuleCondition::Cargo: return rule.value < NUM_CARGO && CargoSpec::Get(rule.value)->IsValid() ? GetString(CargoSpec::Get(rule.value)->name) : GetString(STR_SIGNAL_RULES_GONE);
			case SignalRuleCondition::NextStation: return Station::IsValidID(rule.value) ? GetString(STR_SIGNAL_RULES_STATION, static_cast<StationID>(rule.value)) : GetString(STR_SIGNAL_RULES_GONE);
			case SignalRuleCondition::Group: return Group::IsValidID(rule.value) ? GetString(STR_SIGNAL_RULES_GROUP, static_cast<GroupID>(rule.value)) : GetString(STR_SIGNAL_RULES_GONE);
			case SignalRuleCondition::Length: return GetString(STR_SIGNAL_RULES_TILES, rule.value);
			case SignalRuleCondition::MaxSpeed: return GetString(STR_SIGNAL_RULES_SPEED, PackVelocity(rule.value, VehicleType::Train));
			default: return {};
		}
	}

	static std::string RuleText(const SignalRule &rule)
	{
		return GetString(STR_SIGNAL_RULES_LINE, STR_SIGNAL_RULES_EFFECT_FORBID + to_underlying(rule.effect), rule.negate ? STR_SIGNAL_RULES_IF_NOT : STR_SIGNAL_RULES_IF,
				STR_SIGNAL_RULES_CONDITION_CARGO + to_underlying(rule.condition), ValueName(rule));
	}

	void UpdateButtons()
	{
		const bool mine = this->owner == _local_company;
		const size_t count = this->Rules().size();
		if (this->selected >= static_cast<int>(count)) this->selected = -1;
		for (WidgetID widget : {WID_SR_EFFECT, WID_SR_NEGATE, WID_SR_CONDITION}) this->SetWidgetDisabledState(widget, !mine);
		this->SetWidgetDisabledState(WID_SR_VALUE, !mine || !NeedsValue(this->draft.condition));
		this->SetWidgetDisabledState(WID_SR_ADD, !mine || !this->has_value || count >= MAX_SIGNAL_RULES);
		this->SetWidgetDisabledState(WID_SR_REMOVE, !mine || this->selected < 0);
		this->SetWidgetDisabledState(WID_SR_COPY, count == 0);
		this->SetWidgetDisabledState(WID_SR_PASTE, !mine || _copied_signal_rules.empty());
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_SR_EFFECT: return GetString(STR_SIGNAL_RULES_EFFECT_FORBID + to_underlying(this->draft.effect));
			case WID_SR_NEGATE: return GetString(this->draft.negate ? STR_SIGNAL_RULES_IF_NOT : STR_SIGNAL_RULES_IF);
			case WID_SR_CONDITION: return GetString(STR_SIGNAL_RULES_CONDITION_CARGO + to_underlying(this->draft.condition));
			case WID_SR_VALUE:
				if (!NeedsValue(this->draft.condition)) return GetString(STR_SIGNAL_RULES_NO_VALUE);
				return this->has_value ? ValueName(this->draft) : GetString(STR_SIGNAL_RULES_CHOOSE);
			default: return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		auto widest = [&](std::initializer_list<StringID> strings, uint extra) {
			for (StringID str : strings) size.width = std::max(size.width, GetStringBoundingBox(str).width + padding.width + extra);
		};
		const uint arrow = ScaleGUITrad(14);
		switch (widget) {
			case WID_SR_LIST:
				this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				size.height = this->line_height * static_cast<int>(MAX_SIGNAL_RULES);
				size.width = std::max<uint>(size.width, ScaleGUITrad(420));
				break;
			case WID_SR_EFFECT: widest({STR_SIGNAL_RULES_EFFECT_FORBID, STR_SIGNAL_RULES_EFFECT_AVOID}, arrow); break;
			case WID_SR_NEGATE: widest({STR_SIGNAL_RULES_IF, STR_SIGNAL_RULES_IF_NOT}, arrow); break;
			case WID_SR_CONDITION:
				for (uint i = 0; i < to_underlying(SignalRuleCondition::End); i++) widest({STR_SIGNAL_RULES_CONDITION_CARGO + i}, arrow);
				break;
			case WID_SR_VALUE: size.width = std::max<uint>(size.width, ScaleGUITrad(130)); break;
			default: break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget != WID_SR_LIST) return;
		const std::vector<SignalRule> rules = this->Rules();
		if (rules.empty()) {
			DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), STR_SIGNAL_RULES_NONE, TextColour::Black);
			return;
		}
		Rect line = r.WithHeight(this->line_height);
		for (int i = 0; i < static_cast<int>(rules.size()); i++) {
			if (i == this->selected) GfxFillRect(line.Shrink(WidgetDimensions::scaled.bevel), PC_DARK_GREY);
			DrawString(line.Shrink(WidgetDimensions::scaled.matrix), RuleText(rules[i]), i == this->selected ? TextColour::White : TextColour::Black);
			line = line.Translate(0, this->line_height);
		}
	}

	void Post(SignalRuleAction action, uint8_t index = 0, const SignalRule &rule = {}) const
	{
		Command<Commands::SetSignalRule>::Post(STR_ERROR_CAN_T_CHANGE_SIGNAL_RULES, this->tile, this->track, action, index, rule.effect, rule.negate, rule.condition, rule.value);
	}

	void ChooseValue()
	{
		DropDownList list;
		switch (this->draft.condition) {
			case SignalRuleCondition::Cargo:
				for (const CargoSpec *cs : _sorted_standard_cargo_specs) list.push_back(MakeDropDownListStringItem(GetString(cs->name), cs->Index()));
				break;

			case SignalRuleCondition::NextStation: {
				std::vector<std::pair<std::string, int>> stations;
				for (const Station *st : Station::Iterate()) {
					if (st->facilities.Test(StationFacility::Train) && (st->owner == _local_company || st->owner == OWNER_NONE || st->owner == OWNER_TOWN)) stations.emplace_back(GetString(STR_SIGNAL_RULES_STATION, st->index), st->index.base());
				}
				std::ranges::sort(stations);
				for (auto &[name, id] : stations) list.push_back(MakeDropDownListStringItem(std::move(name), id));
				break;
			}

			case SignalRuleCondition::Group:
				for (const Group *g : Group::Iterate()) {
					if (g->owner == _local_company && g->vehicle_type == VehicleType::Train) list.push_back(MakeDropDownListStringItem(GetString(STR_SIGNAL_RULES_GROUP, g->index), g->index.base()));
				}
				break;

			case SignalRuleCondition::Length:
				ShowQueryString({}, STR_SIGNAL_RULES_QUERY_LENGTH, 4, this, CS_NUMERAL, {});
				return;

			case SignalRuleCondition::MaxSpeed:
				ShowQueryString({}, STR_SIGNAL_RULES_QUERY_SPEED, 6, this, CS_NUMERAL, {});
				return;

			default: return;
		}
		if (list.empty()) {
			ShowErrorMessage(GetEncodedString(STR_SIGNAL_RULES_NOTHING_TO_CHOOSE), {}, WarningLevel::Info);
			return;
		}
		ShowDropDownList(this, std::move(list), this->has_value ? static_cast<int>(this->draft.value) : -1, WID_SR_VALUE);
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value()) return;
		const auto value = ParseInteger<uint>(*str);
		if (!value.has_value() || *value == 0) return;
		this->draft.value = this->draft.condition == SignalRuleCondition::MaxSpeed ? ConvertDisplaySpeedToKmhishSpeed(*value, VehicleType::Train) : *value;
		this->draft.value = std::clamp<uint32_t>(this->draft.value, 1, UINT16_MAX);
		this->has_value = true;
		this->UpdateButtons();
		this->SetDirty();
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		switch (widget) {
			case WID_SR_EFFECT: this->draft.effect = static_cast<SignalRuleEffect>(index); break;
			case WID_SR_NEGATE: this->draft.negate = index != 0; break;
			case WID_SR_CONDITION:
				this->draft.condition = static_cast<SignalRuleCondition>(index);
				this->draft.value = 0;
				this->has_value = !NeedsValue(this->draft.condition);
				break;
			case WID_SR_VALUE:
				this->draft.value = index;
				this->has_value = true;
				break;
			default: return;
		}
		this->UpdateButtons();
		this->SetDirty();
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		auto choose = [&](StringID first, uint count, int current) {
			DropDownList list;
			for (uint i = 0; i < count; i++) list.push_back(MakeDropDownListStringItem(first + i, static_cast<int>(i)));
			ShowDropDownList(this, std::move(list), current, widget);
		};
		switch (widget) {
			case WID_SR_LIST: {
				const int line = (pt.y - this->GetWidget<NWidgetBase>(WID_SR_LIST)->pos_y) / this->line_height;
				this->selected = line >= 0 && line < static_cast<int>(this->Rules().size()) ? line : -1;
				break;
			}
			case WID_SR_REMOVE: if (this->selected >= 0) this->Post(SignalRuleAction::Remove, static_cast<uint8_t>(this->selected)); break;
			case WID_SR_COPY: _copied_signal_rules = this->Rules(); break;
			case WID_SR_PASTE:
				this->Post(SignalRuleAction::Clear);
				for (const SignalRule &rule : _copied_signal_rules) this->Post(SignalRuleAction::Add, 0, rule);
				break;
			case WID_SR_GOTO: ScrollMainWindowToTile(this->tile); break;
			case WID_SR_EFFECT: choose(STR_SIGNAL_RULES_EFFECT_FORBID, to_underlying(SignalRuleEffect::End), to_underlying(this->draft.effect)); break;
			case WID_SR_NEGATE: choose(STR_SIGNAL_RULES_IF, 2, this->draft.negate ? 1 : 0); break;
			case WID_SR_CONDITION: choose(STR_SIGNAL_RULES_CONDITION_CARGO, to_underlying(SignalRuleCondition::End), to_underlying(this->draft.condition)); break;
			case WID_SR_VALUE: this->ChooseValue(); break;
			case WID_SR_ADD: this->Post(SignalRuleAction::Add, 0, this->draft); break;
			default: return;
		}
		this->UpdateButtons();
		this->SetDirty();
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->UpdateButtons();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_signal_rules_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::DarkGreen),
		NWidget(WWT_CAPTION, Colours::DarkGreen, WID_SR_CAPTION), SetStringTip(STR_SIGNAL_RULES_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::DarkGreen),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::DarkGreen, WID_SR_LIST), SetFill(1, 0), SetToolTip(STR_SIGNAL_RULES_LIST_TOOLTIP), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_REMOVE), SetFill(1, 0), SetStringTip(STR_SIGNAL_RULES_REMOVE, STR_SIGNAL_RULES_REMOVE_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_COPY), SetFill(1, 0), SetStringTip(STR_SIGNAL_RULES_COPY, STR_SIGNAL_RULES_COPY_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_PASTE), SetFill(1, 0), SetStringTip(STR_SIGNAL_RULES_PASTE, STR_SIGNAL_RULES_PASTE_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_GOTO), SetFill(1, 0), SetStringTip(STR_CONCESSIONS_GOTO, STR_SIGNAL_RULES_GOTO_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_DROPDOWN, Colours::DarkGreen, WID_SR_EFFECT), SetToolTip(STR_SIGNAL_RULES_EFFECT_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::DarkGreen, WID_SR_NEGATE), SetToolTip(STR_SIGNAL_RULES_NEGATE_TOOLTIP),
		NWidget(WWT_DROPDOWN, Colours::DarkGreen, WID_SR_CONDITION), SetFill(1, 0), SetToolTip(STR_SIGNAL_RULES_CONDITION_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_VALUE), SetToolTip(STR_SIGNAL_RULES_VALUE_TOOLTIP),
	EndContainer(),
	NWidget(WWT_PUSHTXTBTN, Colours::DarkGreen, WID_SR_ADD), SetFill(1, 0), SetStringTip(STR_SIGNAL_RULES_ADD, STR_SIGNAL_RULES_ADD_TOOLTIP),
};

static WindowDesc _signal_rules_desc(
	WindowPosition::Automatic, "signal_rules", 0, 0,
	WindowClass::SignalRules, WindowClass::None,
	{},
	_nested_signal_rules_widgets
);

/**
 * Show the rules of a signal.
 * @param tile Where the signal is.
 * @param track The track.
 */
void ShowSignalRulesWindow(TileIndex tile, Track track)
{
	CloseWindowById(WindowClass::SignalRules, 0);
	new SignalRulesWindow(_signal_rules_desc, tile, track);
}
