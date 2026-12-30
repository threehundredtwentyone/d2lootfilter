#include "Configuration.h"
#include "ItemFilter.h"
#include "mINI.h"
#include <charconv>
#include <filesystem>
#include <format>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
utility::string_umap<std::wstring, std::vector<std::unique_ptr<Action>>> GlobalStyles;
std::map<uint32_t, Rule> GlobalRules;

namespace {
constexpr char settingsFile[] = "d2lootfilter.ini";

int ReadNumber(const std::string& value, const char* key) {
	int number = 0;
	auto end = value.data() + value.size();
	auto parsed = std::from_chars(value.data(), end, number);
	if (parsed.ec != std::errc{} || parsed.ptr != end || number < 0)
		throw std::invalid_argument(std::string("Invalid ") + key);
	return number;
}

Settings ReadSettings(std::string_view profile) {
	Settings settings;
	if (fs::exists(settingsFile)) {
		mINI::INIStructure ini;
		if (!fs::is_regular_file(settingsFile) || !mINI::INIFile(settingsFile).read(ini) || !ini.has("Setting"))
			throw std::runtime_error("Cannot read [Setting]");
		const auto& section = ini["Setting"];
		if (section.has("Path")) settings.wPath = section.get("Path");
		if (section.has("FilterLevel")) settings.nFilterLevel = ReadNumber(section.get("FilterLevel"), "FilterLevel");
		if (section.has("PingLevel")) settings.nPingLevel = ReadNumber(section.get("PingLevel"), "PingLevel");
		if (section.has("RevealKey")) settings.revealKey = ReadNumber(section.get("RevealKey"), "RevealKey");
		if (section.has("AltToggle")) {
			const int mode = ReadNumber(section.get("AltToggle"), "AltToggle");
			if (mode > 1) throw std::invalid_argument("AltToggle must be 0 or 1");
			settings.altToggle = mode == 1;
		}
		if (settings.revealKey > 254) throw std::invalid_argument("Invalid RevealKey");
		if (settings.wPath.empty()) throw std::invalid_argument("Empty Path");
	}
	if (!profile.empty()) settings.profile = profile;
	if (!Configuration::ValidProfile(settings.profile))
		throw std::invalid_argument("Invalid profile name");
	return settings;
}

using Variables = utility::string_umap<std::wstring, int32_t>;
struct GameVariables {
	Variables names, codes, runes, classNames, empty;
	void Load();
	void Initialize(Condition& condition, uint32_t line) const;
};

// One reader owns the entire candidate. Nothing it parses is visible to an
// active rule until all files, expressions and forward references are valid.
struct FilterReader {
	GameVariables variables;
	decltype(GlobalStyles) styles;
	decltype(GlobalRules) rules;
	std::unique_ptr<Expression> audio;
	std::map<uint32_t, std::wstring> sources;
	std::wstring location;
	uint32_t expandedLine = 0;
	std::vector<fs::path> chain;
	struct Reference { std::wstring name, source; };
	std::map<std::wstring, std::vector<Reference>> references;

