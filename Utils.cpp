#include <Windows.h>
#include <cstdint>
#include <fstream>
#include <algorithm>
#include <cctype>
#include "Utils.h"
#include <vector>
#include <regex>
#include "D2Tables.h"
#include "D2Structs.h"
#include "D2Ptrs.h"
#include "mINI.h"
#include "Globals.h"

#pragma comment(lib, "Version.Lib")

#define D2SE_SETUP_FILE "D2SE_SETUP.ini"

D2Version InitGameVersion(LPCVOID pVersionResource) {
    UINT uLen;
    VS_FIXEDFILEINFO* ptFixedFileInfo;
    if (!VerQueryValue(pVersionResource, L"\\", (LPVOID*)&ptFixedFileInfo, &uLen))
        return D2Version::NONE;

    if (uLen == 0)
        return D2Version::ERR;

    WORD major = HIWORD(ptFixedFileInfo->dwFileVersionMS);
    WORD minor = LOWORD(ptFixedFileInfo->dwFileVersionMS);
    WORD revision = HIWORD(ptFixedFileInfo->dwFileVersionLS);
    WORD subrevision = LOWORD(ptFixedFileInfo->dwFileVersionLS);

    if (major != 1)
        return D2Version::ERR;
    if (minor == 0 && revision == 13 && subrevision == 60) return D2Version::V113c;
    if (minor == 14 && revision == 3 && subrevision == 71) return D2Version::V114d;
    if (minor == 0 && revision == 10 && subrevision == 39) return D2Version::V110f;
    return D2Version::ERR;
}

D2Version InitGameVersion() {
    mINI::INIFile file(D2SE_SETUP_FILE);
    mINI::INIStructure coredata;
    bool exists = std::filesystem::exists(D2SE_SETUP_FILE);

    if (!exists) {
        HMODULE hModule = GetModuleHandle(NULL);
        HRSRC hResInfo = FindResource(hModule, MAKEINTRESOURCE(VS_VERSION_INFO), RT_VERSION);
        if (!hResInfo) {
            return D2Version::ERR;
        }
        HGLOBAL hResData = LoadResource(hModule, hResInfo);
        if (!hResData) {
            return D2Version::ERR;
        }
        LPVOID pVersionResource = LockResource(hResData);
        D2Version version = InitGameVersion(pVersionResource);
        FreeResource(hResData);
        return version;
    }
    else {
        file.read(coredata);
        const auto& core = coredata["Protected"]["D2Core"];
        if (core == "1.10f") return D2Version::V110f;
        if (core == "1.13c") return D2Version::V113c;
        return D2Version::ERR;
    }
}

D2Version GetGameVersion() {
    static D2Version GameVersion = InitGameVersion();
    return GameVersion;
}

void LogFilterError(const std::wstring& message) {
    std::wofstream log("d2lootfilter-errors.log", std::ios::app);
    log << message << L'\n';
    PrintGameString(message.substr(0, 180), TextColor::RED);
}

void  PrintGameString(const std::wstring& wStr, TextColor color) {
    if (GetGameVersion() == D2Version::V114d || GetGameVersion() == D2Version::V110f) {
        D2CLIENT_PrintGameStringe_114d(wStr.c_str(), color);
    } else {
        D2CLIENT_PrintGameString(wStr.c_str(), color);
    }
}

Unit* FindUnitFromTable(uint32_t unitId, UnitType type) {
    UnitHashTable serverSideUnitTable = D2CLIENT_ServerSideUnitHashTables[static_cast<int32_t>(type)];
    Unit* unit = serverSideUnitTable.table[unitId];
    if (unit == NULL) {
        UnitHashTable clientSideUnitTable = D2CLIENT_ClientSideUnitHashTables[static_cast<int32_t>(type)];
        unit = clientSideUnitTable.table[unitId];
    }
    return unit;
}

Unit* FindUnit(uint32_t unitId, UnitType type) {
    Unit* unit = D2CLIENT_FindServerSideUnit(unitId, type);
    if (unit == NULL) {
        unit = D2CLIENT_FindClientSideUnit(unitId, type);
    }
    return unit;
}

