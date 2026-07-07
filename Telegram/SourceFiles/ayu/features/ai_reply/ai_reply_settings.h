// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "ayu/libs/json.hpp"
#include "ayu/libs/json_ext.hpp"
#include "data/data_peer_id.h"

#include <map>
#include <vector>

namespace Ayu::AiReply {

enum class Mode {
	Off = 0,
	Draft = 1,
	Auto = 2,
};

NLOHMANN_JSON_SERIALIZE_ENUM(Mode, {
	{Mode::Off, 0},
	{Mode::Draft, 1},
	{Mode::Auto, 2},
})

enum class ProviderMode {
	Hybrid = 0,
	LocalOnly = 1,
	GeminiOnly = 2,
	GeminiWebBridgeOnly = 3,
};

NLOHMANN_JSON_SERIALIZE_ENUM(ProviderMode, {
	{ProviderMode::Hybrid, 0},
	{ProviderMode::LocalOnly, 1},
	{ProviderMode::GeminiOnly, 2},
	{ProviderMode::GeminiWebBridgeOnly, 3},
})

struct Initiative {
	bool enabled = false;
	int intervalHours = 24;
	int dailyLimit = 1;
	int quietStartHour = 1;
	int quietEndHour = 9;
	QString topics;
	TimeId lastSentAt = 0;
	int sentDay = 0;
	int sentToday = 0;
};

struct TaskAttachment {
	QString name;
	QString mime;
	QString description;
	QString path;
};

struct ScheduledTask {
	QString id;
	bool enabled = true;
	uint64 targetPeerId = 0;
	uint64 controlPeerId = 0;
	QString targetName;
	QString prompt;
	std::vector<TaskAttachment> attachments;
	TimeId createdAt = 0;
	TimeId nextRunAt = 0;
	int intervalSeconds = 0;
	int runCount = 0;
	int maxRuns = 0;
	TimeId lastRunAt = 0;
	QString lastStatus;
};

struct PeerSettings {
	bool enabled = false;
	bool learnFromHistory = true;
	bool includeMedia = true;
	bool protectSensitiveTopics = false;
	int replyDelaySeconds = 5;
	bool humanizeDelays = true;
	int burstDelayMinSeconds = 4;
	int burstDelayMaxSeconds = 15;
	int batchMaxMessages = 5;
	int batchMaxWaitSeconds = 45;
	int incomingIdleSeconds = 10;
	int ownerTypingIdleSeconds = 15;
	int followupDelaySeconds = 5;
	int typingCharsPerSecond = 14;
	int interMessageMinMs = 500;
	int interMessageMaxMs = 3000;
	int historyMessages = 30;
	ProviderMode providerMode = ProviderMode::Hybrid;
	bool smartMemory = true;
	bool localThinking = false;
	QString localEndpoint;
	QString localModel;
	QString bridgeEndpoint;
	QString bridgeProfileName;
	int localTimeoutSeconds = 300;
	int replyMaxTokens = 1024;
	int backgroundMaxTokens = 1536;
	QString endpoint;
	std::vector<QString> apiKeys;
	QString model;
};

class Settings {
public:
	[[nodiscard]] static Settings &Instance();

	static void Load();
	static void Save();

	[[nodiscard]] bool enabled() const;
	[[nodiscard]] bool learnFromHistory() const;
	[[nodiscard]] bool includeMedia() const;
	[[nodiscard]] bool protectSensitiveTopics() const;
	[[nodiscard]] int replyDelaySeconds() const;
	[[nodiscard]] bool humanizeDelays() const;
	[[nodiscard]] int burstDelayMinSeconds() const;
	[[nodiscard]] int burstDelayMaxSeconds() const;
	[[nodiscard]] int batchMaxMessages() const;
	[[nodiscard]] int batchMaxWaitSeconds() const;
	[[nodiscard]] int incomingIdleSeconds() const;
	[[nodiscard]] int ownerTypingIdleSeconds() const;
	[[nodiscard]] int followupDelaySeconds() const;
	[[nodiscard]] int typingCharsPerSecond() const;
	[[nodiscard]] int interMessageMinMs() const;
	[[nodiscard]] int interMessageMaxMs() const;
	[[nodiscard]] int historyMessages() const;
	[[nodiscard]] ProviderMode providerMode() const;
	[[nodiscard]] bool smartMemory() const;
	[[nodiscard]] bool keepLocalLoaded() const;
	[[nodiscard]] bool localThinking() const;
	[[nodiscard]] const QString &localEndpoint() const;
	[[nodiscard]] const QString &localModel() const;
	[[nodiscard]] const QString &bridgeEndpoint() const;
	[[nodiscard]] const QString &bridgeApiToken() const;
	[[nodiscard]] const QString &bridgeProjectId() const;
	[[nodiscard]] const QString &bridgeProfileName() const;
	[[nodiscard]] int localTimeoutSeconds() const;
	[[nodiscard]] int replyMaxTokens() const;
	[[nodiscard]] int backgroundMaxTokens() const;
	[[nodiscard]] const QString &endpoint() const;
	[[nodiscard]] const QString &apiKey() const;
	[[nodiscard]] const std::vector<QString> &apiKeys() const;
	[[nodiscard]] const QString &model() const;
	[[nodiscard]] const QString &instructions() const;
	[[nodiscard]] PeerId summaryPeerId() const;
	[[nodiscard]] int summaryEveryHours() const;
	[[nodiscard]] const QString &importantTopics() const;
	[[nodiscard]] TimeId lastSummaryAt(PeerId peerId) const;
	[[nodiscard]] const QString &lastStatus() const;
	[[nodiscard]] Mode peerMode(PeerId peerId) const;
	[[nodiscard]] const std::map<uint64, Mode> &peerModes() const;
	[[nodiscard]] QString peerPrompt(PeerId peerId) const;
	[[nodiscard]] PeerSettings peerSettings(PeerId peerId) const;
	[[nodiscard]] bool hasPeerSettings(PeerId peerId) const;
	[[nodiscard]] Initiative initiative(PeerId peerId) const;
	[[nodiscard]] const std::map<uint64, Initiative> &initiatives() const;
	[[nodiscard]] const std::map<QString, ScheduledTask> &scheduledTasks() const;
	[[nodiscard]] ScheduledTask scheduledTask(const QString &id) const;

