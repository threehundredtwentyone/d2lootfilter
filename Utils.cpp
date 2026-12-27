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

static_assert(offsetof(ItemsTxt, nStackable) == 0x132);
static_assert(offsetof(ItemData, pNextItem) == 0x64);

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
static void VisitBackpack(Visitor visit) {
    auto* player = D2CLIENT_GetPlayerUnit();
    auto* inv = player ? player->pInventory : nullptr;
    if (!inv) return;
    auto* current = inv->pFirstItem;
    // Bound traversal even if the client is updating the list.
    for (uint32_t i = 0; current && i < (std::min)(inv->dwItemCount, 4096u); ++i) {
        if (current->dwUnitType != UnitType::ITEM || !current->pItemData) break;
        const auto* data = current->pItemData;
        if (current != inv->pCursorItem &&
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
    VisitBackpack([&](Unit* current) {
        if (const auto capacity = ReadMaxQuantity(current)) {
            auto& stack = totals[current->dwLineId];
            stack.quantity += D2COMMON_STATLIST_GetUnitStatUnsigned(current, Stat::QUANTITY, 0);
            stack.capacity += capacity;
        }
    });
    return totals;
}

StackTotals ReadInventoryStacks(Unit* item) {
    if (!ReadMaxQuantity(item)) return {};
    StackTotals stack;
    VisitBackpack([&](Unit* current) {
        if (current->dwLineId == item->dwLineId) {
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

