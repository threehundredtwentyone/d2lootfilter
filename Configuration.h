#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <map>
#include "Rule.h"

extern utility::string_umap<std::wstring, std::vector<std::unique_ptr<Action>>> GlobalStyles;
extern std::map<uint32_t, Rule> GlobalRules;

struct Settings {
	std::string wPath;
	int32_t nFilterLevel;
	int32_t nPingLevel;
};

class Configuration {
private:
	Settings m_Settings;
	std::unique_ptr<Expression> m_PlayHiddenDrops;
	bool m_Loaded = false;

	void HandleToken(uint32_t lineNumber, std::vector<std::wstring>& lines);
	std::vector<std::unique_ptr<Action>> ParseStyle(std::vector<std::wstring>& lines);
	Rule ParseRule(uint32_t lineNumber, std::vector<std::wstring>& lines);
	std::vector<std::unique_ptr<Condition>> ParseConditions(std::vector<std::wstring>& lines);
	std::vector<std::unique_ptr<Action>> ParseActions(std::vector<std::wstring>& lines);
	void ReadSettings();
	void InitalizeConditionVariables();
public:
	friend class ItemFilter;

	Configuration() : m_Settings{ "./item.filter", 6, 6 } {}
	// Settings are persisted by the commands that change them. Avoid file
	// I/O and allocations from static destructors under the loader lock.
	~Configuration() = default;

	void SaveSettings();
	void LoadSettings();
	bool IsLoaded() { return m_Loaded; }
	// Preserve the game's normal audio unless the filter explicitly opts out.
	bool PlayHiddenDrops() const { return !m_PlayHiddenDrops || m_PlayHiddenDrops->Evaluate(nullptr) != 0; }
};

