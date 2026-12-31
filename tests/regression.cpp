#include "ItemFilter.h"
#include "Hooking.h"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <chrono>

static Unit item{};
static Unit* live = &item;
static int draws, palette, errors;
static std::wstring lastStatus, lastError, lastMissing;
static std::vector<std::wstring> labelMessages;
static unsigned infoCount;
static void __stdcall draw(uint32_t, uint32_t, uint32_t, uint32_t, uint8_t color, DrawMode) {
    ++draws;
    palette = color;
}
static Unit* __fastcall lookup(uint32_t id, UnitType type) {
    return type == UnitType::ITEM && id == item.dwUnitId ? live : nullptr;
}
static uint32_t quantity = 17;
static uint32_t characterLevel = 0, socketCount = 0;
static uint32_t pocketGold = 0, stashGold = 0;
static BOOL __stdcall noType(Unit*, ItemType) { return FALSE; }
static Unit* __stdcall noPlayer() { return nullptr; }
static Unit player{}, stacks[7]{};
static Unit* __stdcall getPlayer() { return &player; }
static wchar_t* __fastcall keyName(uint16_t i) {
    static wchar_t names[][24] = {L"Key", L"Scroll of Town Portal", L"Tome of Identify", L"Scroll of Identify", L"Tome of Town Portal",
        L"hp1", L"hp5", L"mp5", L"rvs", L"rvl", L"lbl", L"mbl", L"hbl", L"yps",
        L"hp2", L"hp3", L"hp4", L"mp1", L"mp2", L"mp3", L"mp4", L"vps", L"wms"};
    return names[i];
}
static bool testingTomes = false;
static uint32_t pages[7]{};
static BOOL __fastcall drawPlayer(Unit* u, uint32_t, int, int, BOOL, BOOL) {
    return u == &player;
}
static unsigned renderedDrops;
static BOOL __fastcall drawDrop(Unit* u, uint32_t, int, int, BOOL, BOOL) {
    if (u == &item) ++renderedDrops;
    return TRUE;
}
static uint32_t carried = 7, bonus = 0;
static void __fastcall mergeKey(uint8_t*) { carried = 12; }
static uint64_t statReads = 0;
static uint32_t __stdcall statValue(const Unit* u, Stat stat, uint16_t) {
    ++statReads;
    if (stat == Stat::GOLD && u == &player) return pocketGold;
    if (stat == Stat::GOLDBANK && u == &player) return stashGold;
    if (stat == Stat::LEVEL && u == &player) return characterLevel;
    if (stat == Stat::ITEM_NUMSOCKETS && u == &item) return socketCount;
    if (testingTomes) {
        for (int i = 0; i < 7; ++i)
            if (u == &stacks[i]) return stat == Stat::QUANTITY ? pages[i] : 0;
        return 0;
    }
    if (stat == Stat::ITEM_EXTRA_STACK) return u == &stacks[1] ? 5 : (u == &item ? bonus : 0);
    if (stat == Stat::QUANTITY && u != &item) return u == stacks ? carried : 25;
    if (stat == Stat::MAXHP) return 42 << 8;
    if (stat == Stat::QUANTITY) return quantity;
    return 0;
}
static void __stdcall report(const wchar_t* text, TextColor color) {
    if (color == TextColor::YELLOW) {
        lastStatus = text;
        if (lastStatus.starts_with(L"Missing: ")) lastMissing = lastStatus;
        ++infoCount;
        if (lastStatus.find(L"DisplayMode: ") != std::wstring::npos) labelMessages.push_back(lastStatus);
        return;
    }
    lastError = text;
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
        assert(!Hooking::SetCall(nullptr, buffer + 256, 6));
        for (int i = 0; i < 13; ++i) assert(Hooking::SetCall(buffer + i * 16, buffer + 256, 9));
        assert(Hooking::SetCall(buffer + 240, buffer + 256, 6));
        Hooking::SetJmp(buffer + 208, buffer + 256, 6);
        void* gateway = nullptr;
        Hooking::TrampolineHook(buffer + 224, buffer + 256, &gateway, 5);
        assert(gateway && !memcmp(gateway, initial + 224, 5));
        assert(buffer[0] == 0xE8 && buffer[208] == 0xE9 && buffer[224] == 0xE9);
        DllMain(nullptr, DLL_THREAD_DETACH, nullptr);
        assert(buffer[224] == 0xE9);
        DllMain(nullptr, DLL_PROCESS_DETACH, buffer);
        assert(buffer[224] == 0xE9); // process exit must not touch other DLLs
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

// Exercise the real 1.13c register adapters and trampoline with a stand-in
// that records the item instead of touching the game's audio system.
static unsigned played;
static Unit* lastPlayed;
static void __declspec(naked) mockDropSound() {
    __asm {
        push ecx
        push ebx
        push esi
        push edi
        mov esi, eax
        mov lastPlayed, esi
        inc played
        pop edi
        pop esi
        pop ebx
        pop ecx
        ret
    }
}
static void __fastcall soundPacket(uint8_t*) {
    __asm {
        lea eax, item
        call mockDropSound
    }
}
static void __fastcall silentPacket(uint8_t*) {}

static void testDropSounds() {
    char toggle[] = "/mutedrops";
    BYTE modified[6] = {0xE9};
    ItemFilter::InstallDropSoundHook(modified);
    assert(!ItemFilter::CallCommand(toggle) && lastStatus.find(L"unavailable") != std::wstring::npos);
    ItemFilter::InstallDropSoundHook(&mockDropSound);
    // Both paths start with Hide. The final result after Continue decides.
    std::ofstream("item.filter") << "PlayHiddenDrops False\nHide\n Continue\nShow\n Quantity >= 10\n";
    ItemFilter::LoadSettings();
    testingTomes = false;
    live = &item;
    uint8_t packet[8] = {0x9c, 0, 8, 0, 99};
    item.eItemAnimMode = ItemAnimationMode::DROPPING;
    quantity = 1;
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(ITEM_ACTIONS.at(99).bHide && played == 0);
    quantity = 10;
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(!ITEM_ACTIONS.at(99).bHide && played == 1 && lastPlayed == &item);
    ItemFilter::HandlePacket(packet, silentPacket);
    assert(played == 1);
    quantity = 1;
    packet[1] = static_cast<uint8_t>(ItemAction::DROP);
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(ITEM_ACTIONS.at(99).bHide && played == 1);
    ItemFilter::ToggleDebug();
    ItemFilter::HandlePacket(packet, soundPacket);
    ItemFilter::ToggleDebug();
    assert(played == 2);
    assert(!ItemFilter::CallCommand(toggle) && lastStatus.find(L"off | 2 muted") != std::wstring::npos);
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(played == 3 && !ItemFilter::CallCommand(toggle));
    item.eItemAnimMode = ItemAnimationMode::INVENTORY;
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(played == 4);
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    packet[4] = 77; // An unrelated sound must pass through immediately.
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(played == 5);
    packet[4] = 99;
    live = nullptr;
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(played == 5); // Unit vanished. Do not replay a dangling pointer.
    live = &item;
    soundPacket(nullptr);
    assert(played == 6);

    auto loadSound = [](const char* setting) {
        std::ofstream("item.filter") << setting << "\nShow\n Quantity >= 10\nHide\n";
        ItemFilter::LoadSettings();
        assert(GlobalRules.size() == 2 && GlobalRules.contains(2) && GlobalRules.contains(4));
    };
    auto checkSound = [&](bool audible) {
        unsigned before = played;
        ItemFilter::HandlePacket(packet, soundPacket);
        assert(played == before + unsigned(audible));
        assert(ITEM_ACTIONS.at(99).bHide == (quantity < 10));
    };
    loadSound("PlayHiddenDrops True");
    checkSound(true);
    loadSound("PlayHiddenDrops False");
    checkSound(false);
    quantity = 10;
    checkSound(true);
    quantity = 1;
    char low[] = "/pl 3", high[] = "/pinglevel 4", above[] = "/pl 5";
    assert(!ItemFilter::CallCommand(low));
    loadSound("PlayHiddenDrops\t\"Ping Level\" >= 4  # only from level 4");
    checkSound(false);
    assert(!ItemFilter::CallCommand(high));
    checkSound(true);
    assert(!ItemFilter::CallCommand(above));
    checkSound(true);
    assert(!ItemFilter::CallCommand(toggle));
    checkSound(false);
    char reload[] = "/reload";
    assert(!ItemFilter::CallCommand(reload));
    checkSound(true);
    assert(!ItemFilter::CallCommand(low));
    checkSound(false);
    loadSound("PlayHiddenDrops \"Ping Level\" = 3");
    checkSound(true);
    loadSound("PlayHiddenDrops False");
    checkSound(false);
    loadSound("# no directive restores the original audio, even after explicit muting");
    checkSound(true);
    assert(!ItemFilter::CallCommand(toggle));
    checkSound(false);
    assert(!ItemFilter::CallCommand(reload));
    checkSound(true);
    // A standalone setting immediately before the final Hide must neither
    // discard the preceding Show block nor add a rule of its own.
    std::ofstream("item.filter") << "Show\n Quantity >= 10\n\nPlayHiddenDrops True\nHide";
    ItemFilter::LoadSettings();
    assert(GlobalRules.size() == 2 && GlobalRules.contains(1) && GlobalRules.contains(5));
    checkSound(true);
    quantity = 10;
    checkSound(true);
    quantity = 1;
    int beforeErrors = errors;
    std::ofstream("item.filter") << "PlayHiddenDrops False\nPlayHiddenDrops True\nHide\n";
    assert(!ItemFilter::LoadSettings());
    checkSound(true);
    for (auto bad : {"PlayHiddenDrops \"Item Level\" > 0", "PlayHiddenDrops \"Ping Level\" >",
                     "PlayHiddenDrops", "PlayHiddenDrop True"}) {
        std::ofstream("item.filter") << bad << "\nHide\n";
        assert(!ItemFilter::LoadSettings() && GlobalRules.contains(5));
        checkSound(true);
    }
    quantity = 10;
    checkSound(true);
    assert(errors == beforeErrors + 5);
    std::wcout << L"Global and ping-dependent hidden drop audio passed" << std::endl;
    unsigned beforeRestore = played;
    Hooking::RestoreAll();
    ItemFilter::HandlePacket(packet, soundPacket);
    assert(played == beforeRestore + 1);
    std::wcout << L"Drop audio, toggle, debug and hook restoration passed" << std::endl;
}

static BOOL* simulateMenu = nullptr;
static LRESULT __stdcall forwardMessage(HWND, int msg, WPARAM key, LPARAM flags) {
    if (simulateMenu && msg == WM_KEYDOWN && key == VK_ESCAPE && !(flags & (1L << 30))) {
        // 1.13c dismisses Show Items instead of opening the menu if still set.
        if (*D2CLIENT_ShowItems) *D2CLIENT_ShowItems = FALSE;
        else *simulateMenu = !*simulateMenu;
    }
    // The native handler clears Show Items on release, before the toggle.
    if (D2CLIENT_ShowItems && D2CLIENT_LabelKeys.Matches(key) && !D2CLIENT_LabelKeys.Blocked())
        *D2CLIENT_ShowItems = msg == WM_SYSKEYDOWN || msg == WM_KEYDOWN;
    return 42;
}

static void __stdcall drawUI() {}

static Unit* worldTarget;
static int targetLookups;
static Unit* __stdcall getWorldTarget() {
    ++targetLookups;
    return worldTarget;
}

// Run the actual x86 adapter with the game's original stack layout and
// consume its flags in the same way as the client's conditional branch.
static BOOL __declspec(naked) __stdcall keepSelection(BOOL labelHit) {
    __asm {
        sub esp, 0x18
        call ItemFilter::CheckLabelHover_STUB_113c
        setnz al
        movzx eax, al
        add esp, 0x18
        ret 4
    }
}

static void testWorldHover(bool toggled) {
    static Unit target{};
    worldTarget = &target;
    for (auto type : { UnitType::OBJECT, UnitType::TILE, UnitType::MONSTER, UnitType::PLAYER }) {
        target.dwUnitType = type;
        assert(bool(keepSelection(FALSE)) == toggled);
    }
    const auto before = targetLookups;
    assert(keepSelection(TRUE));
    assert(targetLookups == before); // the mouse is on an item label
    worldTarget = nullptr;
    assert(!keepSelection(FALSE));  // cursor moved away, no stale tooltip
    worldTarget = &item;
    assert(!keepSelection(FALSE));  // permit normal item deselection
    worldTarget = nullptr;
}

static unsigned savePathQueries;
static const char* testSavePath = "test saves\\";
static void __fastcall getTestSavePath(char* path, uint32_t capacity) {
    ++savePathQueries;
    strcpy_s(path, capacity, testSavePath);
}

static void testLabelKeyLayout() {
    // A relocated client image with only the fields used for recognition.
    std::vector<BYTE> image(0x120000);
    auto base = reinterpret_cast<uintptr_t>(image.data());
    auto put = [&](size_t offset, uintptr_t value) {
        memcpy(image.data() + offset, &value, sizeof(value));
    };
    image[0x38BC8] = 0xB9;
    put(0x38BC9, base + 0x11A2E0);
    const BYTE step[] = {0x83, 0xC1, 0x0A, 0x42, 0x81, 0xF9};
    memcpy(image.data() + 0x38BFB, step, sizeof(step));
    put(0x38C01, base + 0x11A754);
    put(0xF50CC, base + 0x3B230);
    put(0xF50D0, base + 0x3AEA0);
    image[0x3C892] = 0xA1;
    put(0x3C893, base + 0xFADA4);
    image[0x38F65] = image[0x38F72] = 0x68;
    put(0x38F66, base + 0x119928);
    put(0x38F73, base + 0xD6858);
    memcpy(image.data() + 0xD6858, "%s%s.key", 9);
    const BYTE resolve[] = {0xE8, 0xAF, 0x30, 0xFD, 0xFF, 0xA0};
    memcpy(image.data() + 0x38EE4, resolve, sizeof(resolve));
    put(0x38EEA, base + 0x119860);
    image[0xBF98] = 0xFF;
    image[0xBF99] = 0x25;
    put(0xBF9A, base + 0xCEE38);
    put(0xCEE38, reinterpret_cast<uintptr_t>(&getTestSavePath));
    const auto controls = D2LabelKeys::Read113c(base);
    assert(controls.savePath == &getTestSavePath && controls.realm == reinterpret_cast<const char*>(base + 0x119860));
    for (auto offset : {0x38EE4, 0x38EEA, 0xBF98, 0xBF9A}) {
        image[offset] ^= 1;
        auto unsupported = D2LabelKeys::Read113c(base);
        assert(!unsupported.savePath && unsupported.character && unsupported.bindings);
        image[offset] ^= 1;
    }
    assert(controls.character == reinterpret_cast<const char*>(base + 0x119928));
    image[0x38F66] ^= 1;
    assert(!D2LabelKeys::Read113c(base).character);
    image[0x38F66] ^= 1;
    assert(controls.bindings && !controls.Blocked());
    const D2KeyBinding last{0x25, 'X', 0};
    memcpy(image.data() + 0x11A754 - sizeof(last), &last, sizeof(last));
    assert(controls.Matches('X') && !controls.Matches(VK_MENU));
    for (auto offset : {0xFAD94, 0xFADA4, 0x11C434}) {
        put(offset, 2);
        assert(controls.Blocked());
        put(offset, 0);
    }
    for (auto offset : {0x38BC9, 0x38BFD, 0x38C01, 0xF50CC, 0xF50D0}) {
        image[offset] ^= 1;
        auto fallback = D2LabelKeys::Read113c(base);
        assert(!fallback.bindings && fallback.Matches(VK_MENU) && !fallback.Matches('X'));
        put(0xFADA4, 1);
        assert(fallback.Blocked());
        put(0xFADA4, 0);
        image[offset] ^= 1;
    }
}

static void testAltCycle() {
    testLabelKeyLayout();
    auto* originalLookup = D2CLIENT_fpGroundHoverUnit;
    D2CLIENT_fpGroundHoverUnit = &getWorldTarget;
    BOOL labels = FALSE;
    D2CLIENT_ShowItems = &labels;
    uint32_t panel = 0;
    D2CLIENT_PanelLayout = &panel;
    BOOL inventoryOpen = FALSE;
    D2CLIENT_InventoryOpen = &inventoryOpen;
    auto** originalHover = D2CLIENT_GetHoverItem;
    Unit* panelItem = nullptr;
    D2CLIENT_GetHoverItem = &panelItem;
    D2CLIENT_DrawGameUI = drawUI;
    const auto hidden = static_cast<uint32_t>(UnitFlagEx::NODRAW);
    auto message = [](int msg, WPARAM key = VK_MENU, LPARAM flags = 0) {
        assert(ItemFilter::WndProc(nullptr, msg, key, flags) == 42);
    };
    auto tap = [&] {
        message(WM_SYSKEYDOWN);
        message(WM_SYSKEYDOWN, VK_MENU, 1L << 30);
        message(WM_KEYUP);
    };
    auto expect = [&](bool names, bool all) {
        ItemFilter::DrawGameUI();
        assert(bool(labels) == names);
        testWorldHover(names);
        assert(bool(item.dwFlagEx & hidden) == !all);
        assert(ITEM_ACTIONS.at(99).bHide && !ItemFilter::IsFilterDebug());
    };
    auto checkPanels = [&](bool all) {
        Unit inventoryItem{};
        inventoryItem.dwUnitType = UnitType::ITEM;
        inventoryItem.eItemAnimMode = ItemAnimationMode::INVENTORY;
        inventoryItem.dwUnitId = 987;
        panel = 1;
        inventoryOpen = TRUE;
        panelItem = &inventoryItem;
        const int before = targetLookups;
        assert(keepSelection(FALSE) && targetLookups == before);
        for (auto layout : {1u, 3u, 2u, 1u, 3u}) {
            panel = layout;
            inventoryOpen = layout != 2;
            labels = FALSE; // client resets Show Items during transitions
            message(WM_CANCELMODE, 0);
            const bool showGround = layout == 1;
            for (int frame = 0; frame < 3; ++frame) {
                ItemFilter::DrawGameUI();
                assert(bool(labels) == showGround);
                assert(bool(item.dwFlagEx & hidden) == !all);
                const auto lookups = targetLookups;
                assert(keepSelection(FALSE) && targetLookups == lookups);
                auto& action = ITEM_ACTIONS[inventoryItem.dwUnitId];
                action.bItemDescSet = true;
                action.wsItemDesc = L"{Description} + filtered details";
                wchar_t tooltip[2048] = L"Original stats";
                ItemFilter::GetItemDesc(tooltip);
                assert(std::wstring(tooltip) == L"Original stats + filtered details");
                if (showGround) {
                    const int priorDraws = draws;
                    ItemFilter::DrawGroundItemRect(0, FALSE, &item, 10, 20, 120, 35, 0, DrawMode::TRANS_50);
                    assert(draws == priorDraws + int(all));
                    assert(keepSelection(FALSE));
                }
                if (!frame) assert(ItemFilter::ReloadFilter());
            }
            if (showGround) {
                // A label hit wins on the world side. On leaving the item,
                // world targets and normal deselection must work immediately.
                assert(keepSelection(TRUE));
                panelItem = nullptr;
                expect(true, all);
                panelItem = &inventoryItem;
            }
        }
        *D2CLIENT_UIVar_Game = FALSE; // transient game UI change with vendor open
        ItemFilter::DrawGameUI();
        *D2CLIENT_UIVar_Game = TRUE;
        message(WM_KEYDOWN, VK_ESCAPE);
        panelItem = nullptr;
        panel = 0;
        inventoryOpen = FALSE;
        message(WM_KEYUP, VK_ESCAPE);
        expect(true, all);
        // A different right-side window must still pause the label pass.
        panel = 1;
        ItemFilter::DrawGameUI();
        assert(!labels);
        inventoryOpen = TRUE;
        D2CLIENT_InventoryOpen = nullptr;
        ItemFilter::DrawGameUI();
        assert(!labels); // unrecognized inventory layout
        D2CLIENT_InventoryOpen = &inventoryOpen;
        expect(true, all);
        message(WM_KEYDOWN, VK_ESCAPE);
        panel = 0;
        inventoryOpen = FALSE;
        message(WM_KEYUP, VK_ESCAPE);
        expect(true, all);
    };
    // Use both in-game slots, change them live, then clear the action entirely.
    D2KeyBinding keys[D2LabelKeys::Count]{};
    BOOL chat = FALSE, menu = FALSE;
    uint32_t inputMode = 0;
    std::filesystem::remove("d2lootfilter-TestHero.state");
    std::filesystem::remove("d2lootfilter.state");
    D2CLIENT_LabelKeys = { keys, &chat, &menu, &inputMode, "TestHero" };
    auto& first = keys[72];
    auto& second = keys[73];
    first = {0x25, VK_SPACE, 1};
    second = {0x25, VK_MENU, 0};
    auto press = [&](WPARAM key) {
        message(WM_KEYDOWN, key);
        message(WM_KEYDOWN, key, 1L << 30);
        message(WM_KEYUP, key);
    };
    auto checkEscape = [&](bool visible, bool all) {
        simulateMenu = &menu;
        message(WM_KEYDOWN, VK_ESCAPE);
        assert(menu && !labels);
        message(WM_KEYDOWN, VK_ESCAPE, 1L << 30);
        message(WM_CANCELMODE, 0);
        message(WM_KEYUP, VK_ESCAPE);
        for (int i = 0; i < 3; ++i) {
            ItemFilter::DrawGameUI();
            assert(menu && !labels);
        }
        press(VK_SPACE); // no mode changes inside the menu
        message(WM_KEYDOWN, VK_ESCAPE);
        assert(!menu);
        message(WM_KEYUP, VK_ESCAPE);
        expect(visible, all);
        message(WM_KEYDOWN, VK_ESCAPE);
        assert(menu && !labels);
        ItemFilter::DrawGameUI();
        menu = FALSE; // resume via mouse even if the menu consumed key-up
        expect(visible, all);
        simulateMenu = nullptr;
    };
    checkEscape(false, false);
    press(VK_SPACE);
    expect(true, false);
    checkEscape(true, false);
    tap();
    expect(true, true);
    checkEscape(true, true);
    std::wcout << L"Single Escape opens and closes the menu in all display modes passed" << std::endl;
    press(VK_SPACE);
    expect(false, false);
    second.key = 'V';
    tap();
    expect(false, false);
    chat = TRUE;
    press(VK_SPACE);
    press('V');
    expect(false, false);
    chat = FALSE;
    menu = TRUE;
    press('V');
    message(WM_KEYDOWN, VK_SPACE);
    menu = FALSE;
    message(WM_KEYUP, VK_SPACE);
    expect(false, false);
    inputMode = 2;
    press('V');
    inputMode = 0;
    expect(false, false);
    message(WM_SYSKEYDOWN, 'V', 1L << 29);
    message(WM_SYSKEYUP, 'V');
    message(WM_KEYDOWN, 'V');
    message(WM_KEYUP, VK_SPACE); // no matching press
    expect(false, false);
    second.key = 0xFFFF;
    message(WM_KEYUP, 'V'); // unbound mid-press
    first.key = 0xFFFF;
    tap();
    press(VK_SPACE);
    expect(false, false);
    second.key = 'V';
    panel = 1;
    inventoryOpen = TRUE;
    press('V');
    expect(true, false);
    checkPanels(false);
    second.key = VK_END;
    message(WM_KEYDOWN, VK_END);
    expect(true, false); // a bound End must not reveal hidden items on key down
    message(WM_KEYUP, VK_END);
    expect(true, true);
    press(VK_END);
    expect(false, false);
    D2CLIENT_LabelKeys = {}; // signature mismatch retains left Alt
    D2CLIENT_LabelKeys.character = "TestHero";
    std::wcout << L"Show Items bindings, live changes, chat, menu and End priority passed" << std::endl;

    // All three steps also work without closing the inventory.
    panel = 1;
    inventoryOpen = TRUE;
    expect(false, false);
    tap();
    expect(true, false);
    tap();
    expect(true, true);
    tap();
    expect(false, false);
    panel = 0;
    inventoryOpen = FALSE;
    expect(false, false);
    tap();
    labels = FALSE; // delayed processing of the key-up
    expect(true, false);
    checkPanels(false);
    message(WM_SYSKEYDOWN, VK_MENU, 1L << 24);
    message(WM_SYSKEYUP, VK_MENU, 1L << 24);
    expect(true, false); // AltGr must preserve an existing selection
    message(WM_SYSKEYDOWN);
    message(WM_SYSKEYDOWN, VK_RETURN);
    message(WM_SYSKEYUP);
    expect(true, false);
    tap();
    expect(true, true);
    checkPanels(true);
    ItemFilter::RunRules(&item);
    expect(true, true);
    assert(ItemFilter::ReloadFilter());
    expect(true, true);
    tap();
    expect(false, false);

    message(WM_SYSKEYDOWN, VK_MENU, 1L << 24); // right Alt
    message(WM_SYSKEYUP, VK_MENU, 1L << 24);
    expect(false, false);
    message(WM_SYSKEYDOWN);
    message(WM_SYSKEYDOWN, VK_RETURN);
    message(WM_SYSKEYUP);
    expect(false, false);
    tap();
    tap();
    message(WM_SYSKEYDOWN);
    message(WM_SYSKEYDOWN, VK_TAB);
    message(WM_KILLFOCUS, 0);
    message(WM_SYSKEYUP);
    expect(true, true);
    message(WM_KEYDOWN, VK_ESCAPE);
    assert(!labels);
    message(WM_KEYUP, VK_ESCAPE);
    expect(true, true);
    message(WM_SYSKEYDOWN);
    *D2CLIENT_UIVar_Game = FALSE;
    ItemFilter::DrawGameUI();
    *D2CLIENT_UIVar_Game = TRUE;
    message(WM_SYSKEYUP); // a key press cannot cross a game boundary
    expect(true, true);
    labels = FALSE; // a native UI reset is not a request to change modes
    expect(true, true);

    std::ofstream("d2lootfilter.ini") << "[Setting]\nAltToggle=2\n";
    assert(!ItemFilter::ReloadFilter());
    expect(true, true);
    std::ofstream("d2lootfilter.ini") << "[Setting]\nAltToggle=0\n";
    assert(ItemFilter::ReloadFilter());
    expect(false, false);
    tap();
    expect(false, false);
    std::ofstream("d2lootfilter.ini") << "[Setting]\nAltToggle=1\n";
    assert(ItemFilter::ReloadFilter());
    expect(true, true); // disabling the toggle did not overwrite the saved selection
    tap();
    expect(false, false);
    D2CLIENT_ShowItems = nullptr;
    D2CLIENT_LabelKeys = {};
    D2CLIENT_PanelLayout = nullptr;
    D2CLIENT_InventoryOpen = nullptr;
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=item.filter\nPingLevel=3\nFilterLevel=2\n";
    assert(ItemFilter::ReloadFilter());
    tap(); // unsupported versions pass all Alt events through
    expect(false, false);
    D2CLIENT_GetHoverItem = originalHover;
    D2CLIENT_fpGroundHoverUnit = originalLookup;
    std::wcout << L"Simultaneous ground labels and inventory tooltips, Alt cycle, panel transitions and fallback passed" << std::endl;
    std::wcout << L"Object and exit tooltips, item label priority and deselection passed" << std::endl;
    std::wcout << L"Alt cycle, chords, focus, UI reset, reload and opt-out passed" << std::endl;
}

static void testWorkflow() {
    namespace fs = std::filesystem;
    fs::create_directories("profiles/parts");
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=item.filter\nPingLevel=3\nFilterLevel=2\n";
    std::ofstream("item.filter") << "Hide\n ChatNotify True\n";
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    D2WIN_WndProc = forwardMessage;
    const auto hidden = static_cast<uint32_t>(UnitFlagEx::NODRAW);
    auto message = [](int msg, WPARAM key = VK_END, LPARAM flags = 0) {
        assert(ItemFilter::WndProc(nullptr, msg, key, flags) == 42);
    };
    assert(ItemFilter::ReloadFilter() && (item.dwFlagEx & hidden));
    message(WM_KEYDOWN);
    message(WM_KEYDOWN, VK_END, 1L << 30);
    assert(!(item.dwFlagEx & hidden) && !ItemFilter::IsFilterDebug());
    assert(ITEM_ACTIONS.at(99).bHide);
    ItemFilter::RunRules(&item);
    assert(!(item.dwFlagEx & hidden));
    message(WM_KEYUP);
    assert(item.dwFlagEx & hidden);
    message(WM_SYSKEYDOWN);
    message(WM_ACTIVATEAPP, FALSE);
    assert(item.dwFlagEx & hidden);
    message(WM_KEYDOWN);
    message(WM_KILLFOCUS);
    assert(item.dwFlagEx & hidden);
    std::wcout << L"Temporary reveal, key repeat and focus loss passed" << std::endl;

    testAltCycle();
    auto command = [](std::string value) { assert(!ItemFilter::CallCommand(value.data())); };
    command("/test abc");
    assert(lastError.starts_with(L"Usage: /test"));
    std::ofstream("profiles/farm.filter") <<
        "Show\n SetName Base\n Continue\nInclude \"parts/first part.filter\"\nHide\n";
    std::ofstream("profiles/parts/first part.filter") <<
        "Show\n SetStyle Mark\nInclude style.filter\n";
    std::ofstream("profiles/parts/style.filter") <<
        "Style Mark\n SetName {Name} Farm\n";
    command("/profile farm");
    assert(!(item.dwFlagEx & hidden));
    assert(GlobalRules.size() == 3 && GlobalStyles.size() == 1);
    assert(ITEM_ACTIONS.at(99).wsItemName == L"Base Farm");
    assert((ITEM_ACTIONS.at(99).vMatchedRules == std::vector<uint32_t>{1,5}));
    command("/test 5");
    assert(lastStatus.ends_with(L"first part.filter:1"));
    command("/profile");
    assert(lastStatus.starts_with(L"Profile: farm."));
    auto* activeRule = &GlobalRules.at(5);
    int before = errors;
    for (auto bad : {"", "# empty", "Include missing.filter", "Include parts/../bad.filter", "Show typo",
                     "Hide\n Stats @", "Show\n Code MissingCode", "Show\n SetStyle Missing",
                     "Show\n SetBorderColor 0x100", "Style X\nStyle X\nHide",
                     "Style A\n SetStyle B\nStyle B\n SetStyle A\nShow",
                     "Show\nInclude parts/style.filter\n Continue", "Show\n ChatNotify Unknown"}) {
        std::ofstream("profiles/bad.filter") << bad << "\n";
        command("/profile bad");
        ++before;
        assert(errors == before && &GlobalRules.at(5) == activeRule);
        assert(ITEM_ACTIONS.at(99).wsItemName == L"Base Farm" && !(item.dwFlagEx & hidden));
    }
    assert(!fs::exists("profiles/missing.filter"));
    command("/profile ../item");
    command("/profile absent");
    assert(errors == before + 2 && !fs::exists("profiles/absent.filter"));
    std::ofstream("profiles/parts/style.filter") << "Style Mark\n Typo\n";
    command("/reload");
    assert(lastError.find(L"style.filter:2") != std::wstring::npos);
    assert(&GlobalRules.at(5) == activeRule);
    std::ofstream("profiles/parts/style.filter") << "Style Mark\n SetName Changed\n";
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPingLevel=7\nFilterLevel=2x\n";
    assert(!ItemFilter::ReloadFilter());
    assert(ItemFilter::PingLevel() == 3 && ItemFilter::FilterLevel() == 2);
    assert(ITEM_ACTIONS.at(99).wsItemName == L"Base Farm");
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=item.filter\nRevealKey=36\n";
    command("/reload");
    assert(ITEM_ACTIONS.at(99).wsItemName == L"Changed");
    command("/filterlevel 8");
    command("/fl nonsense");
    assert(ItemFilter::FilterLevel() == 8);
    command("/profile default");
    assert(item.dwFlagEx & hidden);
    message(WM_KEYDOWN);
    assert(item.dwFlagEx & hidden);
    message(WM_KEYDOWN, VK_HOME);
    assert(!(item.dwFlagEx & hidden));
    message(WM_KEYUP, VK_HOME);
    assert(item.dwFlagEx & hidden);
    command("/profile");
    assert(lastStatus.starts_with(L"Profile: default."));
    std::wcout << L"Nested includes, profile switch, settings and rollback passed" << std::endl;
}

// Load English names from the repository so the real filter is checked
// against more than the small synthetic inventory used by the unit tests.
static std::vector<std::wstring> englishNames;
static wchar_t* __fastcall englishName(uint16_t i) { return englishNames.at(i).data(); }

static void testExampleFilter(ItemDataTbl& items, const char* extra) {
    std::ifstream types("../../doc/ENG/Types.md");
    assert(types);
    std::vector<ItemsTxt> rows;
    std::string line;
    while (std::getline(types, line)) {
        const auto bar = line.rfind('|', line.size() - 2);
        if (bar == std::string::npos || line.size() != bar + 6) continue;
        auto& row = rows.emplace_back();
        row.wNameStr = static_cast<uint16_t>(englishNames.size());
        englishNames.emplace_back(line.begin() + (line.front() == '|'), line.begin() + bar);
        memcpy(row.szCode, line.data() + bar + 1, 4);
        if (row.szCode[0] == 'r' && isdigit(row.szCode[1]) && isdigit(row.szCode[2]))
            row.wType[0] = ItemType::RUNE;
    }
    assert(rows.size() > 500);
    items.nItemsTxtRecordCount = static_cast<int>(rows.size());
    items.pItemsTxt = rows.data();
    D2LANG_GetStringFromTblIndex = englishName;
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=../../doc/ENG/item.filter\n";
    Configuration filter;
    assert(filter.LoadSettings());
    assert(GlobalRules.size() == 361 && GlobalStyles.size() == 11);
    std::wcout << L"English item.filter passed (361 rules, 11 styles)" << std::endl;
    assert(filter.LoadSettings("farming"));
    assert(GlobalRules.size() == 362 && GlobalStyles.size() == 11);
    std::wcout << L"Farming profile passed (362 rules, 11 styles)" << std::endl;
    assert(filter.LoadSettings("properties"));
    assert(GlobalRules.size() == 364 && GlobalStyles.size() == 11);
    std::wcout << L"Item properties profile passed (364 rules, 11 styles)" << std::endl;
    assert(filter.LoadSettings("vendor"));
    assert(GlobalRules.size() == 363 && GlobalStyles.size() == 11);
    std::wcout << L"Vendor profile passed (363 rules, 11 styles)" << std::endl;
    if (extra) {
        std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=" << extra << "\n";
        assert(filter.LoadSettings("default"));
        std::wcout << GlobalRules.size() << L" rules, " << GlobalStyles.size() << L" styles" << std::endl;
    }
    items = {};
}

static void testProfileRestart(std::string_view step) {
    constexpr auto state = "d2lootfilter.state";
    auto command = [](std::string value) { assert(!ItemFilter::CallCommand(value.data())); };
    auto expect = [&](const char* character, std::wstring_view profile, bool labels, bool hidden) {
        D2CLIENT_LabelKeys.character = character;
        ItemFilter::DrawGameUI();
        command("/profile");
        assert(lastStatus.starts_with(std::format(L"Profile: {}.", profile)));
        assert(bool(*D2CLIENT_ShowItems) == labels);
        assert(bool(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)) == hidden);
    };
    auto tap = [] {
        ItemFilter::WndProc(nullptr, WM_SYSKEYDOWN, VK_MENU, 0);
        ItemFilter::WndProc(nullptr, WM_SYSKEYUP, VK_MENU, 0);
    };
    if (step == "profile-save") {
        std::filesystem::create_directories("profiles");
        std::ofstream("profiles/farm.filter") << "Show\n SetName Farming\n";
        std::ofstream("profiles/strict.filter") << "Hide\n";
        std::filesystem::remove(state);
        std::ofstream("d2lootfilter-Alex.state") << "filtered"; // pre-profile format
        std::filesystem::remove("d2lootfilter-Blair.state");
        expect("Alex", L"default", true, true);
        command("/profile farm");
        expect("Alex", L"farm", true, false);
        assert(ITEM_ACTIONS.at(99).wsItemName == L"Farming");
        expect("Blair", L"default", false, true);
        command("/profile strict");
        tap();
        expect("Blair", L"strict", true, true);
        expect("Alex", L"farm", true, false);
        command("/profile missing-profile");
        expect("Alex", L"farm", true, false);
        assert(errors == 1);
    } else if (step == "profile-restore") {
        expect("Alex", L"farm", true, false);
        expect("Blair", L"strict", true, true);
        std::ofstream("profiles/farm.filter") << "Show\n Typo\n";
        expect("Alex", L"default", true, true);
        tap(); // changing the mode must not replace the missing profile choice
        expect("Alex", L"default", true, false);
        std::ofstream("profiles/farm.filter") << "Show\n";
        expect("Blair", L"strict", true, true);
        expect("Alex", L"farm", true, false);
        tap();
        expect("Alex", L"farm", false, false);
        std::ofstream("profiles/strict.filter") << "Hide\n Typo\n";
        std::ofstream("item.filter") << "Hide\n Typo\n";
        expect("Blair", L"inactive", false, false);
        assert(!ItemFilter::IsLoaded() && GlobalRules.empty() && GlobalStyles.empty());
        const int before = errors;
        ItemFilter::DrawGameUI();
        assert(errors == before);
        std::ofstream("profiles/strict.filter") << "Hide\n";
        expect("Alex", L"farm", false, false);
        expect("Blair", L"strict", true, true);
    } else if (step == "profile-disabled") {
        expect("Blair", L"strict", false, true);
        command("/profile default");
        expect("Blair", L"default", false, true);
        expect("Alex", L"farm", false, false);
    } else {
        expect("Blair", L"default", true, true);
        expect("Alex", L"farm", false, false);
        std::ofstream("d2lootfilter-Casey.state") << "filtered\n../farm";
        expect("Casey", L"default", true, true);
        assert(!errors);
        std::ofstream("d2lootfilter-Drew.state") << "filtered\nunavailable-profile\n";
        D2CLIENT_GetPlayerUnit = getPlayer;
        expect("Drew", L"default", true, true);
        assert(labelMessages.size() == 1 && labelMessages.back() ==
            L"Profile: default | FilterLevel: 6 | PingLevel: 6 | DisplayMode: Filtered");
        assert(errors == 1 && lastError.find(L"unavailable-profile.filter") != std::wstring::npos);
        expect("Alex", L"farm", false, false);
        HANDLE lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(lock != INVALID_HANDLE_VALUE);
        command("/profile default");
        CloseHandle(lock);
        assert(errors == 2 && lastError.starts_with(L"Cannot save character profile"));
        expect("Alex", L"default", false, true);
        expect("Blair", L"default", true, true);
        expect("Alex", L"farm", false, false);
        std::wcout << L"Per-character profiles, legacy state, fallback and restart passed" << std::endl;
    }
}

