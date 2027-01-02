#include <Windows.h>
#include "D2Ptrs.h"
#include "D2GLCompat.h"
#include "D2Tables.h"
#include "D2Structs.h"
#include "ItemFilter.h"
#include "Rule.h"
#include "Configuration.h"
#include "Utils.h"
#include "Hooking.h"
#include "Globals.h"
#include <queue>
#include <fstream>
#include <charconv>
#include <optional>
#include <utility>

// D2Win also draws non-item tooltips here. The candidate can be a small
// integer (0x0D in the 1.13c block tooltip) or an unrelated address.
// Resolve the ID through the game before reading any candidate fields.
static std::unordered_map<Unit*, uint32_t> trackedItems;
static InventoryTotals previousBag;
static uint32_t stackChecks = 0;
static uint32_t stackChanges = 0;
static bool usesBackpack = false;
static bool usesCraftLevel = false;
static void RefreshCraftRules();
static bool backpackDirty = false;
static WPARAM heldRevealKey = 0;

D2Shop D2Shop::Read113c(uintptr_t base) {
	if (!base) return {};
	// Check the NPC lookup and the purchase tooltip's choice between
	// normal trade (0) and gambling (2), including relocated operands.
	const auto* lookup = reinterpret_cast<const BYTE*>(base + 0x46150);
	const auto* price = reinterpret_cast<const BYTE*>(base + 0x46414);
	const auto npc = base + 0x11971D;
	const auto active = npc + offsetof(D2NpcInteraction, active);
	const auto gamble = base + 0x1197A8;
	const BYTE lookupCheck[] = { 0x85, 0xC0, 0x74, 0x26, 0x8B, 0x0D };
	const BYTE priceCheck[] = { 0x33, 0xDB, 0x85, 0xC0, 0x74, 0x05, 0xBB, 2, 0, 0, 0,
		0xE8, 0x27, 0xFD, 0xFF, 0xFF };
	if (lookup[0] != 0xA1 || memcmp(lookup + 1, &active, sizeof(active)) ||
		memcmp(lookup + 5, lookupCheck, sizeof(lookupCheck)) ||
		memcmp(lookup + 11, &npc, sizeof(npc)) ||
		price[0] != 0xA1 || memcmp(price + 1, &gamble, sizeof(gamble)) ||
		memcmp(price + 5, priceCheck, sizeof(priceCheck))) return {};
	return { reinterpret_cast<const D2NpcInteraction*>(npc), reinterpret_cast<const BOOL*>(gamble) };
}

// Use the same live binding table as the game's keyboard dispatcher. Check
// its bounds, entry stride and Show Items callbacks before reading the table.
D2LabelKeys D2LabelKeys::Read113c(uintptr_t base) {
	D2LabelKeys result;
	// Verify the name passed to the game's "%s%s.key" format independently.
	const auto name = base + 0x119928;
	const auto format = base + 0xD6858;
	const auto* path = reinterpret_cast<const BYTE*>(base + 0x38F65);
	if (path[0] == 0x68 && !memcmp(path + 1, &name, sizeof(name)) &&
		path[13] == 0x68 && !memcmp(path + 14, &format, sizeof(format)) &&
		!memcmp(reinterpret_cast<const char*>(format), "%s%s.key", 9))
		result.character = reinterpret_cast<const char*>(name);

	// Follow the local .key path resolver used by 1.13c (Fog #10115).
	// Use the client's imported function, including any save-path redirection.
	const auto* call = reinterpret_cast<const BYTE*>(base + 0x38EE4);
	const auto* thunk = reinterpret_cast<const BYTE*>(base + 0xBF98);
	const auto slot = base + 0xCEE38;
	const auto realm = base + 0x119860;
	const BYTE resolve[] = { 0xE8, 0xAF, 0x30, 0xFD, 0xFF, 0xA0 };
	if (result.character && !memcmp(call, resolve, sizeof(resolve)) &&
		!memcmp(call + 6, &realm, sizeof(realm)) && thunk[0] == 0xFF && thunk[1] == 0x25 &&
		!memcmp(thunk + 2, &slot, sizeof(slot))) {
		memcpy(&result.savePath, reinterpret_cast<const void*>(slot), sizeof(result.savePath));
		result.realm = reinterpret_cast<const char*>(realm);
	}

	// Esc must still work when a modified key dispatcher falls back to Alt.
	const auto menu = base + 0xFADA4;
	const auto* menuCheck = reinterpret_cast<const BYTE*>(base + 0x3C892);
	if (menuCheck[0] == 0xA1 && !memcmp(menuCheck + 1, &menu, sizeof(menu)))
		result.menu = reinterpret_cast<const BOOL*>(menu);

	const auto table = base + 0x11A2E0;
	const auto end = table + Count * sizeof(D2KeyBinding);
	const auto* scan = reinterpret_cast<const BYTE*>(base + 0x38BC8);
	const BYTE next[] = { 0x83, 0xC1, 0x0A, 0x42, 0x81, 0xF9 };
	const auto* handlers = reinterpret_cast<const uintptr_t*>(base + 0xF4F10 + ShowItems * 12);
	if (scan[0] != 0xB9 || memcmp(scan + 1, &table, sizeof(table)) ||
		memcmp(scan + 0x33, next, sizeof(next)) || memcmp(scan + 0x39, &end, sizeof(end)) ||
		handlers[0] != base + 0x3B230 || handlers[1] != base + 0x3AEA0) return result;
	result.bindings = reinterpret_cast<const D2KeyBinding*>(table);
	result.chat = reinterpret_cast<const BOOL*>(base + 0xFAD94);
	if (!result.menu) result.menu = reinterpret_cast<const BOOL*>(menu);
	result.inputMode = reinterpret_cast<const uint32_t*>(base + 0x11C434);
	return result;
}

bool D2LabelKeys::Matches(WPARAM key) const {
	if (!bindings) return key == VK_MENU; // previous behavior on a modified client
	// The rows can move and either slot can be empty. Never assume a fixed
	// primary key or fall back to Alt when the player cleared both slots.
	for (size_t i = 0; i < Count; ++i) {
		if (bindings[i].key == key && bindings[i].action < 57)
			return bindings[i].action == ShowItems;
	}
	return false;
}

bool D2LabelKeys::Blocked() const {
	return (menu && *menu) || (bindings && (*chat || *inputMode == 2));
}

// The 1.13c client checks UI flag 13 right before drawing ground labels.
// Only use it if the loaded renderer actually reads that relocated address.
static BOOL* InstallLabelToggle() {
	if (GetGameVersion() != D2Version::V113c || !DLLBASE_D2CLIENT) return nullptr;
	const auto* check = reinterpret_cast<const BYTE*>(DLLBASE_D2CLIENT + 0xC3D4E);
	const auto flag = DLLBASE_D2CLIENT + 0xFADB4;
	const auto layout = DLLBASE_D2CLIENT + 0x11C414;
	if (check[0] != 0x39 || check[1] != 0x1D || memcmp(check + 2, &flag, sizeof(flag))
		|| check[6] != 0x74 || check[7] != 0x13) return nullptr;
	// Immediately afterwards the client checks whether both panels are open.
	if (check[8] != 0x83 || check[9] != 0x3D || memcmp(check + 10, &layout, sizeof(layout))
		|| check[14] != 3 || check[15] != 0x74 || check[16] != 0x0A) return nullptr;

	// Verify the lookup used by this renderer and the entire decision before
	// enabling the toggle. Leave a different or already modified client alone.
	const BYTE lookup[] = { 0xE8, 0x9F, 0x8A, 0xFF, 0xFF };
	const BYTE decision[] = { 0x8B, 0x44, 0x24, 0x1C, 0x85, 0xC0, 0x5F, 0x5D, 0x75, 0x23 };
	auto* site = reinterpret_cast<BYTE*>(DLLBASE_D2CLIENT + 0x59483);
	if (!D2CLIENT_fpGroundHoverUnit ||
		memcmp(reinterpret_cast<const void*>(DLLBASE_D2CLIENT + 0x58FDC), lookup, sizeof(lookup)) ||
		memcmp(site, decision, sizeof(decision))) return nullptr;
	if (!Hooking::SetCall(site, &ItemFilter::CheckLabelHover_STUB_113c, 6)) return nullptr;
	D2CLIENT_LabelKeys = D2LabelKeys::Read113c(DLLBASE_D2CLIENT);
	D2CLIENT_PanelLayout = reinterpret_cast<const uint32_t*>(layout);

	// Verify the inventory UI flag separately. If another plugin changed this
	// check, keep the previous pause-on-panels behavior and the Alt cycle.
	const auto* inventoryCheck = reinterpret_cast<const BYTE*>(DLLBASE_D2CLIENT + 0xC3ADF);
	const auto inventoryFlag = DLLBASE_D2CLIENT + 0xFAD84;
	if (inventoryCheck[0] == 0x39 && inventoryCheck[1] == 0x1D &&
		!memcmp(inventoryCheck + 2, &inventoryFlag, sizeof(inventoryFlag)) &&
		inventoryCheck[6] == 0x75 && inventoryCheck[7] == 0x30)
		D2CLIENT_InventoryOpen = reinterpret_cast<const BOOL*>(inventoryFlag);
	return reinterpret_cast<BOOL*>(flag);
}

enum class LabelMode { Off, Filtered, All };
static LabelMode labelMode = LabelMode::Off;
static WPARAM pendingLabelKey = 0;

static bool escapeHeld = false;
struct CharacterState {
	std::string name;
	LabelMode mode = LabelMode::Off;
	std::string profile = "default";
	std::optional<int32_t> filterLevel;
	std::optional<int32_t> pingLevel;
	std::string createdUtc;
};
static CharacterState selection;

// Compare only the identity of the local player. The free hook invalidates
// it even if the next game reuses the same address for the same character.
static const Unit* announcedPlayer = nullptr;

static const wchar_t* DisplayModeName() {
	return labelMode == LabelMode::Filtered ? L"Filtered" :
		labelMode == LabelMode::All ? L"All" : L"Off";
}

void ItemFilter::ShowFilterStatus() {
	const auto& profile = m_Config.Profile();
	INFO_LOG(std::format(L"Profile: {} | FilterLevel: {} | PingLevel: {} | DisplayMode: {}",
		std::wstring(profile.begin(), profile.end()), FilterLevel(), PingLevel(), DisplayModeName()));
}

static std::optional<int32_t> ParseLevel(std::string_view text) {
	int32_t level = 0;
	const auto end = text.data() + text.size();
	const auto parsed = std::from_chars(text.data(), end, level);
	if (parsed.ec != std::errc{} || parsed.ptr != end || level < 0) return std::nullopt;
	return level;
}

static constexpr wchar_t stateFile[] = L"d2lootfilter.state";

// Preserve all seven fractional digits of a Windows FILETIME. Canonical UTC
// strings sort chronologically, including two creations in the same second.
static std::string CreationUtc(FILETIME time) {
	SYSTEMTIME utc{};
	if ((!time.dwHighDateTime && !time.dwLowDateTime) || !FileTimeToSystemTime(&time, &utc)) return {};
	const uint64_t ticks = (uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime;
	return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}.{:07}Z",
		utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute, utc.wSecond, ticks % 10000000);
}

