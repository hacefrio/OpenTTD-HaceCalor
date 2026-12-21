/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file town_destinations.cpp Where the passengers of a town want to go, and where they are carried. */

#include "stdafx.h"
#include "town_destinations.h"
#include "town.h"
#include "station_base.h"
#include "cargotype.h"
#include "settings_type.h"
#include "settings_internal.h"
#include "map_func.h"
#include "linkgraph/linkgraph.h"
#include "network/network.h"
#include "viewport_func.h"
#include "gfx_func.h"
#include "strings_func.h"
#include "window_func.h"
#include "window_gui.h"
#include "zoom_func.h"
#include "timer/timer.h"
#include "timer/timer_window.h"

#include "widgets/town_widget.h"

#include "table/strings.h"

#include "safeguards.h"

/**
 * Do passengers choose where they go (cargodist), or do they board any vehicle?
 * @return True when passengers have destinations.
 */
bool PassengerDestinationsEnabled()
{
	return _settings_game.linkgraph.distribution_pax != DistributionType::Manual;
}

/**
 * Where the passengers of a town would like to go, and where they are carried.
 * The wish is an estimate: passengers of last month spread over the other towns, more to big and close towns.
 * The carried passengers are those on direct links from the stations of the town to stations of other towns.
 * @param town The town.
 * @return The destinations, the most wanted first.
 */
TownDestinations GetTownDestinations(TownID town)
{
	TownDestinations result;
	const Town *t = Town::GetIfValid(town);
	if (t == nullptr) return result;

	for (const CargoSpec *cs : CargoSpec::town_production_cargoes[TownProductionEffect::Passengers]) {
		auto it = t->GetCargoSupplied(cs->Index());
		if (it == t->supplied.end()) continue;
		result.generated += it->history[LAST_MONTH].production;
		result.transported += it->history[LAST_MONTH].transported;
	}

	/* The other towns close enough, weighted by size and distance. */
	std::vector<std::pair<TownDestination, uint64_t>> others;
	uint64_t total_weight = 0;
	for (const Town *u : Town::Iterate()) {
		if (u == t) continue;
		const uint distance = DistanceManhattan(t->xy, u->xy);
		if (distance > TOWN_DESTINATIONS_MAX_DISTANCE) continue;
		const uint64_t weight = static_cast<uint64_t>(u->cache.population) * 1024 / std::max(distance, TOWN_DESTINATIONS_MIN_DISTANCE);
		total_weight += weight;
		others.push_back({TownDestination{u->index, distance, 0, 0, 0}, weight});
	}

	/* The direct links from the stations of the town. */
	for (const Station *st : Station::Iterate()) {
		if (st->town != t) continue;
		bool counted = false;
		for (const CargoSpec *cs : CargoSpec::town_production_cargoes[TownProductionEffect::Passengers]) {
			const GoodsEntry &ge = st->goods[cs->Index()];
			if (ge.HasRating() && !counted) {
				result.stations++;
				counted = true;
			}
			const LinkGraph *lg = LinkGraph::GetIfValid(ge.link_graph);
			if (lg == nullptr || ge.node >= lg->Size()) continue;
			for (const auto &edge : (*lg)[ge.node].edges) {
				if (edge.dest_node >= lg->Size()) continue;
				const Station *to = Station::GetIfValid((*lg)[edge.dest_node].station);
				if (to == nullptr || to->town == t) continue;
				for (auto &[dest, weight] : others) {
					if (dest.town != to->town->index) continue;
					dest.carried += lg->Monthly(edge.usage);
					dest.capacity += lg->Monthly(edge.capacity);
					break;
				}
			}
		}
	}

	for (auto &[dest, weight] : others) {
		if (total_weight > 0) dest.wanted = static_cast<uint>(static_cast<uint64_t>(result.generated) * weight / total_weight);
		result.towns.push_back(dest);
	}
	/* Most wanted first; with few passengers the wish rounds to nothing, then the weight still orders them. */
	std::vector<uint64_t> weights;
	for (const auto &[dest, weight] : others) weights.push_back(weight);
	std::vector<size_t> order(result.towns.size());
	for (size_t i = 0; i < order.size(); i++) order[i] = i;
	std::ranges::sort(order, [&](size_t a, size_t b) {
		const TownDestination &da = result.towns[a];
		const TownDestination &db = result.towns[b];
		if (da.wanted != db.wanted) return da.wanted > db.wanted;
		if (weights[a] != weights[b]) return weights[a] > weights[b];
		return da.town < db.town;
	});
	std::vector<TownDestination> sorted;
	for (size_t i : order) {
		const TownDestination &d = result.towns[i];
		/* The most wanted towns, and every town that is served. */
		if (sorted.size() < TOWN_DESTINATIONS_SHOWN || d.carried > 0 || d.capacity > 0) sorted.push_back(d);
	}
	result.towns = std::move(sorted);
	return result;
}