static void __stdcall freePlayer(Unit*) {}

static void testLevelRestart(bool first) {
    auto command = [](std::string value) { assert(!ItemFilter::CallCommand(value.data())); };
    auto contents = [](const char* path) {
        std::ifstream f(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    constexpr auto state = "d2lootfilter.state";
    if (first) {
        std::filesystem::remove(state);
        std::ofstream("d2lootfilter-Alex.state") << "filtered\nfarm";
        std::filesystem::remove("d2lootfilter-Blair.state");
    }
    std::filesystem::create_directories("profiles");
    std::ofstream("profiles/farm.filter") <<
        "Hide\n Stats \"Filter Level\" >= 5\nShow\n ChatNotify \"Ping Level\" >= 2\n";
    std::ofstream("d2lootfilter.ini") << "[Setting]\nFilterLevel=3\nPingLevel=4\n";
    const auto ini = contents("d2lootfilter.ini");
    auto expect = [&](const char* hero, int filter, int ping) {
        D2CLIENT_LabelKeys.character = hero;
        ItemFilter::DrawGameUI();
        assert(ItemFilter::IsLoaded() && ItemFilter::FilterLevel() == filter && ItemFilter::PingLevel() == ping);
        assert(contents("d2lootfilter.ini") == ini);
    };
    D2CLIENT_GetPlayerUnit = getPlayer;
    D2COMMON_UNITS_FreeUnit = freePlayer;
    if (first) {
        const auto beforeEntry = infoCount;
        D2CLIENT_LabelKeys.character = "";
        ItemFilter::DrawGameUI(); // the name may arrive after the first frame
        D2CLIENT_GetPlayerUnit = noPlayer;
        expect("Alex", 3, 4);
        assert(infoCount == beforeEntry);
        D2CLIENT_GetPlayerUnit = getPlayer;
        expect("Alex", 3, 4);
        assert(infoCount == beforeEntry + 1 && labelMessages.size() == 1);
        assert(lastStatus == L"Profile: farm | FilterLevel: 3 | PingLevel: 4 | DisplayMode: Filtered");
        assert(ITEM_ACTIONS.at(99).bChatAlert);
        command("/pl 0");
        assert(!ITEM_ACTIONS.at(99).bChatAlert);
        command("/filterlevel 7");
        assert(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW));
        command("/reload");
        expect("Alex", 7, 0);
        assert(labelMessages.size() == 1);
        auto tap = [](const wchar_t* expected) {
            const auto before = labelMessages.size();
            ItemFilter::WndProc(nullptr, WM_SYSKEYDOWN, VK_MENU, 0);
            ItemFilter::WndProc(nullptr, WM_SYSKEYDOWN, VK_MENU, 1L << 30);
            assert(labelMessages.size() == before);
            ItemFilter::WndProc(nullptr, WM_SYSKEYUP, VK_MENU, 0);
            ItemFilter::DrawGameUI();
            assert(labelMessages.size() == before + 1 && labelMessages.back() == expected);
        };
        tap(L"DisplayMode: All");
        tap(L"DisplayMode: Off");
        tap(L"DisplayMode: Filtered");
        expect("Blair", 3, 4);
        assert(labelMessages.size() == 5 && labelMessages.back() ==
            L"Profile: default | FilterLevel: 3 | PingLevel: 4 | DisplayMode: Off");
        command("/fl 0");
        command("/pinglevel 9");
        command("/profile farm");
        expect("Blair", 0, 9);
        assert(labelMessages.size() == 5 && ITEM_ACTIONS.at(99).bChatAlert);
        expect("Alex", 7, 0);
        assert(contents(state) == "[Alex]\nDisplayMode=filtered\nProfile=farm\nFilterLevel=7\nPingLevel=0\n\n"
            "[Blair]\nDisplayMode=off\nProfile=farm\nFilterLevel=0\nPingLevel=9\n");
        assert(!std::filesystem::exists("d2lootfilter-Blair.state"));
        std::string legacy;
        std::getline(std::ifstream("d2lootfilter-Alex.state"), legacy);
        assert(legacy == "filtered");
        assert(!errors);
    } else {
        expect("Alex", 7, 0);
        assert(ITEM_ACTIONS.at(99).bHide && labelMessages.size() == 1);
        uint32_t panel = 3;
        D2CLIENT_PanelLayout = &panel;
        *D2CLIENT_UIVar_Game = FALSE;
        ItemFilter::DrawGameUI();
        *D2CLIENT_UIVar_Game = TRUE;
        panel = 0;
        expect("Alex", 7, 0);
        assert(labelMessages.size() == 1);
        ItemFilter::UNITS_FreeUnit(&stacks[0]);
        expect("Alex", 7, 0);
        assert(labelMessages.size() == 1);
        // Same address, same character, new game without an intervening UI frame.
        ItemFilter::UNITS_FreeUnit(&player);
        expect("Alex", 7, 0);
        assert(labelMessages.size() == 2 && labelMessages.back() ==
            L"Profile: farm | FilterLevel: 7 | PingLevel: 0 | DisplayMode: Filtered");
        HANDLE lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(lock != INVALID_HANDLE_VALUE);
        command("/fl 2");
        CloseHandle(lock);
        command("/pl -1");
        command("/fl 2147483648");
        assert(errors == 3);
        expect("Alex", 7, 0);
        expect("Blair", 0, 9);
        assert(ITEM_ACTIONS.at(99).bChatAlert);
        std::ofstream("d2lootfilter-Casey.state") <<
            "DisplayMode=all\nProfile=farm\nFilterLevel=-1\nPingLevel=2\n";
        expect("Casey", 3, 2);
        assert(labelMessages.back() == L"Profile: farm | FilterLevel: 3 | PingLevel: 2 | DisplayMode: All");
        std::wcout << L"Personal levels, legacy defaults, restart, live rules and display messages passed" << std::endl;

        // Another instance adds a section after our last read. A local change
        // must preserve the new entry and all previously imported settings.
        const std::string other = "\r\n[AlexII]\r\nDisplayMode=off\r\nProfile=default\r\n"
            "FilterLevel=9\r\nPingLevel=8\r\nFutureKey=keep";
        std::ofstream(state, std::ios::binary | std::ios::app) << other;
        command("/fl 5");
        assert(contents(state).ends_with(other));
        expect("AlexII", 9, 8);
        expect("Alex", 7, 0);
        command("/pl 6");
        expect("Blair", 0, 9);
        expect("Casey", 5, 2);
        expect("Alex", 7, 6);
        assert(contents(state).ends_with(other));
        assert(contents(state).find("[Alex]\n") == 0);
        const auto good = contents(state);
        for (const auto* bad : {"\n[Alex]\nFilterLevel=1\n", "\n[Unknown\nPingLevel=0\n"}) {
            std::ofstream(state, std::ios::binary) << good << bad;
            const auto before = errors;
            command("/pl 4");
            assert(errors == before + 1 && ItemFilter::PingLevel() == 6);
            assert(contents(state) == good + bad);
        }
        std::ofstream(state, std::ios::binary) << good;
        std::wcout << L"Shared state import, section isolation and malformed-file protection passed" << std::endl;

        // A newly created character with the same name inherits that section.
        ItemFilter::UNITS_FreeUnit(&player);
        expect("Alex", 7, 6);
        assert(lastStatus == L"Profile: farm | FilterLevel: 7 | PingLevel: 6 | DisplayMode: Filtered");
        command("/resetfilter Blair"); // never target a different name
        assert(lastError == L"Usage: /resetfilter" && contents(state) == good);
        std::ofstream("item.filter") << "Hide\n Typo\n";
        command("/resetfilter");
        assert(contents(state) == good && *D2CLIENT_ShowItems);
        expect("Alex", 7, 6);
        std::ofstream("item.filter") << "Show\n";
        lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(lock != INVALID_HANDLE_VALUE);
        command("/resetfilter");
        CloseHandle(lock);
        assert(lastError.find(L"Cannot save character defaults") != std::wstring::npos);
        assert(contents(state) == good && *D2CLIENT_ShowItems && ITEM_ACTIONS.at(99).bHide);
        expect("Alex", 7, 6);
        const auto beforeReset = infoCount;
        command("/resetfilter");
        assert(infoCount == beforeReset + 1);
        assert(lastStatus == L"Profile: default | FilterLevel: 3 | PingLevel: 4 | DisplayMode: Off");
        assert(!*D2CLIENT_ShowItems && !ITEM_ACTIONS.at(99).bHide);
        assert(contents(state).starts_with("[Alex]\nDisplayMode=off\nProfile=default\nFilterLevel=3\nPingLevel=4\n"));
        assert(contents(state).ends_with(good.substr(good.find("[Blair]"))));
        expect("Blair", 0, 9);
        expect("Alex", 3, 4);
        assert(!*D2CLIENT_ShowItems && std::filesystem::exists("d2lootfilter-Alex.state"));
        std::wcout << L"Single session status, reused name and isolated reset with rollback passed" << std::endl;
    }
}

static void testSaveIdentity(std::string_view step) {
    constexpr auto state = "d2lootfilter.state";
    constexpr auto save = "test saves\\Kelly.d2s";
    constexpr auto other = "\n[Other]\nDisplayMode=all\nProfile=default\nFilterLevel=1\nPingLevel=0\n";
    std::filesystem::create_directories("test saves");
    std::filesystem::create_directories("profiles");
    std::ofstream("profiles/farm.filter") << "Show\n";
    std::ofstream("d2lootfilter.ini") << "[Setting]\nFilterLevel=3\nPingLevel=4\n";
    D2CLIENT_LabelKeys.character = "Kelly";
    D2CLIENT_LabelKeys.realm = "";
    D2CLIENT_LabelKeys.savePath = getTestSavePath;
    D2CLIENT_GetPlayerUnit = getPlayer;
    D2COMMON_UNITS_FreeUnit = freePlayer;
    auto read = [](const char* path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    auto stamp = [](WORD day, WORD modifiedDay) {
        SYSTEMTIME date{2026, 1, 0, day, 12, 0, 0, 123};
        FILETIME created{}, modified{};
        assert(SystemTimeToFileTime(&date, &created));
        date.wDay = modifiedDay;
        assert(SystemTimeToFileTime(&date, &modified));
        HANDLE file = CreateFileA("test saves\\Kelly.d2s", FILE_WRITE_ATTRIBUTES, 0, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        assert(file != INVALID_HANDLE_VALUE);
        assert(SetFileTime(file, &created, nullptr, &modified));
        CloseHandle(file);
    };
    auto enter = [&](bool reset) {
        ItemFilter::UNITS_FreeUnit(&player);
        const auto count = labelMessages.size();
        for (int i = 0; i < 10; ++i) ItemFilter::DrawGameUI();
        assert(labelMessages.size() == count + 1);
        assert(labelMessages.back() == (reset ?
            L"Profile: default | FilterLevel: 3 | PingLevel: 4 | DisplayMode: Off" :
            L"Profile: farm | FilterLevel: 7 | PingLevel: 1 | DisplayMode: Filtered"));
        const auto contents = read(state);
        assert(contents.ends_with(other) && contents.find("[Kelly]") == contents.rfind("[Kelly]"));
        assert(read(save) == "test fixture");
        return contents;
    };
    if (step == "save-init") {
        std::ofstream(state, std::ios::binary) <<
            "[Kelly]\nDisplayMode=filtered\nProfile=farm\nFilterLevel=7\nPingLevel=1\n" << other;
        std::ofstream(save, std::ios::binary) << "test fixture";
        stamp(1, 2);
        const auto contents = enter(false);
        assert(contents.find("D2SCreatedUtc=2026-01-01T12:00:00.1230000Z") != std::string::npos);
        assert(savePathQueries == 1 && !errors);
        return;
    }
    if (step == "save-restart") {
        // The game was closed when the character was replaced. The timestamp
        // in the shared file is the only link to the previous session.
        stamp(8, 8);
        const auto replaced = enter(true);
        assert(replaced.find("D2SCreatedUtc=2026-01-08T12:00:00.1230000Z") != std::string::npos);
        assert(!errors && savePathQueries == 1);
        std::wcout << L"Same-name reset after a full process restart passed" << std::endl;
        return;
    }
    const auto original = read(state);
    stamp(1, 3); // a normal save changes only last-write time
    assert(enter(false) == original);
    testSavePath = "missing path";
    assert(enter(false) == original);
    testSavePath = "test saves";
    stamp(5, 3); // restoring a copied save
    const auto restored = enter(false);
    assert(restored.find("D2SCreatedUtc=2026-01-05T12:00:00.1230000Z") != std::string::npos);
    stamp(5, 6);
    assert(enter(false) == restored);
    stamp(7, 7); // same name, later creation
    D2CLIENT_LabelKeys.realm = "realm";
    assert(enter(false) == restored);
    D2CLIENT_LabelKeys.realm = "";
    assert(!errors);
    HANDLE lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(lock != INVALID_HANDLE_VALUE);
    assert(enter(false) == restored);
    CloseHandle(lock);
    assert(errors == 1);
    std::ofstream("item.filter") << "Hide\n Typo\n";
    assert(enter(false) == restored);
    assert(errors == 2);
    std::ofstream("item.filter") << "Hide\n";
    const auto replaced = enter(true);
    assert(replaced.find("D2SCreatedUtc=2026-01-07T12:00:00.1230000Z") != std::string::npos);
    assert(ITEM_ACTIONS.at(99).bHide);
    char profile[] = "/profile farm";
    assert(!ItemFilter::CallCommand(profile));
    assert(read(state).find("D2SCreatedUtc=2026-01-07T12:00:00.1230000Z") != std::string::npos);
    char reset[] = "/resetfilter";
    assert(!ItemFilter::CallCommand(reset) && enter(true) == replaced);
    assert(!ItemFilter::CallCommand(profile));
    assert(read(state).find("Profile=farm") != std::string::npos);
    std::wcout << L"Save creation, same-name reset, copies, missing path and rollback passed" << std::endl;
}

static void testCleanup() {
    constexpr auto state = "d2lootfilter.state";
    constexpr auto backup = "d2lootfilter.state.bak";
    constexpr auto active = "cleanup saves\\Alex.d2s";
    constexpr auto other = "cleanup saves\\bLAIR.D2S";
    constexpr auto restored = "cleanup saves\\Gone.d2s";
    auto read = [](const char* path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    auto command = [](std::string value) {
        lastStatus.clear();
        lastError.clear();
        assert(!ItemFilter::CallCommand(value.data()));
    };
    std::filesystem::create_directories("cleanup saves");
    std::filesystem::remove(backup);
    std::filesystem::remove(restored);
    std::filesystem::remove(active);
    std::ofstream(other) << "other";
    std::ofstream("cleanup saves\\Empty.d2s");
    const std::string prefix = "\xEF\xBB\xBF; keep\r\n";
    const std::string first = "[Gone]\nDisplayMode=all\nProfile=default\n\n";
    const std::string keep = "# comment\r\n[Alex]\r\nDisplayMode=filtered\r\nFilterLevel=3\r\n"
        "[Blair]\r\nDisplayMode=all\r\nFutureKey=keep\r\n[Future]\nKey=1\n"
        "[Empty]\nDisplayMode=off\n[Bad%2FKey]\nDisplayMode=off\n";
    const std::string original = prefix + first + keep + "[Gone%232]\nDisplayMode = off";
    std::ofstream(state, std::ios::binary) << original;
    D2CLIENT_GetPlayerUnit = getPlayer;
    D2COMMON_UNITS_FreeUnit = freePlayer;
    D2CLIENT_LabelKeys.realm = "";
    D2CLIENT_LabelKeys.savePath = getTestSavePath;
    testSavePath = "cleanup saves";
    ItemFilter::DrawGameUI();
    command("/cleanup");
    assert(lastError.starts_with(L"Cleanup canceled"));
    std::ofstream(active) << "active";
    testSavePath = "missing path";
    command("/cleanup");
    assert(lastError.starts_with(L"Cleanup canceled"));
    testSavePath = "cleanup saves";
    D2CLIENT_LabelKeys.realm = "realm";
    command("/cleanup");
    assert(lastError.starts_with(L"Cleanup canceled"));
    D2CLIENT_LabelKeys.realm = "";
    command("/cleanup yes");
    assert(lastError.starts_with(L"Usage:"));
    command("/cleanup confirm");
    assert(lastError.starts_with(L"Run /cleanup first"));
    command("/cleanup");
    assert(lastStatus.starts_with(L"Cleanup: 2 missing") && lastMissing == L"Missing: Gone, Gone#2");
    assert(read(state) == original && !std::filesystem::exists(backup));

    std::ofstream(restored) << "back";
    command("/cleanup confirm");
    assert(lastError.starts_with(L"Cleanup canceled") && read(state) == original);
    std::filesystem::remove(restored);
    command("/cleanup");
    std::ofstream(state, std::ios::app | std::ios::binary) << "\n# edit";
    command("/cleanup confirm");
    assert(lastError.starts_with(L"Cleanup canceled") && read(state) == original + "\n# edit");
    std::ofstream(state, std::ios::binary) << "[broken\nDisplayMode=all";
    command("/cleanup");
    assert(lastError.starts_with(L"Cleanup canceled") && !std::filesystem::exists(backup));
    std::ofstream(state, std::ios::binary) << original;
    command("/cleanup");
    ItemFilter::UNITS_FreeUnit(&player);
    ItemFilter::DrawGameUI();
    command("/cleanup confirm");
    assert(lastError.starts_with(L"Run /cleanup first"));
    const auto current = read(state); // session entry records Alex's creation time
    assert(current.find("D2SCreatedUtc=") != std::string::npos);
    command("/cleanup");
    HANDLE lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(lock != INVALID_HANDLE_VALUE);
    command("/cleanup confirm");
    CloseHandle(lock);
    assert(lastError.starts_with(L"Cleanup failed") && read(state) == current);
    command("/cleanup");
    std::ofstream(backup) << "previous backup";
    lock = CreateFileA(backup, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    assert(lock != INVALID_HANDLE_VALUE);
    command("/cleanup confirm");
    CloseHandle(lock);
    assert(lastError.starts_with(L"Cleanup failed") && read(state) == current && read(backup) == "previous backup");
    command("/cleanup");
    command("/cleanup  confirm ");
    assert(lastStatus.starts_with(L"Cleanup: Removed 2") && read(backup) == current);
    const auto expected = prefix + current.substr(current.find("# comment"),
        current.find("[Gone%232]") - current.find("# comment"));
    assert(read(state) == expected && read(other) == "other" && read(active) == "active");
    assert(*D2CLIENT_ShowItems && ItemFilter::FilterLevel() == 3);
    command("/cleanup confirm");
    assert(lastError.starts_with(L"Run /cleanup first"));
    command("/cleanup");
    assert(lastStatus.starts_with(L"Cleanup: No missing") && read(backup) == current && read(state) == expected);
    std::wcout << L"Local save cleanup preview, confirmation, stale state, session and rollback passed" << std::endl;
}

static Unit vendor{};
static BitBuffer questFlags{};
static int shopPrice, priceQueries;
static BOOL gamble;
static Unit* __fastcall lookupShop(uint32_t id, UnitType type) {
    if (type == UnitType::MONSTER && id == vendor.dwUnitId) return &vendor;
    return lookup(id, type);
}
static uint8_t __stdcall shopDifficulty() { return 2; }
static BitBuffer* __stdcall shopQuests() { return &questFlags; }
static int __stdcall cost(Unit* buyer, Unit* stock, int difficulty, BitBuffer* quests, int npc, int type) {
    assert(buyer == &player && stock == &item && difficulty == 2 && quests == &questFlags);
    if (type == 1) return 17; // original Price
    assert(npc == static_cast<int>(vendor.dwLineId) && type == (gamble ? 2 : 0));
    ++priceQueries;
    return gamble ? 999 : shopPrice;
}

static void testVendor() {
    // Relocated 1.13c references, checked without executing client code.
    std::vector<BYTE> image(0x120000);
    const auto base = reinterpret_cast<uintptr_t>(image.data());
    auto put = [&](size_t offset, uintptr_t value) { memcpy(image.data() + offset, &value, sizeof(value)); };
    image[0x46150] = image[0x46414] = 0xA1;
    put(0x46151, base + 0x119721);
    const BYTE check[] = {0x85, 0xC0, 0x74, 0x26, 0x8B, 0x0D};
    memcpy(image.data() + 0x46155, check, sizeof(check));
    put(0x4615B, base + 0x11971D);
    put(0x46415, base + 0x1197A8);
    const BYTE mode[] = {0x33, 0xDB, 0x85, 0xC0, 0x74, 5, 0xBB, 2, 0, 0, 0, 0xE8, 0x27, 0xFD, 0xFF, 0xFF};
    memcpy(image.data() + 0x46419, mode, sizeof(mode));
    auto shop = D2Shop::Read113c(base);
    assert(shop.npc == reinterpret_cast<D2NpcInteraction*>(base + 0x11971D));
    assert(shop.gambling == reinterpret_cast<BOOL*>(base + 0x1197A8));
    for (auto offset : {0x46151, 0x46156, 0x4615B, 0x46415, 0x46420, 0x46425}) {
        image[offset] ^= 1;
        assert(!D2Shop::Read113c(base).npc);
        image[offset] ^= 1;
    }

    D2CLIENT_LabelKeys = {};
    D2CLIENT_GetPlayerUnit = getPlayer;
    D2CLIENT_FindServerSideUnit = lookupShop;
    D2CLIENT_GetDifficulty = shopDifficulty;
    D2CLIENT_GetQuestFlags = shopQuests;
    D2COMMON_ITEMS_GetTransactionCost = cost;
    vendor.dwUnitType = UnitType::MONSTER;
    vendor.dwUnitId = 331;
    vendor.dwLineId = 148;
    D2NpcInteraction interaction{vendor.dwUnitId, TRUE};
    D2CLIENT_Shop = { &interaction, &gamble };
    Unit* hover = &item;
    D2CLIENT_GetHoverItem = &hover;
    auto label = [] {
        wchar_t name[125] = L"Staff";
        ItemFilter::HandleItemName(&item, name, 125);
        return std::wstring(name);
    };
    auto tooltip = [] {
        wchar_t text[2048] = L"Info";
        ItemFilter::GetItemDesc(text);
        return std::wstring(text);
    };
    auto load = [](const char* rules) {
        std::ofstream("item.filter") << rules;
        assert(ItemFilter::ReloadFilter());
    };
    shopPrice = 250;
    pocketGold = 50;
    stashGold = 199;
    load("Show\n VendorName Akara, \"Drognan\"\n BuyPrice <= 250\n Affordable True\n"
         " SetName {Name} {VendorName} {BuyPrice} {Affordable}\n"
         " SetDescription {Description} {BuyPrice} {VendorName} {Affordable}\n"
         "Show\n Affordable False\n SetName Low {VendorName} {BuyPrice}\n"
         "Show\n VendorName != Akara\n SetName Other {VendorName}\n"
         "Show\n BuyPrice <= 0\n SetName Free\n");
    assert(label() == L"Staff" && !priceQueries);
    item.eItemAnimMode = ItemAnimationMode::INVENTORY;
    assert(label() == L"Staff" && !priceQueries);
    item.pItemData->dwItemFlags = ItemFlags::INSTORE;
    assert(label() == L"Low Akara 250");
    ++stashGold;
    assert(tooltip() == L"Info 250 Akara True" && label() == L"Staff Akara 250 True");
    pocketGold = 251; stashGold = 0;
    shopPrice = 251;
    assert(label() == L"Staff"); // price threshold changed, still affordable
    shopPrice = 250;
    vendor.dwLineId = 177;
    assert(label() == L"Staff Drognan 250 True");
    vendor.dwLineId = 147;
    assert(label() == L"Other Gheed");
    gamble = TRUE;
    assert(label() == L"Low Gheed 999");
    gamble = FALSE;
    interaction.active = FALSE;
    assert(label() == L"Staff");
    interaction.active = TRUE;
    interaction.unitId = 900;
    assert(label() == L"Staff");
    interaction.unitId = vendor.dwUnitId;
    vendor.dwLineId = 9999;
    assert(label() == L"Staff");
    vendor.dwLineId = 148;
    shopPrice = -1;
    assert(label() == L"Staff");
    shopPrice = 250;
    D2CLIENT_GetPlayerUnit = noPlayer;
    assert(label() == L"Staff");
    D2CLIENT_GetPlayerUnit = getPlayer;
    assert(label() == L"Staff Akara 250 True");
    std::ofstream("item.filter") << "Show\n VendorName Akraa\n";
    assert(!ItemFilter::ReloadFilter() && lastError.find(L"Akraa") != lastError.npos);
    assert(label() == L"Staff Akara 250 True");
    load("Show\n SetName {VendorName} {BuyPrice} {Affordable} {Price}\n");
    assert(label() == L"Akara 250 True 17");
    D2CLIENT_Shop = {};
    assert(label() == L"- - - 17");
    D2CLIENT_Shop = { &interaction, &gamble };
    assert(label() == L"Akara 250 True 17");
    item.pItemData->dwItemFlags = 0;
    assert(label() == L"- - - 17");
    auto before = priceQueries;
    load("Show\n VendorName Anya\n SetName {VendorName}\n");
    vendor.dwLineId = 512;
    item.dwFlagEx |= static_cast<uint32_t>(UnitFlagEx::ISVENDORITEM);
    assert(label() == L"Anya" && priceQueries == before);
    // Run the packaged rules against the same stock, with a tiny base filter.
    std::filesystem::create_directories("profiles");
    std::filesystem::copy_file("../../../doc/ENG/profiles/vendor.filter", "profiles/vendor.filter",
        std::filesystem::copy_options::overwrite_existing);
    std::ofstream("item.filter") << "Show\n SetName Base {Name}\n";
    assert(ItemFilter::ReloadFilter("vendor"));
    assert(label().ends_with(L"[250]") && tooltip() == L"Info\nAnya | Affordable: True");
    pocketGold = 249;
    assert(tooltip() == L"Info\nAnya | Affordable: False");
    item.dwFlagEx = 0;
    assert(label() == L"Base Staff" && tooltip() == L"Info");
    std::wcout << L"Vendor lookup, purchases, gambling, gold, invalid context and live updates passed" << std::endl;
}

static uint8_t testDifficulty;
static uint8_t __stdcall currentDifficulty() { return testDifficulty; }
static RunewordTable words{};
static const RunewordTable* __stdcall getWords() { return &words; }
static BOOL __stdcall hasType(Unit* unit, ItemType type) {
    return GetItemsTxt(unit)->wType[0] == type || type == ItemType::WEAPON;
}

static void testRunewords() {
    D2CLIENT_LabelKeys = {};
    D2CLIENT_GetDifficulty = currentDifficulty;
    D2COMMON_ITEMS_CheckItemTypeId = hasType;
    D2LANG_GetStringFromTblIndex = englishName;
    auto& data = *item.pItemData;
    data.dwRarity = ItemRarity::NORMAL;
    data.dwItemLevel = 40;
    auto load = [](const char* text) {
        std::ofstream("item.filter") << text;
        assert(ItemFilter::ReloadFilter());
    };
    auto label = [] {
        wchar_t name[125] = L"Base";
        ItemFilter::HandleItemName(&item, name, 125);
        return std::wstring(name);
    };
    Unit* hover = &item;
    D2CLIENT_GetHoverItem = &hover;
    auto tooltip = [] {
        wchar_t text[2048] = L"Info";
        ItemFilter::GetItemDesc(text);
        return std::wstring(text);
    };
    load("Show\n Difficulty normal\n SetName Normal\n"
         "Show\n Difficulty = NiGhTmArE\n SetName Nightmare\n"
         "Show\n Difficulty >= \"hell\"\n SetName Hell\n");
    for (testDifficulty = 0; testDifficulty < 3; ++testDifficulty) {
        ItemFilter::RunRules(&item);
        assert(label() == (testDifficulty == 0 ? L"Normal" : testDifficulty == 1 ? L"Nightmare" : L"Hell"));
    }
    testDifficulty = 1;
    load("Show\n Difficulty Normal, Nightmare\n Difficulty < Hell\n Difficulty 1\n SetName OK\n");
    assert(label() == L"OK");
    std::ofstream("item.filter") << "Show\n Difficulty Nightmaree\n";
    assert(!ItemFilter::ReloadFilter() && label() == L"OK");
    std::ofstream("item.filter") << "Show\n RunewordBase Spirit\n";
    assert(!ItemFilter::ReloadFilter() && label() == L"OK");
    std::wcout << L"Difficulty names, operators, numbers and rollback passed" << std::endl;

    static ItemTypesTxt types[128]{};
    auto* tables = *D2COMMON_gpDataTables;
    tables->pItemTypesTxt = types;
    tables->nItemTypesTxtRecordCount = 128;
    auto& sword = types[static_cast<int>(ItemType::SWORD)];
    sword.nMaxSock1 = 3; sword.nMaxSock25 = 4; sword.nMaxSock40 = 6;
    static ItemsTxt rows[12]{};
    D2COMMON_ItemDataTbl->nItemsTxtRecordCount = 12;
    D2COMMON_ItemDataTbl->pItemsTxt = rows;
    auto& base = rows[0];
    base.nHasInv = 1; base.nGemSockets = 6;
    base.nInvWidth = 2; base.nInvHeight = 3;
    base.wType[0] = ItemType::SWORD;
    memcpy(base.szCode, "crs ", 4);
    englishNames = {L"Crystal Sword", L"Tal Rune", L"Thul Rune", L"Ort Rune", L"Amn Rune", L"Spirit", L"Test Word",
        L"Dol Rune", L"Eld Rune", L"Lem Rune", L"Shael Rune", L"Pul Rune", L"Mal Rune", L"Lum Rune"};
    for (int i = 5; i <= 11; ++i) rows[i].wNameStr = i + 2;
    for (int i = 1; i <= 4; ++i) {
        rows[i].wNameStr = i;
        rows[i].wType[0] = ItemType::RUNE;
        memcpy(rows[i].szCode, "r01 ", 4);
        rows[i].szCode[2] += char(i - 1);
    }
    static RunewordRow recipes[7]{};
    words = {5, recipes};
    D2COMMON_GetRunewordTable = getWords;
    const char* names[] = {"Spirit", "Insight", "Enigma", "Stealth", "Internal Name"};
    for (int i = 0; i < 5; ++i) {
        auto& row = recipes[i];
        strcpy_s(row.name, names[i]);
        row.complete = 1;
        row.allowed[0] = ItemType::ARMOR;
        for (int j = 0; j < 4; ++j) row.runes[j] = j + 1;
    }
    recipes[0].allowed[0] = ItemType::SWORD;
    recipes[0].allowed[1] = ItemType::SHIELD;
    recipes[0].stringId = 5;
    recipes[1].allowed[0] = ItemType::POLEARM;
    recipes[2].runes[3] = 0;
    recipes[3].runes[2] = recipes[3].runes[3] = -1;
    recipes[4].allowed[0] = ItemType::WEAPON;
    recipes[4].excluded[0] = ItemType::SWORD;
    recipes[4].stringId = 6;

    socketCount = 4;
    data.dwItemFlags = ItemFlags::SOCKETED;
    load("Show\n Difficulty >= Nightmare\n RunewordBase \"Test Word\", spirit\n"
         " SetName {Name} [{Runeword}]\n SetDescription {Description}{Newline}{RunewordInfo}\n"
         "Show\n RunewordPotential Spirit\n SetName Larzuk {LarzukSockets} {RunewordRunes}\n"
         "Show\n Runeword True\n SetName Finished\n");
    assert(label() == L"Base [Spirit]" && tooltip() == L"Info\nSpirit: Tal + Thul + Ort + Amn");
    data.dwRarity = ItemRarity::MAGIC;
    assert(label() == L"Base");
    data.dwRarity = ItemRarity::SUPERIOR;
    data.dwItemFlags |= ItemFlags::ETHEREAL;
    assert(label() == L"Base [Spirit]");
    Inventory sockets{};
    item.pInventory = &sockets;
    sockets.dwItemCount = 1; assert(label() == L"Base");
    sockets.dwItemCount = 0; sockets.pFirstItem = &item;
    assert(label() == L"Base");
    item.pInventory = nullptr;
    assert(label() == L"Base [Spirit]");
    data.dwItemFlags |= ItemFlags::RUNEWORD;
    assert(label() == L"Finished");
    data.dwItemFlags = 0;
    socketCount = 3; assert(label() == L"Base");
    socketCount = 0; assert(label() == L"Larzuk 4 Tal + Thul + Ort + Amn");
    data.dwItemLevel = 41; assert(label() == L"Base");
    data.dwItemLevel = 40;
    base.nQuest = 1; assert(label() == L"Base");
    base.nQuest = 0; socketCount = 4;
    assert(label() == L"Base [Spirit]");
    for (auto bad : {"Spiritt", "\"Spirit", "Spirit,", "Spirit, Missing"}) {
        std::ofstream("item.filter") << "Show\n RunewordBase " << bad << "\n";
        assert(!ItemFilter::ReloadFilter() && label() == L"Base [Spirit]");
    }
    recipes[0].serverOnly = 1;
    load("Show\n RunewordBase Spirit\n SetName Match\n");
    assert(label() == L"Base");
    recipes[0].serverOnly = 0;
    base.wType[0] = ItemType::SHIELD;
    load("Show\n RunewordBase Spirit\n SetName {Runeword}\n Continue\n"
         "Show\n SetName {Name}>{Runeword}\n");
    assert(label() == L"Spirit>");
    load("Show\n RunewordBase == \"Test Word\", Spirit\n SetName {Runeword}\n");
    assert(label() == L"Test Word"); // both match, configured order wins
    base.wType[0] = ItemType::AXE;
    load("Show\n RunewordBase Any\n SetName {Runeword}\n");
    assert(label() == L"Test Word");
    base.wType[0] = ItemType::SWORD;

    // Match the handwritten four-socket sword tooltip, including its line
    // order, color resets and Continue. The table order differs on purpose.
    data.dwRarity = ItemRarity::NORMAL;
    words.count = 7;
    recipes[5] = recipes[6] = recipes[0];
    recipes[5].stringId = recipes[6].stringId = 0;
    strcpy_s(recipes[5].name, "Oath");
    strcpy_s(recipes[6].name, "Passion");
    const int oath[] = {8, 9, 10, 11}, passion[] = {5, 3, 6, 7};
    std::copy_n(oath, 4, recipes[5].runes);
    std::copy_n(passion, 4, recipes[6].runes);
    load("Show\n Rarity Normal\n RunewordBase Spirit, Passion, Oath, Any\n"
         " SetDescription {Description}{RunewordList}{Newline}\n Continue\n"
         "Show\n SetDescription {Description}End{RunewordList}\n SetName Next\n");
    const std::wstring spirit = TEXT_WHITE L"Spirit: " TEXT_ORANGE L"TalThulOrtAmn";
    const std::wstring passionText = TEXT_WHITE L"Passion: " TEXT_ORANGE L"DolOrtEldLem";
    const std::wstring oathText = TEXT_WHITE L"Oath: " TEXT_ORANGE L"ShaelPulMalLum";
    const std::wstring bar = L" " TEXT_GRAY L"| ";
    assert(label() == L"Next" && tooltip() == L"Info" + spirit + bar + passionText + L"\n" + oathText + L"\nEnd");
    item.pInventory = &sockets;
    assert(tooltip() == L"InfoEnd");
    item.pInventory = nullptr;
    load("Show\n RunewordBase Passion, Spirit, Passion\n SetDescription {RunewordList}\n");
    assert(tooltip() == passionText + bar + spirit);
    load("Show\n RunewordPotential Any\n SetDescription {RunewordList}\n");
    socketCount = 0;
    assert(tooltip() == spirit + bar + oathText + L"\n" + passionText);
    socketCount = 4;
    strcpy_s(recipes[6].name, "An exceptionally long name");
    load("Show\n RunewordBase Spirit, \"An exceptionally long name\"\n SetDescription {RunewordList}\n");
    assert(tooltip() == spirit + L"\n" TEXT_WHITE L"An exceptionally long name: " TEXT_ORANGE L"DolOrtEldLem");
    strcpy_s(recipes[6].name, "Passion");
    std::filesystem::create_directories("profiles");
    std::filesystem::copy_file("../../../doc/ENG/profiles/runewords.filter", "profiles/runewords.filter",
        std::filesystem::copy_options::overwrite_existing);
    std::ofstream("item.filter") << "Show\n SetName Default\n";
    assert(ItemFilter::ReloadFilter("runewords"));
    assert(label().ends_with(L"[Spirit]"));
    assert(tooltip() == L"Info" + spirit + bar + oathText + L"\n" + passionText + L"\n");
    base.wType[0] = ItemType::POLEARM; ItemFilter::RunRules(&item);
    assert(label().ends_with(L"[Insight]"));
    base.wType[0] = ItemType::ARMOR;
    socketCount = 3; assert(label().ends_with(L"[Enigma]"));
    socketCount = 2; assert(label().ends_with(L"[Stealth]"));
    base.wType[0] = ItemType::SWORD;
    socketCount = 0; assert(label().ends_with(L"[Larzuk 4: Spirit]"));
    data.dwItemLevel = 41; assert(label() == L"Default");
    std::wcout << L"Runeword eligibility, live sockets, Larzuk, priority, profile and rollback passed" << std::endl;
}

static void testProperties() {
    D2CLIENT_LabelKeys = {};
    D2CLIENT_GetPlayerUnit = getPlayer;
    D2LANG_GetStringFromTblIndex = keyName;
    auto& data = *item.pItemData;
    data.dwItemLevel = 40;
    data.dwRarity = ItemRarity::NORMAL;
    auto* tables = *D2COMMON_gpDataTables;
    static ItemTypesTxt types[64]{};
    tables->pItemTypesTxt = types;
    tables->nItemTypesTxtRecordCount = 64;
    auto& sword = types[static_cast<int>(ItemType::SWORD)];
    sword.nMaxSock1 = 3;
    sword.nMaxSock25 = 4;
    sword.nMaxSock40 = 6;
    static ItemsTxt row{};
    memcpy(row.szCode, "crs ", 4);
    row.wType[0] = ItemType::SWORD;
    row.nInvHeight = 3;
    row.nInvWidth = 2;
    row.nHasInv = 1;
    row.nGemSockets = 6;
    D2COMMON_ItemDataTbl->nItemsTxtRecordCount = 1;
    D2COMMON_ItemDataTbl->pItemsTxt = &row;
    Unit* hover = &item;
    D2CLIENT_GetHoverItem = &hover;
    auto label = [] {
        wchar_t name[125] = L"Base";
        ItemFilter::HandleItemName(&item, name, 125);
        return std::wstring(name);
    };
    auto tooltip = [] {
        wchar_t text[2048] = L"Info";
        ItemFilter::GetItemDesc(text);
        return std::wstring(text);
    };
    auto load = [](const char* rules) {
        std::ofstream("item.filter") << rules;
        assert(ItemFilter::ReloadFilter());
    };
    characterLevel = 93;
    load("Show\n Location Ground, Inventory\n LarzukSockets 4\n CraftLevel >= 66\n"
         " SetName {Name} {Location} {LarzukSockets} {CraftLevel}\n"
         " SetDescription {Description}{Newline}{Location} {CraftLevel} {LarzukSockets}\n"
         "Show\n Location Vendor\n SetName Shop {Location}\n"
         "Show\n SetName {Location} {LarzukSockets}\n");
    assert(label() == L"Base Ground 4 66" && tooltip() == L"Info\nGround 66 4");
    item.eItemAnimMode = ItemAnimationMode::DROPPING;
    assert(label() == L"Base Ground 4 66");
    item.eItemAnimMode = ItemAnimationMode::INVENTORY;
    assert(tooltip() == L"Info\nInventory 66 4");
    data.nInvPage = InventoryPage::CUBE;
    assert(label() == L"Cube 4" && tooltip() == L"Info");
    data.nInvPage = InventoryPage::STASH;
    assert(label() == L"Stash 4");
    data.nInvPage = InventoryPage::UNK;
    assert(label() == L"Unknown 4");
    data.nInvPage = InventoryPage::INVENTORY;
    data.dwItemFlags = ItemFlags::INSTORE;
    assert(label() == L"Shop Vendor");
    data.dwItemFlags = 0;
    item.dwFlagEx |= static_cast<uint32_t>(UnitFlagEx::ISVENDORITEM);
    assert(label() == L"Shop Vendor");
    item.dwFlagEx = 0;
    assert(label() == L"Base Inventory 4 66");
    item.eItemAnimMode = ItemAnimationMode::BODY;
    assert(label() == L"Equipped 4");
    item.eItemAnimMode = ItemAnimationMode::BELT;
    assert(label() == L"Belt 4");
    item.eItemAnimMode = ItemAnimationMode::CURSOR;
    assert(label() == L"Cursor 4");
    item.eItemAnimMode = ItemAnimationMode::SOCKET;
    assert(label() == L"Socket 4");
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    load("Show\n LarzukSockets >= 1\n SetName {LarzukSockets}\nShow\n SetName NA {LarzukSockets}\n");
    for (auto quality : { ItemRarity::NORMAL, ItemRarity::INFERIOR, ItemRarity::SUPERIOR }) {
        data.dwRarity = quality;
        data.dwItemLevel = 25; assert(label() == L"3");
        data.dwItemLevel = 26; assert(label() == L"4");
        data.dwItemLevel = 40; assert(label() == L"4");
        data.dwItemLevel = 41; assert(label() == L"6");
    }
    row.nGemSockets = 4; assert(label() == L"4");
    data.dwRarity = ItemRarity::MAGIC;
    assert(label() == L"1-2" && GetLarzukSockets(&item) == 1);
    row.nGemSockets = 1; assert(label() == L"1");
    row.nGemSockets = 6;
    for (auto quality : { ItemRarity::SET, ItemRarity::UNIQUE, ItemRarity::RARE, ItemRarity::CRAFT }) {
        data.dwRarity = quality;
        assert(label() == L"1");
    }
    data.dwItemFlags = ItemFlags::SOCKETED; assert(label() == L"NA 0");
    data.dwItemFlags = 0;
    socketCount = 1; assert(label() == L"NA 0");
    socketCount = 0;
    row.nGemSockets = 0; assert(label() == L"NA 0");
    row.nGemSockets = 6;
    tables->nItemTypesTxtRecordCount = 1; assert(label() == L"NA 0");
    tables->nItemTypesTxtRecordCount = 64;
    assert(label() == L"1");

    data.dwRarity = ItemRarity::MAGIC;
    data.dwItemLevel = 89;
    characterLevel = 91;
    load("Show\n Location Ground\n Rarity Magic\n CraftLevel >= 90\n SetName Craft {CraftLevel}\nHide\n");
    const auto hidden = static_cast<uint32_t>(UnitFlagEx::NODRAW);
    ItemFilter::DrawGameUI();
    assert((item.dwFlagEx & hidden) && GetCraftLevel(&item) == 89);
    characterLevel = 92;
    ItemFilter::DrawGameUI(); // no packet or draw callback for the hidden item
    assert(!(item.dwFlagEx & hidden) && label() == L"Craft 90");
    characterLevel = 93;
    assert(label() == L"Craft 90"); // both odd, truncate before adding
    characterLevel = 94; assert(label() == L"Craft 91");
    D2CLIENT_GetPlayerUnit = noPlayer;
    assert(label() == L"Base" && GetCraftLevel(&item) == 0);
    D2CLIENT_GetPlayerUnit = getPlayer;
    assert(label() == L"Craft 91");
    std::ofstream("item.filter") << "Hide\n Location Inventroy\n";
    assert(!ItemFilter::ReloadFilter() && lastError.find(L"Inventroy") != lastError.npos);
    assert(label() == L"Craft 91");
    std::wcout << L"Item properties, live locations, Larzuk caps and crafting level changes passed" << std::endl;
}

// run.cmd launches a fresh process for every step in an isolated directory.
static void testLabelRestart(std::string_view step) {
    constexpr auto state = "d2lootfilter.state";
    if (step == "initial") {
        std::filesystem::remove("d2lootfilter-Alex.state");
        std::filesystem::remove("d2lootfilter-Blair.state");
        std::ofstream(state) << "all"; // old shared value must not leak
    }
    D2CLIENT_LabelKeys.character = "Alex";
    if (step == "invalid") std::ofstream(state) << "[Alex]\nDisplayMode=all-invalid\n";
    const bool disabled = step == "disabled" || step == "profile-disabled";
    std::ofstream("d2lootfilter.ini") << "[Setting]\nAltToggle=" << !disabled << "\n";
    std::ofstream("item.filter") << "Hide\n";
    BOOL labels = FALSE;
    D2CLIENT_ShowItems = &labels;
    D2CLIENT_DrawGameUI = drawUI;
    D2WIN_WndProc = forwardMessage;
    D2CLIENT_GetPlayerUnit = noPlayer;
    static UnitHashTable server[6]{};
    static ItemData data{};
    item.pItemData = &data;
    server[static_cast<int>(UnitType::ITEM)].table[99] = &item;
    D2CLIENT_ServerSideUnitHashTables = server;
    D2CLIENT_ClientSideUnitHashTables = nullptr;
    if (step == "runewords") return testRunewords();
    if (step == "vendor") return testVendor();
    if (step == "properties") return testProperties();
    if (step == "cleanup") return testCleanup();
    if (step.starts_with("save-")) return testSaveIdentity(step);
    if (step.starts_with("profile-")) return testProfileRestart(step);
    if (step.starts_with("level-")) return testLevelRestart(step == "level-save");
    auto expect = [&](bool visible, bool all) {
        ItemFilter::DrawGameUI();
        assert(ItemFilter::IsLoaded() && bool(labels) == visible);
        assert(bool(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)) == !all);
    };
    auto key = [](int msg, WPARAM code) {
        assert(ItemFilter::WndProc(nullptr, msg, code, 0) == 42);
    };
    const bool all = step == "all";
    const bool visible = all || step == "filtered" || step == "locked";
    expect(visible, all);
    if (disabled || step == "invalid") return;
    if (step == "off") {
        D2CLIENT_LabelKeys.character = "Blair";
        expect(true, true);
        std::string old;
        std::getline(std::ifstream(state), old);
        assert(old == "; Previous global DisplayMode=all");
        assert(!std::filesystem::exists("d2lootfilter-Alex.state"));
        assert(!std::filesystem::exists("d2lootfilter-Blair.state"));
        return;
    }
    if (step == "filtered") {
        key(WM_SYSKEYDOWN, VK_MENU);
        D2CLIENT_LabelKeys.character = "Blair";
        key(WM_SYSKEYUP, VK_MENU); // the previous character's key press expires
        expect(false, false);
        for (int i = 0; i < 2; ++i) {
            key(WM_SYSKEYDOWN, VK_MENU);
            key(WM_SYSKEYUP, VK_MENU);
        }
        expect(true, true);
        D2CLIENT_LabelKeys.character = "";
        expect(false, false);
        D2CLIENT_LabelKeys.character = "Alex";
        expect(true, false);
        D2CLIENT_LabelKeys.character = "Blair";
        expect(true, true);
        D2CLIENT_LabelKeys.character = "Alex";
        expect(true, false);
    }
    if (step == "initial") assert(std::filesystem::exists(state));
    HANDLE lock = INVALID_HANDLE_VALUE;
    if (step == "locked") {
        lock = CreateFileA(state, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        assert(lock != INVALID_HANDLE_VALUE);
    }
    key(WM_SYSKEYDOWN, VK_MENU);
    key(WM_SYSKEYUP, VK_MENU);
    expect(!all, visible && !all);
    if (step == "locked") {
        CloseHandle(lock);
        assert(errors == 1 && lastError.find(L"Cannot save character display mode") != std::wstring::npos);
        assert(ItemFilter::ReloadFilter());
        expect(true, true); // even on reload the live selection must survive a failed save
        return;
    }
    assert(!errors);
    key(WM_KEYDOWN, VK_END);
    key(WM_KEYDOWN, VK_ESCAPE);
    key(WM_KILLFOCUS, 0);
    *D2CLIENT_UIVar_Game = FALSE;
    labels = FALSE;
    ItemFilter::DrawGameUI();
    *D2CLIENT_UIVar_Game = TRUE;
    expect(!all, visible && !all);
}

int main(int argc, char** argv) {
    testShutdown();
    assert(GetDllOffset(0, 0x1000) == 0);
    std::ofstream("d2lootfilter.ini") << "# preserve this line\n";
    { Configuration unused; }
    std::string firstLine;
    std::getline(std::ifstream("d2lootfilter.ini"), firstLine);
    assert(firstLine == "# preserve this line");
    D2CLIENT_callDrawAltDownItemRectRet = reinterpret_cast<void*>(1);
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
    if (argc == 3 && std::string_view(argv[1]) == "--label-restart") {
        testLabelRestart(argv[2]);
        return 0;
    }
    std::ofstream("d2lootfilter.ini") << "[Setting]\nPath=./item.filter\n";
    std::ofstream("item.filter") << "Hide\n Stats @\nHide\n Typo 1\nShow\n Quantity\t17\n Mode 3\n";
    Configuration config;
    assert(!config.LoadSettings() && !config.IsLoaded() && GlobalRules.empty());
    std::ofstream("item.filter") << "Hide\n Typo 1\n";
    assert(!config.LoadSettings() && GlobalRules.empty());
    std::ofstream("item.filter") << "\n\n\n\nShow\n Quantity\t17\n Mode 3\n";
    assert(config.LoadSettings());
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
    std::ofstream("item.filter") <<
        "Hide\n Mode 3\n InventoryMaxQuantity > 0\n InventoryQuantity >= InventoryMaxQuantity\n"
        "Show\n MaxQuantity > 0\n Quantity <= MaxQuantity\n"
        " SetName {Name} {Quantity}/{MaxQuantity}\n"
        " SetDescription {Description} {InventoryQuantity}/{InventoryMaxQuantity}\n";
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 2);
    static ItemsTxt row{};
    items.nItemsTxtRecordCount = 1;
    items.pItemsTxt = &row;
    row.dwMaxStack = 20;
    assert(ReadMaxQuantity(&item) == 0);
    row.nStackable = 1;
    quantity = 12;
    bonus = 600;
    assert(ReadMaxQuantity(&item) == 511);
    bonus = 0;
    ItemFilter::RunRules(&item);
    auto label = []() {
        wchar_t buf[125] = L"Stack";
        ItemFilter::HandleItemName(&item, buf, 125);
        return std::wstring(buf);
    };
    assert(label() == L"Stack 12/20");
    bonus = 3;
    assert(label() == L"Stack 12/23");
    static Inventory inv{};
    static ItemData stackData[7]{};
    player.pInventory = &inv;
    inv.pFirstItem = stacks;
    inv.pLastItem = &stacks[6];
    inv.dwItemCount = 7;
    for (int i = 0; i < 7; ++i) {
        stacks[i].dwUnitType = UnitType::ITEM;
        stacks[i].dwUnitId = 100 + i;
        stacks[i].pItemData = &stackData[i];
        stackData[i].pNextItem = i < 6 ? &stacks[i+1] : nullptr;
    }
    stackData[2].nInvPage = InventoryPage::CUBE;
    stackData[3].nInvPage = InventoryPage::STASH;
    stacks[4].eItemAnimMode = ItemAnimationMode::BODY;
    stacks[5].dwLineId = 1;
    inv.pCursorItem = &stacks[6];
    D2CLIENT_GetPlayerUnit = getPlayer;
    // No UI, item render, tooltip, move packet or reload. Only the player is drawn.
    live = &item;
    D2CLIENT_UNITDRAW_DrawUnit = drawPlayer;
    static UnitHashTable server[6]{}, client[6]{};
    D2CLIENT_ServerSideUnitHashTables = server;
    D2CLIENT_ClientSideUnitHashTables = client;
    auto& ground = server[static_cast<int>(UnitType::ITEM)].table[99];
    ground = &item;
    ItemFilter::RefreshStackRules();
    wchar_t info[2048] = L"Bag";
    ItemFilter::GetItemDesc(info);
    assert(std::wstring(info) == L"Bag 32/45");
    for (auto count : {20u, 19u, 20u, 0u}) {
        carried = count;
        Sleep(130);
        assert(ItemFilter::UNITDRAW_DrawUnit(&player, 0, 0, 0, FALSE, FALSE));
        assert(ITEM_ACTIONS.at(99).bHide == (count == 20));
        assert(bool(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)) == (count == 20));
    }
    std::wcout << L"Ground visibility changed both ways on player frames" << std::endl;
    // The drop packet can arrive before the item lands. Only its mode changes.
    live = &item;
    item.eItemAnimMode = ItemAnimationMode::DROPPING;
    carried = 20;
    ItemFilter::RunRules(&item);
    assert(!ITEM_ACTIONS.at(99).bHide);
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    assert(ItemFilter::IsUnitNoDraw(&item) && ITEM_ACTIONS.at(99).bHide);
    carried = 7;
    ItemFilter::RefreshStackRules();
    assert(!ItemFilter::IsUnitNoDraw(&item));
    carried = 20;
    ItemFilter::RefreshStackRules();
    assert(ItemFilter::IsUnitNoDraw(&item) && ITEM_ACTIONS.at(99).bHide);
    carried = 19;
    // Neither a new packet nor any drawing callbacks for this hidden drop.
    live = nullptr;
    ground = nullptr;
    ItemFilter::RefreshStackRules();
    assert(ITEM_ACTIONS.at(99).bHide);
    live = &item;
    ground = &item;
    ItemFilter::RefreshStackRules();
    assert(!(ItemFilter::IsUnitNoDraw(&item) & 1));
    assert(!ITEM_ACTIONS.at(99).bHide && !(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)));
    assert(ITEM_ACTIONS.at(99).wsItemDesc == L"{Description} 44/45");
    item.eItemAnimMode = ItemAnimationMode::INVENTORY;
    quantity = 11;
    ItemFilter::RefreshStackRules();
    assert(label() == L"Stack 11/23");
    assert(ITEM_ACTIONS.at(99).wsItemName == L"{Name} 11/23");
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    quantity = 12;
    stackData[0].nInvPage = InventoryPage::STASH;
    ItemFilter::RefreshStackRules();
    assert(ItemFilter::IsUnitNoDraw(&item));
    stackData[1].nInvPage = InventoryPage::STASH;
    ItemFilter::RefreshStackRules();
    assert(!ItemFilter::IsUnitNoDraw(&item));
    assert(label() == L"Stack 12/23");
    static CharStatsTxt classes[7]{};
    wcscpy_s(classes[6].wszClassName, L"Assassin");
    data.nCharStatsTxtRecordCount = 7;
    data.pCharStatsTxt = classes;
    D2LANG_GetStringFromTblIndex = keyName;
    memcpy(row.szCode, "key ", 4);
    row.dwMaxStack = 12;
    bonus = 0;
    static ItemsTxt records[23]{};
    records[0] = row;
    const char* codes[] = {"key ", "tsc ", "ibk ", "isc ", "tbk ", "hp1 ", "hp5 ", "mp5 ", "rvs ", "rvl ", "lbl ", "mbl ", "hbl ", "yps ",
        "hp2 ", "hp3 ", "hp4 ", "mp1 ", "mp2 ", "mp3 ", "mp4 ", "vps ", "wms "};
    for (int i = 1; i < 23; ++i) {
        memcpy(records[i].szCode, codes[i], 4);
        records[i].wNameStr = i;
        records[i].nStackable = i < 5 && i % 2 == 0;
        records[i].dwMaxStack = records[i].nStackable ? 20 : 0;
    }
    items.pItemsTxt = records;
    items.nItemsTxtRecordCount = 23;
    std::ofstream("item.filter") <<
        "#show keys\nShow\n\tType Key\n\tPlayerClass != Assassin\n\tInventoryQuantity < 12\n\nHide\n";
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 2);
    items.nItemsTxtRecordCount = 1;
    stackData[0].nInvPage = InventoryPage::INVENTORY;
    carried = 11;
    ItemFilter::RunRules(&item);
    ItemFilter::RefreshStackRules();
    assert(!ITEM_ACTIONS.at(99).bHide);
    if (argc > 1 && std::string(argv[1]) == "--bench") {
        // 40 backpack slots, one stack. Stress all drops with the same rule.
        static Unit other[39]{};
        static ItemData slots[39]{};
        stackData[0].pNextItem = other;
        inv.dwItemCount = 40;
        inv.pLastItem = &other[38];
        for (int i = 0; i < 39; ++i) {
            other[i].dwUnitType = UnitType::ITEM;
            other[i].dwLineId = 1;
            other[i].pItemData = &slots[i];
            slots[i].pNextItem = i == 38 ? nullptr : &other[i+1];
        }
        static Unit drops[200]{};
        for (int size : {1, 200}) {
            ground = nullptr;
            for (int n = 0; n < size; ++n) {
                drops[n] = item;
                drops[n].dwUnitId = 99 + n * 128;
                drops[n].pRoomNext = ground;
                ground = &drops[n];
                ItemFilter::RunRules(ground);
            }
            ItemFilter::RefreshStackRules();
            for (int changing : {0, 1}) {
                const int rounds = 200;
                statReads = 0;
                const auto start = std::chrono::steady_clock::now();
                for (int r = 0; r < rounds; ++r) {
                    if (changing) carried = r % 2 ? 11 : 12;
                    for (int i = 0; i < 10; ++i) ItemFilter::RefreshStackRules();
                    for (int i = 0; i < 25; ++i)
                        for (int n = 0; n < size; ++n)
                            assert(bool(ItemFilter::IsUnitNoDraw(&drops[n]) & 1) == (carried >= 12));
                }
                const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now()-start);
                std::wcout << size << L" drops, " << changing << L" change/s: " << elapsed.count()/rounds
                           << L" us/s, " << statReads/rounds << L" stat calls/s" << std::endl;
            }
        }
        return 0;
    }
    // In 1.13c a previously visible drop retains ISINLOS. The Alt list
    // reads this bit directly, independently of the NODRAW test.
    constexpr auto inSight = static_cast<uint32_t>(UnitFlagEx::ISINLOS);
    constexpr auto noDraw = static_cast<uint32_t>(UnitFlagEx::NODRAW);
    constexpr auto otherFlag = static_cast<uint32_t>(UnitFlagEx::ITEMINIT);
    item.dwFlagEx = inSight | otherFlag;
    // The picked-up stack no longer exists after the merge. Refresh the
    // other ground key on the next player frame without waiting for a timer.
    uint8_t packet[8] = {0x9c, static_cast<uint8_t>(ItemAction::ADD_QUANTITY), 8, 0, 77};
    ItemFilter::HandlePacket(packet, mergeKey);
    assert(ItemFilter::UNITDRAW_DrawUnit(&player, 0, 0, 0, FALSE, FALSE));
    assert(ITEM_ACTIONS.at(99).bHide && (item.dwFlagEx & noDraw));
    assert(!(item.dwFlagEx & inSight) && (item.dwFlagEx & otherFlag));
    D2CLIENT_UNITDRAW_DrawUnit = drawDrop;
    item.dwFlagEx |= inSight; // a second drawing path refreshed line of sight
    assert(!ItemFilter::UNITDRAW_DrawUnit(&item, 0, 0, 0, FALSE, FALSE));
    assert(!renderedDrops && !(item.dwFlagEx & inSight));
    int before = draws;
    ItemFilter::DrawGroundItemRect(0, TRUE, &item, 1, 2, 3, 4, 0, DrawMode::TRANS_50);
    assert(draws == before);
    ItemFilter::DrawGroundItemRect(0, FALSE, &item, 1, 2, 3, 4, 0, DrawMode::TRANS_50);
    assert(draws == before);
    item.eItemAnimMode = ItemAnimationMode::INVENTORY;
    item.dwFlagEx = inSight | otherFlag;
    assert(!(ItemFilter::IsUnitNoDraw(&item) & 1) && item.dwFlagEx == (inSight | otherFlag));
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    assert(ItemFilter::IsUnitNoDraw(&item) & 1);
    const auto reads = statReads;
    for (int i = 0; i < 200; ++i) assert(ItemFilter::IsUnitNoDraw(&item) & 1);
    assert(statReads == reads);
    carried = 11;
    ItemFilter::RefreshStackRules();
    assert(!ITEM_ACTIONS.at(99).bHide && !(item.dwFlagEx & noDraw));
    assert(!(item.dwFlagEx & inSight)); // do not force visibility through walls
    item.dwFlagEx |= inSight; // native game line-of-sight pass
    assert(ItemFilter::UNITDRAW_DrawUnit(&item, 0, 0, 0, FALSE, FALSE));
    assert(renderedDrops == 1 && (item.dwFlagEx & inSight));
    render(&item, 0);
    item.dwFlagEx = 0;
    std::wcout << L"Previously visible ground sprite and Alt label passed" << std::endl;
    ITEM_ACTIONS.erase(99);
    Unit another = item;
    another.dwUnitId = 227;
    ground->pRoomNext = &another;
    live = nullptr; // The ID lookup is unavailable, but the live table still has the drop.
    for (auto count : {12u, 11u, 12u, 0u}) {
        carried = count;
        ItemFilter::RefreshStackRules();
        assert(ITEM_ACTIONS.contains(99) && ITEM_ACTIONS.at(99).bHide == (count >= 12));
        assert(bool(item.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)) == (count >= 12));
        assert(ITEM_ACTIONS.at(227).bHide == (count >= 12));
        assert(bool(another.dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)) == (count >= 12));
        char command[] = "/stackcheck";
        assert(!ItemFilter::CallCommand(command));
        assert(lastStatus.find(count >= 12 ? L"Hide | NoDraw true" : L"Show | NoDraw false") != std::wstring::npos);
    }
    ground->pRoomNext = nullptr;
    player.dwClassId = PlayerClass::ASSASSIN;
    ItemFilter::RunRules(&item);
    assert(ITEM_ACTIONS.at(99).bHide);
    player.dwClassId = PlayerClass::AMAZON;
    live = &item;
    items.nItemsTxtRecordCount = 0;
    std::wcout << L"Live table visibility without Mode passed" << std::endl;
    ModeCondition drops(L"3, 5");
    drops.Initialize(1, {});
    for (unsigned mode = 0; mode <= 6; ++mode) {
        item.eItemAnimMode = static_cast<ItemAnimationMode>(mode);
        assert(drops.Evaluate(&item) == (mode == 3 || mode == 5));
    }
    item.eItemAnimMode = ItemAnimationMode::GROUND;
    std::wcout << L"Item modes 0-6 passed" << std::endl;
    testingTomes = true;
    items.nItemsTxtRecordCount = 5;
    std::ofstream("item.filter") <<
        "Show\n Code tsc, isc\n InventoryQuantity < InventoryMaxQuantity\n"
        " SetName {Name} [{InventoryQuantity}/{InventoryMaxQuantity}]\n"
        "Hide\n Code tsc, isc\n";
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 2);
    item.dwLineId = 1;
    another.dwLineId = 3;
    another.eItemAnimMode = ItemAnimationMode::GROUND;
    ground->pRoomNext = &another;
    stacks[0].dwLineId = stacks[2].dwLineId = 4;
    stacks[1].dwLineId = 2;
    stacks[5].dwLineId = 1; // loose portal scroll
    pages[5] = 1;
    stackData[0].nInvPage = InventoryPage::STASH;
    stackData[1].nInvPage = InventoryPage::INVENTORY;
    pages[1] = 19;
    ItemFilter::RunRules(&item);
    ItemFilter::RunRules(&another);
    ItemFilter::RefreshStackRules();
    auto verify = [&](Unit& scroll, int n, int cap) {
        auto& a = ITEM_ACTIONS.at(scroll.dwUnitId);
        assert(a.inventoryStacks && a.inventoryStacks->quantity == n && a.inventoryStacks->capacity == cap);
        assert(a.bHide == (n >= cap) && bool(scroll.dwFlagEx & noDraw) == a.bHide);
        if (!a.bHide) assert(a.wsItemName == L"{Name} [" + std::to_wstring(n) + L"/" + std::to_wstring(cap) + L"]");
    };
    verify(item, 0, 0);
    verify(another, 19, 20);
    assert(ReadMaxQuantity(&item) == 0);
    stackData[0].nInvPage = InventoryPage::INVENTORY;
    pages[1] = 20;
    ItemFilter::RefreshStackRules();
    verify(item, 0, 20);
    verify(another, 20, 20);
    for (auto count : {19u, 20u, 19u, 20u}) {
        pages[0] = count;
        ItemFilter::RefreshStackRules();
        verify(item, count, 20);
        verify(another, 20, 20);
    }
    stackData[2].nInvPage = InventoryPage::INVENTORY;
    pages[2] = 7;
    ItemFilter::RefreshStackRules();
    verify(item, 27, 40);
    assert(ReadInventoryStacks(&item) == ReadInventoryStacks(&stacks[0]));
    pages[2] = 20;
    pages[1] = 18;
    ItemFilter::RefreshStackRules();
    verify(item, 40, 40);
    verify(another, 18, 20);
    stackData[1].nInvPage = InventoryPage::CUBE;
    ItemFilter::RefreshStackRules();
    verify(another, 0, 0);
    std::wcout << L"Town Portal and Identify tome visibility passed" << std::endl;
    items.nItemsTxtRecordCount = 23;
    std::ofstream("item.filter") <<
        "Hide\n Code hp1, hp2, hp3, hp4, hp5, mp1, mp2, mp3, mp4, mp5, rvs, rvl, vps, yps, wms\n InventoryQuantity >= InventoryMaxQuantity\n"
        "Show\n Code hp5, mp5, rvl\n SetName {Name} [{InventoryQuantity}/{InventoryMaxQuantity}]\n";
    config.LoadSettings();
    assert(errors == 2 && GlobalRules.size() == 2);
    static StaticPath paths[7]{};
    for (int i=0; i<7; ++i) {
        stacks[i].pStaticPath = &paths[i];
        stacks[i].eItemAnimMode = ItemAnimationMode::INVENTORY;
        stackData[i].nInvPage = InventoryPage::INVENTORY;
        stacks[i].dwLineId = 6;
    }
    auto place = [&](int index, uint32_t line, int slot) {
        stacks[index].dwLineId = line;
        stacks[index].eItemAnimMode = ItemAnimationMode::BELT;
        paths[index].nXPos = slot;
    };
    item.dwLineId = 6;
    another.dwLineId = 7;
    ItemFilter::RunRules(&item);
    ItemFilter::RunRules(&another);
    ItemFilter::RefreshStackRules();
    verify(item,0,0);
    verify(another,0,0);
    place(0,5,0);
    place(1,7,1);
    ItemFilter::RefreshStackRules();
    verify(item,1,1);
    verify(another,1,1);
    stacks[4].eItemAnimMode = ItemAnimationMode::BODY;
    stackData[4].nBodyLoc = 8;
    for (int i=10; i<=12; ++i) {
        stacks[4].dwLineId = i;
        ItemFilter::RefreshStackRules();
        verify(item,1,i-8);
        verify(another,1,i-8);
    }
    place(2,6,4);
    place(3,5,8);
    place(5,6,12);
    ItemFilter::RefreshStackRules();
    verify(item,4,4);
    verify(another,1,4);
    stacks[5].eItemAnimMode = ItemAnimationMode::INVENTORY;
    ItemFilter::RefreshStackRules();
    verify(item,3,4);
    place(5,6,2);
    ItemFilter::RefreshStackRules();
    verify(item,4,8);
    place(5,13,12);
    ItemFilter::RefreshStackRules();
    verify(item,3,3);
    place(0,8,0);
    ItemFilter::RefreshStackRules();
    verify(item,0,0);
    another.dwLineId = 9;
    ItemFilter::RunRules(&another);
    verify(another,1,1);
    stacks[5].eItemAnimMode = ItemAnimationMode::INVENTORY;
    ItemFilter::RefreshStackRules();
    verify(another,1,2);
    std::wcout << L"Belt columns, potion groups and live changes passed" << std::endl;
    std::wcout << L"Stack capacity and inventory tests passed" << std::endl;
    testDropSounds();
    testWorkflow();
    testExampleFilter(items, argc > 1 ? argv[1] : nullptr);
    std::wcout << L"Regression tests passed" << std::endl;
}
