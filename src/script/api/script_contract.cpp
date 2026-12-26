/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_contract.cpp Implementation of ScriptContract. */

#include "../../stdafx.h"
#include "script_contract.hpp"
#include "script_error.hpp"
#include "../../company_base.h"
#include "script_road.hpp"
#include "../script_instance.hpp"
#include "../../gameplay_cmd.h"

#include "../../safeguards.h"

/** Find a contract by its number. */
static const Contract *FindContract(SQInteger id)
{
	auto it = std::ranges::find_if(_contracts, [id](const Contract &c) { return c.id == id; });
	return it == _contracts.end() ? nullptr : &*it;
}

/* static */ SQInteger ScriptContract::GetContractCount()
{
	return static_cast<SQInteger>(_contracts.size());
}

/* static */ SQInteger ScriptContract::GetContract(SQInteger index)
{
	if (index < 0 || index >= GetContractCount()) return 0;
	return _contracts[index].id;
}

/* static */ bool ScriptContract::IsValidContract(SQInteger contract)
{
	return FindContract(contract) != nullptr;
}

/* static */ ScriptContract::ContractType ScriptContract::GetType(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? CT_INVALID : static_cast<ContractType>(to_underlying(c->kind));
}

/* static */ TownID ScriptContract::GetTown(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? TownID::Invalid() : c->town;
}

/* static */ IndustryID ScriptContract::GetIndustry(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? IndustryID::Invalid() : c->industry;
}

/* static */ CargoType ScriptContract::GetCargo(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? INVALID_CARGO : c->cargo;
}

/* static */ SQInteger ScriptContract::GetGoal(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? -1 : static_cast<SQInteger>(c->goal);
}

/* static */ SQInteger ScriptContract::GetProgress(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? -1 : static_cast<SQInteger>(c->progress);
}

/* static */ Money ScriptContract::GetReward(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? Money{-1} : c->reward;
}

/* static */ ScriptCompany::CompanyID ScriptContract::GetCompany(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? ScriptCompany::COMPANY_INVALID : ScriptCompany::ToScriptCompanyID(c->company);
}

/* static */ ScriptDate::Date ScriptContract::GetEndDate(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr ? ScriptDate::DATE_INVALID : static_cast<ScriptDate::Date>((c->company == ::CompanyID::Invalid() ? c->offer_end : c->deadline).base());
}

/* static */ bool ScriptContract::Accept(SQInteger contract)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsValidContract(contract));

	return ScriptObject::Command<Commands::AcceptContract>::Do(static_cast<uint32_t>(contract));
}

/* static */ bool ScriptContract::IsTender(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c != nullptr && c->IsTender();
}

/* static */ TownID ScriptContract::GetOtherTown(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	return c == nullptr || !c->IsTender() ? TownID::Invalid() : c->other_town;
}

/* static */ bool ScriptContract::Bid(SQInteger contract, Money price)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, IsTender(contract));

	return ScriptObject::Command<Commands::BidTender>::Do(static_cast<uint32_t>(contract), price);
}

/* static */ Money ScriptContract::GetBid(SQInteger contract)
{
	const Contract *c = FindContract(contract);
	const ::CompanyID company = ScriptObject::GetCompany();
	return c == nullptr || !::Company::IsValidID(company) ? Money{0} : Money{c->bids[company.base()]};
}

/* static */ bool ScriptContract::BuildHighway(SQInteger contract)
{
	EnforceCompanyModeValid(false);
	EnforcePrecondition(false, GetType(contract) == CT_HIGHWAY);
	EnforcePrecondition(false, ScriptRoad::IsRoadTypeAvailable(ScriptRoad::GetCurrentRoadType()));

	return ScriptObject::Command<Commands::BuildTenderHighway>::Do(static_cast<uint32_t>(contract), ScriptObject::GetRoadType());
}