static bool ValidCreationUtc(std::string_view value) {
	if (value.size() != 28 || !value.ends_with('Z')) return false;
	SYSTEMTIME utc{};
	unsigned fraction = 0;
	if (sscanf_s(std::string(value).c_str(), "%4hu-%2hu-%2huT%2hu:%2hu:%2hu.%7uZ",
		&utc.wYear, &utc.wMonth, &utc.wDay, &utc.wHour, &utc.wMinute, &utc.wSecond, &fraction) != 7)
		return false;
	FILETIME time{};
	if (!SystemTimeToFileTime(&utc, &time)) return false;
	const uint64_t ticks = ((uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime) + fraction;
	return CreationUtc({ DWORD(ticks), DWORD(ticks >> 32) }) == value;
}

static std::string LocalSaveFolder() {
	const auto& client = D2CLIENT_LabelKeys;
	if (!client.savePath || !client.realm || *client.realm || selection.name.empty() ||
		selection.name.find_first_of("\\/:*?\"<>|") != std::string::npos) return {};
	char folder[MAX_PATH]{};
	client.savePath(folder, sizeof(folder));
	const auto length = strnlen(folder, sizeof(folder));
	if (!length || length == sizeof(folder)) return {};
	std::string path(folder, length);
	if (path.back() != '\\' && path.back() != '/') path += '\\';
	return path;
}

static std::string ReadSaveCreation(bool& copied) {
	auto path = LocalSaveFolder();
	if (path.empty()) return {};
	path += selection.name + ".d2s";
	WIN32_FILE_ATTRIBUTE_DATA data{};
	if (!GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data) ||
		(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || (!data.nFileSizeHigh && !data.nFileSizeLow))
		return {};
	// A copy can have a creation time later than its last modification.
	copied = CompareFileTime(&data.ftLastWriteTime, &data.ftCreationTime) < 0;
	return CreationUtc(data.ftCreationTime);
}

// Use the same escaping as older per-character filenames. A modded name
// cannot introduce a path separator or an extra section header.
static std::string CharacterKey(std::string_view name = selection.name) {
	std::string key;
	for (unsigned char c : name) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
			(c >= '0' && c <= '9') || c == '_' || c == '-') key += c;
		else key += std::format("%{:02X}", c);
	}
	return key;
}

static std::string_view TrimState(std::string_view text) {
	const auto first = text.find_first_not_of(" \t\r\n");
	if (first == text.npos) return {};
	return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

struct StateSection {
	std::string_view key;
	size_t start, end;
	bool character = false;
};

// Only the current section is replaced. Preserve every other character's
// bytes, including values introduced by a different version of the filter.
struct CharacterFile {
	std::string text;
	size_t begin = std::string::npos;
	size_t end = 0;

	bool Read(std::string_view key, std::vector<StateSection>* sections = nullptr) {
		if (GetFileAttributesW(stateFile) == INVALID_FILE_ATTRIBUTES)
			return GetLastError() == ERROR_FILE_NOT_FOUND;
		std::ifstream file(stateFile, std::ios::binary | std::ios::ate);
		const auto size = file.tellg();
		if (size < 0 || size > 4 * 1024 * 1024) return false;
		text.resize(static_cast<size_t>(size));
		file.seekg(0);
		if (!file.read(text.data(), text.size()) || text.find('\0') != text.npos) return false;

		const auto old = TrimState(text);
		if (old == "off" || old == "filtered" || old == "all")
			text = std::format("; Previous global DisplayMode={}\n", old);

		bool inSection = false;
		bool inTarget = false;
		for (size_t pos = text.starts_with("\xEF\xBB\xBF") ? 3 : 0; pos < text.size();) {
			const auto start = pos;
			const auto newline = text.find('\n', pos);
			pos = newline == text.npos ? text.size() : newline + 1;
			const auto line = TrimState(std::string_view(text).substr(start, pos - start));
			if (line.empty()) {
				if (sections && inSection && sections->back().end == start) sections->back().end = pos;
				continue;
			}
			if (line.front() == ';' || line.front() == '#') continue;
			if (line.front() == '[') {
				if (line.size() < 3 || line.back() != ']') return false;
				inSection = true;
				const auto section = TrimState(line.substr(1, line.size() - 2));
				if (sections) sections->push_back({ section, start, pos });
				inTarget = section == key;
				if (inTarget) {
					if (begin != text.npos) return false; // ambiguous duplicate
					begin = end = pos;
				}
			} else if (!inSection) return false;
			else {
				if (inTarget) end = pos; // preserve trailing comments and blank lines
				if (sections) {
					auto& section = sections->back();
					section.end = pos;
					const auto split = line.find('=');
					if (split != line.npos && TrimState(line.substr(0, split)) == "DisplayMode")
						section.character = true;
				}
			}
		}
		return true;
	}
};

static void ParseCharacterState(std::string_view remaining, bool legacy) {
	auto readLine = [&]() {
		auto line = remaining.substr(0, remaining.find('\n'));
		remaining.remove_prefix(line.size());
		if (!remaining.empty()) remaining.remove_prefix(1);
		if (line.ends_with('\r')) line.remove_suffix(1);
		return line;
	};
	auto readMode = [](std::string_view mode) {
		if (mode == "filtered") selection.mode = LabelMode::Filtered;
		else if (mode == "all") selection.mode = LabelMode::All;
	};
	// Legacy files contain a bare mode and optionally a profile on line two.
	if (legacy && remaining.find('=') == remaining.npos) {
		readMode(readLine());
		const auto profile = readLine();
		if (Configuration::ValidProfile(profile)) selection.profile = profile;
		return;
	}
	while (!remaining.empty()) {
		const auto line = readLine();
		const auto split = line.find('=');
		if (split == line.npos) continue;
		const auto key = TrimState(line.substr(0, split));
		const auto value = TrimState(line.substr(split + 1));
		if (key == "DisplayMode") readMode(value);
		else if (key == "Profile" && Configuration::ValidProfile(value)) selection.profile = value;
		else if (key == "FilterLevel") selection.filterLevel = ParseLevel(value);
		else if (key == "PingLevel") selection.pingLevel = ParseLevel(value);
		else if (key == "D2SCreatedUtc" && ValidCreationUtc(value)) selection.createdUtc = value;
	}
}

// Return true only when a new section should be created after the filter
// loads and the INI defaults for missing levels are known.
static bool ReadCharacterState(std::string_view name) {
	selection = { std::string(name) };
	if (name.empty()) return false;
	const auto key = CharacterKey();
	CharacterFile shared;
	if (!shared.Read(key)) {
		ERROR_LOG(L"Cannot read d2lootfilter.state. Using defaults.");
		return false;
	}
	if (shared.begin != shared.text.npos) {
		ParseCharacterState(std::string_view(shared.text).substr(shared.begin, shared.end - shared.begin), false);
		return false;
	}

	const auto path = "d2lootfilter-" + key + ".state";
	if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
		std::ifstream legacy(path, std::ios::binary);
		char data[256]{};
		legacy.read(data, sizeof(data));
		if (!legacy.eof() || legacy.bad()) {
			ERROR_LOG(L"Cannot import old character settings. Using defaults.");
			return false;
		}
		ParseCharacterState({ data, static_cast<size_t>(legacy.gcount()) }, true);
	} else if (GetLastError() != ERROR_FILE_NOT_FOUND) return false;
	return true;
}

// Serialize read/modify/replace across multiple local PlugY instances.
struct CharacterWriteLock {
	HANDLE handle = CreateMutexW(nullptr, FALSE, L"Local\\D2LootFilter.CharacterState");
	DWORD result = handle ? WaitForSingleObject(handle, 100) : WAIT_FAILED;
	bool acquired() const { return result == WAIT_OBJECT_0 || result == WAIT_ABANDONED; }
	~CharacterWriteLock() {
		if (acquired()) ReleaseMutex(handle);
		if (handle) CloseHandle(handle);
	}
};

static bool ReplaceStateFile(const wchar_t* path, std::string_view text) {
	wchar_t temp[MAX_PATH];
	if (!GetTempFileNameW(L".", L"d2l", 0, temp)) return false;
	std::ofstream file(temp, std::ios::binary);
	file << text;
	file.close();
	if (file && MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING)) return true;
	DeleteFileW(temp);
	return false;
}

static bool WriteCharacterState(LabelMode mode, std::string_view profile, int filter, int ping, bool createOnly) {
	if (selection.name.empty()) return false;
	const auto key = CharacterKey();
	CharacterWriteLock lock;
	CharacterFile shared;
	if (!lock.acquired() || !shared.Read(key)) return false;
	if (shared.begin == shared.text.npos) {
		if (!shared.text.empty() && shared.text.back() != '\n') shared.text += '\n';
		if (!shared.text.empty()) shared.text += '\n';
		shared.text += "[" + key + "]\n";
		shared.begin = shared.end = shared.text.size();
	} else if (createOnly) return true;

	auto settings = std::format("DisplayMode={}\nProfile={}\nFilterLevel={}\nPingLevel={}\n",
		mode == LabelMode::Filtered ? "filtered" : mode == LabelMode::All ? "all" : "off",
		profile, filter, ping);
	if (!selection.createdUtc.empty()) settings += "D2SCreatedUtc=" + selection.createdUtc + "\n";
	// A manually added section may end right after the closing bracket.
	const bool needsNewline = shared.begin && shared.text[shared.begin - 1] != '\n';
	const bool followed = shared.end < shared.text.size() && shared.text[shared.end] == '[';
	shared.text.replace(shared.begin, shared.end - shared.begin,
		(needsNewline ? "\n" : "") + settings + (followed ? "\n" : ""));

	return ReplaceStateFile(stateFile, shared.text);
}

// Only accept a key the character writer could have produced. In particular,
// never pass separators, wildcards or embedded NULs to the filesystem.
static std::string CharacterName(std::string_view key) {
	if (key.size() > 45) return {};
	std::string name;
	for (size_t i = 0; i < key.size(); ++i) {
		unsigned char c = key[i];
		if (c == '%') {
			if (i + 2 >= key.size()) return {};
			const auto hex = key.data() + i + 1;
			auto result = std::from_chars(hex, hex + 2, c, 16);
			if (result.ec != std::errc{} || result.ptr != hex + 2) return {};
			i += 2;
		}
		if (c < 32) return {};
		name += c;
	}
	if (name.size() > 15 || name.find_first_of("\\/:*?\"<>|") != name.npos ||
		CharacterKey(name) != key) return {};
	return name;
}

struct CleanupPreview {
	std::string folder, character, original;
	std::vector<std::string> missing;
	bool operator==(const CleanupPreview&) const = default;
};
static std::optional<CleanupPreview> pendingCleanup;

