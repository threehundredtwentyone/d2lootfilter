#include "Condition.h"
#include "Configuration.h"
#include "Utils.h"
#include "Globals.h"
#include <algorithm>

bool CodeCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(GetItemsTxt(pItem)->dwCode);
	return m_Expression->Evaluate(pItem);
}

void CodeCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool TypeCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(GetItemsTxt(pItem)->dwCode);
	return m_Expression->Evaluate(pItem);
}

void TypeCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool PlayerClassCondition::Evaluate(Unit* pItem) {
	Unit* pUnit = D2CLIENT_GetPlayerUnit();
	m_Left.SetValue(static_cast<int32_t>(pUnit->dwClassId));
	return m_Expression->Evaluate(pItem);
}

void PlayerClassCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool ClassCondition::Evaluate(Unit* pItem) {
	return m_Expression->Evaluate(pItem);
}

void ClassCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::ParseCall(m_Value.c_str(), Token::CLASS);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool RarityCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(static_cast<int32_t>(pItem->pItemData->dwRarity));
	return m_Expression->Evaluate(pItem);
}

void RarityCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool EtherealCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue((pItem->pItemData->dwItemFlags & ItemFlags::ETHEREAL) == ItemFlags::ETHEREAL);
	return m_Expression->Evaluate(pItem);
}

void EtherealCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool RunewordCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue((pItem->pItemData->dwItemFlags & ItemFlags::RUNEWORD) == ItemFlags::RUNEWORD);
	return m_Expression->Evaluate(pItem);
}

void RunewordCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

// Compile the requested names into copies owned by the candidate filter.
// No pointers into the game's tables survive a reload or a game change.
void RunewordBaseCondition::Initialize(uint32_t, const utility::string_umap<std::wstring, int32_t>&) {
	const auto* table = D2COMMON_GetRunewordTable ? D2COMMON_GetRunewordTable() : nullptr;
	const auto* items = D2COMMON_ItemDataTbl;
	const auto* types = D2COMMON_gpDataTables ? *D2COMMON_gpDataTables : nullptr;
	if (!table || !table->rows || table->count <= 0 || table->count > 65536 ||
		!items || !items->pItemsTxt || !types || !types->pItemTypesTxt ||
		!D2COMMON_ITEMS_CheckItemTypeId || !D2LANG_GetStringFromTblIndex)
		throw std::invalid_argument("Runeword tables unavailable (requires 1.13c)");

	auto readTypes = [&](const auto& source, std::vector<ItemType>& dest) {
		for (const auto type : source) {
			if (type == ItemType::NONE_1) break;
			if (static_cast<int>(type) >= types->nItemTypesTxtRecordCount)
				throw std::invalid_argument("Invalid runeword item type");
			dest.push_back(type);
		}
	};

	// A named priority list can end with Any. Include each recipe only once.
	std::vector<bool> included(table->count);
	std::wstring_view list = trim(m_Value);
	if (list.starts_with(L"=")) list = trim(list.substr(list.starts_with(L"==") ? 2 : 1));
	for (;;) {
		const auto comma = list.find(L',');
		auto token = trim(list.substr(0, comma));
		if (token.size() >= 2 && token.front() == '"' && token.back() == '"')
			token = trim(token.substr(1, token.size() - 2));
		if (token.empty() || token.find(L'"') != token.npos)
			throw std::invalid_argument("Expected a runeword name or a comma-separated list");
		const std::wstring requested(token);
		const bool any = !_wcsicmp(requested.c_str(), L"Any");
		bool known = false;
		for (int index = 0; index < table->count; ++index) {
			const auto& row = table->rows[index];
			if (!row.complete) continue;
			const auto len = strnlen(row.name, sizeof(row.name));
			std::wstring name(row.name, row.name + len);
			const auto* localized = row.stringId && row.stringId != 0xFFFF ?
				D2LANG_GetStringFromTblIndex(row.stringId) : nullptr;
			if (!any && _wcsicmp(name.c_str(), requested.c_str()) &&
				(!localized || _wcsicmp(localized, requested.c_str()))) continue;
			known = true;
			// A server-only recipe can be named in a portable profile, but
			// it cannot match until the game has enabled it locally.
			if (row.serverOnly || included[index]) continue;
			included[index] = true;
			Recipe recipe;
			recipe.hint.name = localized && *localized ? localized : name;
			readTypes(row.allowed, recipe.allowed);
			readTypes(row.excluded, recipe.excluded);
			for (int id : row.runes) {
				if (id <= 0) break;
				if (id >= items->nItemsTxtRecordCount) throw std::invalid_argument("Invalid runeword ingredient");
				const auto* text = D2LANG_GetStringFromTblIndex(items->pItemsTxt[id].wNameStr);
				if (!text || !*text) throw std::invalid_argument("Missing rune name");
				std::wstring_view rune(text);
				if (rune.ends_with(L" Rune")) rune.remove_suffix(5);
				if (recipe.sockets) recipe.hint.runes += L" + ";
				recipe.hint.runes += rune;
				if (rune.ends_with(L"-Rune")) rune.remove_suffix(5);
				if (rune.starts_with(L"Rune ")) rune.remove_prefix(5);
				recipe.hint.compact += rune;
				++recipe.sockets;
			}
			if (!recipe.allowed.empty() && recipe.sockets && !recipe.hint.name.empty())
				recipes.push_back(std::move(recipe));
		}
		if (!known) throw FilterError{ L"Unknown or incomplete runeword: " + requested };
		if (comma == list.npos) break;
		list.remove_prefix(comma + 1);
	}
}

