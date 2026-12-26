/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file rivals_gui.cpp The window to choose the rivals: characters of the AI MetroRival, and the companies playing. */

#include "stdafx.h"
#include "gameplay.h"
#include "ai/ai.hpp"
#include "ai/ai_config.hpp"
#include "command_func.h"
#include "company_base.h"
#include "company_cmd.h"
#include "company_func.h"
#include "company_gui.h"
#include "dropdown_type.h"
#include "dropdown_func.h"
#include "dropdown_common_type.h"
#include "error.h"
#include "gfx_func.h"
#include "gui.h"
#include "network/network.h"
#include "palette_func.h"
#include "settings_internal.h"
#include "settings_type.h"
#include "strings_func.h"
#include "textbuf_gui.h"
#include "timer/timer.h"
#include "timer/timer_window.h"
#include "vehicle_base.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"

#include "widgets/rivals_widget.h"

#include "table/strings.h"

#include "safeguards.h"

static constexpr std::string_view RIVAL_AI = "MetroRival"; ///< The AI that plays the characters.
static constexpr uint RIVAL_CHARACTERS = 10; ///< Characters to choose from.
static constexpr std::array<int, RIVAL_CHARACTERS> RIVAL_PERSONALITIES = {1, 2, 3, 4, 5, 6, 8, 9, 10, 11}; ///< Setting "personality" of each; 7 is the rival of old games.
static constexpr uint RIVAL_MAX_NEW_GAMES = 8; ///< Highest number of rivals to choose for new games.

/** What the AI calls each character, in English for everyone; the game shows them in the language of the player. */
static constexpr std::array<std::string_view, RIVAL_CHARACTERS> RIVAL_NAMES = {
	"The Metro", "Budget Buses", "The Hauler", "The Airline", "The Bridge Builder", "The Shark", "The Connector", "The Express", "The Intercity", "The Toll Company",
};
/** The names of older versions, that are still in saved games. */
static constexpr std::array<std::string_view, RIVAL_CHARACTERS> RIVAL_OLD_NAMES = {
	"El Metro", "Buses Baratos", "El Carguero", "La Aerol\u00ednea", "El Puentero", "El Tibur\u00f3n", "La Conectora", "El Expreso", "El Interurbano", "El Concesionario",
};

/**
 * Find the character that belongs to the name of a company of an AI.
 * @param name The name of the company.
 * @return The character, from 1, and what follows its name, like the number of a second one; or 0 when it is no character.
 */
std::pair<uint, std::string_view> FindRivalName(std::string_view name)
{
	for (uint i = 0; i < RIVAL_CHARACTERS; i++) {
		for (std::string_view known : {RIVAL_NAMES[i], RIVAL_OLD_NAMES[i]}) {
			if (!name.starts_with(known)) continue;
			const std::string_view rest = name.substr(known.size());
			if (rest.empty() || (rest.size() > 1 && rest[0] == ' ' && rest.find_first_not_of("0123456789", 1) == std::string_view::npos)) return {i + 1, rest};
		}
	}
	return {0, {}};
}

/** The English name of a character, for scripts: they must not depend on the language of whoever runs them. */
std::string_view GetRivalScriptName(uint character)
{
	return RIVAL_NAMES[character - 1];
}

/**
 * Start a rival.
 * @param character The character, from 1; 0 for one that is not playing yet.
 * @param difficulty From 1 (easy) to 3 (hard).
 * @return What went wrong, or \c STR_NULL.
 */