static std::string VerifiedCleanupFolder() {
	const auto* current = D2CLIENT_LabelKeys.character;
	if (!ItemFilter::IsTxtDataLoaded() || !announcedPlayer || !current ||
		strnlen(current, 16) >= 16 || selection.name != current) return {};
	const auto folder = LocalSaveFolder();
	if (folder.empty()) return {};
	char absolute[MAX_PATH]{};
	const auto length = GetFullPathNameA(folder.c_str(), MAX_PATH, absolute, nullptr);
	if (!length || length >= MAX_PATH) return {};
	std::string path(absolute, length);
	if (path.back() != '\\') path += '\\';
	WIN32_FIND_DATAA active{};
	const auto search = FindFirstFileA((path + selection.name + ".d2s").c_str(), &active);
	if (search == INVALID_HANDLE_VALUE) return {};
	FindClose(search);
	if ((active.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
		(!active.nFileSizeHigh && !active.nFileSizeLow)) return {};
	return path;
}

static void CleanupCharacters(std::string_view argument) {
	auto previous = std::exchange(pendingCleanup, std::nullopt);
	const bool confirm = argument == "confirm";
	if (!argument.empty() && !confirm) {
		ERROR_LOG(L"Usage: /cleanup or /cleanup confirm");
		return;
	}
	if (confirm && !previous) {
		ERROR_LOG(L"Run /cleanup first to preview missing characters.");
		return;
	}

	CharacterWriteLock lock;
	CharacterFile shared;
	std::vector<StateSection> sections;
	if (!lock.acquired() || !shared.Read(CharacterKey(), &sections)) {
		ERROR_LOG(L"Cleanup canceled. Cannot read d2lootfilter.state safely.");
		return;
	}
	CleanupPreview plan{ VerifiedCleanupFolder(), selection.name };
	if (plan.folder.empty()) {
		ERROR_LOG(L"Cleanup canceled. Cannot verify the active local .d2s file.");
		return;
	}

	// Probe exact filenames so Windows handles case and character encoding.
	// Only a definite missing file qualifies. A missing folder is an error.
	std::string cleaned;
	size_t kept = 0;
	for (const auto& section : sections) {
		if (!section.character) continue;
		const auto name = CharacterName(section.key);
		if (name.empty() || !_stricmp(name.c_str(), plan.character.c_str())) continue;
		const auto path = plan.folder + name + ".d2s";
		WIN32_FILE_ATTRIBUTE_DATA data{};
		if (GetFileAttributesExA(path.c_str(), GetFileExInfoStandard, &data)) continue;
		if (GetLastError() != ERROR_FILE_NOT_FOUND || path.size() >= MAX_PATH) {
			ERROR_LOG(L"Cleanup canceled. Cannot check all local saves.");
			return;
		}
		plan.missing.push_back(name);
		cleaned.append(shared.text, kept, section.start - kept);
		kept = section.end;
	}
	if (plan.missing.empty()) {
		INFO_LOG(L"Cleanup: No missing characters found.");
		return;
	}
	cleaned.append(shared.text, kept);
	plan.original = std::move(shared.text);
	if (!confirm) {
		std::wstring names;
		for (const auto& name : plan.missing) {
			if (names.size() + name.size() > 90) {
				INFO_LOG(L"Missing: " + names);
				names.clear();
			}
			if (!names.empty()) names += L", ";
			for (unsigned char c : name) names += wchar_t(c);
		}
		INFO_LOG(L"Missing: " + names);
		INFO_LOG(std::format(L"Cleanup: {} missing in this save folder. Use /cleanup confirm.", plan.missing.size()));
		pendingCleanup = std::move(plan);
		return;
	}
	if (*previous != plan) {
		ERROR_LOG(L"Cleanup canceled. Settings or saves changed. Run /cleanup again.");
		return;
	}
	if (!ReplaceStateFile(L"d2lootfilter.state.bak", plan.original) ||
		!ReplaceStateFile(stateFile, cleaned)) {
		ERROR_LOG(L"Cleanup failed. Original d2lootfilter.state kept.");
		return;
	}
	INFO_LOG(std::format(L"Cleanup: Removed {} entries. Backup: d2lootfilter.state.bak", plan.missing.size()));
}

static bool SaveCharacterState(bool createOnly = false) {
	if (!WriteCharacterState(selection.mode, selection.profile, ItemFilter::FilterLevel(),
		ItemFilter::PingLevel(), createOnly)) return false;
	selection.filterLevel = ItemFilter::FilterLevel();
	selection.pingLevel = ItemFilter::PingLevel();
	return true;
}

static bool PanelOpen() {
	return D2CLIENT_PanelLayout && *D2CLIENT_PanelLayout != 0;
}

// labelMode is the user selection. The game can clear its display flag
// independently while opening inventory, vendors, stash or other panels.
static void SyncGroundLabels() {
	// The native renderer clips loot to the left half for a right-side inventory.
	// A vendor or stash can also set InventoryOpen, but occupies both halves.
	const bool inventoryOnly = D2CLIENT_PanelLayout && *D2CLIENT_PanelLayout == 1 &&
		D2CLIENT_InventoryOpen && *D2CLIENT_InventoryOpen;
	// Esc dismisses Show Items before opening the menu. Leave it cleared
	// throughout native key processing and until the menu is actually closed.
	const bool menuOpen = D2CLIENT_LabelKeys.menu && *D2CLIENT_LabelKeys.menu;
	if (menuOpen) escapeHeld = false; // the menu may consume the key-up
	const BOOL visible = labelMode != LabelMode::Off && !escapeHeld && !menuOpen &&
		(!PanelOpen() || inventoryOnly);
	if (D2CLIENT_ShowItems && *D2CLIENT_ShowItems != visible) *D2CLIENT_ShowItems = visible;
}

// On 1.13c the world tooltip is drawn before the list of ground labels.
// The list normally clears both tooltip and selection on a label miss.
// Preserve the current world target during a toggle, never a previous frame's.
static BOOL HasTooltipTarget(bool allowHud) {
	if (labelMode == LabelMode::Off) return FALSE;
	// The inventory has already drawn its tooltip when the ground-label pass
	// finishes. Preserve it on every frame without dereferencing the UI item.
	if (D2CLIENT_GetHoverItem && *D2CLIENT_GetHoverItem) return TRUE;
	using GetTarget = Unit* (__stdcall*)();
	const auto* target = reinterpret_cast<GetTarget>(D2CLIENT_fpGroundHoverUnit)();
	// Skill buttons have no world target. Allow them only while drawing a
	// plain frame, never when deciding whether to retain a world selection.
	if (!target) return allowHud;
	switch (target->dwUnitType) {
	case UnitType::OBJECT:
	case UnitType::TILE:
	case UnitType::MONSTER:
	case UnitType::PLAYER:
		return TRUE;
	default:
		return FALSE;
	}
}

static BOOL __stdcall KeepHoverTooltip() {
	return HasTooltipTarget(false);
}

// Reproduce the client's label-hit test. The inserted call adds one return
// address to the original stack offset. The following pops preserve ZF for JNZ.
void __declspec(naked) __stdcall ItemFilter::CheckLabelHover_STUB_113c() {
	__asm {
		mov eax, [esp + 0x20]
		test eax, eax
		jnz finished
		push ecx
		push edx
		call KeepHoverTooltip
		pop edx
		pop ecx
		test eax, eax
	finished:
		ret
	}
}

static bool RevealAll() {
	return heldRevealKey || labelMode == LabelMode::All;
}

static void SetDisplay(LabelMode mode, WPARAM revealKey);

static bool IsDrop(const Unit* item) {
	return item->eItemAnimMode == ItemAnimationMode::GROUND ||
		item->eItemAnimMode == ItemAnimationMode::DROPPING;
}

static bool ShouldHideDrop(const ActionResult& action) {
	return action.bHide && !ItemFilter::IsFilterDebug();
}

// 1.13c schedules the falling sound and the item-specific impact inside
// the packet handler, before RunRules. Keep the request local to that packet.
static void* originalDropSound = nullptr;
static bool muteHiddenDrops = false;
static uint32_t mutedDrops = 0;

struct DropRequest {
	static inline thread_local DropRequest* active = nullptr;
	DropRequest* outer = active;
	uint32_t id;
	Unit* item = nullptr;

	explicit DropRequest(uint32_t unitId) : id(unitId) {
		active = originalDropSound && muteHiddenDrops ? this : nullptr;
	}
	~DropRequest() { active = outer; }
};

// D2Client passes the item in EAX, __fastcall uses ECX.
static void __declspec(naked) __fastcall PlayDropSound(Unit*) {
	__asm {
		mov eax, ecx
		jmp dword ptr [originalDropSound]
	}
}

static void __fastcall OnDropSound(Unit* item) {
	auto* request = DropRequest::active;
	if (request && ItemFilter::IsItem(item) && item->dwUnitId == request->id && IsDrop(item)) {
		request->item = item;
		return;
	}
	PlayDropSound(item);
}

static void __declspec(naked) DropSoundStub() {
	__asm {
		mov ecx, eax
		jmp OnDropSound
	}
}

void ItemFilter::InstallDropSoundHook(void* entry) {
	// Five complete instructions, no relative operands. Leave a modified
	// entry (e.g. another plug-in's jump) alone.
	constexpr BYTE prologue[] = { 0x51, 0x53, 0x56, 0x57, 0x8B, 0xF0 };
	if (!entry || memcmp(entry, prologue, sizeof(prologue)) != 0) return;
	Hooking::TrampolineHook(entry, &DropSoundStub, &originalDropSound, sizeof(prologue));
}

// In 1.13c the Alt list and cursor selection read ISINLOS independently.
// NODRAW skips the client's normal line-of-sight update, so a drop that was
// visible can keep its old label. Never force line of sight when showing it.
static bool ApplyDropVisibility(Unit* item, const ActionResult& action) {
	if (!IsDrop(item)) return false;
	constexpr auto noDraw = static_cast<uint32_t>(UnitFlagEx::NODRAW);
	constexpr auto inSight = static_cast<uint32_t>(UnitFlagEx::ISINLOS);
	if (!RevealAll() && ShouldHideDrop(action)) {
		item->dwFlagEx = (item->dwFlagEx | noDraw) & ~inSight;
		return true;
	}
	if (item->dwFlagEx & noDraw) item->dwFlagEx &= ~noDraw;
	return false;
}

static bool IsTrackedItem(Unit* candidate) {
	auto it = trackedItems.find(candidate);
	return it != trackedItems.end() && FindUnit(it->second, UnitType::ITEM) == candidate;
}

static std::queue<uint32_t> AUTOMAP_ITEMS;

const char* CMD_RELOAD = "/reload";
const char* CMD_FILTERLEVEL = "/fl";
const char* CMD_FILTERLEVEL2 = "/filterlevel";
const char* CMD_PINGLEVEL = "/pl";
const char* CMD_PINGLEVEL2 = "/pinglevel";
const char* CMD_DEBUG = "/debug";
const char* CMD_TEST = "/test";
const char* CMD_CLIP = "/clip";

ItemFilter::ItemFilter() {
	D2CLIENT_ShowItems = InstallLabelToggle();
	//check if plugy already installed a command hook
	//if so we do a trampoline, if not we isntall our own stub.
	bool IsPlugyCommandHook = (*(BYTE*)D2CLIENT_callCommand) == 0xE8;
	
	//alot of 114d functions need diff stubs or they changed from __stdcall to __fastcall
	if (GetGameVersion() == D2Version::V114d) {
		//Item Action Own/World Packet Hooks
		Hooking::TrampolineHook(D2CLIENT_ItemActionWorld, &ItemActionWorld, reinterpret_cast<void**>(&D2CLIENT_ItemActionWorld), 9);
		Hooking::TrampolineHook(D2CLIENT_ItemActionOwned, &ItemActionOwned, reinterpret_cast<void**>(&D2CLIENT_ItemActionOwned), 9);

		//Item Name Hook
		Hooking::TrampolineHook(D2CLIENT_GetItemName_114d, &GetItemName_114d, reinterpret_cast<void**>(&D2CLIENT_GetItemName_114d), 8);

		//Item Desc Hook
		Hooking::SetJmp(D2CLIENT_fpGetItemDescPatch, &GetItemDesc_STUB_114d, 6);
		
		//Automap Draw Hook
		Hooking::TrampolineHook(D2CLIENT_AUTOMAP_Draw, &AUTOMAP_Draw, reinterpret_cast<void**>(&D2CLIENT_AUTOMAP_Draw), 9);

		//Unit Draw Hook
		Hooking::TrampolineHook(D2CLIENT_UNITDRAW_DrawUnit, &UNITDRAW_DrawUnit, reinterpret_cast<void**>(&D2CLIENT_UNITDRAW_DrawUnit), 6);

		//No draw hooks
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_1, &CheckUnitNoDraw1_STUB, 9);
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_2, &CheckUnitNoDraw2_STUB_114d, 9);

		//Call Command Hook
		Hooking::SetCall(D2CLIENT_callCommand, &CallCommand_STUB_114d, 5);

		//Item Rect on Ground Hooks
		Hooking::SetCall(D2WIN_callDrawAltDownItemRectPatch, &DrawAltDownItemRect_STUB_114d, 5);
		Hooking::SetCall(D2WIN_callDrawHoverItemRectPatch, &DrawHoverItemRect_STUB, 5);

		//Item Rect in Inv Hook
		Hooking::SetCall(D2CLIENT_callDrawInventoryItemRectPatch, &DrawInventoryItemRect_STUB_114d, 5);

		//Cleanup Cached Item Data Hook
		Hooking::TrampolineHook(D2COMMON_UNITS_FreeUnit, &UNITS_FreeUnit, reinterpret_cast<void**>(&D2COMMON_UNITS_FreeUnit), 7);

		//Load Datatables Hook
		Hooking::TrampolineHook(D2CLIENT_DrawGameUI, &DrawGameUI, reinterpret_cast<void**>(&D2CLIENT_DrawGameUI), 6);
	} else if (GetGameVersion() == D2Version::V113c) {
		D2CLIENT_Shop = D2Shop::Read113c(DLLBASE_D2CLIENT);
		InstallDropSoundHook(reinterpret_cast<void*>(DLLBASE_D2CLIENT + 0x827C0));

		//Item Action Own/World Packet Hooks
		Hooking::TrampolineHook(D2CLIENT_ItemActionWorld, &ItemActionWorld, reinterpret_cast<void**>(&D2CLIENT_ItemActionWorld), 6);
		Hooking::TrampolineHook(D2CLIENT_ItemActionOwned, &ItemActionOwned, reinterpret_cast<void**>(&D2CLIENT_ItemActionOwned), 6);

		//Item Name Hook
		Hooking::TrampolineHook(D2CLIENT_GetItemName, &GetItemName, reinterpret_cast<void**>(&D2CLIENT_GetItemName), 5);

		//Item Desc Hook
		Hooking::SetJmp(D2CLIENT_fpGetItemDescPatch, &GetItemDesc_STUB, 6);

		//Automap Draw Hook
		Hooking::TrampolineHook(D2CLIENT_AUTOMAP_Draw, &AUTOMAP_Draw, reinterpret_cast<void**>(&D2CLIENT_AUTOMAP_Draw), 6);

		//Unit Draw Hook
		Hooking::TrampolineHook(D2CLIENT_UNITDRAW_DrawUnit, &UNITDRAW_DrawUnit, reinterpret_cast<void**>(&D2CLIENT_UNITDRAW_DrawUnit), 5);

		//No draw hooks
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_1, &CheckUnitNoDraw1_STUB, 9);
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_2, &CheckUnitNoDraw2_STUB, 9);

		//Call Command Hook
		Hooking::SetCall(D2CLIENT_callCommand, &CallCommand_STUB, 5);

		//Item Rect on Ground Hooks
		Hooking::SetCall(D2WIN_callDrawAltDownItemRectPatch, &DrawAltDownItemRect_STUB, 5);
		Hooking::SetCall(D2WIN_callDrawHoverItemRectPatch, &DrawHoverItemRect_STUB, 5);

		//Item Rect in Inv Hook
		Hooking::SetCall(D2CLIENT_callDrawInventoryItemRectPatch, &DrawInventoryItemRect_STUB, 5);

		//Cleanup Cached Item Data Hook
		Hooking::TrampolineHook(D2COMMON_UNITS_FreeUnit, &UNITS_FreeUnit, reinterpret_cast<void**>(&D2COMMON_UNITS_FreeUnit), 5);

		//Load Datatables Hook
		Hooking::TrampolineHook(D2CLIENT_DrawGameUI, &DrawGameUI, reinterpret_cast<void**>(&D2CLIENT_DrawGameUI), 5);
	} else if (GetGameVersion() == D2Version::V110f) {
		//Item Action Own/World Packet Hooks
		Hooking::TrampolineHook(D2CLIENT_ItemActionWorld, &ItemActionWorld, reinterpret_cast<void**>(&D2CLIENT_ItemActionWorld), 6);
		Hooking::TrampolineHook(D2CLIENT_ItemActionOwned, &ItemActionOwned, reinterpret_cast<void**>(&D2CLIENT_ItemActionOwned), 6);

		//Item Name Hook
		Hooking::TrampolineHook(D2CLIENT_GetItemName_114d, &GetItemName_114d, reinterpret_cast<void**>(&D2CLIENT_GetItemName_114d), 5);

		//Item Desc Hook
		Hooking::SetJmp(D2CLIENT_fpGetItemDescPatch, &GetItemDesc_STUB, 6);

		//Automap Draw Hook
		Hooking::TrampolineHook(D2CLIENT_AUTOMAP_Draw, &AUTOMAP_Draw, reinterpret_cast<void**>(&D2CLIENT_AUTOMAP_Draw), 6);

		//Unit Draw Hook
		Hooking::TrampolineHook(D2CLIENT_UNITDRAW_DrawUnit, &UNITDRAW_DrawUnit, reinterpret_cast<void**>(&D2CLIENT_UNITDRAW_DrawUnit), 6);

		//No draw hooks
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_1, &CheckUnitNoDraw1_STUB, 9);
		Hooking::SetCall(D2CLIENT_checkUnitNoDrawPatch_2, &CheckUnitNoDraw2_STUB, 9);

		//Call Command Hook
		Hooking::SetCall(D2CLIENT_callCommand, &CallCommand_STUB, 5);

		//Item Rect on Ground Hooks
		Hooking::SetCall(D2WIN_callDrawAltDownItemRectPatch, &DrawAltDownItemRect_STUB_110f, 5);
		Hooking::SetCall(D2WIN_callDrawHoverItemRectPatch, &DrawHoverItemRect_STUB, 5);

		//Item Rect in Inv Hook
		Hooking::SetCall(D2CLIENT_callDrawInventoryItemRectPatch, &DrawInventoryItemRect_STUB_110f, 5);

		//Cleanup Cached Item Data Hook
		Hooking::TrampolineHook(D2COMMON_UNITS_FreeUnit, &UNITS_FreeUnit, reinterpret_cast<void**>(&D2COMMON_UNITS_FreeUnit), 5);

		//Load Datatables Hook
		Hooking::TrampolineHook(D2CLIENT_DrawGameUI, &DrawGameUI, reinterpret_cast<void**>(&D2CLIENT_DrawGameUI), 8);
	}
	//User Input/WndProc Hook
	Hooking::TrampolineHook(D2WIN_WndProc, &WndProc, reinterpret_cast<void**>(&D2WIN_WndProc), 5);
}