/** Where the passengers of a town want to go, and where they are carried. */
struct TownDestinationsWindow : Window {
	TownDestinations data{};
	Scrollbar *vscroll = nullptr;
	uint line_height = 0;

	TownDestinationsWindow(WindowDesc &desc, WindowNumber window_number) : Window(desc)
	{
		this->CreateNestedTree();
		this->vscroll = this->GetScrollbar(WID_TDS_SCROLLBAR);
		this->FinishInitNested(window_number);
		this->Rebuild();
	}

	TownID GetTown() const { return static_cast<TownID>(this->window_number); }

	void Rebuild()
	{
		this->data = GetTownDestinations(this->GetTown());
		this->vscroll->SetCount(this->data.towns.size());
		this->SetWidgetDisabledState(WID_TDS_ENABLE, PassengerDestinationsEnabled() || (_networking && !_network_server));
		this->SetDirty();
	}

	std::string GetWidgetString(WidgetID widget, StringID stringid) const override
	{
		if (widget == WID_TDS_CAPTION) return GetString(STR_TOWN_DESTINATIONS_CAPTION, this->GetTown());
		return this->Window::GetWidgetString(widget, stringid);
	}

	void UpdateWidgetSize(WidgetID widget, Dimension &size, [[maybe_unused]] const Dimension &padding, [[maybe_unused]] Dimension &fill, [[maybe_unused]] Dimension &resize) override
	{
		switch (widget) {
			case WID_TDS_INFO:
				size.height = GetCharacterHeight(FontSize::Normal) * 4 + WidgetDimensions::scaled.framerect.Vertical();
				size.width = std::max<uint>(size.width, ScaleGUITrad(460));
				break;

			case WID_TDS_LIST:
				this->line_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.matrix.Vertical();
				resize.height = this->line_height;
				fill.height = this->line_height;
				size.height = this->line_height * 10;
				break;

			default: break;
		}
	}

	void DrawWidget(const Rect &r, WidgetID widget) const override
	{
		switch (widget) {
			case WID_TDS_INFO: {
				Rect ir = r.Shrink(WidgetDimensions::scaled.framerect);
				const uint pct = this->data.generated == 0 ? 0 : this->data.transported * 100 / this->data.generated;
				ir.top = DrawStringMultiLine(ir, GetString(STR_TOWN_DESTINATIONS_GENERATED, this->data.generated, this->data.transported, pct, this->data.stations), TextColour::Black);
				DrawStringMultiLine(ir, PassengerDestinationsEnabled() ? STR_TOWN_DESTINATIONS_ON : STR_TOWN_DESTINATIONS_OFF, TextColour::Black);
				break;
			}

			case WID_TDS_LIST: {
				Rect line = r.WithHeight(this->line_height);
				const auto [first, last] = this->vscroll->GetVisibleRangeIterators(this->data.towns);
				for (auto it = first; it != last; ++it) {
					const bool served = it->carried > 0 || it->capacity > 0;
					const std::string text = served
							? GetString(STR_TOWN_DESTINATIONS_ROW_SERVED, it->town, it->distance, it->wanted, it->carried, it->capacity)
							: GetString(STR_TOWN_DESTINATIONS_ROW_UNSERVED, it->town, it->distance, it->wanted);
					DrawString(line.Shrink(WidgetDimensions::scaled.matrix), text, served ? TextColour::Black : TextColour::Orange);
					line = line.Translate(0, this->line_height);
				}
				if (this->data.towns.empty()) DrawString(r.Shrink(WidgetDimensions::scaled.matrix), STR_TOWN_DESTINATIONS_NONE, TextColour::Black);
				break;
			}

			default: break;
		}
	}

