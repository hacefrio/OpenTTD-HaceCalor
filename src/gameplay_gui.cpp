/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gameplay_gui.cpp The windows of contracts and events, and of the options of the mod. */

#include "stdafx.h"
#include "gameplay.h"
#include "gameplay_cmd.h"
#include "network/network.h"
#include "window_gui.h"
#include "dropdown_func.h"
#include "dropdown_type.h"
#include "window_func.h"
#include "strings_func.h"
#include "company_func.h"
#include "company_base.h"
#include "town.h"
#include "industry.h"
#include "viewport_func.h"
#include "command_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "settings_type.h"
#include "settings_internal.h"
#include "currency_func.h"
#include "querystring_gui.h"
#include "string_func.h"
#include "textbuf_gui.h"
#include "core/string_consumer.hpp"
#include "widgets/gameplay_widget.h"
#include "table/strings.h"

#include "zoom_func.h"

#include "safeguards.h"

/** One row of the list. */
struct ContractRow {
	std::string text; ///< What is shown.
	TextColour colour = TextColour::Black; ///< Its colour.
	uint32_t contract = 0; ///< The contract; 0 for a heading or an event.
	TileIndex tile = INVALID_TILE; ///< Where clicking scrolls to.
	bool offered = false; ///< A contract that can be accepted.
	bool tender = false; ///< A tender that takes bids.
};

/** Contracts offered and accepted, and events going on. */
struct ContractsWindow : Window {
	std::vector<ContractRow> rows{}; ///< The rows of the list.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the list.
	int selected = -1; ///< Selected row.
	uint32_t bidding = 0; ///< The tender the player types a price for.

	ContractsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_CT_SCROLLBAR);
		this->FinishInitNested(number);
		this->Rebuild();
	}

	/** Where a contract is. */
	static TileIndex ContractTile(const Contract &c)
	{
		if (c.kind == ContractKind::IndustrySupply) {
			const Industry *i = Industry::GetIfValid(c.industry);
			return i == nullptr ? INVALID_TILE : i->location.tile;
		}
		const Town *t = Town::GetIfValid(c.town);
		return t == nullptr ? INVALID_TILE : t->xy;
	}

	void Rebuild()
	{
		const uint32_t keep = (this->selected >= 0 && this->selected < static_cast<int>(this->rows.size())) ? this->rows[this->selected].contract : 0;
		this->rows.clear();
		const TimerGameEconomy::Date today = TimerGameEconomy::date;

		this->rows.push_back({GetString(STR_CONTRACTS_HEADING_MINE), TextColour::Gold});
		bool any = false;
		for (const Contract &c : _contracts) {
			if (!Company::IsValidID(c.company) || c.company != _local_company || c.goal == 0) continue;
			const int days = (c.deadline - today).base();
			if (c.IsTender()) {
				this->rows.push_back({GetString(STR_CONTRACTS_ROW_TENDER_MINE, GetContractText(c), c.progress, c.reward - c.reward * TENDER_ADVANCE / 100, std::max(0, days)),
						TextColour::Black, c.id, ContractTile(c)});
				any = true;
				continue;
			}
			this->rows.push_back({GetString(STR_CONTRACTS_ROW_MINE, GetContractText(c), c.progress, c.goal, c.reward, std::max(0, days)),
					TextColour::Black, c.id, ContractTile(c)});
			any = true;
		}
		if (!any) this->rows.push_back({GetString(STR_CONTRACTS_NONE_MINE), TextColour::Grey});

		this->rows.push_back({GetString(STR_CONTRACTS_HEADING_TENDERS), TextColour::Gold});
		any = false;
		for (const Contract &c : _contracts) {
			if (c.company != CompanyID::Invalid() || !c.IsTender()) continue;
			const int days = std::max(0, (c.offer_end - today).base());
			const uint bids = static_cast<uint>(std::ranges::count_if(c.bids, [](int64_t bid) { return bid > 0; }));
			const int64_t own = Company::IsValidID(_local_company) ? c.bids[_local_company.base()] : 0;
			this->rows.push_back({own > 0 ? GetString(STR_CONTRACTS_ROW_TENDER_BID, GetContractText(c), c.reward, days, bids, own) : GetString(STR_CONTRACTS_ROW_TENDER, GetContractText(c), c.reward, days, bids),
					TextColour::Black, c.id, ContractTile(c), false, true});
			any = true;
		}
		if (!any) this->rows.push_back({GetString(STR_CONTRACTS_NONE_TENDERS), TextColour::Grey});

		this->rows.push_back({GetString(STR_CONTRACTS_HEADING_OFFERED), TextColour::Gold});
		any = false;
		for (const Contract &c : _contracts) {
			if (c.company != CompanyID::Invalid() || c.IsTender()) continue;
			const int days = (c.offer_end - today).base();
			this->rows.push_back({GetString(STR_CONTRACTS_ROW_OFFERED, GetContractText(c), c.reward, std::max(0, days)),
					TextColour::Black, c.id, ContractTile(c), true});
			any = true;
		}
		if (!any) this->rows.push_back({GetString(STR_CONTRACTS_NONE_OFFERED), TextColour::Grey});

		bool others = false;
		for (const Contract &c : _contracts) {
			if (c.company == CompanyID::Invalid() || c.company == _local_company || !Company::IsValidID(c.company)) continue;
			if (!others) this->rows.push_back({GetString(STR_CONTRACTS_HEADING_OTHERS), TextColour::Gold});
			others = true;
			this->rows.push_back({c.IsTender() ? GetString(STR_CONTRACTS_ROW_TENDER_OTHER, c.company, GetContractText(c), c.progress) : GetString(STR_CONTRACTS_ROW_OTHER, c.company, GetContractText(c), c.progress, c.goal), TextColour::Grey, c.id, ContractTile(c)});
		}

		this->rows.push_back({GetString(STR_CONTRACTS_HEADING_EVENTS), TextColour::Gold});
		if (_game_events.empty()) this->rows.push_back({GetString(_gameplay_options.events ? STR_CONTRACTS_NO_EVENTS : STR_CONTRACTS_EVENTS_OFF), TextColour::Grey});
		for (const GameEvent &e : _game_events) {
			const int days = std::max(0, (e.end - today).base());
			std::string text;
			TileIndex tile = INVALID_TILE;
			switch (e.kind) {
				case GameEventKind::Festival: text = GetString(STR_CONTRACTS_EVENT_FESTIVAL, e.town, days); break;
				case GameEventKind::Tourists: text = GetString(STR_CONTRACTS_EVENT_TOURISTS, e.town, days); break;
				case GameEventKind::Strike: text = GetString(STR_CONTRACTS_EVENT_STRIKE, e.industry, days); break;
				case GameEventKind::Boom: text = GetString(STR_CONTRACTS_EVENT_BOOM, e.industry, days); break;
				default: break;
			}
			if (const Town *t = Town::GetIfValid(e.town); t != nullptr) tile = t->xy;
			if (const Industry *i = Industry::GetIfValid(e.industry); i != nullptr) tile = i->location.tile;
			this->rows.push_back({std::move(text), TextColour::DarkGreen, 0, tile});
		}

		this->selected = -1;
		for (size_t i = 0; i < this->rows.size(); i++) {
			if (keep != 0 && this->rows[i].contract == keep) this->selected = static_cast<int>(i);
		}
		this->vscroll->SetCount(this->rows.size());
		this->UpdateButtons();
		this->SetDirty();
	}

	void UpdateButtons()
	{
		const bool tender = this->selected >= 0 && this->rows[this->selected].tender;
		const bool can_accept = this->selected >= 0 && (tender || this->rows[this->selected].offered) && Company::IsValidID(_local_company);
		this->SetWidgetDisabledState(WID_CT_ACCEPT, !can_accept);
		this->GetWidget<NWidgetCore>(WID_CT_ACCEPT)->SetStringTip(tender ? STR_CONTRACTS_BID : STR_CONTRACTS_ACCEPT, tender ? STR_CONTRACTS_BID_TOOLTIP : STR_CONTRACTS_ACCEPT_TOOLTIP);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		if (widget != WID_CT_LIST) return;
		resize.height = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		fill.height = resize.height;
		size.height = 14 * resize.height;
		size.width = std::max<uint>(size.width, ScaleGUITrad(600));
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		if (widget == WID_CT_INFO) {
			DrawStringMultiLine(r.Shrink(WidgetDimensions::scaled.framerect), STR_CONTRACTS_INFO, TextColour::Black);
			return;
		}
		if (widget != WID_CT_LIST) return;
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		const int row = GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(2);
		auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rows);
		for (auto it = first; it != last; ++it) {
			const Rect line = ir.WithHeight(row);
			const int index = static_cast<int>(std::distance(this->rows.begin(), it));
			if (index == this->selected) GfxFillRect(line, PC_DARK_GREY);
			DrawString(line, it->text, index == this->selected ? TextColour::White : it->colour);
			ir.top += row;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_CT_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rows, pt.y, this, WID_CT_LIST, WidgetDimensions::scaled.framerect.top);
				if (it == this->rows.end()) return;
				this->selected = static_cast<int>(std::distance(this->rows.begin(), it));
				if (it->tile != INVALID_TILE && (click_count > 1 || it->contract == 0)) ScrollMainWindowToTile(it->tile);
				this->UpdateButtons();
				this->SetDirty();
				break;
			}

			case WID_CT_ACCEPT:
				if (this->selected >= 0 && this->rows[this->selected].tender) {
					this->bidding = this->rows[this->selected].contract;
					auto it = std::ranges::find_if(_contracts, [this](const Contract &c) { return c.id == this->bidding; });
					if (it == _contracts.end() || !Company::IsValidID(_local_company)) break;
					const int64_t own = it->bids[_local_company.base()];
					ShowQueryString(GetString(STR_JUST_INT, (own > 0 ? Money{own} : it->reward) * GetCurrency().rate), STR_CONTRACTS_BID_QUERY, 14, this, CS_NUMERAL, {});
					break;
				}
				if (this->selected >= 0 && this->rows[this->selected].offered) {
					Command<Commands::AcceptContract>::Post(STR_ERROR_CAN_T_ACCEPT_CONTRACT, this->rows[this->selected].contract);
				}
				break;

			case WID_CT_GOTO:
				if (this->selected >= 0 && this->rows[this->selected].tile != INVALID_TILE) ScrollMainWindowToTile(this->rows[this->selected].tile);
				break;

			default: break;
		}
	}

	void OnQueryTextFinished(std::optional<std::string> str) override
	{
		if (!str.has_value()) return;
		const auto value = ParseInteger<int64_t>(*str, 10, true);
		if (!value.has_value()) return;
		Command<Commands::BidTender>::Post(STR_ERROR_CAN_T_BID, this->bidding, Money{*value / GetCurrency().rate});
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_CT_LIST, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** The days left change every day. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(3), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_contracts_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_CONTRACTS_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_CT_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_CT_SCROLLBAR), SetToolTip(STR_CONTRACTS_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_CT_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_CT_ACCEPT), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_CONTRACTS_ACCEPT, STR_CONTRACTS_ACCEPT_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_CT_GOTO), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_CONTRACTS_GOTO, STR_CONTRACTS_GOTO_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_CT_INFO), SetFill(1, 0), SetResize(1, 0), SetMinimalSize(0, 66), EndContainer(),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _contracts_desc(
	WindowPosition::Automatic, "contracts", 0, 0,
	WindowClass::Contracts, WindowClass::None,
	{},
	_nested_contracts_widgets
);