void ItemFilter::Initialize() {
	if (Instance != nullptr) {
		return;
	}
	struct MakeUniqueEnabler : public ItemFilter {};
	Instance = std::make_unique<MakeUniqueEnabler>();
}

void ItemFilter::SyncCharacter() {
	const char* name = D2CLIENT_LabelKeys.character;
	const auto length = name ? strnlen(name, 16) : 0;
	const std::string_view current = length && length < 16 ? std::string_view(name, length) : std::string_view{};
	if (selection.name == current) return;

	announcedPlayer = nullptr;
	pendingCleanup.reset();
	const bool createSection = ReadCharacterState(current);
	pendingLabelKey = 0;
	heldRevealKey = 0;
	m_Config.Deactivate();
	// Keep the saved choice intact so a missing file can be restored.
	// The first player frame prints the combined status, even on fallback.
	if (LoadSettings(selection.profile) || (selection.profile != "default" && LoadSettings("default"))) {
		RefreshLiveItems();
		if (createSection && !SaveCharacterState(true)) {
			ERROR_LOG(L"Cannot add character to d2lootfilter.state. Previous files kept.");
		}
		return;
	}
	muteHiddenDrops = false;
	SetDisplay(LabelMode::Off, 0);
	RefreshLiveItems();
}

bool ItemFilter::LoadSettings(std::string_view profile) {
	if (!m_Config.LoadSettings(profile)) return false;
	ApplyCharacterSettings();
	return true;
}

void ItemFilter::ApplyCharacterSettings() {
	// Apply per-character overrides before evaluating audio and live drops.
	if (selection.filterLevel) FilterLevel() = *selection.filterLevel;
	if (selection.pingLevel) PingLevel() = *selection.pingLevel;
	muteHiddenDrops = !m_Config.PlayHiddenDrops();
	if (!m_Config.m_Settings.altToggle || !D2CLIENT_ShowItems) {
		pendingLabelKey = 0;
		SetDisplay(LabelMode::Off, heldRevealKey);
	} else {
		SetDisplay(selection.mode, heldRevealKey);
	}
}

void ItemFilter::ResetCharacterFilter() {
	if (IsTxtDataLoaded()) SyncCharacter();
	if (!IsTxtDataLoaded() || selection.name.empty() || !D2CLIENT_LabelKeys.character) {
		ERROR_LOG(L"No active character to reset.");
		return;
	}
	if (ApplyCharacterDefaults()) ShowFilterStatus();
}

bool ItemFilter::ApplyCharacterDefaults() {
	// Keep an explicit section so an old per-character file cannot be
	// imported again when the name is reused.
	if (!m_Config.LoadSettings("default", [](const Settings& defaults) {
		return WriteCharacterState(LabelMode::Off, defaults.profile,
			defaults.nFilterLevel, defaults.nPingLevel, false);
	})) return false;
	selection.mode = LabelMode::Off;
	selection.profile = "default";
	selection.filterLevel = FilterLevel();
	selection.pingLevel = PingLevel();
	pendingLabelKey = 0;
	heldRevealKey = 0;
	ApplyCharacterSettings();
	RefreshLiveItems();
	return true;
}

// Check at game entry, including re-entry with the same name. Do not query
// the filesystem on each frame or use the last-write time as an identity.
void ItemFilter::CheckSaveCreation() {
	bool copied = false;
	const auto created = ReadSaveCreation(copied);
	if (created.empty() || created == selection.createdUtc) return;
	const auto previous = selection.createdUtc;
	selection.createdUtc = created;
	if (!previous.empty() && created > previous && !copied) {
		// Commit the new timestamp and defaults together, or retain both.
		if (!ApplyCharacterDefaults()) selection.createdUtc = previous;
	} else if (!SaveCharacterState()) {
		selection.createdUtc = previous;
		ERROR_LOG(L"Cannot save .d2s creation time. Character settings kept.");
	}
}

void ItemFilter::RunRules(Unit* pItem, const StackTotals* inventory) {
	trackedItems[pItem] = pItem->dwUnitId;
	auto& result = ITEM_ACTIONS[pItem->dwUnitId] = ActionResult{};
	result.inventoryCheck = stackChecks;
	if (inventory) result.inventoryStacks = *inventory;
	result.nEvaluatedQuantity = D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::QUANTITY, 0);

	for (auto& entry : GlobalRules) {
		Rule* rule = &entry.second;
		if (rule->Evaluate(pItem)) {
			result.vMatchedRules.push_back(rule->GetLineNumber());
			rule->EvaluateActionResult(result, pItem);
			if (!result.bContinue) {
				break;
			}
		}
	}
	if (result.inventoryStacks) usesBackpack = true;
	if (result.craftLevel) usesCraftLevel = true;
	ApplyDropVisibility(pItem, result);
}

bool ItemFilter::IsItem(Unit* pUnit) {
	return pUnit != NULL && pUnit->dwUnitType == UnitType::ITEM;
}

bool ItemFilter::HasActions(Unit* pUnit) {
	return IsItem(pUnit) && ITEM_ACTIONS.contains(pUnit->dwUnitId);
}

POINT ItemFilter::ScreenToAutomap(int nX, int nY) {
	nX *= 32; nY *= 32;
	int x = ((nX - nY) / 2 / (*(int*)D2CLIENT_Divisor)) - (*D2CLIENT_Offset).x + 8;
	int y = ((nX + nY) / 4 / (*(int*)D2CLIENT_Divisor)) - (*D2CLIENT_Offset).y - 8;
	if (D2CLIENT_GetAutomapSize()) {
		--x;
		y += 5;
	}
	return { x, y };
}

// Share one timer between UI and world drawing. A hidden item need never be
// rendered and an inventory change need not send a packet for the ground item.
static void PollStackRules() {
	if (!usesBackpack) return;
	static DWORD lastCheck = 0;
	const DWORD now = GetTickCount();
	if (backpackDirty || now - lastCheck >= 100) {
		lastCheck = now;
		backpackDirty = false;
		ItemFilter::RefreshStackRules();
	}
}

