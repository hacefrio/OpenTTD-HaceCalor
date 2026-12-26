/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */
/** @file challenges.h Challenges: a goal and a time to reach it, for a medal. */

#ifndef CHALLENGES_H
#define CHALLENGES_H

#include "company_type.h"
#include "economy_type.h"
#include "town_type.h"
#include "timer/timer_game_economy.h"

#include <map>
#include <string>

/** What has to be reached. */
enum class ChallengeKind : uint8_t {
	Tolls, ///< Earn money with tolls and fees, without any vehicle.
	Metro, ///< New towns with a station below the ground.
	Viaducts, ///< New towns with a station in the air.
	Tenders, ///< Win tenders and build them.
	Passengers, ///< Deliver passengers.
	Growth, ///< Let a small town grow.
	Leader, ///< Be the company with the highest value.
	NoDebt, ///< A good year without a loan.
	End, ///< End marker.
};

/** The prize. */
enum class Medal : uint8_t {
	None, ///< Not reached yet.
	Bronze, ///< Within the time.
	Silver, ///< Within three quarters of the time.
	Gold, ///< Within half of the time.
};

/** What a challenge asks for. */
struct ChallengeSpec {
	int64_t goal; ///< The number to reach.
	int years; ///< The time for it.
};
const ChallengeSpec &GetChallengeSpec(ChallengeKind kind);

/** The challenge a company is doing. */
struct Challenge {
	ChallengeKind kind = ChallengeKind::End; ///< What it is.
	TimerGameEconomy::Date start{}; ///< When it started.
	int64_t base = 0; ///< What there was at the start, that does not count.
	int64_t counted = 0; ///< What was added up since then.
	int64_t progress = 0; ///< How far it is, compared with the goal.
	TownID town = TownID::Invalid(); ///< The town that has to grow.

	TimerGameEconomy::Date GetEnd() const;
	Medal GetMedal(TimerGameEconomy::Date date) const;
};

extern std::map<CompanyID, Challenge> _challenges;
extern std::map<std::pair<CompanyID, ChallengeKind>, Medal> _challenge_medals; ///< Medals won in this game.

void ClearChallenges();
void ChallengesMonthlyLoop();
void NoteChallengeFees(CompanyID company, Money amount);
void NoteChallengePassengers(CompanyID company, uint amount);
void NoteChallengeTender(CompanyID company);

Medal GetBestMedal(ChallengeKind kind);
std::string GetChallengeText(ChallengeKind kind, TownID town = TownID::Invalid());

void ShowChallengesWindow();

#endif /* CHALLENGES_H */
