#include <Windows.h>
#include <unordered_map>
#include "Action.h"
#include "D2Structs.h"
#include "D2Ptrs.h"
#include "ItemFilter.h"
#include "Globals.h"

typedef std::wstring(*TokenReplaceFunction)(ActionResult& action, Unit* pItem);

#define COLOR(STR, IDX) { L"{"#STR"}", ##IDX## }
static const utility::string_umap<std::wstring, std::wstring> COLOR_TO_STRING = {
	COLOR(White, TEXT_WHITE),
	COLOR(Red, TEXT_RED),
	COLOR(Green, TEXT_GREEN),
	COLOR(Blue, TEXT_BLUE),
	COLOR(Gold, TEXT_GOLD),
	COLOR(Gray, TEXT_GRAY),
	COLOR(Grey, TEXT_GRAY),
	COLOR(Black, TEXT_BLACK),
	COLOR(Tan, TEXT_TAN),
	COLOR(Orange, TEXT_ORANGE),
	COLOR(Yellow, TEXT_YELLOW),
	COLOR(Purple, TEXT_PURPLE),
	COLOR(Dark Green, TEXT_DARK_GREEN),
	//Glide Only
	COLOR(Coral, TEXT_CORAL),
	COLOR(Sage, TEXT_SAGE),
	COLOR(Teal, TEXT_TEAL),
	COLOR(Light Gray, TEXT_LIGHT_GRAY),
	COLOR(Light Grey, TEXT_LIGHT_GRAY)
};
#undef COLOR

#define COLOR(STR, IDX) { L#STR, ##IDX## }, { L"\""#STR"\"", ##IDX## } 
static const utility::string_umap<std::wstring, uint8_t> COLOR_TO_PALETTE_IDX = {
	COLOR(White, 0x20),
	COLOR(White, 0x20),
	COLOR(Red, 0x0A),
	COLOR(Green, 0x84),
	COLOR(Blue, 0x97),
	COLOR(Gold, 0x0D),
	COLOR(Gray, 0xD0),
	COLOR(Grey, 0xD0),
	COLOR(Black, 0x00),
	COLOR(Tan, 0x5A),
	COLOR(Orange, 0x60),
	COLOR(Yellow, 0x0C),
	COLOR(Purple, 0x9B),
	COLOR(Dark Green, 0x76),
	COLOR(Coral, 0x66),
	COLOR(Sage, 0x82),
	COLOR(Teal, 0xCB),
	COLOR(Light Gray, 0xD6),
	COLOR(Light Grey, 0xD6)
};
#undef COLOR

static std::wstring GetItemName(ActionResult& action, Unit* pItem) {
	if (action.bItemNameSet) {
		return action.wsItemName;
	} else {
		return L"{Name}";
	}
}

static std::wstring GetItemDesc(ActionResult& action, Unit* pItem) {
	if (action.bItemDescSet) {
		return action.wsItemDesc;
	} else {
		return  L"{Description}";
	}
}

static std::wstring GetItemLevel(ActionResult& action, Unit* pItem) {
	return std::to_wstring(pItem->pItemData->dwItemLevel);
}

static std::wstring GetPotionNumber(ActionResult& action, Unit* pItem) {
	if(D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::HEALING_POTION)
		|| D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::MANA_POTION)) {
		return GetItemCode(pItem).substr(2);
	}
	if (D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::REJUV_POTION)) {
		std::wstring code = GetItemCode(pItem);
		return code == L"rvl" ? L"2" : L"1";
	}
	if (D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::POTION)) {
		return L"1";
	}
	return L"";
}

static std::wstring GetRuneNumber(ActionResult& action, Unit* pItem) {
	if (D2COMMON_ITEMS_CheckItemTypeId(pItem, ItemType::RUNE)) {
		return std::to_wstring(std::stoi(GetItemCode(pItem).substr(1)));
	}
	return L"";
}

static std::wstring Newline(ActionResult& action, Unit* pItem) {
	return L"\n";
}

static std::wstring GetItemPrice(ActionResult& action, Unit* pItem) {
	action.usesQuantity = true; // vendor value may depend on the stack count
	int nPrice = 0;
	Unit* pPlayer = D2CLIENT_GetPlayerUnit();
	if (pItem != NULL && pPlayer != NULL) {
		nPrice = D2COMMON_ITEMS_GetTransactionCost(pPlayer, pItem, D2CLIENT_GetDifficulty(), D2CLIENT_GetQuestFlags(), 0x201, 1);
	}
	return std::to_wstring(nPrice);
}