void __stdcall ItemFilter::DrawGameUI() {
	if (DLLBASE_D2CLIENT && D2CLIENT_ShowItems) D2GLCompat::Initialize();
	if (!IsTxtDataLoaded()) {
		// The client may clear its UI between games. Only key presses expire.
		pendingLabelKey = 0;
		heldRevealKey = 0;
		escapeHeld = false;
		if (!PanelOpen() && !D2CLIENT_LabelKeys.Blocked()) {
			announcedPlayer = nullptr;
			pendingCleanup.reset();
		}
	} else {
		SyncCharacter();
		if (!m_Config.attempted) {
			// A verified client can draw before its character name is available.
			if (!D2CLIENT_LabelKeys.character) ReloadFilter();
			else if (LoadSettings()) RefreshLiveItems();
		}
		if (usesCraftLevel) RefreshCraftRules();
		if (labelMode != LabelMode::Off) SyncGroundLabels();
		if (D2CLIENT_ShowItems && IsLoaded() && !selection.name.empty()) {
			const auto* player = D2CLIENT_GetPlayerUnit();
			if (player && player != announcedPlayer) {
				pendingCleanup.reset();
				announcedPlayer = player;
				CheckSaveCreation();
				ShowFilterStatus();
			}
		}
	}
	PollStackRules();
	D2CLIENT_DrawGameUI();
}

void ItemFilter::HandlePacket(uint8_t* pBitStream, D2GSServerToClientPacketHandlerFn pHandler) {
	/*
	cmd = 0x9c (world)/0x9d (owned)
	[uint8_t bCmd] [uint8_t bAction] [uint8_t bMessageSize?] [uint8_t bUnk?] [uint32_t dwUnitId] ...
	0x9c: [uint8_t[...] itemData]
	0x9d: [uint8_t[0x28] unk?] [uint8_t[...] itemData]
	*/
	uint32_t unitId = *(uint32_t*)&pBitStream[4];
	const auto action = static_cast<ItemAction>(pBitStream[1]);

	Unit* soundItem;
	{
		DropRequest request(unitId);
		pHandler(pBitStream);
		soundItem = request.item;
	}
	// Several pickup packets can arrive together. Sample once on the next
	// frame, even when the merged unit has already been removed.
	if (action != ItemAction::NEW_GROUND && action != ItemAction::OLD_GROUND)
		backpackDirty = true;

	Unit* pItem = FindUnit(unitId, UnitType::ITEM);
	if (pItem == NULL) {
		return;
	}

	//TODO: exclude NPC items?

	RunRules(pItem);
	// Never replay a stale pointer or generate a sound for a silent packet.
	if (soundItem == pItem) {
		if (IsDrop(pItem) && ShouldHideDrop(ITEM_ACTIONS.at(unitId))) ++mutedDrops;
		else PlayDropSound(pItem);
	}
	DoChatAlert(pItem);
}

//Hooked Methods
void __fastcall ItemFilter::ItemActionWorld(uint8_t* pBitstream) {
	ItemFilter::HandlePacket(pBitstream, D2CLIENT_ItemActionWorld);
}

void __fastcall ItemFilter::ItemActionOwned(uint8_t* pBitstream) {
	ItemFilter::HandlePacket(pBitstream, D2CLIENT_ItemActionOwned);
}

BOOL __fastcall ItemFilter::GetItemName_114d(Unit* pItem, wchar_t* pBuffer, uint32_t dwSize) {
	BOOL ret = D2CLIENT_GetItemName_114d(pItem, pBuffer, dwSize);
	HandleItemName(pItem, pBuffer, dwSize);
	return ret;
}

BOOL __stdcall ItemFilter::GetItemName(Unit* pItem, wchar_t* pBuffer, uint32_t dwSize) {
	BOOL ret = D2CLIENT_GetItemName(pItem, pBuffer, dwSize);
	HandleItemName(pItem, pBuffer, dwSize);
	return ret;
}

static StackTotals TotalsFor(const InventoryTotals& bag, uint32_t line) {
	auto it = bag.find(line);
	return it == bag.end() ? StackTotals{} : it->second;
}

// Stack updates can arrive without a move packet. Check before testing any
// action flags, since a quantity threshold can enable a previously unmatched rule.
static bool HasCurrentDisplayActions(Unit* pItem) {
	if (!ItemFilter::HasActions(pItem)) return false;
	auto& cached = ITEM_ACTIONS.at(pItem->dwUnitId);
	// A drop may have been outside the live tables during the last change.
	// Compare once per sample, never walk the backpack from a drawing loop.
	if (cached.inventoryStacks && cached.inventoryCheck != stackChecks) {
		cached.inventoryCheck = stackChecks;
		const auto totals = TotalsFor(previousBag, InventoryLine(pItem->dwLineId));
		if (*cached.inventoryStacks != totals) {
			ItemFilter::RunRules(pItem, &totals);
			return true;
		}
	}
	if ((cached.location && *cached.location != ReadLocation(pItem)) ||
		(cached.offer && *cached.offer != ReadVendorOffer(pItem, cached.offer->priceRequested)) ||
		(cached.larzuk && *cached.larzuk != ReadLarzukSockets(pItem)) ||
		(cached.craftLevel && *cached.craftLevel != ReadCraftLevel(pItem, ReadCharacterLevel())) ||
		(cached.evaluatedMode && *cached.evaluatedMode != pItem->eItemAnimMode) ||
		(cached.usesQuantity &&
		 cached.nEvaluatedQuantity != D2COMMON_STATLIST_GetUnitStatUnsigned(pItem, Stat::QUANTITY, 0)) ||
		(cached.maxQuantity && *cached.maxQuantity != ReadMaxQuantity(pItem))) {
		ItemFilter::RunRules(pItem);
	}
	return true;
}

// Read the live unit tables used by /reload, including hidden and uncached
// drops. Never retain a unit pointer across frames for this traversal.
template<class Visitor>
static void VisitLiveItems(Visitor visit) {
	for (auto* tables : {D2CLIENT_ServerSideUnitHashTables, D2CLIENT_ClientSideUnitHashTables}) {
		if (!tables) continue;
		for (auto* head : tables[static_cast<int>(UnitType::ITEM)].table) {
			auto* unit = head;
			for (unsigned n = 0; unit && n < 4096; ++n) {
				auto* next = unit->pRoomNext;
				if (ItemFilter::IsItem(unit) && unit->pItemData) visit(unit);
				if (next == unit) break;
				unit = next;
			}
		}
	}
}

// A hidden drop has no rendering callback. Revisit only dependent rules
// when a level-up can change a crafting threshold.
static void RefreshCraftRules() {
	static int32_t previousLevel = -1;
	const auto level = ReadCharacterLevel();
	if (level == previousLevel) return;
	previousLevel = level;
	VisitLiveItems([&](Unit* item) {
		const auto it = ITEM_ACTIONS.find(item->dwUnitId);
		if (it == ITEM_ACTIONS.end() || !it->second.craftLevel || !trackedItems.contains(item)) return;
		if (*it->second.craftLevel != ReadCraftLevel(item, level)) ItemFilter::RunRules(item);
	});
}

void ItemFilter::RefreshLiveItems() {
	ITEM_ACTIONS.clear();
	trackedItems.clear();
	previousBag.clear();
	AUTOMAP_ITEMS = {};
	usesCraftLevel = usesBackpack = backpackDirty = false;
	// Re-evaluate existing drops silently. Only fresh drops trigger alerts.
	VisitLiveItems([](Unit* item) {
		if (!trackedItems.contains(item)) RunRules(item);
	});
}

bool ItemFilter::ReloadFilter(std::string_view profile) {
	if (!LoadSettings(profile)) return false;
	RefreshLiveItems();
	const auto& name = m_Config.Profile();
	INFO_LOG(std::format(L"Loaded {} ({} rules, PingLevel {}, FilterLevel {})",
		std::wstring(name.begin(), name.end()), GlobalRules.size(), PingLevel(), FilterLevel()));
	return true;
}

static void SetDisplay(LabelMode mode, WPARAM revealKey) {
	const bool previouslyRevealed = RevealAll();
	const bool updateLabels = mode != LabelMode::Off || labelMode != LabelMode::Off;
	labelMode = mode;
	heldRevealKey = revealKey;
	if (!updateLabels && previouslyRevealed == RevealAll()) return;
	if (!ItemFilter::IsTxtDataLoaded()) return;
	if (updateLabels) SyncGroundLabels();
	if (previouslyRevealed == RevealAll()) return;
	// Hidden items may receive no drawing callbacks. Revisit live drops on
	// both edges without rerolling rules, changing audio or emitting alerts.
	VisitLiveItems([](Unit* item) {
		if (IsDrop(item) && ItemFilter::HasActions(item))
			ApplyDropVisibility(item, ITEM_ACTIONS.at(item->dwUnitId));
	});
}

void ItemFilter::RefreshStackRules() {
	if (!usesBackpack) return;
	auto* player = D2CLIENT_GetPlayerUnit();
	if (!player || !player->pInventory) return;
	auto bag = ReadBackpack();
	++stackChecks;
	if (bag == previousBag) return;
	++stackChanges;
	VisitLiveItems([&](Unit* item) {
		const auto line = InventoryLine(item->dwLineId);
		const auto totals = TotalsFor(bag, line);
		if (totals == TotalsFor(previousBag, line)) return;
		auto it = ITEM_ACTIONS.find(item->dwUnitId);
		if (it != ITEM_ACTIONS.end() && trackedItems.contains(item)) {
			// Keep unrelated random rolls, styles and alerts untouched.
			if (!it->second.inventoryStacks) return;
		} else if (!IsDrop(item)) return;
		RunRules(item, &totals);
	});
	previousBag = std::move(bag);
}

void __stdcall ItemFilter::HandleItemName(Unit* pItem, wchar_t* pBuffer, uint32_t dwSize) {
	if (HasCurrentDisplayActions(pItem)
		&& ITEM_ACTIONS[pItem->dwUnitId].bItemNameSet) {
		std::wstring copy = ITEM_ACTIONS[pItem->dwUnitId].wsItemName;
		replace(copy, L"{Name}", pBuffer);
		if (dwSize) wcsncpy_s(pBuffer, (std::min)(dwSize, 0x7du), copy.c_str(), _TRUNCATE);
	}
}

void __stdcall ItemFilter::GetItemDesc(wchar_t* pBuffer) {
	Unit* pItem = *D2CLIENT_GetHoverItem;
	if (HasCurrentDisplayActions(pItem)
		&& ITEM_ACTIONS[pItem->dwUnitId].bItemDescSet) {
		std::wstring copy = ITEM_ACTIONS[pItem->dwUnitId].wsItemDesc;
		replace(copy, L"{Description}", pBuffer);
		wcsncpy_s(pBuffer, 0x800, copy.c_str(), _TRUNCATE);
	}
}

void __stdcall ItemFilter::AUTOMAP_Draw() {
	D2CLIENT_AUTOMAP_Draw();
	while (!AUTOMAP_ITEMS.empty()) {
		Unit* pItem = FindUnit(AUTOMAP_ITEMS.front(), UnitType::ITEM);
		AUTOMAP_ITEMS.pop();
		if (pItem == NULL) {
			continue;
		}
		if (HasCurrentDisplayActions(pItem)
			&& ITEM_ACTIONS[pItem->dwUnitId].bMinimapIcon
			&& !ApplyDropVisibility(pItem, ITEM_ACTIONS.at(pItem->dwUnitId))) {
			POINT p = ScreenToAutomap(pItem->pStaticPath->nXPos, pItem->pStaticPath->nYPos);
			D2GFX_DrawSolidRectEx(p.x - 5, p.y - 5, p.x + 5, p.y + 5, ITEM_ACTIONS[pItem->dwUnitId].nMinimapIconPaletteIndex, DrawMode::NORMAL);
		}
	}
}

