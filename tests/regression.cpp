#include "ItemFilter.h"
#include "Hooking.h"
#include <cassert>
#include <filesystem>
#include <iostream>

static Unit item{};
static Unit* live = &item;
static int draws, palette, errors;
static void __stdcall draw(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t color, DrawMode) {
    ++draws;
    palette = color;
}
static Unit* __fastcall lookup(uint32_t id, UnitType type) {
    return type == UnitType::ITEM && id == item.dwUnitId ? live : nullptr;
}
static uint32_t quantity = 17;
static BOOL __stdcall noType(Unit*, ItemType) { return FALSE; }
static Unit* __stdcall noPlayer() { return nullptr; }
static uint32_t __stdcall statValue(const Unit*, Stat stat, uint16_t) {
    if (stat == Stat::MAXHP) return 42 << 8;
    if (stat == Stat::QUANTITY) return quantity;
    return 0;
}
static void __stdcall report(const wchar_t* text, TextColor) {
    ++errors;
    std::wcout << text << std::endl;
}
BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID);

static void testShutdown() {
    // Simulate the game's patch sites in a private buffer. Never execute it.
    auto buffer = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(buffer);
    BYTE initial[256]{};
    for (int i = 0; i < 256; ++i) initial[i] = static_cast<BYTE>(i);
    for (int cycle = 0; cycle < 3; ++cycle) {
        memcpy(buffer, initial, sizeof(initial));
        for (int i = 0; i < 13; ++i) Hooking::SetCall(buffer + i * 16, buffer + 256, 9);
        Hooking::SetJmp(buffer + 208, buffer + 256, 6);
        void* gateway = nullptr;
        Hooking::TrampolineHook(buffer + 224, buffer + 256, &gateway, 5);
        assert(gateway && !memcmp(gateway, initial + 224, 5));
        assert(buffer[0] == 0xE8 && buffer[208] == 0xE9 && buffer[224] == 0xE9);
        DllMain(nullptr, DLL_THREAD_DETACH, nullptr);
        assert(buffer[224] == 0xE9);
        DllMain(nullptr, DLL_PROCESS_DETACH, nullptr);
        assert(!memcmp(buffer, initial, sizeof(initial)));
        MEMORY_BASIC_INFORMATION info{};
        assert(VirtualQuery(gateway, &info, sizeof(info)) && info.State == MEM_FREE);
        assert(VirtualQuery(buffer, &info, sizeof(info)) && info.Protect == PAGE_READWRITE);
        Hooking::RestoreAll();
    }
    // A later plug-in has replaced our call. Preserve its bytes.
    Hooking::SetCall(buffer, buffer + 256, 5);
    memcpy(buffer, initial + 16, 5);
    Hooking::RestoreAll();
    assert(!memcmp(buffer, initial + 16, 5));
    assert(VirtualFree(buffer, 0, MEM_RELEASE));
    std::cout << "Shutdown checks passed" << std::endl;
}

int main(int argc, char** argv) {
    testShutdown();
    D2GFX_DrawSolidRectEx = draw;
    D2CLIENT_FindServerSideUnit = D2CLIENT_FindClientSideUnit = lookup;
    D2COMMON_STATLIST_GetUnitStatUnsigned = statValue;
    D2CLIENT_PrintGameString = report;
    item.dwUnitId = 99;
    item.dwUnitType = UnitType::ITEM;
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    auto render = [](Unit* ptr, int expected) {
        int before = draws;
        ItemFilter::DrawGroundItemRect(0, FALSE, ptr, 219, 183, 472, 227, 0, DrawMode::TRANS_50);
        assert(draws == before + 1 && palette == expected);
    };
    ItemFilter::RunRules(&item);
    auto& action = ITEM_ACTIONS[99];
    action.bBackgroundPaletteIndexSet = true;
    action.nBackgroundPaletteIndex = 42;
    render(reinterpret_cast<Unit*>(13), 0);
    render(reinterpret_cast<Unit*>(0x12345678), 0);
    render(&item, 42);
    live = nullptr;
    render(&item, 0);
    StatsCondition bow(L"\"+%d to Bow and Crossbow Skills\" = 0");
    bow.Initialize(1, {});
    assert(bow.Evaluate(&item) && errors == 0);
    assert(Parser::Parse(L"Stat(7)")->Evaluate(&item) == 42);
    assert(Parser::Parse(L"Min(0,7,3)")->Evaluate(&item) == 3);
    assert(Parser::Parse(L"MinIn(0,7,3)")->Evaluate(&item) == 0);
    assert(Parser::Parse(L"Max(0,7,3)")->Evaluate(&item) == 7);
    for (auto bad : {L"@", L"Stat()", L"1 >", L"1 2", L"\"oops", L"Min(1,2"}) {
        try { Parser::Parse(bad); assert(false); }
        catch (const std::logic_error&) {}
    }
    BOOL active = TRUE;
    D2CLIENT_UIVar_Game = &active;
    static DataTables data{};
    DataTables* tables = &data;
    D2COMMON_gpDataTables = &tables;
    static ItemDataTbl items{};
    D2COMMON_ItemDataTbl = &items;
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=./item.filter\n";
    std::ofstream("item.filter") << "Hide\n Stats @\nHide\n Typo 1\nShow\n Quantity\t17\n Mode 3\n";
    Configuration config;
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 1 && GlobalRules.at(5).Evaluate(&item));
    item.eItemAnimMode = ItemAnimationMode::BODY;
    assert(!GlobalRules.at(5).Evaluate(&item));
    static ItemData itemData{};
    item.pItemData = &itemData;
    D2COMMON_ITEMS_CheckItemTypeId = noType;
    D2CLIENT_GetPlayerUnit = noPlayer;
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    std::ofstream("item.filter") << "Show\n Quantity >= 10\n SetName {Name} [{Quantity}]\n SetDescription {Description}{Newline}Menge {Quantity}\n";
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 1);
    // Only the initial item packet runs rules. Later stack changes have no move packet.
    Unit* hover = &item;
    D2CLIENT_GetHoverItem = &hover;
    quantity = 0;
    ItemFilter::RunRules(&item);
    for (auto count : {0u, 1u, 9u, 10u, 17u, 250u, 249u, 10u, 9u, 0u}) {
        quantity = count;
        wchar_t name[125] = L"Stack";
        wchar_t desc[2048] = L"Info";
        if (count % 2) ItemFilter::GetItemDesc(desc);
        ItemFilter::HandleItemName(&item, name, 125);
        if (!(count % 2)) ItemFilter::GetItemDesc(desc);
        assert(name == (count >= 10 ? L"Stack [" + std::to_wstring(count) + L"]" : std::wstring(L"Stack")));
        assert(desc == (count >= 10 ? L"Info\nMenge " + std::to_wstring(count) : std::wstring(L"Info")));
        const auto& result = ITEM_ACTIONS.at(item.dwUnitId);
        assert(result.bItemNameSet == (count >= 10));
        assert(result.bItemDescSet == (count >= 10));
        if (count >= 10) {
            assert(result.wsItemName == L"{Name} [" + std::to_wstring(count) + L"]");
            assert(result.wsItemDesc == L"{Description}\nMenge " + std::to_wstring(count));
        }
    }
    std::wcout << L"Quantity checks passed" << std::endl;
    std::wcout << L"Regression tests passed" << std::endl;
    if (argc > 1) {
        std::filesystem::copy_file(argv[1], "item.filter", std::filesystem::copy_options::overwrite_existing);
        config.LoadSettings();
        std::wcout << GlobalRules.size() << L" rules, " << GlobalStyles.size() << L" styles" << std::endl;
    }
}