/** Show the contracts and the events going on. */
void ShowContractsWindow()
{
	AllocateWindowDescFront<ContractsWindow>(_contracts_desc, 0);
}

/** The options of the mod: those of the game, for every player, and those of the own screen. */
struct ModOptionsWindow : Window {
	/** Lengths of a year to choose from: minutes and name. */
	static constexpr std::pair<int, StringID> YEAR_LENGTHS[] = {
		{12, STR_MOD_OPTIONS_YEAR_LENGTH_NORMAL},
		{24, STR_MOD_OPTIONS_YEAR_LENGTH_2},
		{48, STR_MOD_OPTIONS_YEAR_LENGTH_4},
		{96, STR_MOD_OPTIONS_YEAR_LENGTH_8},
		{0, STR_MOD_OPTIONS_YEAR_LENGTH_FROZEN},
	};

	ModOptionsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->InitNested(number);
		this->OnInvalidateData();
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_MO_EVENTS: Command<Commands::SetGameplayOptions>::Post(GameplayOption::Events, !_gameplay_options.events); break;
			case WID_MO_WEAR: Command<Commands::SetGameplayOptions>::Post(GameplayOption::TrackWear, !_gameplay_options.track_wear); break;
			case WID_MO_ALERTS: Command<Commands::SetGameplayOptions>::Post(GameplayOption::Alerts, !_gameplay_options.alerts); break;
			case WID_MO_TOWN_GROWTH: Command<Commands::SetGameplayOptions>::Post(GameplayOption::TownGrowth, !_gameplay_options.town_growth); break;
			case WID_MO_TOWN_STOPS: Command<Commands::SetGameplayOptions>::Post(GameplayOption::TownStops, !_gameplay_options.town_stops); break;
			case WID_MO_RIVAL_VEHICLES: {
				DropDownList list;
				for (uint number : {50, 100, 150, 250, 400}) list.push_back(MakeDropDownListStringItem(GetString(STR_JUST_COMMA, number), number));
				list.push_back(MakeDropDownListStringItem(STR_MOD_OPTIONS_RIVAL_VEHICLES_NONE, 0));
				ShowDropDownList(this, std::move(list), _gameplay_options.rival_road_vehicles, WID_MO_RIVAL_VEHICLES);
				break;
			}
			case WID_MO_ROAD_JOINING: {
				DropDownList list;
				for (uint i = 0; i < to_underlying(RoadJoining::End); i++) list.push_back(MakeDropDownListStringItem(STR_MOD_OPTIONS_ROAD_JOINING_NOBODY + i, i));
				ShowDropDownList(this, std::move(list), to_underlying(_gameplay_options.road_joining), WID_MO_ROAD_JOINING);
				break;
			}
			case WID_MO_YEAR_LENGTH: {
				DropDownList list;
				for (const auto &[minutes, str] : YEAR_LENGTHS) list.push_back(MakeDropDownListStringItem(str, minutes));
				ShowDropDownList(this, std::move(list), _settings_game.economy.minutes_per_calendar_year, WID_MO_YEAR_LENGTH);
				break;
			}
			case WID_MO_FADE:
				SetSettingValue(GetSettingFromName("gui.layer_fade")->AsIntSetting(), _settings_client.gui.layer_fade ? 0 : 1);
				this->InvalidateData();
				break;
			case WID_MO_CARS: {
				DropDownList list;
				for (uint i = 0; i < 3; i++) list.push_back(MakeDropDownListStringItem(STR_CONFIG_SETTING_PRIVATE_CARS_NONE + i, i));
				ShowDropDownList(this, std::move(list), _settings_client.gui.private_cars_shown, WID_MO_CARS);
				break;
			}
			case WID_MO_FULL_MAP:
				SetSettingValue(GetSettingFromName("gui.full_map_on_zoom_out")->AsIntSetting(), _settings_client.gui.full_map_on_zoom_out ? 0 : 1);
				this->InvalidateData();
				break;
			default: break;
		}
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_MO_RIVAL_VEHICLES) Command<Commands::SetGameplayOptions>::Post(GameplayOption::RivalRoadVehicles, static_cast<uint16_t>(index));
		if (widget == WID_MO_ROAD_JOINING) Command<Commands::SetGameplayOptions>::Post(GameplayOption::RoadJoining, static_cast<uint16_t>(index));
		if (widget == WID_MO_CARS) {
			SetSettingValue(GetSettingFromName("gui.private_cars_shown")->AsIntSetting(), index);
			this->InvalidateData();
		}
		if (widget == WID_MO_YEAR_LENGTH) Command<Commands::SetGameplayOptions>::Post(GameplayOption::YearLength, static_cast<uint16_t>(index));
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_MO_GAME) return GetString(_networking && !_network_server ? STR_MOD_OPTIONS_GAME_SERVER : STR_MOD_OPTIONS_GAME);
		if (widget == WID_MO_YEAR_LENGTH) {
			for (const auto &[minutes, str] : YEAR_LENGTHS) if (minutes == _settings_game.economy.minutes_per_calendar_year) return GetString(str);
			return GetString(STR_MOD_OPTIONS_YEAR_LENGTH_OTHER, _settings_game.economy.minutes_per_calendar_year);
		}
		if (widget == WID_MO_CARS) return GetString(STR_CONFIG_SETTING_PRIVATE_CARS_NONE + _settings_client.gui.private_cars_shown);
		if (widget == WID_MO_ROAD_JOINING) return GetString(STR_MOD_OPTIONS_ROAD_JOINING_NOBODY + to_underlying(_gameplay_options.road_joining));
		if (widget != WID_MO_RIVAL_VEHICLES) return this->Window::GetWidgetString(widget, stringid);
		if (_gameplay_options.rival_road_vehicles == 0) return GetString(STR_MOD_OPTIONS_RIVAL_VEHICLES_NONE);
		return GetString(STR_JUST_COMMA, _gameplay_options.rival_road_vehicles);
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, bool gui_scope = true) override
	{
		if (!gui_scope) return;
		/* In a network game these belong to the server. */
		this->SetWidgetsDisabledState(_networking && !_network_server, WID_MO_EVENTS, WID_MO_WEAR, WID_MO_ALERTS, WID_MO_TOWN_STOPS, WID_MO_TOWN_GROWTH, WID_MO_RIVAL_VEHICLES, WID_MO_ROAD_JOINING, WID_MO_YEAR_LENGTH);
		this->SetWidgetLoweredState(WID_MO_EVENTS, _gameplay_options.events);
		this->SetWidgetLoweredState(WID_MO_WEAR, _gameplay_options.track_wear);
		this->SetWidgetLoweredState(WID_MO_ALERTS, _gameplay_options.alerts);
		this->SetWidgetLoweredState(WID_MO_TOWN_STOPS, _gameplay_options.town_stops);
		this->SetWidgetLoweredState(WID_MO_TOWN_GROWTH, _gameplay_options.town_growth);
		this->SetWidgetLoweredState(WID_MO_FADE, _settings_client.gui.layer_fade);
		this->SetWidgetLoweredState(WID_MO_FULL_MAP, _settings_client.gui.full_map_on_zoom_out);
		this->SetDirty();
	}
};