//nXpos and nYpos don't appear to be right...
BOOL __fastcall ItemFilter::UNITDRAW_DrawUnit(Unit* pUnit, uint32_t dwColorTint, int nXpos, int nYpos, BOOL bFade, BOOL bDrawOverlays) {
	if (pUnit && pUnit->dwUnitType == UnitType::PLAYER && !ITEM_ACTIONS.empty())
		PollStackRules();
	if (HasCurrentDisplayActions(pUnit)) {
		const auto& result = ITEM_ACTIONS.at(pUnit->dwUnitId);
		if (ApplyDropVisibility(pUnit, result)) return FALSE;
		if (result.bMinimapIcon) AUTOMAP_ITEMS.push(pUnit->dwUnitId);
	}
	return D2CLIENT_UNITDRAW_DrawUnit(pUnit, dwColorTint, nXpos, nYpos, bFade, bDrawOverlays);
}

void __stdcall ItemFilter::UNITS_FreeUnit(Unit* pUnit) {
	if (pUnit == announcedPlayer) {
		announcedPlayer = nullptr;
		pendingCleanup.reset();
	}
	if (HasActions(pUnit)) {
		trackedItems.erase(pUnit);
		ITEM_ACTIONS.erase(pUnit->dwUnitId);
	}
	D2COMMON_UNITS_FreeUnit(pUnit);
}


void __stdcall ItemFilter::DrawDebugInfo(Unit* pItem, uint32_t nXStart, uint32_t nYStart, uint32_t nXEnd, uint32_t nYEnd) {
	if (!HasActions(pItem)) {
		return;
	}
	ActionResult* actions = &ITEM_ACTIONS[pItem->dwUnitId];
	std::vector<std::wstring> lines;
	std::wostringstream os;
	os << L"Matched Lines #: " << TEXT_GREEN;
	if (actions->vMatchedRules.size() > 0) {
		for (auto& match : actions->vMatchedRules) {
			if (&match != &actions->vMatchedRules.front()) {
				os << L", ";
			}
			os << match;
		}
	}
	else {
		os << TEXT_RED << L"None";
	}
	ItemsTxt* pItemTxt = GetItemsTxt(pItem);

	lines.push_back(std::format(L"ID: {}{}", TEXT_WHITE, pItem->dwUnitId));
	lines.push_back(std::format(L"File Index: {}{}", TEXT_WHITE, pItem->pItemData->dwFileIndex));
	lines.push_back(std::format(L"Type: {}{}", TEXT_WHITE, D2LANG_GetStringFromTblIndex(pItemTxt->wNameStr)));
	std::wstring wCode = std::wstring(4, L' ');
	mbstowcs(&wCode[0], pItemTxt->szCode, 4);
	lines.push_back(std::format(L"Code: {}{}", TEXT_WHITE, wCode));
	lines.push_back(std::format(L"Quality: {}{}", TEXT_WHITE, QualitiesLookup.at(GetQualityLevel(pItem))));
	lines.push_back(std::format(L"Rarity: {}{}", TEXT_WHITE, RaritiesLookup.at(static_cast<int32_t>(pItem->pItemData->dwRarity))));
	lines.push_back(std::format(L"Class: {}{}", TEXT_WHITE, ItemTypesLookup.at(static_cast<int32_t>(pItemTxt->wType[0]))));
	lines.push_back(os.str());
	lines.push_back(std::format(L"Shown: {}{}", TEXT_WHITE, actions->bHide ? L"False" : L"True"));
	if (actions->bItemNameSet) {
		lines.push_back(std::format(L"Name: {}{}", TEXT_WHITE, actions->wsItemName));
	}
	if (actions->bItemDescSet) {
		lines.push_back(std::format(L"Description: {}{}", TEXT_WHITE, actions->wsItemDesc));
	}
	if (actions->bChatAlert) {
		lines.push_back(std::format(L"Chat Alert: {}{}", TEXT_WHITE, actions->bChatAlert ? L"True" : L"False"));
	}
	if (actions->bMinimapIcon) {
		lines.push_back(std::format(L"Minimap Icon: {}{:#04x}", TEXT_WHITE, actions->nMinimapIconPaletteIndex));
	}
	if (actions->bBorderPaletteIndexSet) {
		lines.push_back(std::format(L"Border Color: {}{:#04x}", TEXT_WHITE, actions->nBorderPaletteIndex));
	}
	if (actions->bInvBackgroundPaletteIndexSet) {
		lines.push_back(std::format(L"Inventory Color: {}{:#04x}", TEXT_WHITE, actions->nInvBackgroundPaletteIndex));
	}
	if (actions->inventoryBorder) {
		lines.push_back(std::format(L"Inventory Border Color: {}{:#04x}", TEXT_WHITE, *actions->inventoryBorder));
	}
	lines.push_back(std::format(L"Weight: {}{}", TEXT_WHITE, actions->nWeight));

	auto width = 0;
	for (auto& line : lines) {
		uint32_t w, fileNo;
		if (GetGameVersion() == D2Version::V114d || GetGameVersion() == D2Version::V110f) {
			w = D2WIN_GetTextPixelWidth(line.c_str());
		} else {
			D2WIN_GetTextPixelWidthFileNo(line.c_str(), &w, &fileNo);
		}
		if (w > width) {
			width = w;
		}
	}

	int mid = (nXEnd - nXStart) / 2 + nXStart;
	bool left = (mid >= (*D2CLIENT_ResolutionX / 2));
	auto pad = 10;
	auto xStart = 0, xEnd = 0;
	if (left) {
		xStart = nXStart - width - pad * 2;
		xEnd = nXStart;
	} else {
		xStart = nXEnd;
		xEnd = nXEnd + width + pad * 2;
	}
	auto lineHeight = 15;
	auto y = nYStart;

	D2GFX_DrawSolidRectEx(xStart, y, xEnd, y + (lines.size() * lineHeight), 0x0, DrawMode::TRANS_75);
	for (auto& line : lines) {
		D2WIN_D2DrawText(line.c_str(), xStart + pad, y += lineHeight, TextColor::GOLD, TRUE);
	}
}

/*
Handles the following.
1) Item rect on ground when holding alt
2) Item rect on ground when you hover over
*/
void __stdcall ItemFilter::DrawGroundItemRect(DWORD retAddress, BOOL isHovered, Unit* pItem, uint32_t nXStart, uint32_t nYStart, uint32_t nXEnd, uint32_t nYEnd, uint8_t nPaletteIndex, DrawMode eDrawMode) {
	if (retAddress == reinterpret_cast<DWORD>(D2CLIENT_callDrawAltDownItemRectRet)) {
		//drawing a rect that isnt for an item. this is kinda a hack checking ret address of caller.
		D2GFX_DrawSolidRectEx(nXStart, nYStart, nXEnd, nYEnd, nPaletteIndex, eDrawMode);
		return;
	}
	if (pItem == nullptr) {
		pItem = *D2CLIENT_GetHoverItem;
	}
	if (!IsTrackedItem(pItem)) {
		D2GFX_DrawSolidRectEx(nXStart, nYStart, nXEnd, nYEnd, nPaletteIndex, eDrawMode);
		return;
	}
	if ((isHovered || eDrawMode == DrawMode::NORMAL) && IsFilterDebug()) {
		DrawDebugInfo(pItem, nXStart, nYStart, nXEnd, nYEnd);
	}
	if (HasCurrentDisplayActions(pItem)
		&& (pItem->eItemAnimMode == ItemAnimationMode::DROPPING
			|| pItem->eItemAnimMode == ItemAnimationMode::GROUND)) {
		if (ApplyDropVisibility(pItem, ITEM_ACTIONS.at(pItem->dwUnitId))) return;
		nPaletteIndex = ITEM_ACTIONS[pItem->dwUnitId].bBackgroundPaletteIndexSet ? ITEM_ACTIONS[pItem->dwUnitId].nBackgroundPaletteIndex : nPaletteIndex;
		if (ITEM_ACTIONS[pItem->dwUnitId].bBorderPaletteIndexSet) {
			auto pad = 1;
			RECT rect = { nXStart + pad, nYStart + pad, nXEnd - pad, nYEnd - pad };
			D2GFX_DrawRect(&rect, ITEM_ACTIONS[pItem->dwUnitId].nBorderPaletteIndex);
		}
		if (eDrawMode == DrawMode::TRANS_50) {
			eDrawMode = ITEM_ACTIONS[pItem->dwUnitId].eDrawModeAlt;
		} else {
			eDrawMode = ITEM_ACTIONS[pItem->dwUnitId].eDrawModeHover;
		}
	}
	//call original
	D2GFX_DrawSolidRectEx(nXStart, nYStart, nXEnd, nYEnd, nPaletteIndex, eDrawMode);
}

namespace D2GLCompat {
	// D2GL treats the game's Show Items flag as a held Alt key. Hide that
	// flag only inside a non-loot tooltip call. Restore even on nested draws.
	class FrameScope {
		BOOL* flag = nullptr;
		BOOL saved = FALSE;
	public:
		explicit FrameScope(bool allowHud) {
			if (labelMode != LabelMode::Off && D2CLIENT_ShowItems && *D2CLIENT_ShowItems &&
				HDText() && (PanelOpen() || HasTooltipTarget(allowHud))) {
				flag = D2CLIENT_ShowItems;
				saved = *flag;
				*flag = FALSE;
			}
		}
		~FrameScope() { if (flag) *flag = saved; }
	};

	void __fastcall DrawFrame(const wchar_t* text, int x, int y, uint32_t color, uint32_t centered) {
		FrameScope scope(/*allowHud=*/true);
		originalFrame(text, x, y, color, centered);
	}

	// D2Win #10070 calls #10085 internally and then stores the unit's
	// health value. This bypasses the client's plain frame import.
	void __fastcall DrawHealthFrame(const wchar_t* text, int x, int y, uint32_t color, uint32_t centered, uint32_t hp) {
		FrameScope scope(/*allowHud=*/false);
		originalHealthFrame(text, x, y, color, centered, hp);
	}

	bool DrawStyledLabel(const GroundLabel& label) {
		if (!HDText() || !D2WIN_D2DrawText || !D2GFX_DrawSolidRectEx || !D2GFX_DrawRect ||
			!IsTrackedItem(label.item) || !IsDrop(label.item) || !HasCurrentDisplayActions(label.item))
			return false;
		const auto& action = ITEM_ACTIONS.at(label.item->dwUnitId);
		if (ApplyDropVisibility(label.item, action)) return true;
		const bool hovered = label.mode == static_cast<uint32_t>(DrawMode::NORMAL);
		if (!action.bBackgroundPaletteIndexSet && !action.bBorderPaletteIndexSet &&
			!(hovered && ItemFilter::IsFilterDebug())) return false;
		if (label.right <= label.left || label.bottom <= label.top ||
			!wmemchr(label.text, 0, _countof(label.text))) return false;

		// D2GL replaces D2Win's rectangular text entirely. Reuse the same
		// palette, opacity, border and debug path as the original renderer.
		ItemFilter::DrawGroundItemRect(0, hovered, label.item, label.left, label.top,
			label.right, label.bottom, static_cast<uint8_t>(label.background), static_cast<DrawMode>(label.mode));
		D2WIN_D2DrawText(label.text, label.left + 4, label.bottom - 3, static_cast<TextColor>(label.color), 0);
		return true;
	}

	using RectText = void (__fastcall*)(const wchar_t*, int, int, uint32_t, uint32_t, uint32_t);
	static RectText originalLabel = nullptr;
	static void __fastcall DrawLabel(const wchar_t* text, int x, int y, uint32_t bg, uint32_t mode, uint32_t color) {
		const auto offset = reinterpret_cast<uintptr_t>(text) - (DLLBASE_D2CLIENT + 0x11FEF8 + offsetof(GroundLabel, text));
		if (offset < sizeof(GroundLabel) * 32 && offset % sizeof(GroundLabel) == 0) {
			const auto& label = *reinterpret_cast<const GroundLabel*>(DLLBASE_D2CLIENT + 0x11FEF8 + offset);
			if (label.left == x && label.bottom == y && DrawStyledLabel(label)) return;
		}
		originalLabel(text, x, y, bg, mode, color);
	}