static std::wstring GetItemQuantity(ActionResult& action, Unit* pItem) {
	action.usesQuantity = true;
	return std::to_wstring(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::QUANTITY, 0));
}

static std::wstring FormatRunewordList(const RunewordMatches& matches) {
	// D2 draws the first tooltip row at the bottom. Keep the highest-priority
	// pair there and wrap before a long entry. Color codes take no visible space.
	std::wstring result;
	size_t width = 0;
	unsigned entries = 0;
	for (const auto* hint : matches) {
		const auto length = hint->name.size() + 2 + hint->compact.size();
		if (entries && (entries == 2 || width + 3 + length > 50)) {
			result += L'\n';
			width = entries = 0;
		}
		if (entries) {
			result += L" " TEXT_GRAY L"| ";
			width += 3;
		}
		result += TEXT_WHITE;
		result += hint->name;
		result += L": " TEXT_ORANGE;
		result += hint->compact;
		width += length;
		++entries;
	}
	return result;
}

static void ReplaceItemTokens(std::wstring& result, Unit* item, const RunewordMatches* matches) {
	if (result.find(L"{Runeword") != result.npos) {
		const auto* hint = matches && !matches->empty() ? matches->front() : nullptr;
		if (result.find(L"{RunewordList}") != result.npos)
			replace(result, L"{RunewordList}", hint ? FormatRunewordList(*matches) : L"");
		replace(result, L"{Runeword}", hint ? hint->name : L"");
		replace(result, L"{RunewordRunes}", hint ? hint->runes : L"");
		replace(result, L"{RunewordInfo}", hint ? hint->name + L": " + hint->runes : L"");
	}
	const bool price = result.find(L"{BuyPrice}") != result.npos;
	const bool affordable = result.find(L"{Affordable}") != result.npos;
	const bool vendor = result.find(L"{VendorName}") != result.npos;
	if (price || affordable || vendor) {
		const auto offer = GetVendorOffer(item, price || affordable);
		if (vendor) replace(result, L"{VendorName}", offer.vendor < 0 ? L"-" : VendorsLookup.at(offer.vendor));
		if (price) replace(result, L"{BuyPrice}", offer.buyPrice < 0 ? L"-" : std::to_wstring(offer.buyPrice));
		if (affordable) replace(result, L"{Affordable}", offer.buyPrice < 0 ? L"-" : offer.affordable ? L"True" : L"False");
	}
	if (result.find(L"{Location}") != std::wstring::npos)
		replace(result, L"{Location}", LocationsLookup.at(GetLocation(item)));
	if (result.find(L"{LarzukSockets}") != std::wstring::npos) {
		const auto sockets = GetLarzukResult(item);
		replace(result, L"{LarzukSockets}", sockets.random ? L"1-2" : std::to_wstring(sockets.guaranteed));
	}
	if (result.find(L"{CraftLevel}") != std::wstring::npos)
		replace(result, L"{CraftLevel}", std::to_wstring(GetCraftLevel(item)));
	if (result.find(L"{MaxQuantity}") != std::wstring::npos)
		replace(result, L"{MaxQuantity}", std::to_wstring(GetMaxQuantity(item)));
	if (result.find(L"{InventoryQuantity}") != std::wstring::npos)
		replace(result, L"{InventoryQuantity}", std::to_wstring(GetInventoryQuantity(item)));
	if (result.find(L"{InventoryMaxQuantity}") != std::wstring::npos)
		replace(result, L"{InventoryMaxQuantity}", std::to_wstring(GetInventoryMaxQuantity(item)));
}

static std::wstring GetItemSockets(ActionResult& action, Unit* pItem) {
	return std::to_wstring(D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::ITEM_NUMSOCKETS, 0));
}


ColorTextAction::ColorTextAction(std::wstring_view value, ActionType type) : Action(value, type) {
	for (auto const& color : COLOR_TO_STRING) {
		replace(m_Value, color.first, color.second);
	}
}