	void Read(const fs::path& path);
	void ValidateStyles();
};

void FilterReader::Read(const fs::path& path) {
	const auto file = path.lexically_normal();
	if (chain.size() >= 16) throw std::invalid_argument("Include nesting exceeds 16 files");
	if (!fs::is_regular_file(file)) throw FilterError{ L"Missing file: " + file.wstring() };
	for (const auto& parent : chain)
		if (fs::equivalent(parent, file)) throw FilterError{ L"Include cycle: " + file.wstring() };
	std::ifstream input(file, std::ios::binary);
	if (!input) throw FilterError{ L"Cannot open " + file.wstring() };
	chain.push_back(file);

	Rule* rule = nullptr;
	std::wstring style;
	std::string raw;
	uint32_t line = 0;
	while (std::getline(input, raw)) {
		location = std::format(L"{}:{}", file.wstring(), ++line);
		if (++expandedLine > 200000) throw std::invalid_argument("Too many expanded lines");
		if (line == 1 && raw.starts_with("\xEF\xBB\xBF")) raw.erase(0, 3);
		if (raw.find('\0') != std::string::npos) throw std::invalid_argument("Unexpected NUL byte");
		// Accept UTF-8 and older filters in the local Windows code page.
		const auto cp = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.c_str(), -1, nullptr, 0) ? CP_UTF8 : CP_ACP;
		std::wstring text(raw.size() + 1, L'\0');
		const int len = MultiByteToWideChar(cp, 0, raw.c_str(), -1, text.data(), static_cast<int>(text.size()));
		if (!len) throw std::invalid_argument("Cannot decode filter text");
		text.resize(len - 1);
		const auto content = trim(std::wstring_view(text).substr(0, text.find(L'#')));
		if (content.empty()) continue;
		const size_t end = (std::min)(content.find_first_of(L" \t"), content.size());
		const auto key = content.substr(0, end);
		std::wstring value(trim(content.substr(end)));
		if (key == L"Include") {
			if (value.starts_with(L'"') && value.ends_with(L'"') && value.size() >= 2)
				value = value.substr(1, value.size() - 2);
			if (value.empty() || value.find(L'"') != std::wstring::npos || fs::path(value).has_root_path())
				throw std::invalid_argument("Expected relative Include path");
			rule = nullptr;
			style.clear();
			Read(file.parent_path() / value);
		} else if (key == L"PlayHiddenDrops") {
			if (audio) throw std::invalid_argument("Duplicate PlayHiddenDrops");
			audio = Parser::ParsePingCondition(value.c_str());
		} else if (key == L"Style") {
			if (value.empty() || !styles.try_emplace(value).second)
				throw std::invalid_argument("Missing or duplicate style name");
			style = value;
			rule = nullptr;
		} else if (key == L"Show" || key == L"Hide") {
			if (!value.empty()) throw std::invalid_argument("Unexpected text after Show/Hide");
			style.clear();
			rule = &rules.try_emplace(expandedLine, expandedLine).first->second;
			sources.emplace(expandedLine, location);
			rule->AddAction(key == L"Show" ? ShowAction::MakeInstance() : HideAction::MakeInstance());
		} else {
			if (!rule && style.empty()) throw std::invalid_argument("Expected Show, Hide, Style or Include");
			if (rule) {
				if (auto condition = ConditionFactory::MakeInstance(key, value)) {
					variables.Initialize(*condition, line);
					rule->AddCondition(std::move(condition));
					continue;
				}
			}
			auto action = ActionFactory::MakeInstance(key, value);
			if (!action) throw FilterError{ std::format(L"Unknown directive: {}", key) };
			if (action->GetType() == ActionType::CONTINUE && !value.empty())
				throw std::invalid_argument("Unexpected text after Continue");
			if (action->GetType() == ActionType::SET_STYLE)
				references[style].push_back({value, location});
			action->Initialize(line, variables.empty);
			if (rule) rule->AddAction(std::move(action));
			else styles.at(style).push_back(std::move(action));
		}
	}
	if (!input.eof() || input.bad()) throw std::runtime_error("Filter read failed");
	chain.pop_back();
}

void FilterReader::ValidateStyles() {
	std::set<std::wstring> visiting, checked;
	auto visit = [&](auto& self, const std::wstring& name) -> void {
		if (checked.contains(name)) return;
		if (visiting.size() >= 32 || !visiting.insert(name).second)
			throw std::invalid_argument("Recursive or excessively nested SetStyle");
		for (const auto& ref : references[name]) {
			location = ref.source;
			if (!styles.contains(ref.name))
				throw FilterError{ L"Unknown style: " + ref.name };
			self(self, ref.name);
		}
		visiting.erase(name);
		checked.insert(name);
	};
	visit(visit, L"");
	for (const auto& [name, actions] : styles) visit(visit, name);
}

void GameVariables::Load() {
	DataTables* sgptDataTables = D2COMMON_gpDataTables ? *D2COMMON_gpDataTables : nullptr;

	if (D2COMMON_ItemDataTbl && D2COMMON_ItemDataTbl->pItemsTxt) {
		for (int i = 0; i < D2COMMON_ItemDataTbl->nItemsTxtRecordCount; i++) {
			ItemsTxt* pItemTxt = &D2COMMON_ItemDataTbl->pItemsTxt[i];
			const auto* name = D2LANG_GetStringFromTblIndex(pItemTxt->wNameStr);
			if (!name) throw std::runtime_error("Missing item name in game tables");
			std::wstring wNameStr(name);
			auto [it, result] = names.try_emplace(wNameStr, pItemTxt->dwCode);
			// Mapping duplicated names to an empty code
			if (!result && it->second != pItemTxt->dwCode) {
				it->second = 0x20202020;
			}
			std::wstring wCode = std::wstring(4, L' ');
			mbstowcs(&wCode[0], pItemTxt->szCode, 4);
			wCode = trim(wCode);
			codes[wCode] = pItemTxt->dwCode;
			if (pItemTxt->wType[0] == ItemType::RUNE) {
				int nRuneNumber = std::stoi(std::string(&pItemTxt->szCode[1], 3));
				runes[wNameStr] = nRuneNumber;
				size_t nFound = wNameStr.find(L" ");
				if (nFound != std::wstring::npos) {
					runes[wNameStr.substr(0, nFound)] = nRuneNumber;
				}
			}
		}
	}

	if (sgptDataTables && sgptDataTables->pCharStatsTxt) {
		for (int i = 0; i < sgptDataTables->nCharStatsTxtRecordCount; i++) {
			CharStatsTxt* pCharStats = &sgptDataTables->pCharStatsTxt[i];
			std::wstring className = std::wstring(pCharStats->wszClassName);
			className = trim(className);
			classNames[className] = i;
		}
	}
}