	static bool MatchesImport(const BYTE* stub, uintptr_t slot, FARPROC expected) {
		return expected && stub[0] == 0xFF && stub[1] == 0x25 &&
			!memcmp(stub + 2, &slot, sizeof(slot)) && *reinterpret_cast<FARPROC*>(slot) == expected;
	}

	void Initialize() {
		// PlugY can initialize before the renderer. Resolve once on the
		// first game UI draw. Never load a graphics DLL or change its config.
		static bool checked = false;
		if (checked || GetGameVersion() != D2Version::V113c) return;
		checked = true;
		for (auto name : { "glide3x.dll", "ddraw.dll" }) {
			if (const auto module = GetModuleHandleA(name)) {
				query = reinterpret_cast<Query>(GetProcAddress(module, "_d2glConfigQueryImpl@4"));
				if (query) break;
			}
		}
		if (!query) return;
		const auto win = reinterpret_cast<HMODULE>(DLLBASE_D2WIN);
		const auto frame = GetProcAddress(win, MAKEINTRESOURCEA(10085));
		const auto health = GetProcAddress(win, MAKEINTRESOURCEA(10070));
		const auto label = GetProcAddress(win, MAKEINTRESOURCEA(10013));
		auto* frameStub = reinterpret_cast<BYTE*>(DLLBASE_D2CLIENT + 0xD384);
		auto* healthStub = reinterpret_cast<BYTE*>(DLLBASE_D2CLIENT + 0xD360);
		auto* labelStub = reinterpret_cast<BYTE*>(DLLBASE_D2CLIENT + 0xD3AE);
		auto* draw = reinterpret_cast<BYTE*>(DLLBASE_D2CLIENT + 0x5946E);
		const BYTE labelCall[] = {0x8D, 0x8E, 0xFC, 0xFE, 0xFF, 0xFF, 0xE8, 0x3B, 0x3F, 0xFB, 0xFF};
		// Only adapt verified client calls. D2Win remains under D2GL's control.
		if (MatchesImport(frameStub, DLLBASE_D2CLIENT + 0xCEBC8, frame)) {
			originalFrame = reinterpret_cast<Frame>(frame);
			Hooking::SetJmp(frameStub, &DrawFrame, 6);
		}
		if (MatchesImport(healthStub, DLLBASE_D2CLIENT + 0xCEBB0, health)) {
			originalHealthFrame = reinterpret_cast<HealthFrame>(health);
			Hooking::SetJmp(healthStub, &DrawHealthFrame, 6);
		}
		if (MatchesImport(labelStub, DLLBASE_D2CLIENT + 0xCEBA4, label) &&
			!memcmp(draw - 6, labelCall, sizeof(labelCall))) {
			originalLabel = reinterpret_cast<RectText>(label);
			Hooking::SetCall(draw, &DrawLabel, 5);
		}
	}
}

void __stdcall ItemFilter::DrawInventoryItemRect(Unit* pItem, uint32_t nXStart, uint32_t nYStart, uint32_t nXEnd, uint32_t nYEnd, uint8_t nPaletteIndex, DrawMode eDrawMode) {
	std::optional<uint8_t> border;
	if (IsTrackedItem(pItem) && HasCurrentDisplayActions(pItem)) {
		const auto& action = ITEM_ACTIONS.at(pItem->dwUnitId);
		// Preserve the client's red and green placement feedback.
		if ((nPaletteIndex == 0xEA || nPaletteIndex == 0x8A) && action.bInvBackgroundPaletteIndexSet)
			nPaletteIndex = action.nInvBackgroundPaletteIndex;
		if (pItem->eItemAnimMode == ItemAnimationMode::INVENTORY)
			border = action.inventoryBorder;
	}
	D2GFX_DrawSolidRectEx(nXStart, nYStart, nXEnd, nYEnd, nPaletteIndex, eDrawMode);
	// The client supplies one rectangle for the complete item, including multi-slot items.
	if (border && D2GFX_DrawRect && nXEnd > nXStart + 2 && nYEnd > nYStart + 2) {
		RECT rect{ static_cast<LONG>(nXStart + 1), static_cast<LONG>(nYStart + 1),
			static_cast<LONG>(nXEnd - 1), static_cast<LONG>(nYEnd - 1) };
		D2GFX_DrawRect(&rect, *border);
	}
}

//returns result of nodraw flag shift
BOOL __fastcall ItemFilter::IsUnitNoDraw(Unit* pUnit) {
	if (HasCurrentDisplayActions(pUnit)) {
		ApplyDropVisibility(pUnit, ITEM_ACTIONS.at(pUnit->dwUnitId));
	}
	return pUnit->dwFlagEx >> 0x12;
}

BOOL __stdcall ItemFilter::CallCommand(char* sCmd) {
	if (!strcmp(sCmd, "/mutedrops")) {
		if (!originalDropSound) {
			INFO_LOG(L"Hidden drop mute unavailable");
			return FALSE;
		}
		muteHiddenDrops = !muteHiddenDrops;
		INFO_LOG(std::format(L"Hidden drop mute {} | {} muted | debug {}",
			muteHiddenDrops ? L"on" : L"off", mutedDrops, IsFilterDebug()));
		return FALSE;
	}
	if (!strcmp(sCmd, "/stackcheck")) {
		INFO_LOG(std::format(L"Stack v7 | checks {} | changes {} | debug {}", stackChecks, stackChanges, IsFilterDebug()));
		unsigned shown = 0;
		VisitLiveItems([&](Unit* item) {
			if (shown >= 3 || item->eItemAnimMode != ItemAnimationMode::GROUND) return;
			const auto code = GetItemCode(item);
			if (code != L"key" && code != L"tsc" && code != L"isc" && !IsBeltPotion(item->dwLineId)) return;
			++shown;
			auto it = ITEM_ACTIONS.find(item->dwUnitId);
			const auto bag = ReadInventoryStacks(item);
			const auto line = it == ITEM_ACTIONS.end() || it->second.vMatchedRules.empty() ? 0u : it->second.vMatchedRules.back();
			INFO_LOG(std::format(L"{} #{} | bag {}/{} | line {} | {} | NoDraw {} | LOS {}", code, item->dwUnitId,
				bag.quantity, bag.capacity, line, it == ITEM_ACTIONS.end() ? L"uncached" : (it->second.bHide ? L"Hide" : L"Show"),
				bool(item->dwFlagEx & static_cast<uint32_t>(UnitFlagEx::NODRAW)),
				bool(item->dwFlagEx & static_cast<uint32_t>(UnitFlagEx::ISINLOS))));
			if (it != ITEM_ACTIONS.end() && it->second.inventoryStacks && *it->second.inventoryStacks != bag) {
				INFO_LOG(std::format(L"Pending inventory update (cached {})", it->second.inventoryStacks->quantity));
			}
		});
		if (!shown) PrintGameString(L"No ground keys, scrolls or potions found", TextColor::WHITE);
		return FALSE;
	}
	std::string_view cmd(sCmd);
	const auto splitAt = cmd.find_first_of(" \t");
	const auto command = cmd.substr(0, splitAt);
	auto argument = splitAt == cmd.npos ? cmd.substr(cmd.size()) : cmd.substr(splitAt);
	while (!argument.empty() && (argument.front() == ' ' || argument.front() == '\t')) argument.remove_prefix(1);
	while (!argument.empty() && (argument.back() == ' ' || argument.back() == '\t')) argument.remove_suffix(1);
	if (command == "/cleanup") {
		CleanupCharacters(argument);
		return FALSE;
	}
	if (command == CMD_RELOAD) {
		if (argument.empty()) ReloadFilter();
		else { ERROR_LOG(std::wstring(L"Usage: /reload")); }
		return FALSE;
	}
	if (command == "/resetfilter") {
		if (argument.empty()) ResetCharacterFilter();
		else { ERROR_LOG(L"Usage: /resetfilter"); }
		return FALSE;
	}
	if (command == "/profile") {
		if (IsTxtDataLoaded()) SyncCharacter();
		if (argument.empty()) {
			const auto& name = m_Config.Profile();
			INFO_LOG(std::format(L"Profile: {}. Use /profile <name> or /profile default.",
				IsLoaded() ? std::wstring(name.begin(), name.end()) : L"inactive"));
		} else if (ReloadFilter(argument) && D2CLIENT_LabelKeys.character) {
			selection.profile = m_Config.Profile();
			if (!SaveCharacterState()) {
				ERROR_LOG(L"Cannot save character profile. Selection applies to this session only.");
			}
		}
		return FALSE;
	}
	const bool ping = command == CMD_PINGLEVEL || command == CMD_PINGLEVEL2;
	if (ping || command == CMD_FILTERLEVEL || command == CMD_FILTERLEVEL2) {
		const auto level = ParseLevel(argument);
		if (!level) {
			ERROR_LOG(std::wstring(L"Expected a non-negative integer level."));
			return FALSE;
		}
		const bool personal = D2CLIENT_LabelKeys.character || D2CLIENT_ShowItems;
		if (IsTxtDataLoaded()) SyncCharacter();
		if (personal && (!IsTxtDataLoaded() || selection.name.empty() || !IsLoaded())) {
			ERROR_LOG(L"Cannot set levels without an active character and filter.");
			return FALSE;
		}
		auto& current = ping ? PingLevel() : FilterLevel();
		const int previous = current;
		current = *level;
		const bool saved = personal ? SaveCharacterState() : m_Config.SaveSettings();
		if (!saved) {
			current = previous;
			if (personal) {
				ERROR_LOG(L"Cannot save character levels. Previous levels kept.");
			}
			return FALSE;
		}
		if (ping) muteHiddenDrops = !m_Config.PlayHiddenDrops();
		if (current != previous) RefreshLiveItems();
		return FALSE;
	}

	if (command == CMD_DEBUG && argument.empty()) {
		ItemFilter::ToggleDebug();
		return FALSE;
	}

	if (command == CMD_TEST) {
		uint32_t rule = 0;
		const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), rule);
		if (parsed.ec != std::errc{} || parsed.ptr != argument.data() + argument.size() || !rule) {
			ERROR_LOG(std::wstring(L"Usage: /test <rule number>"));
			return FALSE;
		}
		ItemFilter::DebugRule(rule);
		return FALSE;
	}

	if (command == CMD_CLIP && argument.empty()) {
		ItemFilter::Clip();
		return FALSE;
	}
	return TRUE;
}

void ItemFilter::DoChatAlert(Unit* pUnit) {
	if (HasActions(pUnit)
		&& ITEM_ACTIONS[pUnit->dwUnitId].bChatAlert
		&& (pUnit->eItemAnimMode == ItemAnimationMode::DROPPING
			|| pUnit->eItemAnimMode == ItemAnimationMode::GROUND)) {
		wchar_t buffer[0x100] = L"";
		if (GetGameVersion() == D2Version::V114d || GetGameVersion() == D2Version::V110f) {
			D2CLIENT_GetItemName_114d(pUnit, buffer, 0x100);
		} else {
			D2CLIENT_GetItemName(pUnit, buffer, 0x100);
		}
		HandleItemName(pUnit, buffer, 0x100);
		std::wstring result = std::wstring(buffer);
		replace(result, L"\n", L" - ");
		PrintGameString(result, TextColor::WHITE);
	}
}

void ItemFilter::ToggleDebug() {
	DebugFlag = !DebugFlag;
	INFO_LOG(std::format(L"Debug {}", IsFilterDebug() ? L"On" : L"Off"));
}