uint32_t __fastcall GetDllOffset(uint32_t baseAddress, int offset) {
    if (!baseAddress) return 0;
    DEBUG_LOG(std::format(L"baseAddress: {}\n", baseAddress));
    DEBUG_LOG(std::format(L"offset: {}\n", offset));
    DEBUG_LOG(std::format(L"return: {}\n", baseAddress + offset));
    if (offset < 0)
        return (uint32_t)GetProcAddress((HMODULE)baseAddress, (LPCSTR)(-offset));
    return baseAddress + offset;
}

std::wstring_view ltrim(std::wstring_view s) {
	s.remove_prefix(std::distance(s.cbegin(), std::find_if(s.cbegin(), s.cend(),
		[](wchar_t c) {return !iswspace(c); })));

	return s;
}

std::wstring_view rtrim(std::wstring_view s) {
	s.remove_suffix(std::distance(s.crbegin(), std::find_if(s.crbegin(), s.crend(),
		[](wchar_t c) {return !iswspace(c); })));

	return s;
}

std::wstring_view trim(std::wstring_view s) {
	return ltrim(rtrim(s));
}

std::wstring ltrim_copy(std::wstring_view s) {
    return std::wstring(ltrim(s));
}

// trim from end (copying)
std::wstring rtrim_copy(std::wstring_view s) {
    return std::wstring(rtrim(s));
}

// trim from both ends (copying)
std::wstring trim_copy(std::wstring_view s) {
    return std::wstring(trim(s));
}

void replace(std::wstring& subject, std::wstring_view search, std::wstring_view replace) {
    size_t pos = 0;
    while ((pos = subject.find(search, pos)) != std::wstring_view::npos) {
        subject.replace(pos, search.length(), replace);
        pos += replace.length();
    }
}

std::vector<std::wstring> split(std::wstring_view stringToSplit, std::wstring_view regexPattern)
{
    std::vector<std::wstring> result;

    const std::wregex rgx(regexPattern.begin(), regexPattern.end());
    std::regex_token_iterator<std::wstring_view::iterator> iter(stringToSplit.begin(), stringToSplit.end(), rgx, -1);

    for (std::regex_token_iterator<std::wstring_view::iterator> end; iter != end; ++iter)
    {
        result.emplace_back(iter->str());
    }

    return result;
}

ItemsTxt* GetItemsTxt(Unit* pUnit) {
    return &D2COMMON_ItemDataTbl->pItemsTxt[pUnit->dwLineId];
}

ItemLocation ReadLocation(const Unit* item) {
    if (!item) return ItemLocation::Unknown;
    switch (item->eItemAnimMode) {
    case ItemAnimationMode::GROUND:
    case ItemAnimationMode::DROPPING: return ItemLocation::Ground;
    case ItemAnimationMode::BODY: return ItemLocation::Equipped;
    case ItemAnimationMode::BELT: return ItemLocation::Belt;
    case ItemAnimationMode::CURSOR: return ItemLocation::Cursor;
    case ItemAnimationMode::SOCKET: return ItemLocation::Socket;
    case ItemAnimationMode::INVENTORY: {
        const auto* data = item->pItemData;
        if (!data) return ItemLocation::Unknown;
        if ((item->dwFlagEx & static_cast<uint32_t>(UnitFlagEx::ISVENDORITEM)) ||
            (data->dwItemFlags & ItemFlags::INSTORE)) return ItemLocation::Vendor;
        switch (data->nInvPage) {
        case InventoryPage::INVENTORY: return ItemLocation::Inventory;
        case InventoryPage::STASH: return ItemLocation::Stash;
        case InventoryPage::CUBE: return ItemLocation::Cube;
        default: return ItemLocation::Unknown;
        }
    }
    default: return ItemLocation::Unknown;
    }
}