void GameVariables::Initialize(Condition& condition, uint32_t line) const {
	const auto* variables = &empty;
	switch (condition.GetType()) {
	case ConditionType::TYPE: variables = &names; break;
	case ConditionType::CODE: variables = &codes; break;
	case ConditionType::RUNE: variables = &runes; break;
	case ConditionType::PLAYERCLASS: variables = &classNames; break;
	case ConditionType::CLASS: variables = &ItemTypes; break;
	case ConditionType::RARITY: variables = &Rarities; break;
	case ConditionType::LOCATION: variables = &Locations; break;
	case ConditionType::VENDORNAME: variables = &Vendors; break;
	case ConditionType::QUALITY: variables = &Qualities; break;
	case ConditionType::AREA_LEVEL: throw std::invalid_argument("AreaLevel is not implemented");
	default: break;
	}
	condition.Initialize(line, *variables);
}

} // namespace

bool Configuration::SaveSettings() try {
	mINI::INIFile file(settingsFile);
	mINI::INIStructure data;
	if (fs::exists(settingsFile)) {
		if (!fs::is_regular_file(settingsFile) || !file.read(data) || !data.has("Setting"))
			throw std::runtime_error("Unreadable settings");
	} else {
		data["Setting"]["Path"] = m_Settings.wPath;
	}
	data["Setting"]["FilterLevel"] = std::to_string(m_Settings.nFilterLevel);
	data["Setting"]["PingLevel"] = std::to_string(m_Settings.nPingLevel);
	if (!file.write(data)) throw std::runtime_error("Write failed");
	return true;
} catch (const std::exception&) {
	ERROR_LOG(std::wstring(L"Cannot save d2lootfilter.ini"));
	return false;
}

std::wstring Configuration::Source(uint32_t id) const {
	auto it = sources.find(id);
	return it == sources.end() ? L"" : it->second;
}

// Rollback is valid only within one character. No rule from the outgoing
// character should apply if the incoming profile and the base filter fail.
void Configuration::Deactivate() {
	m_Loaded = false;
	m_Settings = Settings{};
	m_PlayHiddenDrops.reset();
	sources.clear();
	GlobalRules.clear();
	GlobalStyles.clear();
}

bool Configuration::LoadSettings(std::string_view profile, bool (*beforeCommit)(const Settings&)) {
	if (!ItemFilter::IsTxtDataLoaded()) return false;
	attempted = true;
	FilterReader reader;
	reader.location = L"d2lootfilter.ini";
	auto reject = [&](std::wstring_view reason) {
		ERROR_LOG(std::format(L"{}: {}. {}", reader.location, reason,
			m_Loaded ? L"Previous filter kept." :
			(!profile.empty() && profile != "default") ? L"Profile not loaded." : L"Filter inactive. Fix and /reload."));
		return false;
	};
	try {
		auto next = ReadSettings(profile.empty() ? std::string_view(m_Settings.profile) : profile);
		fs::path path(next.wPath);
		if (next.profile != "default") path = path.parent_path() / "profiles" / (next.profile + ".filter");
		reader.location = path.wstring();
		reader.variables.Load();
		reader.Read(path);
		if (reader.rules.empty()) throw std::invalid_argument("No Show or Hide rules");
		reader.ValidateStyles();

		IndexInventoryItems();
		// A reset must persist the validated defaults before replacing live rules.
		if (beforeCommit) {
			reader.location = L"d2lootfilter.state";
			if (!beforeCommit(next)) return reject(L"Cannot save character defaults");
		}
		GlobalRules.swap(reader.rules);
		GlobalStyles.swap(reader.styles);
		sources.swap(reader.sources);
		m_PlayHiddenDrops.swap(reader.audio);
		m_Settings = std::move(next);
		m_Loaded = true;
	} catch (const FilterError& error) {
		return reject(error.message);
	} catch (const std::exception& error) {
		const std::string message(error.what());
		return reject(std::wstring(message.begin(), message.end()));
	}
	std::error_code ec;
	if (!fs::exists(settingsFile, ec) && !ec) SaveSettings();
	return true;
}