	void OnClick([[maybe_unused]] Point pt, WidgetID widget, [[maybe_unused]] int click_count) override
	{
		switch (widget) {
			case WID_TDS_LIST: {
				auto it = this->vscroll->GetScrolledItemFromWidget(this->data.towns, pt.y, this, WID_TDS_LIST);
				if (it == this->data.towns.end()) return;
				if (const Town *u = Town::GetIfValid(it->town); u != nullptr) ScrollMainWindowToTile(u->xy);
				break;
			}

			case WID_TDS_ENABLE:
				if (const SettingDesc *sd = GetSettingFromName("linkgraph.distribution_pax"); sd != nullptr && sd->IsIntSetting()) {
					SetSettingValue(sd->AsIntSetting(), to_underlying(DistributionType::Symmetric));
				}
				this->Rebuild();
				break;

			default: break;
		}
	}

	void OnResize() override
	{
		this->vscroll->SetCapacityFromWidget(this, WID_TDS_LIST);
	}

	void OnInvalidateData([[maybe_unused]] int data = 0, [[maybe_unused]] bool gui_scope = true) override
	{
		if (!gui_scope) return;
		this->Rebuild();
	}

	/** Links and passengers change all the time; rebuild now and then. */
	const IntervalTimer<TimerWindow> refresh_interval = {std::chrono::seconds(5), [this](auto) {
		this->Rebuild();
	}};
};

static constexpr std::initializer_list<NWidgetPart> _nested_town_destinations_widgets = {
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_CLOSEBOX, Colours::Brown),
		NWidget(WWT_CAPTION, Colours::Brown, WID_TDS_CAPTION),
		NWidget(WWT_SHADEBOX, Colours::Brown),
		NWidget(WWT_STICKYBOX, Colours::Brown),
	EndContainer(),
	NWidget(WWT_PANEL, Colours::Brown, WID_TDS_INFO), SetFill(1, 0), SetResize(1, 0), EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PANEL, Colours::Brown, WID_TDS_LIST), SetFill(1, 1), SetResize(1, 1), SetScrollbar(WID_TDS_SCROLLBAR), SetToolTip(STR_TOWN_DESTINATIONS_LIST_TOOLTIP), EndContainer(),
		NWidget(NWID_VSCROLLBAR, Colours::Brown, WID_TDS_SCROLLBAR),
	EndContainer(),
	NWidget(NWID_HORIZONTAL),
		NWidget(WWT_PUSHTXTBTN, Colours::Brown, WID_TDS_ENABLE), SetFill(1, 0), SetResize(1, 0), SetStringTip(STR_TOWN_DESTINATIONS_ENABLE, STR_TOWN_DESTINATIONS_ENABLE_TOOLTIP),
		NWidget(WWT_RESIZEBOX, Colours::Brown),
	EndContainer(),
};

static WindowDesc _town_destinations_desc(
	WindowPosition::Automatic, "town_destinations", 480, 260,
	WindowClass::TownDestinations, WindowClass::None,
	{},
	_nested_town_destinations_widgets
);

/**
 * Show where the passengers of a town want to go.
 * @param town The town.
 */
void ShowTownDestinations(TownID town)
{
	if (!Town::IsValidID(town)) return;
	AllocateWindowDescFront<TownDestinationsWindow>(_town_destinations_desc, town);
}