VendorOffer ReadVendorOffer(Unit* item, bool withPrice) {
    VendorOffer offer;
    offer.priceRequested = withPrice;
    const auto& shop = D2CLIENT_Shop;
    if (ReadLocation(item) != ItemLocation::Vendor || !shop.npc || !shop.npc->active ||
        !D2CLIENT_FindServerSideUnit) return offer;
    const auto id = shop.npc->unitId;
    const auto* npc = D2CLIENT_FindServerSideUnit(id, UnitType::MONSTER);
    if (!npc || npc->dwUnitId != id || npc->dwUnitType != UnitType::MONSTER ||
        !VendorsLookup.contains(npc->dwLineId)) return offer;
    offer.vendor = npc->dwLineId;
    if (!withPrice || !shop.gambling || !D2CLIENT_GetPlayerUnit || !D2CLIENT_GetQuestFlags ||
        !D2CLIENT_GetDifficulty || !D2COMMON_ITEMS_GetTransactionCost ||
        !D2COMMON_STATLIST_GetUnitStatUnsigned) return offer;

    auto* player = D2CLIENT_GetPlayerUnit();
    auto* quests = D2CLIENT_GetQuestFlags();
    if (!player || !quests) return offer;
    // Match the native shop tooltip. Transaction 1 is the existing sell price.
    const int price = D2COMMON_ITEMS_GetTransactionCost(player, item, D2CLIENT_GetDifficulty(),
        quests, offer.vendor, *shop.gambling ? 2 : 0);
    if (price < 0) return offer;
    offer.buyPrice = price;
    const uint64_t gold = D2COMMON_STATLIST_GetUnitStatUnsigned(player, Stat::GOLD, 0);
    const uint64_t bank = D2COMMON_STATLIST_GetUnitStatUnsigned(player, Stat::GOLDBANK, 0);
    offer.affordable = gold + bank >= static_cast<uint64_t>(price);
    return offer;
}

VendorOffer GetVendorOffer(Unit* item, bool withPrice) {
    // Record location even on a failed condition. A purchase can move an item
    // from shop to backpack without changing its animation mode.
    if (!item || GetLocation(item) != static_cast<int32_t>(ItemLocation::Vendor)) return {};
    auto it = ITEM_ACTIONS.find(item->dwUnitId);
    if (it == ITEM_ACTIONS.end()) return ReadVendorOffer(item, withPrice);
    auto& offer = it->second.offer;
    if (!offer || (withPrice && !offer->priceRequested)) offer = ReadVendorOffer(item, withPrice);
    return *offer;
}

static_assert(sizeof(ItemTypesTxt) == 0xE4 && offsetof(ItemTypesTxt, nMaxSock1) == 0x1A);
static_assert(offsetof(ItemsTxt, nGemSockets) == 0x138);

// -1 excludes unsuitable or occupied items. Zero is reserved for potential
// bases, so an occupied socket can never be mistaken for an unsocketed item.
int ReadBaseSockets(const Unit* item) {
    const auto* data = item ? item->pItemData : nullptr;
    const auto* rows = D2COMMON_ItemDataTbl;
    if (!data || data->dwRarity < ItemRarity::INFERIOR || data->dwRarity > ItemRarity::SUPERIOR ||
        (data->dwItemFlags & ItemFlags::RUNEWORD) || !rows || !rows->pItemsTxt ||
        rows->nItemsTxtRecordCount <= 0 || item->dwLineId >= static_cast<uint32_t>(rows->nItemsTxtRecordCount) ||
        rows->pItemsTxt[item->dwLineId].nQuest) return -1;
    const auto* inventory = item->pInventory;
    if (inventory && (inventory->pFirstItem || inventory->dwItemCount)) return -1;
    const auto count = D2COMMON_STATLIST_GetUnitStatUnsigned(item, Stat::ITEM_NUMSOCKETS, 0);
    if (count > 6 || (!count && (data->dwItemFlags & ItemFlags::SOCKETED))) return -1;
    return static_cast<int>(count);
}

