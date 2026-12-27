/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file company_type.h Types related to companies. */

#ifndef COMPANY_TYPE_H
#define COMPANY_TYPE_H

#include <array>
#include <bit>

#include "core/bitmath_func.hpp"
#include "core/pool_type.hpp"

/** At most 100 companies; the special owners come right after them. In tiles and NewGRFs owners keep their old numbers, see #EncodeOwner. */
using CompanyID = PoolID<uint8_t, struct CompanyIDTag, 100, 0xFF>;

/* 'Fake' companies used for networks */
static constexpr CompanyID COMPANY_INACTIVE_CLIENT{253}; ///< The client is joining
static constexpr CompanyID COMPANY_NEW_COMPANY{254}; ///< The client wants a new company
static constexpr CompanyID COMPANY_SPECTATOR{255}; ///< The client is spectating

using Owner = CompanyID;
static constexpr Owner OWNER_BEGIN = Owner::Begin(); ///< First owner
static constexpr Owner OWNER_TOWN{100}; ///< A town owns the tile, or a town is expanding
static constexpr Owner OWNER_NONE{101}; ///< The tile has no ownership
static constexpr Owner OWNER_WATER{102}; ///< The tile/execution is done by "water"
static constexpr Owner OWNER_DEITY{103}; ///< The object is owned by a superuser / goal script
static constexpr Owner OWNER_END{104}; ///< Last + 1 owner
static constexpr Owner INVALID_OWNER = Owner::Invalid(); ///< An invalid owner

static const uint8_t MAX_COMPANIES = CompanyID::End().base();
static_assert(OWNER_TOWN.base() == MAX_COMPANIES);

static constexpr uint8_t OLD_MAX_COMPANIES = 15; ///< The number of companies there used to be; the special owners were numbered right after them.
static constexpr uint8_t OWNER_SPECIAL_COUNT = OWNER_END.base() - OWNER_TOWN.base(); ///< The number of special owners.

/**
 * Get the number of an owner as it is stored in tiles and given to NewGRFs: the first 15 companies and
 * the special owners have the numbers they always had, the other companies come after them.
 * @param owner The owner.
 * @return The stored number.
 */
constexpr uint8_t EncodeOwner(Owner owner)
{
	const uint8_t o = owner.base();
	if (o < OLD_MAX_COMPANIES || o >= OWNER_END.base()) return o;
	if (o < MAX_COMPANIES) return o + OWNER_SPECIAL_COUNT;
	return o - MAX_COMPANIES + OLD_MAX_COMPANIES;
}

/**
 * Get the owner of a number made by #EncodeOwner.
 * @param code The stored number.
 * @return The owner.
 */
constexpr Owner DecodeOwner(uint8_t code)
{
	if (code < OLD_MAX_COMPANIES || code >= OWNER_END.base()) return Owner{code};
	if (code < OLD_MAX_COMPANIES + OWNER_SPECIAL_COUNT) return Owner{static_cast<uint8_t>(code - OLD_MAX_COMPANIES + MAX_COMPANIES)};
	return Owner{static_cast<uint8_t>(code - OWNER_SPECIAL_COUNT)};
}

/**
 * Convert an owner that was loaded from a game from before there could be 100 companies.
 * @param owner The loaded number.
 * @return The owner it means now; numbers that are already right are kept.
 */
constexpr Owner ConvertOldOwner(Owner owner)
{
	const uint8_t o = owner.base();
	return o >= OLD_MAX_COMPANIES && o < OLD_MAX_COMPANIES + OWNER_SPECIAL_COUNT ? DecodeOwner(o) : owner;
}

static_assert(EncodeOwner(OWNER_TOWN) == 0x0F && EncodeOwner(OWNER_DEITY) == 0x12 && DecodeOwner(0x10) == OWNER_NONE);
static_assert(DecodeOwner(EncodeOwner(Owner{99})) == Owner{99} && DecodeOwner(EncodeOwner(Owner{15})) == Owner{15});

static const uint MAX_LENGTH_PRESIDENT_NAME_CHARS = 32; ///< The maximum length of a president name in characters including '\0'
static const uint MAX_LENGTH_COMPANY_NAME_CHARS   = 32; ///< The maximum length of a company name in characters including '\0'

static const uint MAX_HISTORY_QUARTERS            = 24; ///< The maximum number of quarters kept as performance's history

static const uint MIN_COMPETITORS_INTERVAL = 0;   ///< The minimum interval (in minutes) between competitors.
static const uint MAX_COMPETITORS_INTERVAL = 500; ///< The maximum interval (in minutes) between competitors.

typedef Owner CompanyID;

/** A set of companies. Works like #BaseBitSet, but there are more companies than bits in a number. */
class CompanyMask {
public:
	std::array<uint64_t, 2> words{}; ///< A bit for each company. Public for the savegames only.
	static_assert(MAX_COMPANIES <= 128);