bool RunewordBaseCondition::Evaluate(Unit* item) {
	matches.clear();
	if (!item || recipes.empty()) return false;
	int sockets = ReadBaseSockets(item);
	if (auto it = ITEM_ACTIONS.find(item->dwUnitId); it != ITEM_ACTIONS.end())
		it->second.baseSockets = sockets;
	if (m_Type == ConditionType::RUNEWORD_POTENTIAL) {
		if (sockets != 0) return false;
		sockets = GetLarzukSockets(item);
	}
	if (sockets <= 0) return false;
	const auto applies = [item](ItemType type) { return D2COMMON_ITEMS_CheckItemTypeId(item, type) != FALSE; };
	for (const auto& recipe : recipes) {
		if (recipe.sockets != sockets ||
			std::any_of(recipe.excluded.begin(), recipe.excluded.end(), applies) ||
			!std::any_of(recipe.allowed.begin(), recipe.allowed.end(), applies)) continue;
		matches.push_back(&recipe.hint);
	}
	return !matches.empty();
}

bool PrefixCondition::Evaluate(Unit* pItem) {
	uint8_t isIdentified = (pItem->pItemData->dwItemFlags & ItemFlags::IDENTIFIED) == ItemFlags::IDENTIFIED;
	if (!isIdentified) {
		return false;
	}
	for (auto& prefix : pItem->pItemData->wMagicPrefix) {
		m_Left.SetValue(prefix);
		if (m_Expression->Evaluate(pItem)) {
			return true;
		}
	}
	return false;
}

void PrefixCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool SuffixCondition::Evaluate(Unit* pItem) {
	uint8_t isIdentified = (pItem->pItemData->dwItemFlags & ItemFlags::IDENTIFIED) == ItemFlags::IDENTIFIED;
	if (!isIdentified) {
		return false;
	}
	for (auto& prefix : pItem->pItemData->wMagicSuffix) {
		m_Left.SetValue(prefix);
		if (m_Expression->Evaluate(pItem)) {
			return true;
		}
	}
	return false;
}

void SuffixCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool ItemLevelCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(pItem->pItemData->dwItemLevel);
	return m_Expression->Evaluate(pItem);
}

void ItemLevelCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool QualityCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(GetQualityLevel(pItem));
	return m_Expression->Evaluate(pItem);
}

void QualityCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool AreaLevelCondition::Evaluate(Unit* pItem) {
	return false;
}

void AreaLevelCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool CharacterLevelCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2COMMON_STATLIST_GetUnitStatUnsigned(D2CLIENT_GetPlayerUnit(), Stat::LEVEL, 0));
	return m_Expression->Evaluate(pItem);
}

void CharacterLevelCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool DifficultyCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2CLIENT_GetDifficulty());
	return m_Expression->Evaluate(pItem);
}

void DifficultyCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	// Resolve difficulty names without changing the case of global expressions.
	auto values = variables;
	const wchar_t* names[] = { L"Normal", L"Nightmare", L"Hell" };
	for (size_t pos = 0; pos < m_Value.size();) {
		if (!iswalpha(m_Value[pos])) { ++pos; continue; }
		const auto start = pos;
		while (pos < m_Value.size() && iswalpha(m_Value[pos])) ++pos;
		const auto word = m_Value.substr(start, pos - start);
		for (int level = 0; level < 3; ++level)
			if (!_wcsicmp(word.c_str(), names[level])) values[word] = level;
	}
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, values);
};

bool RuneCondition::Evaluate(Unit* pItem) {
	if (!D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::RUNE)) {
		return false;
	}
	int nRuneNumber = std::stoi(std::string(&GetItemsTxt(pItem)->szCode[1], 3));
	m_Left.SetValue(nRuneNumber);
	return m_Expression->Evaluate(pItem);
}

void RuneCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool IdCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(pItem->dwLineId);
	return m_Expression->Evaluate(pItem);
}

void IdCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool GoldCondition::Evaluate(Unit* pItem) {
	if (!D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::GOLD)) {
		return false;
	}
	m_Left.SetValue(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::GOLD, 0));
	return m_Expression->Evaluate(pItem);
}

void GoldCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool StatsCondition::Evaluate(Unit* pItem) {
	return m_Expression->Evaluate(pItem);
}

void StatsCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	for (const auto& stat : CustomStats) {
		replace(m_Value, stat.first, stat.second);
	}
	m_Expression = Parser::Parse(m_Value.c_str());
	m_Expression->SetVariables(nLineNumber, variables);
};

bool DefenseCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::ARMORCLASS, 0));
	return m_Expression->Evaluate(pItem);
}

void DefenseCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool ArmorCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::ANY_ARMOR));
	return m_Expression->Evaluate(pItem);
}

void ArmorCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool WeaponCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::WEAPON));
	return m_Expression->Evaluate(pItem);
}

void WeaponCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool VendorCondition::Evaluate(Unit* item) {
	const bool nameOnly = m_Type == ConditionType::VENDORNAME;
	const auto offer = GetVendorOffer(item, !nameOnly);
	// Missing information must never satisfy "Affordable False", a low
	// price threshold or a negated vendor name.
	if (offer.vendor < 0 || (!nameOnly && offer.buyPrice < 0)) {
		m_Left.SetValue(-1);
		return false;
	}
	m_Left.SetValue(nameOnly ? offer.vendor : m_Type == ConditionType::BUYPRICE ? offer.buyPrice : int(offer.affordable));
	return m_Expression->Evaluate(item);
}

bool PriceCondition::Evaluate(Unit* pItem) {
	Unit* pPlayer = D2CLIENT_GetPlayerUnit();
	if (pItem != NULL && pPlayer != NULL) {
		if (auto it = ITEM_ACTIONS.find(pItem->dwUnitId); it != ITEM_ACTIONS.end())
			it->second.usesQuantity = true;
		int nPrice = D2COMMON_ITEMS_GetTransactionCost(pPlayer, pItem, D2CLIENT_GetDifficulty(), D2CLIENT_GetQuestFlags(), 0x201, 1);
		m_Left.SetValue(nPrice);
		return m_Expression->Evaluate(pItem);
	}
	return false;
}

void PriceCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool QuantityCondition::Evaluate(Unit* pItem) {
	switch (m_Type) {
	case ConditionType::MAXQUANTITY: m_Left.SetValue(GetMaxQuantity(pItem)); break;
	case ConditionType::INVENTORYQUANTITY: m_Left.SetValue(GetInventoryQuantity(pItem)); break;
	case ConditionType::INVENTORYMAXQUANTITY: m_Left.SetValue(GetInventoryMaxQuantity(pItem)); break;
	default:
		if (auto it = ITEM_ACTIONS.find(pItem->dwUnitId); it != ITEM_ACTIONS.end())
			it->second.usesQuantity = true;
		m_Left.SetValue(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::QUANTITY, 0));
		break;
	}
	return m_Expression->Evaluate(pItem);
}

void QuantityCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool ModeCondition::Evaluate(Unit* pItem) {
	if (auto it = ITEM_ACTIONS.find(pItem->dwUnitId); it != ITEM_ACTIONS.end())
		it->second.evaluatedMode = pItem->eItemAnimMode;
	m_Left.SetValue(static_cast<int32_t>(pItem->eItemAnimMode));
	return m_Expression->Evaluate(pItem);
}

void ModeCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool IdentifiedCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue((pItem->pItemData->dwItemFlags & ItemFlags::IDENTIFIED) == ItemFlags::IDENTIFIED);
	return m_Expression->Evaluate(pItem);
}

void IdentifiedCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool SocketsCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::ITEM_NUMSOCKETS, 0));
	return m_Expression->Evaluate(pItem);
}

void SocketsCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool WidthCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(GetItemsTxt(pItem)->nInvWidth);
	return m_Expression->Evaluate(pItem);
}

void WidthCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool HeightCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(GetItemsTxt(pItem)->nInvHeight);
	return m_Expression->Evaluate(pItem);
}

void HeightCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool RandomCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(rand() % 100);	//random between 0-99
	return m_Expression->Evaluate(pItem);
}

void RandomCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool OwnedCondition::Evaluate(Unit* pItem) {
	//only check set/unique items for duplicates
	if (pItem->pItemData->dwRarity != ItemRarity::SET
		&& pItem->pItemData->dwRarity != ItemRarity::UNIQUE) {
		return false;
	}

	Unit* pPlayer = D2CLIENT_GetPlayerUnit();
	if (!pPlayer || !pPlayer->pInventory) {
		return false;
	}

	int32_t unitId = pItem->dwUnitId;
	int32_t fileIndex = pItem->pItemData->dwFileIndex;
	ItemRarity rarity = pItem->pItemData->dwRarity;
	int value = 0;
	
	for (int i = 0; i < 128; i++) {
		Unit* pOtherItem = FindUnitFromTable(i, UnitType::ITEM);
		while (pOtherItem) {
			if (pOtherItem->pItemData->dwRarity != ItemRarity::SET
				&& pOtherItem->pItemData->dwRarity != ItemRarity::UNIQUE) {
				pOtherItem = pOtherItem->pRoomNext;
				continue;
			}
			if (fileIndex == pOtherItem->pItemData->dwFileIndex
				&& pItem->pItemData->dwRarity == pOtherItem->pItemData->dwRarity
				&& unitId != pOtherItem->dwUnitId) {
				value = 1;
				break;
			}
			pOtherItem = pOtherItem->pRoomNext;
		}
		if (value == 1) {
			break;
		}
	}

	m_Left.SetValue(value);
	return m_Expression->Evaluate(pItem);
}

void OwnedCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
};

bool HasWeightCondition::Evaluate(Unit* pItem) {
	m_Left.SetValue(ITEM_ACTIONS[pItem->dwUnitId].nWeight);
	return m_Expression->Evaluate(pItem);
}

void HasWeightCondition::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	m_Expression = Parser::Parse(m_Value.c_str(), &m_Left);
	m_Expression->SetVariables(nLineNumber, variables);
}