	void setEnabled(bool value);
	void setLearnFromHistory(bool value);
	void setIncludeMedia(bool value);
	void setProtectSensitiveTopics(bool value);
	void setReplyDelaySeconds(int value);
	void setHumanizeDelays(bool value);
	void setBurstDelayMinSeconds(int value);
	void setBurstDelayMaxSeconds(int value);
	void setBatchMaxMessages(int value);
	void setBatchMaxWaitSeconds(int value);
	void setIncomingIdleSeconds(int value);
	void setOwnerTypingIdleSeconds(int value);
	void setFollowupDelaySeconds(int value);
	void setTypingCharsPerSecond(int value);
	void setInterMessageMinMs(int value);
	void setInterMessageMaxMs(int value);
	void setHistoryMessages(int value);
	void setProviderMode(ProviderMode value);
	void setSmartMemory(bool value);
	void setKeepLocalLoaded(bool value);
	void setLocalThinking(bool value);
	void setLocalEndpoint(QString value);
	void setLocalModel(QString value);
	void setBridgeEndpoint(QString value);
	void setBridgeApiToken(QString value);
	void setBridgeProjectId(QString value);
	void setBridgeProfileName(QString value);
	void setLocalTimeoutSeconds(int value);
	void setReplyMaxTokens(int value);
	void setBackgroundMaxTokens(int value);
	void setEndpoint(QString value);
	void setApiKey(QString value);
	void setApiKeys(std::vector<QString> value);
	void setModel(QString value);
	void setInstructions(QString value);
	void setSummaryPeerId(PeerId value);
	void setSummaryEveryHours(int value);
	void setImportantTopics(QString value);
	void setLastSummaryAt(PeerId peerId, TimeId value);
	void setLastStatus(QString value);
	void setPeerMode(PeerId peerId, Mode mode);
	void setPeerPrompt(PeerId peerId, QString value);
	void setPeerSettings(PeerId peerId, PeerSettings value);
	void setInitiative(PeerId peerId, Initiative value);
	void upsertScheduledTask(ScheduledTask value);
	void removeScheduledTask(const QString &id);

	friend void to_json(nlohmann::json &json, const Settings &settings);
	friend void from_json(const nlohmann::json &json, Settings &settings);

private:
	bool _enabled = false;
	bool _learnFromHistory = true;
	bool _includeMedia = true;
	bool _protectSensitiveTopics = false;
	int _replyDelaySeconds = 5;
	bool _humanizeDelays = true;
	int _burstDelayMinSeconds = 4;
	int _burstDelayMaxSeconds = 15;
	int _batchMaxMessages = 5;
	int _batchMaxWaitSeconds = 45;
	int _incomingIdleSeconds = 10;
	int _ownerTypingIdleSeconds = 15;
	int _followupDelaySeconds = 5;
	int _typingCharsPerSecond = 14;
	int _interMessageMinMs = 500;
	int _interMessageMaxMs = 3000;
	int _historyMessages = 30;
	ProviderMode _providerMode = ProviderMode::Hybrid;
	bool _smartMemory = true;
	bool _keepLocalLoaded = true;
	bool _localThinking = false;
	QString _localEndpoint = u"http://127.0.0.1:11434/v1/chat/completions"_q;
	QString _localModel = u"qwen3.5:9b"_q;
	QString _bridgeEndpoint = u"http://127.0.0.1:17448"_q;
	QString _bridgeApiToken;
	QString _bridgeProjectId = u"proj_ayugram"_q;
	QString _bridgeProfileName;
	int _localTimeoutSeconds = 300;
	int _replyMaxTokens = 1024;
	int _backgroundMaxTokens = 1536;
	QString _endpoint = u"https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"_q;
	QString _apiKey;
	std::vector<QString> _apiKeys;
	QString _model = u"gemini-3.5-flash"_q;
	QString _instructions;
	uint64 _summaryPeerId = 0;
	int _summaryEveryHours = 24;
	QString _importantTopics = u"ци6, civilization, гулять, встреча, "
		u"встретиться, срочно, важное, созвон"_q;
	std::map<uint64, TimeId> _lastSummaries;
	QString _lastStatus = u"Запросов ещё не было"_q;
	std::map<uint64, Mode> _peerModes;
	std::map<uint64, QString> _peerPrompts;
	std::map<uint64, PeerSettings> _peerSettings;
	std::map<uint64, Initiative> _initiatives;
	std::map<QString, ScheduledTask> _scheduledTasks;

};

void to_json(nlohmann::json &json, const Settings &settings);
void from_json(const nlohmann::json &json, Settings &settings);

} // namespace Ayu::AiReply