LarzukResult ReadLarzukSockets(const Unit* item) {
    const auto* data = item ? item->pItemData : nullptr;
    const auto* rows = D2COMMON_ItemDataTbl;
    const auto* tables = D2COMMON_gpDataTables ? *D2COMMON_gpDataTables : nullptr;
    if (!data || !data->dwItemLevel || (data->dwItemFlags & (ItemFlags::SOCKETED | ItemFlags::RUNEWORD)) ||
        !rows || !rows->pItemsTxt || rows->nItemsTxtRecordCount <= 0 ||
        item->dwLineId >= static_cast<uint32_t>(rows->nItemsTxtRecordCount) ||
        !tables || !tables->pItemTypesTxt) return {};

    const auto& base = rows->pItemsTxt[item->dwLineId];
    const auto type = static_cast<int>(base.wType[0]);
    if (!base.nGemSockets || !base.nHasInv || base.nQuest || type >= tables->nItemTypesTxtRecordCount ||
        D2COMMON_STATLIST_GetUnitStatUnsigned(item, Stat::ITEM_NUMSOCKETS, 0)) return {};
    const auto& caps = tables->pItemTypesTxt[type];
    const int limit = data->dwItemLevel <= 25 ? caps.nMaxSock1 :
        data->dwItemLevel <= 40 ? caps.nMaxSock25 : caps.nMaxSock40;
    const int sockets = (std::min)({limit, int(base.nGemSockets), base.nInvWidth * base.nInvHeight, 6});
    if (sockets <= 0) return {};
    switch (data->dwRarity) {
    case ItemRarity::INFERIOR:
    case ItemRarity::NORMAL:
    case ItemRarity::SUPERIOR: return { sockets };
    case ItemRarity::MAGIC: return { 1, sockets >= 2 };
    case ItemRarity::RARE:
    case ItemRarity::SET:
    case ItemRarity::UNIQUE:
    case ItemRarity::CRAFT: return { 1 };
    default: return {};
    }
}

int32_t ReadCharacterLevel() {
    const auto* player = D2CLIENT_GetPlayerUnit ? D2CLIENT_GetPlayerUnit() : nullptr;
    return player ? D2COMMON_STATLIST_GetUnitStatUnsigned(player, Stat::LEVEL, 0) : 0;
}

int32_t ReadCraftLevel(const Unit* item, int32_t characterLevel) {
    if (!item || !item->pItemData || !item->pItemData->dwItemLevel || characterLevel <= 0) return 0;
    // The game truncates each half separately.
    return characterLevel / 2 + item->pItemData->dwItemLevel / 2;
}

// Remember failed conditions too, so subsequent moves and level-ups can
// activate rules which did not match when the item first appeared.
int32_t GetLocation(Unit* item) {
    const auto result = ReadLocation(item);
    if (item) {
        if (auto it = ITEM_ACTIONS.find(item->dwUnitId); it != ITEM_ACTIONS.end())
            it->second.location = result;
    }
    return static_cast<int32_t>(result);
}

LarzukResult GetLarzukResult(Unit* item) {
    const auto result = ReadLarzukSockets(item);
    if (item) {
        if (auto it = ITEM_ACTIONS.find(item->dwUnitId); it != ITEM_ACTIONS.end())
            it->second.larzuk = result;
    }
    return result;
}

int32_t GetLarzukSockets(Unit* item) { return GetLarzukResult(item).guaranteed; }

int32_t GetCraftLevel(Unit* item) {
    const auto result = ReadCraftLevel(item, ReadCharacterLevel());
    if (item) {
        if (auto it = ITEM_ACTIONS.find(item->dwUnitId); it != ITEM_ACTIONS.end())
            it->second.craftLevel = result;
    }
    return result;
}

static_assert(offsetof(ItemsTxt, nStackable) == 0x132);
static_assert(offsetof(ItemData, pNextItem) == 0x64);

namespace {
    struct TomePair {
        uint32_t scroll = UINT32_MAX;
        uint32_t tome = UINT32_MAX;
    };
    TomePair portal, identify;
    enum Potion : uint8_t { Other, Health, Mana, Rejuvenation, Stamina, Antidote, Thawing };
    std::vector<Potion> potions;
    std::vector<uint32_t> potionLines;
    bool watchBelt = false;

    Potion Classify(std::string_view code) {
        if (code[2] >= '1' && code[2] <= '5') {
            if (code.starts_with("hp")) return Health;
            if (code.starts_with("mp")) return Mana;
        }
        if (code == "rvs" || code == "rvl") return Rejuvenation;
        if (code == "vps") return Stamina;
        if (code == "yps") return Antidote;
        if (code == "wms") return Thawing;
        return Other;
    }

