/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */
/** @file challenges.cpp Challenges: a goal and a time to reach it, for a medal. */

#include "stdafx.h"
#include "challenges.h"
#include "gameplay_cmd.h"
#include "command_func.h"
#include "company_base.h"
#include "company_func.h"
#include "core/string_consumer.hpp"
#include "economy_func.h"
#include "fileio_func.h"
#include "news_func.h"
#include "station_base.h"
#include "strings_func.h"
#include "town.h"
#include "elevated.h"
#include "vehicle_base.h"
#include "window_func.h"

#include <set>

#include "table/strings.h"

#include "safeguards.h"

std::map<CompanyID, Challenge> _challenges;
std::map<std::pair<CompanyID, ChallengeKind>, Medal> _challenge_medals;

static constexpr uint32_t GROWTH_MIN_TOWN = 300; ///< Fewest people of the town that has to grow.
static constexpr uint32_t GROWTH_MAX_TOWN = 1500; ///< Most people of it.
static constexpr int LEADER_MIN_COMPANIES = 3; ///< Companies there have to be to lead them.

/** Goal and years of a challenge. */
const ChallengeSpec &GetChallengeSpec(ChallengeKind kind)
{
	static constexpr ChallengeSpec SPECS[] = {
		{250'000, 10}, // Tolls
		{10, 12}, // Metro
		{8, 10}, // Viaducts
		{3, 10}, // Tenders
		{150'000, 8}, // Passengers
		{1'500, 10}, // Growth
		{100, 12}, // Leader
		{500'000, 10}, // NoDebt
	};
	static_assert(std::size(SPECS) == to_underlying(ChallengeKind::End));
	return SPECS[to_underlying(kind)];
}

/** The last day of a challenge. */
TimerGameEconomy::Date Challenge::GetEnd() const
{
	return this->start + GetChallengeSpec(this->kind).years * CalendarTime::DAYS_IN_YEAR;
}

/** The medal for reaching the goal on a date. */
Medal Challenge::GetMedal(TimerGameEconomy::Date date) const
{
	const int used = (date - this->start).base(), all = (this->GetEnd() - this->start).base();
	if (used > all) return Medal::None;
	if (used * 2 <= all) return Medal::Gold;
	return used * 4 <= all * 3 ? Medal::Silver : Medal::Bronze;
}

/** Forget all challenges, for a new or loaded game. */
void ClearChallenges()
{
	_challenges.clear();
	_challenge_medals.clear();
}

/** Towns where a company has a rail station with passengers below the ground, or in the air. */
static int64_t CountStationTowns(CompanyID company, bool air)
{
	std::set<TownID> towns;
	for (const Station *st : Station::Iterate()) {
		if (st->owner != company || !st->facilities.Test(StationFacility::Train) || st->town == nullptr) continue;
		if (!IsUndergroundTile(st->train_station.tile) || IsAirTile(st->train_station.tile) != air) continue;
		if (st->time_since_load <= 50 || st->time_since_unload <= 50) towns.insert(st->town->index);
	}
	return static_cast<int64_t>(towns.size());
}

/** What a company has now of the thing a challenge is about; it is compared with what there was at the start. */
static int64_t Measure(CompanyID company, const Challenge &ch)
{
	const Company *c = Company::Get(company);
	switch (ch.kind) {
		case ChallengeKind::Metro: return CountStationTowns(company, false);
		case ChallengeKind::Viaducts: return CountStationTowns(company, true);
		case ChallengeKind::Growth: {
			const Town *t = Town::GetIfValid(ch.town);
			return t == nullptr ? 0 : t->cache.population;
		}
		case ChallengeKind::Leader: {
			Money best = 1;
			int companies = 0;
			for (const Company *other : Company::Iterate()) {
				companies++;
				if (other != c) best = std::max(best, CalculateCompanyValue(other));
			}
			/* A lead without competition is none. */
			if (companies < LEADER_MIN_COMPANIES) return 0;
			const Money value = CalculateCompanyValue(c);
			return value > best ? 100 : std::clamp<int64_t>((value * 100 / best).base(), 0, 99);
		}
		case ChallengeKind::NoDebt: {
			if (c->current_loan > 0) return 0;
			Money result = 0;
			for (uint q = 0; q < std::min<uint>(4, c->num_valid_stat_ent); q++) result += c->old_economy[q].income + c->old_economy[q].expenses;
			return std::max<int64_t>(0, result.base());
		}
		default: return ch.counted;
	}
}

/** Bring the progress of a challenge up to date. */
static void UpdateProgress(CompanyID company, Challenge &ch)
{
	ch.progress = std::clamp<int64_t>(Measure(company, ch) - ch.base, 0, GetChallengeSpec(ch.kind).goal);
}

/** Does a company have any vehicle? */
static bool HasVehicles(CompanyID company)
{
	return std::ranges::any_of(Company::Get(company)->group_all, [](const GroupStatistics &g) { return g.num_vehicle > 0; });
}

/** A company earned a toll or a fee of another company or of a private car. */
void NoteChallengeFees(CompanyID company, Money amount)
{
	auto it = _challenges.find(company);
	if (it != _challenges.end() && it->second.kind == ChallengeKind::Tolls && !HasVehicles(company)) it->second.counted += amount.base();
}

/** A company delivered passengers. */
void NoteChallengePassengers(CompanyID company, uint amount)
{
	auto it = _challenges.find(company);
	if (it != _challenges.end() && it->second.kind == ChallengeKind::Passengers) it->second.counted += amount;
}

/** A company finished a tender. */
void NoteChallengeTender(CompanyID company)
{
	auto it = _challenges.find(company);
	if (it != _challenges.end() && it->second.kind == ChallengeKind::Tenders) it->second.counted++;
}

/* The best medals of all games of the player: a small file, one line for each challenge. */

static const std::string MEDALS_FILE = "medallas.txt"; ///< Its name, in the personal folder.

using BestMedals = std::array<Medal, to_underlying(ChallengeKind::End)>;

/** The best medals, read from the file the first time. */
static BestMedals &GetBestMedals()
{
	static BestMedals medals{};
	static bool loaded = false;
	if (loaded) return medals;
	loaded = true;
	auto file = FileHandle::Open(_personal_dir + MEDALS_FILE, "rb");
	if (!file.has_value()) return medals;
	std::array<char, 1024> buffer;
	const size_t size = fread(buffer.data(), 1, buffer.size(), *file);
	StringConsumer consumer{std::string_view{buffer.data(), size}};
	while (consumer.AnyBytesLeft()) {
		const auto kind = consumer.TryReadIntegerBase<uint>(10);
		consumer.SkipUntilCharNotIn(" ");
		const auto medal = consumer.TryReadIntegerBase<uint>(10);
		consumer.SkipUntilChar('\n', StringConsumer::SKIP_ONE_SEPARATOR);
		if (kind.has_value() && medal.has_value() && *kind < medals.size() && *medal <= to_underlying(Medal::Gold)) medals[*kind] = static_cast<Medal>(*medal);
	}
	return medals;
}

/** The best medal the player ever won with a challenge. */
Medal GetBestMedal(ChallengeKind kind)
{
	return GetBestMedals()[to_underlying(kind)];
}

/** Remember a medal of the player for all games. */
static void NoteBestMedal(ChallengeKind kind, Medal medal)
{
	BestMedals &medals = GetBestMedals();
	if (medals[to_underlying(kind)] >= medal) return;
	medals[to_underlying(kind)] = medal;
	auto file = FileHandle::Open(_personal_dir + MEDALS_FILE, "wb");
	if (!file.has_value()) return;
	for (size_t i = 0; i < medals.size(); i++) fmt::print(*file, "{} {}\n", i, to_underlying(medals[i]));
}

/**
 * What a challenge asks for.
 * @param kind The challenge.
 * @param town The town that has to grow, once it is known.
 */
std::string GetChallengeText(ChallengeKind kind, TownID town)
{
	const ChallengeSpec &spec = GetChallengeSpec(kind);
	if (kind == ChallengeKind::Growth && Town::IsValidID(town)) return GetString(STR_CHALLENGE_GROWTH_TOWN, town, spec.goal, spec.years);
	return GetString(STR_CHALLENGE_TEXT_TOLLS + to_underlying(kind), spec.goal, spec.years);
}

/** Every month: see how far everybody is, give the medals, and end what took too long. */
void ChallengesMonthlyLoop()
{
	std::erase_if(_challenges, [](const auto &entry) { return !Company::IsValidID(entry.first) || (entry.second.kind == ChallengeKind::Growth && !Town::IsValidID(entry.second.town)); });
	std::erase_if(_challenge_medals, [](const auto &entry) { return !Company::IsValidID(entry.first.first); });
	for (auto it = _challenges.begin(); it != _challenges.end();) {
		auto &[company, ch] = *it;
		UpdateProgress(company, ch);
		const std::string name = GetString(STR_CHALLENGE_NAME_TOLLS + to_underlying(ch.kind));
		if (ch.progress >= GetChallengeSpec(ch.kind).goal) {
			const Medal medal = std::max(Medal::Bronze, ch.GetMedal(TimerGameEconomy::date));
			Medal &best = _challenge_medals[{company, ch.kind}];
			best = std::max(best, medal);
			if (company == _local_company) {
				NoteBestMedal(ch.kind, medal);
				AddNewsItem(GetEncodedString(STR_NEWS_CHALLENGE_DONE, STR_CHALLENGE_MEDAL_NONE + to_underlying(medal), name), NewsType::CompanyInfo, NewsStyle::Normal, {});
			}
			it = _challenges.erase(it);
		} else if (TimerGameEconomy::date > ch.GetEnd()) {
			if (company == _local_company) AddNewsItem(GetEncodedString(STR_NEWS_CHALLENGE_FAILED, name), NewsType::CompanyInfo, NewsStyle::Normal, {});
			it = _challenges.erase(it);
		} else {
			++it;
		}
	}
	InvalidateWindowClassesData(WindowClass::Challenges);
}

/** The town for a new challenge of growth: one that is still small, the closest to the middle size. */
static TownID FindTownToGrow()
{
	TownID best = TownID::Invalid();
	uint32_t best_distance = UINT32_MAX;
	for (const Town *t : Town::Iterate()) {
		const uint32_t people = t->cache.population;
		if (people < GROWTH_MIN_TOWN || people > GROWTH_MAX_TOWN) continue;
		const uint32_t distance = Delta(people, (GROWTH_MIN_TOWN + GROWTH_MAX_TOWN) / 2);
		if (distance >= best_distance) continue;
		best = t->index;
		best_distance = distance;
	}
	return best;
}

/**
 * Start a challenge, or give up the one going on.
 * @param flags Operation to perform.
 * @param kind The challenge; #ChallengeKind::End to give up.
 * @return The cost of this operation or an error.
 */
CommandCost CmdStartChallenge(DoCommandFlags flags, ChallengeKind kind)
{
	if (!Company::IsValidID(_current_company) || kind > ChallengeKind::End) return CMD_ERROR;
	auto it = _challenges.find(_current_company);
	if (kind == ChallengeKind::End) {
		if (it == _challenges.end()) return CMD_ERROR;
		if (flags.Test(DoCommandFlag::Execute)) _challenges.erase(it);
	} else {
		if (it != _challenges.end()) return CommandCost(STR_ERROR_CHALLENGE_BUSY);
		if (kind == ChallengeKind::Tolls && HasVehicles(_current_company)) return CommandCost(STR_ERROR_CHALLENGE_VEHICLES);
		if (kind == ChallengeKind::Leader && Company::GetNumItems() < LEADER_MIN_COMPANIES) return CommandCost(STR_ERROR_CHALLENGE_COMPANIES);

		Challenge ch;
		ch.kind = kind;
		ch.start = TimerGameEconomy::date;
		if (kind == ChallengeKind::Growth) {
			ch.town = FindTownToGrow();
			if (ch.town == TownID::Invalid()) return CommandCost(STR_ERROR_CHALLENGE_NO_TOWN);
		}
		/* These two are about how the company is then, not about what was added. */
		if (kind != ChallengeKind::Leader && kind != ChallengeKind::NoDebt) ch.base = Measure(_current_company, ch);
		UpdateProgress(_current_company, ch);
		if (ch.progress >= GetChallengeSpec(kind).goal) return CommandCost(STR_ERROR_CHALLENGE_ALREADY);
		if (flags.Test(DoCommandFlag::Execute)) _challenges[_current_company] = ch;
	}
	if (flags.Test(DoCommandFlag::Execute)) InvalidateWindowClassesData(WindowClass::Challenges);
	return CommandCost();
}
