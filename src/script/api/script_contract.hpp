/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file script_contract.hpp Everything to query and accept contracts. */

#ifndef SCRIPT_CONTRACT_HPP
#define SCRIPT_CONTRACT_HPP

#include "script_company.hpp"
#include "script_date.hpp"
#include "../../industry_type.h"
#include "../../town_type.h"

/**
 * Class that handles the contracts that towns and industries offer.
 * @api ai game
 */
class ScriptContract : public ScriptObject {
public:
	/** What has to be done for a contract. */
	enum ContractType {
		CT_TOWN = 0, ///< Deliver a cargo at the stations of a town.
		CT_INDUSTRY = 1, ///< Deliver a cargo to an industry.
		CT_HIGHWAY = 2, ///< Tender: build a highway between two towns.
		CT_RAIL = 3, ///< Tender: run passenger trains between two towns.
		CT_INVALID = 0xFF, ///< There is no such contract.
	};

	/**
	 * Get the number of contracts, both offered and accepted ones.
	 * @return The number of contracts.
	 */
	static SQInteger GetContractCount();

	/**
	 * Get one of the contracts.
	 * @param index The index in the list, from 0 to GetContractCount() - 1.
	 * @return The number of the contract, or 0 if there is none.
	 * @note The index of a contract changes; its number does not.
	 */
	static SQInteger GetContract(SQInteger index);

	/**
	 * Check whether a contract is still offered or going on.
	 * @param contract The number of the contract.
	 * @return True if and only if the contract exists.
	 */
	static bool IsValidContract(SQInteger contract);

	/**
	 * Get what has to be done.
	 * @param contract The number of the contract.
	 * @return The type of the contract.
	 */
	static ContractType GetType(SQInteger contract);

	/**
	 * Get the town of a contract.
	 * @param contract The number of the contract.
	 * @return The town where to deliver, or the town of the industry.
	 */
	static TownID GetTown(SQInteger contract);

	/**
	 * Get the industry of a contract.
	 * @param contract The number of the contract.
	 * @return The industry to supply; invalid for contracts of towns.
	 */
	static IndustryID GetIndustry(SQInteger contract);

	/**
	 * Get the cargo to deliver.
	 * @param contract The number of the contract.
	 * @return The cargo.
	 */
	static CargoType GetCargo(SQInteger contract);

	/**
	 * Get how much has to be delivered.
	 * @param contract The number of the contract.
	 * @return The amount, or -1 if the contract does not exist.
	 */
	static SQInteger GetGoal(SQInteger contract);

	/**
	 * Get how much was delivered since the contract was accepted.
	 * @param contract The number of the contract.
	 * @return The amount, or -1 if the contract does not exist.
	 */
	static SQInteger GetProgress(SQInteger contract);

	/**
	 * Get the money paid when the contract is done.
	 * @param contract The number of the contract.
	 * @return The reward, or -1 if the contract does not exist.
	 */
	static Money GetReward(SQInteger contract);

	/**
	 * Get who accepted the contract.
	 * @param contract The number of the contract.
	 * @return The company; COMPANY_INVALID while it is offered.
	 */
	static ScriptCompany::CompanyID GetCompany(SQInteger contract);

	/**
	 * Get when the offer ends or, for an accepted contract, when it has to be done.
	 * @param contract The number of the contract.
	 * @return The date.
	 */
	static ScriptDate::Date GetEndDate(SQInteger contract);

	/**
	 * Accept a contract that is offered.
	 * @param contract The number of the contract.
	 * @pre IsValidContract(contract).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the company got the contract.
	 */
	static bool Accept(SQInteger contract);

	/**
	 * Check whether a contract is a tender: every company may send one bid, and the cheapest one wins when it closes.
	 * @param contract The number of the contract.
	 * @return True if and only if it is a tender, open or being built.
	 */
	static bool IsTender(SQInteger contract);

	/**
	 * Get the second town of a tender.
	 * @param contract The number of the contract.
	 * @return The town; invalid if it is not a tender.
	 */
	static TownID GetOtherTown(SQInteger contract);

	/**
	 * Offer to do a tender for a price, or change your bid.
	 * @param contract The number of the tender.
	 * @param price What you ask, at most GetReward(contract); 0 takes the bid back.
	 * @pre IsTender(contract).
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if the bid was taken.
	 */
	static bool Bid(SQInteger contract, Money price);

	/**
	 * Get your own bid for a tender.
	 * @param contract The number of the tender.
	 * @return The bid; 0 if there is none.
	 */
	static Money GetBid(SQInteger contract);

	/**
	 * Build the highway of a tender, with the current road type, from one town to the other.
	 * @param contract The number of the tender.
	 * @pre GetType(contract) == CT_HIGHWAY.
	 * @game @pre ScriptCompanyMode::IsValid().
	 * @return True if and only if it was built. In test mode it tells what it costs, also before you won it.
	 * @note This looks for a way; do not call it more often than needed.
	 */
	static bool BuildHighway(SQInteger contract);
};

#endif /* SCRIPT_CONTRACT_HPP */