    struct Belt {
        int rows = 1;
        struct Slot { Potion kind = Other; bool occupied = false; };
        Slot slots[16]{};
        void add(Unit* unit) {
            const auto line = unit->dwLineId;
            if (unit->eItemAnimMode == ItemAnimationMode::BODY && unit->pItemData->nBodyLoc == 8 &&
                line < potions.size()) {
                const std::string_view code(GetItemsTxt(unit)->szCode, 3);
                rows = (code == "lbl" || code == "vbl") ? 2 :
                    (code == "mbl" || code == "tbl") ? 3 : 4;
            } else if (unit->eItemAnimMode == ItemAnimationMode::BELT && unit->pStaticPath) {
                int slot = unit->pStaticPath->nXPos;
                if (slot >= 0 && slot < 16)
                    slots[slot] = {line < potions.size() ? potions[line] : Other, true};
            }
        }
        StackTotals totals(Potion kind) const {
            StackTotals result;
            for (int col = 0; col < 4; ++col) {
                // Reserve empty columns. The bottom slot determines the family.
                if (slots[col].kind != kind) continue;
                for (int i = col; i < 4 * rows; i += 4) {
                    if (slots[i].kind == kind) ++result.quantity;
                    if (!slots[i].occupied) ++result.capacity;
                }
            }
            result.capacity += result.quantity;
            return result;
        }
    };
}

bool IsBeltPotion(uint32_t line) {
    return line < potions.size() && potions[line] != Other;
}

// Resolve mod-specific row numbers once on filter load. Only inventory
// queries follow this mapping. Code, Type, Quantity and MaxQuantity do not.
void IndexInventoryItems() {
    // Allocate before clearing the live index so a failed load keeps it intact.
    const auto* table = D2COMMON_ItemDataTbl;
    if (table && table->pItemsTxt && table->nItemsTxtRecordCount > 0) {
        potions.reserve(table->nItemsTxtRecordCount);
        potionLines.reserve(table->nItemsTxtRecordCount);
    }
    portal = identify = TomePair{};
    potions.clear();
    potionLines.clear();
    watchBelt = false;
    if (!table || !table->pItemsTxt || table->nItemsTxtRecordCount <= 0) return;
    potions.resize(table->nItemsTxtRecordCount);
    for (int i = 0; i < table->nItemsTxtRecordCount; ++i) {
        const char* code = table->pItemsTxt[i].szCode;
        if (code[3] != ' ' && code[3] != 0) continue;
        const std::string_view id(code, 3);
        if (id == "tsc") portal.scroll = i;
        else if (id == "tbk") portal.tome = i;
        else if (id == "isc") identify.scroll = i;
        else if (id == "ibk") identify.tome = i;
        else if (auto kind = Classify(id); kind != Other) {
            potions[i] = kind;
            potionLines.push_back(i);
        }
    }
}

uint32_t InventoryLine(uint32_t line) {
    if (line == portal.scroll) return portal.tome;
    if (line == identify.scroll) return identify.tome;
    return line;
}

int32_t ReadMaxQuantity(Unit* item) {
    auto* table = D2COMMON_ItemDataTbl;
    if (!item || !table || !table->pItemsTxt || table->nItemsTxtRecordCount <= 0 ||
        item->dwLineId >= static_cast<uint32_t>(table->nItemsTxtRecordCount)) return 0;
    const auto* row = GetItemsTxt(item);
    if (!row->nStackable) return 0;
    const auto bonus = static_cast<int32_t>(D2COMMON_STATLIST_GetUnitStatUnsigned(item, Stat::ITEM_EXTRA_STACK, 0));
    return static_cast<int32_t>(std::clamp<int64_t>(int64_t(row->dwMaxStack) + bonus, 0, 511));
}