	constexpr CompanyMask() = default;
	constexpr bool operator ==(const CompanyMask &) const noexcept = default;

	/**
	 * Add all companies, also the ones that don't exist.
	 * @return This set.
	 */
	constexpr CompanyMask &Set()
	{
		this->words = ALL;
		return *this;
	}

	/**
	 * Add a company.
	 * @param c The company.
	 * @return This set.
	 */
	constexpr CompanyMask &Set(CompanyID c)
	{
		this->words[c.base() / 64] |= Bit(c);
		return *this;
	}

	/**
	 * Add or remove a company.
	 * @param c The company.
	 * @param set Whether to add it.
	 * @return This set.
	 */
	constexpr CompanyMask &Set(CompanyID c, bool set) { return set ? this->Set(c) : this->Reset(c); }

	/**
	 * Remove all companies.
	 * @return This set.
	 */
	constexpr CompanyMask &Reset()
	{
		this->words = {};
		return *this;
	}

	/**
	 * Remove a company.
	 * @param c The company.
	 * @return This set.
	 */
	constexpr CompanyMask &Reset(CompanyID c)
	{
		this->words[c.base() / 64] &= ~Bit(c);
		return *this;
	}

	/**
	 * Add a company that is not in the set, or remove one that is.
	 * @param c The company.
	 * @return This set.
	 */
	constexpr CompanyMask &Flip(CompanyID c)
	{
		this->words[c.base() / 64] ^= Bit(c);
		return *this;
	}

	/**
	 * Is a company in the set?
	 * @param c The company; special owners are never in the set.
	 * @return Whether it is.
	 */
	constexpr bool Test(CompanyID c) const { return c < MAX_COMPANIES && (this->words[c.base() / 64] & Bit(c)) != 0; }

	/**
	 * Are all companies in the set?
	 * @return Whether they are.
	 */
	constexpr bool All() const { return this->words == ALL; }

	/**
	 * Is any company in the set?
	 * @return Whether there is one.
	 */
	constexpr bool Any() const { return (this->words[0] | this->words[1]) != 0; }

	/**
	 * Is the set empty?
	 * @return Whether it is.
	 */
	constexpr bool None() const { return !this->Any(); }

	/**
	 * Count the companies in the set.
	 * @return The number of companies.
	 */
	constexpr uint Count() const { return std::popcount(this->words[0]) + std::popcount(this->words[1]); }

	/** Goes through the companies of a set, in order. */
	struct Iterator {
		std::array<uint64_t, 2> left; ///< The companies still to come.

		constexpr bool operator ==(const Iterator &) const noexcept = default;
		constexpr CompanyID operator *() const { return CompanyID{static_cast<uint8_t>(this->left[0] != 0 ? std::countr_zero(this->left[0]) : 64 + std::countr_zero(this->left[1]))}; }

		constexpr Iterator &operator ++()
		{
			uint64_t &word = this->left[this->left[0] != 0 ? 0 : 1];
			word &= word - 1;
			return *this;
		}
	};

	constexpr Iterator begin() const { return {this->words}; }
	constexpr Iterator end() const { return {}; }

	/**
	 * Get the first companies as the bits NewGRFs know.
	 * @return A bit for each of the first 15 companies.
	 */
	constexpr uint16_t OldBits() const { return static_cast<uint16_t>(this->words[0] & ((1U << OLD_MAX_COMPANIES) - 1)); }

private:
	static constexpr std::array<uint64_t, 2> ALL{UINT64_MAX, (uint64_t{1} << (MAX_COMPANIES - 64)) - 1}; ///< All companies.

	/**
	 * Get the bit of a company within its word.
	 * @param c The company.
	 * @return The bit.
	 */
	static constexpr uint64_t Bit(CompanyID c) { return uint64_t{1} << (c.base() % 64); }
};

struct Company;

struct CompanyManagerFace {
	uint style = 0; ///< Company manager face style.
	uint32_t bits = 0; ///< Company manager face bits, meaning is dependent on style.
	std::string style_label; ///< Face style label.
};

/** The reason why the company was removed. */
enum class CompanyRemoveReason : uint8_t {
	Manual, ///< The company is manually removed.
	Autoclean, ///< The company is removed due to autoclean.
	Bankrupt, ///< The company went belly-up.

	End, ///< Sentinel for end.

	None = Manual, ///< Dummy reason for actions that don't need one.
};

/** The action to do with Commands::CompanyControl. */
enum class CompanyCtrlAction : uint8_t {
	New, ///< Create a new company.
	NewAI, ///< Create a new AI company.
	Delete, ///< Delete a company.
};

/** The action to do with Commands::CompanyAllowListControl. */
enum class CompanyAllowListCtrlAction : uint8_t {
	AddKey, ///< Create a public key.
	RemoveKey, ///< Remove a public key.
	AllowAny, ///< Allow joining the company without a key.
	AllowListed, ///< Allow only listed keys to join the company.
};

#endif /* COMPANY_TYPE_H */