StringID StartRival(uint character, uint difficulty)
{
	if (_game_mode != GameMode::Normal) return STR_ERROR_RIVAL_ONLY_SERVER;
	if (_networking && (!_network_server || !_settings_game.ai.ai_in_multiplayer)) return STR_ERROR_RIVAL_ONLY_SERVER;
	if (Company::GetNumItems() == CompanyPool::MAX_SIZE) return STR_ERROR_RIVAL_NO_ROOM;
	if (AI::FindInfo(std::string{RIVAL_AI}, -1, false) == nullptr) return STR_ERROR_RIVAL_NOT_FOUND;

	/* The new company takes the first free number, and with it the options for that number. */
	int slot = 0;
	for (const Company *c : Company::Iterate()) {
		if (c->index != slot) break;
		slot++;
	}
	AIConfig *config = AIConfig::GetConfig(static_cast<CompanyID>(slot));
	config->Change(RIVAL_AI, -1, false);
	config->SetSetting("personality", IsInsideMM(character, 1, RIVAL_CHARACTERS + 1) ? RIVAL_PERSONALITIES[character - 1] : 0);
	config->SetSetting("difficulty", difficulty);
	const bool done = Command<Commands::CompanyControl>::Post(CompanyCtrlAction::NewAI, CompanyID::Invalid(), CompanyRemoveReason::None, ClientID::Invalid);
	/* The company has its own copy now; another that starts here later is not the same character again. */
	if (!_networking) config->Change(std::nullopt);
	return done ? STR_NULL : STR_ERROR_RIVAL_NO_ROOM;
}

/** The rivals that play, and the characters that can join. */
struct RivalsWindow : Window {
	std::vector<CompanyID> rivals{}; ///< The companies of the list.
	Scrollbar *vscroll = nullptr; ///< Scrollbar of the companies.
	CompanyID selected = CompanyID::Invalid(); ///< Selected company.
	uint character = 1; ///< Selected character.
	static inline uint difficulty = 2; ///< How hard the next rival plays.