template<class Visitor>
static void VisitBackpack(Visitor visit, Belt* belt = nullptr) {
    auto* player = D2CLIENT_GetPlayerUnit();
    auto* inv = player ? player->pInventory : nullptr;
    if (!inv) return;
    auto* current = inv->pFirstItem;
    // Bound traversal even if the client is updating the list.
    for (uint32_t i = 0; current && i < (std::min)(inv->dwItemCount, 4096u); ++i) {
        if (current->dwUnitType != UnitType::ITEM || !current->pItemData) break;
        const auto* data = current->pItemData;
        if (belt && current != inv->pCursorItem) belt->add(current);
        if (current->dwLineId != portal.scroll && current->dwLineId != identify.scroll &&
            current != inv->pCursorItem &&
            current->eItemAnimMode == ItemAnimationMode::INVENTORY &&
            data->nInvPage == InventoryPage::INVENTORY) {
            visit(current);
        }
        if (current == inv->pLastItem || current == data->pNextItem) break;
        current = data->pNextItem;
    }
}

InventoryTotals ReadBackpack() {
    InventoryTotals totals;
    Belt belt;
    VisitBackpack([&](Unit* current) {
        if (IsBeltPotion(current->dwLineId)) return;
        if (const auto capacity = ReadMaxQuantity(current)) {
            auto& stack = totals[current->dwLineId];
            stack.quantity += D2COMMON_STATLIST_GetUnitStatUnsigned(current, Stat::QUANTITY, 0);
            stack.capacity += capacity;
        }
    }, watchBelt ? &belt : nullptr);
    if (watchBelt) {
        for (auto line : potionLines) {
            auto value = belt.totals(potions[line]);
            if (value.capacity) totals[line] = value;
        }
    }
    return totals;
}

StackTotals ReadInventoryStacks(Unit* item) {
    if (!item) return {};
    if (IsBeltPotion(item->dwLineId)) {
        watchBelt = true;
        Belt belt;
        VisitBackpack([](Unit*) {}, &belt);
        return belt.totals(potions[item->dwLineId]);
    }
    const auto line = InventoryLine(item->dwLineId);
    if (line == UINT32_MAX || (line == item->dwLineId && !ReadMaxQuantity(item))) return {};
    StackTotals stack;
    VisitBackpack([&](Unit* current) {
        if (current->dwLineId == line) {
            stack.quantity += D2COMMON_STATLIST_GetUnitStatUnsigned(current, Stat::QUANTITY, 0);
            stack.capacity += ReadMaxQuantity(current);
        }
    });
    return stack;
}

// Record only dependencies actually evaluated, including failed conditions.
int32_t GetMaxQuantity(Unit* item) {
    auto it = ITEM_ACTIONS.find(item->dwUnitId);
    if (it == ITEM_ACTIONS.end()) return ReadMaxQuantity(item);
    auto& value = it->second.maxQuantity;
    if (!value) value = ReadMaxQuantity(item);
    return *value;
}

static StackTotals GetInventoryStacks(Unit* item) {
    auto it = ITEM_ACTIONS.find(item->dwUnitId);
    if (it == ITEM_ACTIONS.end()) return ReadInventoryStacks(item);
    auto& value = it->second.inventoryStacks;
    if (!value) value = ReadInventoryStacks(item);
    return *value;
}

int32_t GetInventoryQuantity(Unit* item) { return GetInventoryStacks(item).quantity; }
int32_t GetInventoryMaxQuantity(Unit* item) { return GetInventoryStacks(item).capacity; }

std::wstring GetItemCode(Unit* pUnit) {
    ItemsTxt* pItemTxt = GetItemsTxt(pUnit);
    std::wstring wCode = std::wstring(4, L' ');
    mbstowcs(&wCode[0], pItemTxt->szCode, 4);
    wCode = trim(wCode);
    return wCode;
}

int32_t GetQualityLevel(Unit* pItem) {
    ItemsTxt* pItemTxt = GetItemsTxt(pItem);
    int32_t quality = -1;
    if (pItemTxt->dwCode == pItemTxt->dwUltraCode) {
        quality = 2;
    }
    else if (pItemTxt->dwCode == pItemTxt->dwUberCode) {
        quality = 1;
    }
    else if (pItemTxt->dwCode == pItemTxt->dwNormCode) {
        quality = 0;
    }
    return quality;
}