PaletteIndexAction::PaletteIndexAction(std::wstring_view value, ActionType type) : Action(value, type) {
	if (auto search = COLOR_TO_PALETTE_IDX.find(m_Value); search != COLOR_TO_PALETTE_IDX.end()) {
		m_PaletteIndex = search->second;
	}
	else {
		size_t end = 0;
		const int color = std::stoi(m_Value, &end, 16);
		if (end != m_Value.size() || color < 0 || color > 255) throw std::invalid_argument("Invalid palette index");
		m_PaletteIndex = static_cast<uint8_t>(color);
	}
}


void HideAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bHide = true;
}

void ShowAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bHide = false;
}

void ContinueAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bContinue = true;
}

void SetStyleAction::SetResult(ActionResult& action, Unit* pItem) const {
	if (auto search = GlobalStyles.find(m_Value); search != GlobalStyles.end()) {
		for (const auto& act : search->second) {
			act->SetResult(action, pItem);
		}
	}
}

void SetNameAction::SetResult(ActionResult& action, Unit* pItem) const {
	static const utility::string_umap<std::wstring, TokenReplaceFunction> TOKEN_REPLACEMENT_FUNCTIONS = {
		{ L"{Name}", &GetItemName },
		{ L"{Sockets}", &GetItemSockets },
		{ L"{Price}", &GetItemPrice },
		{ L"{Quantity}", &GetItemQuantity },
		{ L"{Item Level}", &GetItemLevel },
		{ L"{Rune Number}", &GetRuneNumber },
		{ L"{Potion Number}", &GetPotionNumber },
		{ L"{Newline}", &Newline }
	};
	//we got here from a CONTINUE
	std::wstring result = m_Value;
	for (const auto& token : TOKEN_REPLACEMENT_FUNCTIONS) {
		if (result.find(token.first) != std::wstring::npos) replace(result, token.first, token.second(action, pItem));
	}
	ReplaceItemTokens(result, pItem, action.runewords);
	action.wsItemName = result;
	action.bItemNameSet = true;
}

void SetDescriptionAction::SetResult(ActionResult& action, Unit* pItem) const {
	static const utility::string_umap<std::wstring, TokenReplaceFunction> TOKEN_REPLACEMENT_FUNCTIONS = {
		{ L"{Description}", &GetItemDesc },
		{ L"{Sockets}", &GetItemSockets },
		{ L"{Price}", &GetItemPrice },
		{ L"{Quantity}", &GetItemQuantity },
		{ L"{Item Level}", &GetItemLevel },
		{ L"{Rune Number}", &GetRuneNumber },
		{ L"{Newline}", &Newline }
	};
	//we got here from a CONTINUE
	std::wstring result = m_Value;
	for (const auto& token : TOKEN_REPLACEMENT_FUNCTIONS) {
		if (result.find(token.first) != std::wstring::npos) replace(result, token.first, token.second(action, pItem));
	}
	ReplaceItemTokens(result, pItem, action.runewords);
	action.wsItemDesc = result;
	action.bItemDescSet = true;
}

void SetBackgroundColorAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bBackgroundPaletteIndexSet = true;
	action.nBackgroundPaletteIndex = m_PaletteIndex;
}

void SetInventoryColorAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bInvBackgroundPaletteIndexSet = true;
	action.nInvBackgroundPaletteIndex = m_PaletteIndex;
}

void SetBorderColorAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bBorderPaletteIndexSet = true;
	action.nBorderPaletteIndex = m_PaletteIndex;
}

ChatNotifyAction::ChatNotifyAction(std::wstring_view value) : Action(value, ActionType::CHAT_NOTIFY) {
	m_Expression = Parser::Parse(m_Value.c_str());
	m_Expression->SetVariables(0, {});
}

void ChatNotifyAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bChatAlert = m_Expression->Evaluate(pItem) != 0;
}

void PlayAlertAction::SetResult(ActionResult& action, Unit* pItem) const {
}

void MinimapIconAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.bMinimapIcon = true;
	action.nMinimapIconPaletteIndex = m_PaletteIndex;
}

void WeightAction::Initialize(uint32_t nLineNumber, const utility::string_umap<std::wstring, int32_t>& variables) {
	for (auto stat : CustomStats) {
		replace(m_Value, stat.first, stat.second);
	}
	m_Expression = Parser::Parse(m_Value.c_str());
	m_Expression->SetVariables(nLineNumber, variables);
}

void WeightAction::SetResult(ActionResult& action, Unit* pItem) const {
	action.nWeight += m_Expression->Evaluate(pItem);
}