static constexpr std::initializer_list<NWidgetPart> _nested_mod_options_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_MOD_OPTIONS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown),
		NWidget(NWID_VERTICAL), SetPIP(0, WidgetDimensions::unscaled.vsep_normal, 0), SetPadding(WidgetDimensions::unscaled.sparse),
			NWidget(WWT_TEXT, Colours::Invalid, WID_MO_GAME), SetFill(1, 0), SetTextStyle(TextColour::Gold),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_CONTRACTS_OPTION_EVENTS, STR_CONTRACTS_OPTION_EVENTS_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_EVENTS), SetAlternateColourTip(Colours::Grey, STR_CONTRACTS_OPTION_EVENTS_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_CONTRACTS_OPTION_WEAR, STR_CONTRACTS_OPTION_WEAR_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_WEAR), SetAlternateColourTip(Colours::Grey, STR_CONTRACTS_OPTION_WEAR_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_CONTRACTS_OPTION_ALERTS, STR_CONTRACTS_OPTION_ALERTS_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_ALERTS), SetAlternateColourTip(Colours::Grey, STR_CONTRACTS_OPTION_ALERTS_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_CONTRACTS_OPTION_TOWN_STOPS, STR_CONTRACTS_OPTION_TOWN_STOPS_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_TOWN_STOPS), SetAlternateColourTip(Colours::Grey, STR_CONTRACTS_OPTION_TOWN_STOPS_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_TOWN_GROWTH, STR_MOD_OPTIONS_TOWN_GROWTH_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_TOWN_GROWTH), SetAlternateColourTip(Colours::Grey, STR_MOD_OPTIONS_TOWN_GROWTH_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_RIVAL_VEHICLES, STR_MOD_OPTIONS_RIVAL_VEHICLES_TOOLTIP),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_MO_RIVAL_VEHICLES), SetMinimalSize(90, 0), SetToolTip(STR_MOD_OPTIONS_RIVAL_VEHICLES_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_ROAD_JOINING, STR_MOD_OPTIONS_ROAD_JOINING_TOOLTIP),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_MO_ROAD_JOINING), SetMinimalSize(130, 0), SetToolTip(STR_MOD_OPTIONS_ROAD_JOINING_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_YEAR_LENGTH, STR_MOD_OPTIONS_YEAR_LENGTH_TOOLTIP),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_MO_YEAR_LENGTH), SetMinimalSize(130, 0), SetToolTip(STR_MOD_OPTIONS_YEAR_LENGTH_TOOLTIP),
			EndContainer(),
			NWidget(NWID_SPACER), SetMinimalSize(0, WidgetDimensions::unscaled.vsep_wide),
			NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Gold), SetStringTip(STR_MOD_OPTIONS_SCREEN),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_FADE, STR_MOD_OPTIONS_FADE_TOOLTIP),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_FADE), SetAlternateColourTip(Colours::Grey, STR_MOD_OPTIONS_FADE_TOOLTIP),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_CARS, STR_CONFIG_SETTING_PRIVATE_CARS_HELPTEXT),
				NWidget(WWT_DROPDOWN, Colours::Brown, WID_MO_CARS), SetMinimalSize(90, 0), SetToolTip(STR_CONFIG_SETTING_PRIVATE_CARS_HELPTEXT),
			EndContainer(),
			NWidget(NWID_HORIZONTAL), SetPIP(0, WidgetDimensions::unscaled.hsep_wide, 0),
				NWidget(WWT_TEXT, Colours::Invalid), SetFill(1, 0), SetTextStyle(TextColour::Black), SetStringTip(STR_MOD_OPTIONS_FULL_MAP, STR_CONFIG_SETTING_FULL_MAP_HELPTEXT),
				NWidget(WWT_BOOLBTN, Colours::Brown, WID_MO_FULL_MAP), SetAlternateColourTip(Colours::Grey, STR_CONFIG_SETTING_FULL_MAP_HELPTEXT),
			EndContainer(),
		EndContainer(),
	EndContainer(),
};

static WindowDesc _mod_options_desc(
	WindowPosition::Center, {}, 0, 0,
	WindowClass::Contracts, WindowClass::None,
	{},
	_nested_mod_options_widgets
);

/** Show the options of the mod. It has the class of the contracts window, so both hear of changed options. */
void ShowModOptionsWindow()
{
	AllocateWindowDescFront<ModOptionsWindow>(_mod_options_desc, 1);
}