	RivalsWindow(WindowDesc &desc, WindowNumber number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_RV_SCROLLBAR);
		this->FinishInitNested(number);
		this->Rebuild();
	}

	void Rebuild()
	{
		this->rivals.clear();
		for (const Company *c : Company::Iterate()) if (c->is_ai) this->rivals.push_back(c->index);
		std::ranges::stable_sort(this->rivals, [](CompanyID a, CompanyID b) { return Company::Get(a)->old_economy[0].company_value > Company::Get(b)->old_economy[0].company_value; });
		if (std::ranges::find(this->rivals, this->selected) == this->rivals.end()) this->selected = CompanyID::Invalid();
		this->vscroll->SetCount(this->rivals.size());
		const bool server = !_networking || _network_server;
		this->SetWidgetDisabledState(WID_RV_COMPANY, this->selected == CompanyID::Invalid());
		this->SetWidgetDisabledState(WID_RV_REMOVE, this->selected == CompanyID::Invalid() || !server);
		this->SetWidgetDisabledState(WID_RV_ADD, !server);
		this->SetDirty();
	}

	static int RowHeight()
	{
		return std::max<int>(GetCharacterHeight(FontSize::Normal), GetSpriteSize(SPR_COMPANY_ICON).height) + ScaleGUITrad(4);
	}

	static int CharacterHeight()
	{
		return 2 * GetCharacterHeight(FontSize::Normal) + ScaleGUITrad(6);
	}

	/** Whether a company with the name of a character plays. */
	bool IsPlaying(uint character) const
	{
		const std::string name = GetString(STR_RIVAL_NAME_1 + character - 1);
		return std::ranges::any_of(this->rivals, [&](CompanyID c) { return Company::IsValidID(c) && GetString(STR_COMPANY_NAME, c).starts_with(name); });
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		switch (widget) {
			case WID_RV_DIFFICULTY: return GetString(STR_RIVALS_DIFFICULTY, STR_RIVALS_EASY + RivalsWindow::difficulty - 1);
			case WID_RV_NEW_GAMES: return GetString(STR_RIVALS_NEW_GAMES, _settings_newgame.difficulty.max_no_competitors);
			default: return this->Window::GetWidgetString(widget, stringid);
		}
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, Dimension &resize) override
	{
		switch (widget) {
			case WID_RV_PLAYING:
				resize.height = fill.height = RowHeight();
				size.height = 5 * RowHeight() + WidgetDimensions::scaled.framerect.Vertical();
				size.width = std::max<uint>(size.width, ScaleGUITrad(400));
				break;

			case WID_RV_CHARACTERS:
				size.height = RIVAL_CHARACTERS * CharacterHeight() + WidgetDimensions::scaled.framerect.Vertical();
				for (uint i = 0; i < RIVAL_CHARACTERS; i++) {
					size.width = std::max<uint>(size.width, GetStringBoundingBox(STR_RIVAL_STYLE_1 + i).width + ScaleGUITrad(30));
				}
				break;

			case WID_RV_DIFFICULTY:
				for (uint i = 0; i < 3; i++) size.width = std::max<uint>(size.width, GetStringBoundingBox(GetString(STR_RIVALS_DIFFICULTY, STR_RIVALS_EASY + i)).width + padding.width);
				break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
		if (widget == WID_RV_PLAYING) {
			if (this->rivals.empty()) {
				DrawString(ir, STR_RIVALS_NONE, TextColour::Grey);
				return;
			}
			const int row = RowHeight();
			const Dimension icon = GetSpriteSize(SPR_COMPANY_ICON);
			auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->rivals);
			for (auto it = first; it != last; ++it) {
				const Company *c = Company::GetIfValid(*it);
				if (c == nullptr) continue; // Gone since the list was made; it is made again soon.
				const Rect line = ir.WithHeight(row);
				if (*it == this->selected) GfxFillRect(line, PC_DARK_GREY);
				DrawCompanyIcon(*it, line.left + ScaleGUITrad(2), CentreBounds(line.top, line.bottom, icon.height));
				uint vehicles = 0;
				for (const GroupStatistics &g : c->group_all) vehicles += g.num_vehicle;
				/* Only the server knows the options of an AI. */
				int level = 0;
				if (c->ai_config != nullptr && c->ai_config->HasScript() && c->ai_config->GetName() == RIVAL_AI) level = c->ai_config->GetSetting("difficulty");
				const Rect text = line.Indent(icon.width + ScaleGUITrad(8), false).CentreToHeight(GetCharacterHeight(FontSize::Normal));
				DrawString(text, GetString(level >= 1 && level <= 3 ? STR_RIVALS_ROW_LEVEL : STR_RIVALS_ROW, *it, CalculateCompanyValue(c), vehicles, STR_RIVALS_EASY + std::clamp(level, 1, 3) - 1),
						*it == this->selected ? TextColour::White : TextColour::Black);
				ir.top += row;
			}
			return;
		}
		if (widget != WID_RV_CHARACTERS) return;
		for (uint i = 1; i <= RIVAL_CHARACTERS; i++) {
			const Rect box = ir.WithHeight(CharacterHeight());
			const bool chosen = i == this->character;
			if (chosen) GfxFillRect(box, PC_DARK_GREY);
			Rect text = box.Shrink(ScaleGUITrad(3), ScaleGUITrad(2));
			DrawString(text, GetString(this->IsPlaying(i) ? STR_RIVALS_CHARACTER_PLAYING : STR_RIVALS_CHARACTER, STR_RIVAL_NAME_1 + i - 1), chosen ? TextColour::White : TextColour::Gold);
			text.top += GetCharacterHeight(FontSize::Normal);
			DrawString(text.Indent(ScaleGUITrad(8), false), STR_RIVAL_STYLE_1 + i - 1, chosen ? TextColour::White : TextColour::Black);
			ir.top += CharacterHeight();
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, int click_count) override
	{
		switch (widget) {
			case WID_RV_PLAYING: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->rivals, pt.y, this, WID_RV_PLAYING, WidgetDimensions::scaled.framerect.top, RowHeight());
				if (it == this->rivals.end()) return;
				this->selected = *it;
				this->Rebuild();
				if (click_count > 1 && Company::IsValidID(this->selected)) ShowCompany(this->selected);
				break;
			}

			case WID_RV_CHARACTERS: {
				const int row = (pt.y - this->GetWidget<NWidgetBase>(WID_RV_CHARACTERS)->pos_y - WidgetDimensions::scaled.framerect.top) / CharacterHeight();
				if (row < 0 || row >= static_cast<int>(RIVAL_CHARACTERS)) return;
				this->character = row + 1;
				this->SetWidgetDirty(WID_RV_CHARACTERS);
				if (click_count > 1) this->Add();
				break;
			}

			case WID_RV_COMPANY:
				if (Company::IsValidID(this->selected)) ShowCompany(this->selected);
				break;

			case WID_RV_REMOVE:
				if (!Company::IsValidAiID(this->selected)) return;
				ShowQuery(GetEncodedString(STR_RIVALS_REMOVE_CAPTION), GetEncodedString(STR_RIVALS_REMOVE_QUERY, this->selected), this, [](Window *w, bool confirmed) {
					const CompanyID c = static_cast<RivalsWindow *>(w)->selected;
					if (!confirmed || !Company::IsValidAiID(c) || (_networking && !_network_server)) return;
					Command<Commands::CompanyControl>::Post(CompanyCtrlAction::Delete, c, CompanyRemoveReason::Manual, ClientID::Invalid);
				});
				break;

			case WID_RV_DIFFICULTY: {
				DropDownList list;
				for (int i = 1; i <= 3; i++) list.push_back(MakeDropDownListStringItem(STR_RIVALS_EASY + i - 1, i));
				ShowDropDownList(this, std::move(list), RivalsWindow::difficulty, WID_RV_DIFFICULTY);
				break;
			}

			case WID_RV_NEW_GAMES: {
				DropDownList list;
				for (uint i = 0; i <= RIVAL_MAX_NEW_GAMES; i++) list.push_back(MakeDropDownListStringItem(GetString(STR_JUST_INT, i), i));
				ShowDropDownList(this, std::move(list), _settings_newgame.difficulty.max_no_competitors, WID_RV_NEW_GAMES);
				break;
			}

			case WID_RV_ADD: this->Add(); break;
			default: break;
		}
	}

	/** Let the selected character play. */
	void Add()
	{
		if (this->IsWidgetDisabled(WID_RV_ADD)) return;
		if (StringID error = StartRival(this->character, RivalsWindow::difficulty); error != STR_NULL) {
			ShowErrorMessage(GetEncodedString(STR_ERROR_CAN_T_START_RIVAL), GetEncodedString(error), WarningLevel::Info);
		}
		this->Rebuild();
	}

	void OnDropdownSelect(WidgetID widget, int index, int) override
	{
		if (widget == WID_RV_DIFFICULTY) RivalsWindow::difficulty = std::clamp(index, 1, 3);
		if (widget == WID_RV_NEW_GAMES) {
			/* For new games only: the game going on keeps its own number. */
			_settings_newgame.difficulty.max_no_competitors = static_cast<uint8_t>(index);
		}
		this->SetDirty();
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_RV_PLAYING, WidgetDimensions::scaled.framerect.Vertical());
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (gui_scope) this->Rebuild();
	}

	/** Companies come, go and grow. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(1), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_rivals_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown), SetStringTip(STR_RIVALS_CAPTION, STR_TOOLTIP_WINDOW_TITLE_DRAG_THIS),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_DEFSIZEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_RV_PLAYING), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_RV_SCROLLBAR), SetToolTip(STR_RIVALS_PLAYING_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_RV_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_RV_COMPANY), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_RIVALS_COMPANY, STR_RIVALS_COMPANY_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_RV_REMOVE), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_RIVALS_REMOVE, STR_RIVALS_REMOVE_TOOLTIP),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_RV_CHARACTERS), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_RIVALS_CHARACTERS_TOOLTIP), EndContainer(),
	NWidget(NWID_HORIZONTAL, NWidContainerFlag::EqualSize),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_RV_DIFFICULTY), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_RIVALS_DIFFICULTY_TOOLTIP),
		NWidget(WWT_PUSHTXTBTN, Colours::Orange, WID_RV_ADD), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_RIVALS_ADD, STR_RIVALS_ADD_TOOLTIP),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_DROPDOWN, Colours::Brown, WID_RV_NEW_GAMES), SetFill(1, 0), SetResize(1, 0), SetToolTip(STR_RIVALS_NEW_GAMES_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _rivals_desc(
	WindowPosition::Automatic, "rivals", 0, 0,
	WindowClass::Rivals, WindowClass::None,
	{},
	_nested_rivals_widgets
);

/** Show the window of the rivals. */
void ShowRivalsWindow()
{
	AllocateWindowDescFront<RivalsWindow>(_rivals_desc, 0);
}