void ItemFilter::DebugRule(uint32_t nLineNumber) {
	auto rule = GlobalRules.find(nLineNumber);
	if (rule == GlobalRules.end()) {
		ERROR_LOG(std::format(L"No rule found on line {}.", nLineNumber));
		return;
	}
	Unit* pUnit = *D2CLIENT_GetHoverItem;
	if (!IsItem(pUnit)) {
		ERROR_LOG(std::format(L"No item found under cursor."));
		return;
	}
	HasCurrentDisplayActions(pUnit);
	INFO_LOG(m_Config.Source(nLineNumber));
	for (auto& condition : rule->second.GetConditions()) {
		TextColor color = condition->Evaluate(pUnit) ? TextColor::GREEN : TextColor::RED;
		PrintGameString(condition->ToString(pUnit), color);
	}
}

void ItemFilter::Clip() {
	Unit* pItem = *D2CLIENT_GetHoverItem;
	if (!IsItem(pItem)) {
		ERROR_LOG(std::format(L"No item found under cursor."));
		return;
	}
	LPTSTR  lptstrCopy;
	HGLOBAL hglbCopy;

	if (!OpenClipboard(NULL)) {
		return;
	}

	// Allocate a global memory object for the text.
	ItemsTxt* pItemTxt = GetItemsTxt(pItem);

	std::wstring wCode = std::wstring(4, L' ');
	mbstowcs(&wCode[0], pItemTxt->szCode, 4);
	wCode = trim(wCode);

	std::wstring s = std::format(L"Show\n\tType {}\n\tCode {}\n\tQuality {}\n\tRarity {}\n\tClass {}\n\n",
		D2LANG_GetStringFromTblIndex(pItemTxt->wNameStr),
		wCode,
		QualitiesLookup.at(GetQualityLevel(pItem)),
		RaritiesLookup.at(static_cast<int32_t>(pItem->pItemData->dwRarity)),
		ItemTypesLookup.at(static_cast<int32_t>(pItemTxt->wType[0])));
	hglbCopy = GlobalAlloc(GMEM_MOVEABLE, (s.size() + 1) * sizeof(wchar_t));
	if (hglbCopy == NULL)
	{
		CloseClipboard();
		return;
	}

	lptstrCopy = (LPTSTR)GlobalLock(hglbCopy);
	memcpy(lptstrCopy, s.c_str(), s.size() * sizeof(wchar_t));
	GlobalUnlock(hglbCopy);

	EmptyClipboard();
	SetClipboardData(CF_UNICODETEXT, hglbCopy);

	CloseClipboard();

	INFO_LOG(std::format(L"Item successfully copied to clipboard."));
}

static bool IsSingleKey(WPARAM key, LPARAM flags) {
	if (key != VK_MENU && ((flags & (1L << 29)) || (GetKeyState(VK_MENU) & 0x8000))) return false;
	for (int modifier : { VK_CONTROL, VK_SHIFT, VK_LWIN, VK_RWIN }) {
		if (key != modifier && (GetKeyState(modifier) & 0x8000)) return false;
	}
	return true;
}

LRESULT ItemFilter::WndProc(HWND hWnd, int msg, WPARAM wParam, LPARAM lParam) {
	// D2GL consumes Enter in Alt+Enter, but forwards the window style
	// transition. Cancel only a pending Alt tap, even at identical sizes.
	if (pendingLabelKey == VK_MENU && D2GLCompat::query && msg == WM_STYLECHANGED &&
		wParam == static_cast<WPARAM>(GWL_STYLE) && lParam) {
		const auto* style = reinterpret_cast<const STYLESTRUCT*>(lParam);
		if ((style->styleOld ^ style->styleNew) & WS_CAPTION) pendingLabelKey = 0;
	}
	const bool lostFocus = msg == WM_KILLFOCUS ||
		((msg == WM_ACTIVATEAPP || msg == WM_ACTIVATE) && LOWORD(wParam) == 0);
	if (lostFocus) escapeHeld = false;
	if (lostFocus || msg == WM_CANCELMODE) {
		// Menus can cancel mouse capture without the game losing focus.
		pendingLabelKey = 0;
		SetDisplay(labelMode, 0);
	}

	const bool down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
	const bool up = msg == WM_KEYUP || msg == WM_SYSKEYUP;
	if (!down && !up) return D2WIN_WndProc(hWnd, msg, wParam, lParam);

	const bool alt = wParam == VK_MENU || wParam == VK_LMENU || wParam == VK_RMENU;
	const bool rightAlt = wParam == VK_RMENU || (alt && (lParam & (1L << 24)));
	const WPARAM key = alt ? VK_MENU : wParam;
	if (D2CLIENT_ShowItems && m_Config.attempted && IsTxtDataLoaded()) SyncCharacter();
	const bool labelKey = D2CLIENT_ShowItems && m_Config.m_Settings.altToggle && IsLoaded() &&
		key && key < 255 && key != VK_ESCAPE && D2CLIENT_LabelKeys.Matches(key);

	if (key == VK_ESCAPE) escapeHeld = down && labelMode != LabelMode::Off;
	if (down) {
		if (key != pendingLabelKey || rightAlt) pendingLabelKey = 0;
		if (lParam & (1L << 30)) return D2WIN_WndProc(hWnd, msg, wParam, lParam);
		if (wParam == VK_ESCAPE) {
			// Escape also opens Save and Exit. Keep the chosen mode.
			SetDisplay(labelMode, 0);
		} else if (labelKey) {
			if (!rightAlt && IsTxtDataLoaded() && !D2CLIENT_LabelKeys.Blocked() && IsSingleKey(key, lParam))
				pendingLabelKey = key;
		} else if (wParam && wParam == static_cast<WPARAM>(m_Config.m_Settings.revealKey)
			&& IsTxtDataLoaded() && !D2CLIENT_LabelKeys.Blocked()) {
			SetDisplay(labelMode, wParam);
		}
	} else {
		const bool tapped = pendingLabelKey && pendingLabelKey == key && !rightAlt;
		if (pendingLabelKey == key) pendingLabelKey = 0;
		if (wParam == heldRevealKey) SetDisplay(labelMode, 0);
		if ((GetKeyState(VK_CONTROL) & 0x8000) && IsTxtDataLoaded()) {
			if (wParam == 'Z' && (GetKeyState(VK_SHIFT) & 0x8000)) ToggleDebug();
			if (wParam == 'R') ReloadFilter();
		}
		if (labelKey) {
			// Let the native handler release Show Items before restoring our mode.
			const auto result = D2WIN_WndProc(hWnd, msg, wParam, lParam);
			auto mode = labelMode;
			if (tapped && IsTxtDataLoaded() && !D2CLIENT_LabelKeys.Blocked()) {
				switch (mode) {
				case LabelMode::Off: mode = LabelMode::Filtered; break;
				case LabelMode::Filtered: mode = LabelMode::All; break;
				case LabelMode::All: mode = LabelMode::Off; break;
				}
			}
			const bool changed = mode != labelMode;
			SetDisplay(mode, heldRevealKey);
			if (changed) {
				selection.mode = mode;
				INFO_LOG(std::format(L"DisplayMode: {}", DisplayModeName()));
				if (!SaveCharacterState()) {
					ERROR_LOG(L"Cannot save character display mode. Selection applies to this session only.");
				}
			}
			return result;
		}
	}
	return D2WIN_WndProc(hWnd, msg, wParam, lParam);
}

void __declspec(naked) __stdcall ItemFilter::GetItemDesc_STUB() {
	__asm {
			add esp, 0x808;
			push eax;
			call ItemFilter::GetItemDesc;
			ret 0xc;
	}
}

void __declspec(naked) __stdcall ItemFilter::GetItemDesc_STUB_114d() {
	__asm {
		mov esp, ebp
		pop ebp
		push eax;
		call ItemFilter::GetItemDesc;
		ret 0xc;
	}
}

void __declspec(naked) __stdcall ItemFilter::CheckUnitNoDraw1_STUB() {
	__asm
	{
		push ecx;
		push edx;
		mov ecx, esi;
		call ItemFilter::IsUnitNoDraw;
		pop edx;
		pop ecx;
		ret;
	}
}

void __declspec(naked) __stdcall ItemFilter::CheckUnitNoDraw2_STUB() {
	__asm
	{
		push eax;
		push ecx;
		mov ecx, edi;
		call ItemFilter::IsUnitNoDraw;
		mov edx, eax;
		pop ecx;
		pop eax;
		ret;
	}
}

void __declspec(naked) __stdcall ItemFilter::CheckUnitNoDraw2_STUB_114d() {
	__asm
	{
		push ecx;
		push edx;
		mov ecx, ebx;
		call ItemFilter::IsUnitNoDraw;
		pop edx;
		pop ecx;
		ret;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawAltDownItemRect_STUB_110f() {
	__asm
	{
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		mov eax, [esp + 0x4c];
		push[eax - 0x4];
		push 0;
		push 0;
		call ItemFilter::DrawGroundItemRect;
		ret 0x18;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawAltDownItemRect_STUB() {
	__asm
	{
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esi - 0x4];
		push 0;
		push 0;
		call ItemFilter::DrawGroundItemRect;
		ret 0x18;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawAltDownItemRect_STUB_114d() {
	__asm
	{
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		mov eax, [esp + 0x40];
		push[eax - 0x4];
		push 0;
		push [esp + 0x60];
		call ItemFilter::DrawGroundItemRect;
		ret 0x18;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawHoverItemRect_STUB() {
	__asm
	{
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		//seems to return item cursor is over on ground
		call D2CLIENT_fpGroundHoverUnit;
		push eax;
		push 1;
		push 0;
		call ItemFilter::DrawGroundItemRect;
		ret 0x18;
	}
}

//Copy what D2Client.6FB5B0F0(guessed Arg1, Arg2, Arg3, Arg4) is doing and put ptItem
void __declspec(naked) __stdcall ItemFilter::DrawInventoryItemRect_STUB_110f() {
	__asm
	{
		push[esp + 0x10];
		push[esp + 0x10];
		mov eax, [esp + 0x10];
		add eax, edx;
		push eax;
		mov eax, [esp + 0x10];
		add eax, ecx;
		push eax;
		push edx;
		push ecx;
		push[esp + 0x38];
		call ItemFilter::DrawInventoryItemRect;
		ret 0x10;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawInventoryItemRect_STUB() {
	__asm
	{
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x18];
		push[esp + 0x3C];
		call ItemFilter::DrawInventoryItemRect;
		ret 0x18;
	}
}

void __declspec(naked) __stdcall ItemFilter::DrawInventoryItemRect_STUB_114d() {
	__asm
	{
		push[esp + 0x10];
		push[esp + 0x10];
		mov eax, [esp + 0x10];
		add eax, edx;
		push eax;
		mov eax, [esp + 0x10];
		add eax, ecx;
		push eax;
		push edx;
		push ecx;
		push[esp + 0x2c];
		call ItemFilter::DrawInventoryItemRect;
		ret 0x10;
	}
}

//straight from plugy source but after (nopickup instead of soundchoasdebug)
void __declspec(naked) __stdcall ItemFilter::CallCommand_STUB_114d() {
	__asm
	{
		TEST EAX, EAX
		JE MANAGESOUNDCHAOSDEBUG
		PUSH EDI
		CALL ItemFilter::CallCommand
		TEST EAX, EAX
		JNZ MANAGESOUNDCHAOSDEBUG
		ADD DWORD PTR SS : [ESP] , 19
	MANAGESOUNDCHAOSDEBUG :
		RETN 8
	}
}

void __declspec(naked) __stdcall ItemFilter::CallCommand_STUB() {
	__asm
	{
		TEST EAX, EAX
		JE MANAGESOUNDCHAOSDEBUG
		PUSH ESI
		CALL ItemFilter::CallCommand
		TEST EAX, EAX
		JNZ MANAGESOUNDCHAOSDEBUG
		ADD DWORD PTR SS : [ESP] , 21
	MANAGESOUNDCHAOSDEBUG :
		RETN 8
	}
}
