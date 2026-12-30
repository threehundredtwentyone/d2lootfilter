#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <map>
#include "Rule.h"

extern utility::string_umap<std::wstring, std::vector<std::unique_ptr<Action>>> GlobalStyles;
extern std::map<uint32_t, Rule> GlobalRules;

struct FilterError { std::wstring message; };

struct Settings {
	std::string wPath = "./item.filter";
	int32_t nFilterLevel = 6;
	int32_t nPingLevel = 6;
	int32_t revealKey = VK_END;
	bool altToggle = true;
	std::string profile = "default";
};

class Configuration {
	Settings m_Settings;
	std::unique_ptr<Expression> m_PlayHiddenDrops;
	std::map<uint32_t, std::wstring> sources;
	bool m_Loaded = false;
	bool attempted = false;
public:
	friend class ItemFilter;

	// Settings are persisted by the commands that change them. Avoid file
	// I/O and allocations from static destructors under the loader lock.
	~Configuration() = default;

	static bool ValidProfile(std::string_view name) {
		return !name.empty() && name.size() <= 64 &&
			name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == name.npos;
	}
	void Deactivate();
	bool SaveSettings();
	bool LoadSettings(std::string_view profile = {}, bool (*beforeCommit)(const Settings&) = nullptr);
	std::wstring Source(uint32_t id) const;
	const std::string& Profile() const { return m_Settings.profile; }
	bool IsLoaded() { return m_Loaded; }
	// Preserve the game's normal audio unless the filter explicitly opts out.
	bool PlayHiddenDrops() const { return !m_PlayHiddenDrops || m_PlayHiddenDrops->Evaluate(nullptr) != 0; }
};

