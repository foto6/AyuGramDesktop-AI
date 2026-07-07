// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/ai_reply/ai_reply_settings.h"

#include "core/application.h"

#include <algorithm>
#include <fstream>

namespace Ayu::AiReply {
namespace {

using Json = nlohmann::json;

[[nodiscard]] std::string SettingsPath() {
	return (cWorkingDir() + u"tdata/ayu_ai_reply.json"_q).toStdString();
}

[[nodiscard]] QString NormalizeGeminiModel(QString value) {
	value = value.trimmed();
	if (value.compare(u"Gemini 3.5 Flash"_q, Qt::CaseInsensitive) == 0) {
		return u"gemini-3.5-flash"_q;
	} else if (value.compare(
			u"Gemini 3.1 Flash Lite"_q,
			Qt::CaseInsensitive) == 0) {
		return u"gemini-3.1-flash-lite"_q;
	} else if (value.compare(
			u"Gemini 3.1 Flash Lite Preview"_q,
			Qt::CaseInsensitive) == 0) {
		return u"gemini-3.1-flash-lite-preview"_q;
	} else if (value.compare(
			u"Gemini 3 Flash Preview"_q,
			Qt::CaseInsensitive) == 0) {
		return u"gemini-3-flash-preview"_q;
	}
	return value;
}

void NormalizePeerSettings(PeerSettings &value) {
	value.replyDelaySeconds = std::clamp(value.replyDelaySeconds, 1, 60);
	value.burstDelayMinSeconds = std::clamp(
		value.burstDelayMinSeconds,
		1,
		120);
	value.burstDelayMaxSeconds = std::clamp(
		value.burstDelayMaxSeconds,
		value.burstDelayMinSeconds,
		180);
	value.batchMaxMessages = std::clamp(value.batchMaxMessages, 1, 20);
	value.batchMaxWaitSeconds = std::clamp(value.batchMaxWaitSeconds, 5, 300);
	value.incomingIdleSeconds = std::clamp(
		value.incomingIdleSeconds,
		0,
		120);
	value.ownerTypingIdleSeconds = std::clamp(
		value.ownerTypingIdleSeconds,
		0,
		300);
	value.followupDelaySeconds = std::clamp(value.followupDelaySeconds, 1, 60);
	value.typingCharsPerSecond = std::clamp(
		value.typingCharsPerSecond,
		3,
		50);
	value.interMessageMinMs = std::clamp(value.interMessageMinMs, 100, 10000);
	value.interMessageMaxMs = std::clamp(
		value.interMessageMaxMs,
		value.interMessageMinMs,
		15000);
	value.historyMessages = std::clamp(value.historyMessages, 5, 400);
	value.localTimeoutSeconds = std::clamp(
		value.localTimeoutSeconds,
		30,
		1800);
	value.replyMaxTokens = std::clamp(value.replyMaxTokens, 128, 4096);
	value.backgroundMaxTokens = std::clamp(
		value.backgroundMaxTokens,
		256,
		8192);
	value.localEndpoint = value.localEndpoint.trimmed();
	value.localModel = value.localModel.trimmed();
	value.bridgeEndpoint = value.bridgeEndpoint.trimmed();
	value.bridgeProfileName = value.bridgeProfileName.trimmed();
	value.endpoint = value.endpoint.trimmed();
	value.model = NormalizeGeminiModel(std::move(value.model));
	value.apiKeys.erase(
		std::remove_if(
			begin(value.apiKeys),
			end(value.apiKeys),
			[](const QString &key) {
				return key.trimmed().isEmpty();
			}),
		end(value.apiKeys));
	for (auto &key : value.apiKeys) {
		key = key.trimmed();
	}
}

[[nodiscard]] Json PeerSettingsJson(const PeerSettings &value) {
	return {
		{ "enabled", value.enabled },
		{ "learnFromHistory", value.learnFromHistory },
		{ "includeMedia", value.includeMedia },
		{ "protectSensitiveTopics", value.protectSensitiveTopics },
		{ "replyDelaySeconds", value.replyDelaySeconds },
		{ "humanizeDelays", value.humanizeDelays },
		{ "burstDelayMinSeconds", value.burstDelayMinSeconds },
		{ "burstDelayMaxSeconds", value.burstDelayMaxSeconds },
		{ "batchMaxMessages", value.batchMaxMessages },
		{ "batchMaxWaitSeconds", value.batchMaxWaitSeconds },
		{ "incomingIdleSeconds", value.incomingIdleSeconds },
		{ "ownerTypingIdleSeconds", value.ownerTypingIdleSeconds },
		{ "followupDelaySeconds", value.followupDelaySeconds },
		{ "typingCharsPerSecond", value.typingCharsPerSecond },
		{ "interMessageMinMs", value.interMessageMinMs },
		{ "interMessageMaxMs", value.interMessageMaxMs },
		{ "historyMessages", value.historyMessages },
		{ "providerMode", value.providerMode },
		{ "smartMemory", value.smartMemory },
		{ "localThinking", value.localThinking },
		{ "localEndpoint", value.localEndpoint },
		{ "localModel", value.localModel },
		{ "bridgeEndpoint", value.bridgeEndpoint },
		{ "bridgeProfileName", value.bridgeProfileName },
		{ "localTimeoutSeconds", value.localTimeoutSeconds },
		{ "replyMaxTokens", value.replyMaxTokens },
		{ "backgroundMaxTokens", value.backgroundMaxTokens },
		{ "endpoint", value.endpoint },
		{ "apiKeys", value.apiKeys },
		{ "model", value.model },
	};
}

[[nodiscard]] PeerSettings PeerSettingsFromJson(
		const Json &json,
		PeerSettings defaults) {
	defaults.enabled = json.value("enabled", true);
	defaults.learnFromHistory = json.value(
		"learnFromHistory",
		defaults.learnFromHistory);
	defaults.includeMedia = json.value("includeMedia", defaults.includeMedia);
	defaults.protectSensitiveTopics = json.value(
		"protectSensitiveTopics",
		defaults.protectSensitiveTopics);
	defaults.replyDelaySeconds = json.value(
		"replyDelaySeconds",
		defaults.replyDelaySeconds);
	defaults.humanizeDelays = json.value(
		"humanizeDelays",
		defaults.humanizeDelays);
	defaults.burstDelayMinSeconds = json.value(
		"burstDelayMinSeconds",
		defaults.burstDelayMinSeconds);
	defaults.burstDelayMaxSeconds = json.value(
		"burstDelayMaxSeconds",
		defaults.burstDelayMaxSeconds);
	defaults.batchMaxMessages = json.value(
		"batchMaxMessages",
		defaults.batchMaxMessages);
	defaults.batchMaxWaitSeconds = json.value(
		"batchMaxWaitSeconds",
		defaults.batchMaxWaitSeconds);
	defaults.incomingIdleSeconds = json.value(
		"incomingIdleSeconds",
		defaults.incomingIdleSeconds);
	defaults.ownerTypingIdleSeconds = json.value(
		"ownerTypingIdleSeconds",
		defaults.ownerTypingIdleSeconds);
	defaults.followupDelaySeconds = json.value(
		"followupDelaySeconds",
		defaults.followupDelaySeconds);
	defaults.typingCharsPerSecond = json.value(
		"typingCharsPerSecond",
		defaults.typingCharsPerSecond);
	defaults.interMessageMinMs = json.value(
		"interMessageMinMs",
		defaults.interMessageMinMs);
	defaults.interMessageMaxMs = json.value(
		"interMessageMaxMs",
		defaults.interMessageMaxMs);
	defaults.historyMessages = json.value(
		"historyMessages",
		defaults.historyMessages);
	defaults.providerMode = json.value("providerMode", defaults.providerMode);
	defaults.smartMemory = json.value("smartMemory", defaults.smartMemory);
	defaults.localThinking = json.value(
		"localThinking",
		defaults.localThinking);
	defaults.localEndpoint = json.value(
		"localEndpoint",
		defaults.localEndpoint);
	defaults.localModel = json.value("localModel", defaults.localModel);
	defaults.bridgeEndpoint = json.value(
		"bridgeEndpoint",
		defaults.bridgeEndpoint);
	defaults.bridgeProfileName = json.value(
		"bridgeProfileName",
		defaults.bridgeProfileName).trimmed();
	defaults.localTimeoutSeconds = json.value(
		"localTimeoutSeconds",
		defaults.localTimeoutSeconds);
	defaults.replyMaxTokens = json.value(
		"replyMaxTokens",
		defaults.replyMaxTokens);
	defaults.backgroundMaxTokens = json.value(
		"backgroundMaxTokens",
		defaults.backgroundMaxTokens);
	defaults.endpoint = json.value("endpoint", defaults.endpoint);
	defaults.apiKeys = json.value("apiKeys", defaults.apiKeys);
	defaults.model = json.value("model", defaults.model);
	NormalizePeerSettings(defaults);
	return defaults;
}

void NormalizeScheduledTask(ScheduledTask &value) {
	value.id = value.id.trimmed();
	value.targetName = value.targetName.trimmed();
	value.prompt = value.prompt.trimmed();
	value.lastStatus = value.lastStatus.trimmed();
	value.intervalSeconds = std::clamp(
		value.intervalSeconds,
		0,
		365 * 24 * 60 * 60);
	if (value.intervalSeconds > 0 && value.intervalSeconds < 60) {
		value.intervalSeconds = 60;
	}
	value.runCount = std::max(value.runCount, 0);
	value.maxRuns = std::clamp(value.maxRuns, 0, 10000);
	value.createdAt = std::max(value.createdAt, TimeId(0));
	value.nextRunAt = std::max(value.nextRunAt, TimeId(0));
	value.lastRunAt = std::max(value.lastRunAt, TimeId(0));
	for (auto &attachment : value.attachments) {
		attachment.name = attachment.name.trimmed();
		attachment.mime = attachment.mime.trimmed();
		attachment.description = attachment.description.trimmed();
		attachment.path = attachment.path.trimmed();
	}
	value.attachments.erase(
		std::remove_if(
			begin(value.attachments),
			end(value.attachments),
			[](const TaskAttachment &attachment) {
				return attachment.path.trimmed().isEmpty();
			}),
		end(value.attachments));
}

[[nodiscard]] Json ScheduledTaskJson(const ScheduledTask &value) {
	auto attachments = Json::array();
	for (const auto &attachment : value.attachments) {
		attachments.push_back({
			{ "name", attachment.name },
			{ "mime", attachment.mime },
			{ "description", attachment.description },
			{ "path", attachment.path },
		});
	}
	return {
		{ "id", value.id },
		{ "enabled", value.enabled },
		{ "targetPeerId", value.targetPeerId },
		{ "controlPeerId", value.controlPeerId },
		{ "targetName", value.targetName },
		{ "prompt", value.prompt },
		{ "attachments", std::move(attachments) },
		{ "createdAt", value.createdAt },
		{ "nextRunAt", value.nextRunAt },
		{ "intervalSeconds", value.intervalSeconds },
		{ "runCount", value.runCount },
		{ "maxRuns", value.maxRuns },
		{ "lastRunAt", value.lastRunAt },
		{ "lastStatus", value.lastStatus },
	};
}

[[nodiscard]] ScheduledTask ScheduledTaskFromJson(
		const QString &id,
		const Json &json) {
	auto result = ScheduledTask();
	result.id = json.value("id", id);
	result.enabled = json.value("enabled", true);
	result.targetPeerId = json.value("targetPeerId", uint64(0));
	result.controlPeerId = json.value("controlPeerId", uint64(0));
	result.targetName = json.value("targetName", QString());
	result.prompt = json.value("prompt", QString());
	result.createdAt = json.value("createdAt", TimeId(0));
	result.nextRunAt = json.value("nextRunAt", TimeId(0));
	result.intervalSeconds = json.value("intervalSeconds", 0);
	result.runCount = json.value("runCount", 0);
	result.maxRuns = json.value("maxRuns", 0);
	result.lastRunAt = json.value("lastRunAt", TimeId(0));
	result.lastStatus = json.value("lastStatus", QString());
	if (json.contains("attachments") && json["attachments"].is_array()) {
		for (const auto &attachment : json["attachments"]) {
			result.attachments.push_back({
				.name = attachment.value("name", QString()),
				.mime = attachment.value("mime", QString()),
				.description = attachment.value("description", QString()),
				.path = attachment.value("path", QString()),
			});
		}
	}
	NormalizeScheduledTask(result);
	return result;
}

} // namespace

Settings &Settings::Instance() {
	static auto instance = Settings();
	return instance;
}

void Settings::Load() {
	auto file = std::ifstream(SettingsPath());
	if (!file.good()) {
		return;
	}
	try {
		auto json = Json();
		file >> json;
		from_json(json, Instance());
	} catch (...) {
		LOG(("AiReply: failed to read settings."));
	}
}

void Settings::Save() {
	auto file = std::ofstream(SettingsPath());
	file << Json(Instance()).dump(4);
}

bool Settings::enabled() const {
	return _enabled;
}

bool Settings::learnFromHistory() const {
	return _learnFromHistory;
}

bool Settings::includeMedia() const {
	return _includeMedia;
}

bool Settings::protectSensitiveTopics() const {
	return _protectSensitiveTopics;
}

int Settings::replyDelaySeconds() const {
	return _replyDelaySeconds;
}

bool Settings::humanizeDelays() const {
	return _humanizeDelays;
}

int Settings::burstDelayMinSeconds() const {
	return _burstDelayMinSeconds;
}

int Settings::burstDelayMaxSeconds() const {
	return _burstDelayMaxSeconds;
}

int Settings::batchMaxMessages() const {
	return _batchMaxMessages;
}

int Settings::batchMaxWaitSeconds() const {
	return _batchMaxWaitSeconds;
}

int Settings::incomingIdleSeconds() const {
	return _incomingIdleSeconds;
}

int Settings::ownerTypingIdleSeconds() const {
	return _ownerTypingIdleSeconds;
}

int Settings::followupDelaySeconds() const {
	return _followupDelaySeconds;
}

int Settings::typingCharsPerSecond() const {
	return _typingCharsPerSecond;
}

int Settings::interMessageMinMs() const {
	return _interMessageMinMs;
}

int Settings::interMessageMaxMs() const {
	return _interMessageMaxMs;
}

int Settings::historyMessages() const {
	return _historyMessages;
}

ProviderMode Settings::providerMode() const {
	return _providerMode;
}

bool Settings::smartMemory() const {
	return _smartMemory;
}

bool Settings::keepLocalLoaded() const {
	return _keepLocalLoaded;
}

bool Settings::localThinking() const {
	return _localThinking;
}

const QString &Settings::localEndpoint() const {
	return _localEndpoint;
}

const QString &Settings::localModel() const {
	return _localModel;
}

const QString &Settings::bridgeEndpoint() const {
	return _bridgeEndpoint;
}

const QString &Settings::bridgeApiToken() const {
	return _bridgeApiToken;
}

const QString &Settings::bridgeProjectId() const {
	return _bridgeProjectId;
}

const QString &Settings::bridgeProfileName() const {
	return _bridgeProfileName;
}

int Settings::localTimeoutSeconds() const {
	return _localTimeoutSeconds;
}

int Settings::replyMaxTokens() const {
	return _replyMaxTokens;
}

int Settings::backgroundMaxTokens() const {
	return _backgroundMaxTokens;
}

const QString &Settings::endpoint() const {
	return _endpoint;
}

const QString &Settings::apiKey() const {
	return _apiKey;
}

const std::vector<QString> &Settings::apiKeys() const {
	return _apiKeys;
}

const QString &Settings::model() const {
	return _model;
}

const QString &Settings::instructions() const {
	return _instructions;
}

PeerId Settings::summaryPeerId() const {
	return PeerId(PeerIdHelper(_summaryPeerId));
}

int Settings::summaryEveryHours() const {
	return _summaryEveryHours;
}

const QString &Settings::importantTopics() const {
	return _importantTopics;
}

TimeId Settings::lastSummaryAt(PeerId peerId) const {
	const auto i = _lastSummaries.find(peerId.value);
	return (i == end(_lastSummaries)) ? TimeId(0) : i->second;
}

const QString &Settings::lastStatus() const {
	return _lastStatus;
}

Mode Settings::peerMode(PeerId peerId) const {
	const auto i = _peerModes.find(peerId.value);
	return (i == end(_peerModes)) ? Mode::Off : i->second;
}

const std::map<uint64, Mode> &Settings::peerModes() const {
	return _peerModes;
}

QString Settings::peerPrompt(PeerId peerId) const {
	const auto i = _peerPrompts.find(peerId.value);
	return (i == end(_peerPrompts)) ? QString() : i->second;
}

PeerSettings Settings::peerSettings(PeerId peerId) const {
	const auto i = _peerSettings.find(peerId.value);
	if (i != end(_peerSettings)) {
		return i->second;
	}
	return {
		.enabled = false,
		.learnFromHistory = _learnFromHistory,
		.includeMedia = _includeMedia,
		.protectSensitiveTopics = _protectSensitiveTopics,
		.replyDelaySeconds = _replyDelaySeconds,
		.humanizeDelays = _humanizeDelays,
		.burstDelayMinSeconds = _burstDelayMinSeconds,
		.burstDelayMaxSeconds = _burstDelayMaxSeconds,
		.batchMaxMessages = _batchMaxMessages,
		.batchMaxWaitSeconds = _batchMaxWaitSeconds,
		.incomingIdleSeconds = _incomingIdleSeconds,
		.ownerTypingIdleSeconds = _ownerTypingIdleSeconds,
		.followupDelaySeconds = _followupDelaySeconds,
		.typingCharsPerSecond = _typingCharsPerSecond,
		.interMessageMinMs = _interMessageMinMs,
		.interMessageMaxMs = _interMessageMaxMs,
		.historyMessages = _historyMessages,
		.providerMode = _providerMode,
		.smartMemory = _smartMemory,
		.localThinking = _localThinking,
		.localEndpoint = _localEndpoint,
		.localModel = _localModel,
		.bridgeEndpoint = _bridgeEndpoint,
		.bridgeProfileName = _bridgeProfileName,
		.localTimeoutSeconds = _localTimeoutSeconds,
		.replyMaxTokens = _replyMaxTokens,
		.backgroundMaxTokens = _backgroundMaxTokens,
		.endpoint = _endpoint,
		.apiKeys = _apiKeys,
		.model = _model,
	};
}

bool Settings::hasPeerSettings(PeerId peerId) const {
	return _peerSettings.contains(peerId.value);
}

Initiative Settings::initiative(PeerId peerId) const {
	const auto i = _initiatives.find(peerId.value);
	return (i == end(_initiatives)) ? Initiative() : i->second;
}

const std::map<uint64, Initiative> &Settings::initiatives() const {
	return _initiatives;
}

const std::map<QString, ScheduledTask> &Settings::scheduledTasks() const {
	return _scheduledTasks;
}

ScheduledTask Settings::scheduledTask(const QString &id) const {
	const auto i = _scheduledTasks.find(id.trimmed());
	return (i == end(_scheduledTasks)) ? ScheduledTask() : i->second;
}

void Settings::setEnabled(bool value) {
	if (_enabled == value) {
		return;
	}
	_enabled = value;
	Save();
}

void Settings::setLearnFromHistory(bool value) {
	if (_learnFromHistory == value) {
		return;
	}
	_learnFromHistory = value;
	Save();
}

void Settings::setIncludeMedia(bool value) {
	if (_includeMedia == value) {
		return;
	}
	_includeMedia = value;
	Save();
}

void Settings::setProtectSensitiveTopics(bool value) {
	if (_protectSensitiveTopics == value) {
		return;
	}
	_protectSensitiveTopics = value;
	Save();
}

void Settings::setReplyDelaySeconds(int value) {
	value = std::clamp(value, 1, 60);
	if (_replyDelaySeconds == value) {
		return;
	}
	_replyDelaySeconds = value;
	Save();
}

void Settings::setHumanizeDelays(bool value) {
	if (_humanizeDelays == value) {
		return;
	}
	_humanizeDelays = value;
	Save();
}

void Settings::setBurstDelayMinSeconds(int value) {
	value = std::clamp(value, 1, 120);
	if (_burstDelayMinSeconds == value) {
		return;
	}
	_burstDelayMinSeconds = value;
	_burstDelayMaxSeconds = std::max(_burstDelayMaxSeconds, value);
	Save();
}

void Settings::setBurstDelayMaxSeconds(int value) {
	value = std::clamp(value, _burstDelayMinSeconds, 180);
	if (_burstDelayMaxSeconds == value) {
		return;
	}
	_burstDelayMaxSeconds = value;
	Save();
}

void Settings::setBatchMaxMessages(int value) {
	value = std::clamp(value, 1, 20);
	if (_batchMaxMessages == value) {
		return;
	}
	_batchMaxMessages = value;
	Save();
}

void Settings::setBatchMaxWaitSeconds(int value) {
	value = std::clamp(value, 5, 300);
	if (_batchMaxWaitSeconds == value) {
		return;
	}
	_batchMaxWaitSeconds = value;
	Save();
}

void Settings::setIncomingIdleSeconds(int value) {
	value = std::clamp(value, 0, 120);
	if (_incomingIdleSeconds == value) {
		return;
	}
	_incomingIdleSeconds = value;
	Save();
}

void Settings::setOwnerTypingIdleSeconds(int value) {
	value = std::clamp(value, 0, 300);
	if (_ownerTypingIdleSeconds == value) {
		return;
	}
	_ownerTypingIdleSeconds = value;
	Save();
}

void Settings::setFollowupDelaySeconds(int value) {
	value = std::clamp(value, 1, 60);
	if (_followupDelaySeconds == value) {
		return;
	}
	_followupDelaySeconds = value;
	Save();
}

void Settings::setTypingCharsPerSecond(int value) {
	value = std::clamp(value, 3, 50);
	if (_typingCharsPerSecond == value) {
		return;
	}
	_typingCharsPerSecond = value;
	Save();
}

void Settings::setInterMessageMinMs(int value) {
	value = std::clamp(value, 100, 10000);
	if (_interMessageMinMs == value) {
		return;
	}
	_interMessageMinMs = value;
	_interMessageMaxMs = std::max(_interMessageMaxMs, value);
	Save();
}

void Settings::setInterMessageMaxMs(int value) {
	value = std::clamp(value, _interMessageMinMs, 15000);
	if (_interMessageMaxMs == value) {
		return;
	}
	_interMessageMaxMs = value;
	Save();
}

void Settings::setHistoryMessages(int value) {
	value = std::clamp(value, 5, 400);
	if (_historyMessages == value) {
		return;
	}
	_historyMessages = value;
	Save();
}

void Settings::setProviderMode(ProviderMode value) {
	if (_providerMode == value) {
		return;
	}
	_providerMode = value;
	Save();
}

void Settings::setSmartMemory(bool value) {
	if (_smartMemory == value) {
		return;
	}
	_smartMemory = value;
	Save();
}

void Settings::setKeepLocalLoaded(bool value) {
	if (_keepLocalLoaded == value) {
		return;
	}
	_keepLocalLoaded = value;
	Save();
}

void Settings::setLocalThinking(bool value) {
	if (_localThinking == value) {
		return;
	}
	_localThinking = value;
	Save();
}

void Settings::setLocalEndpoint(QString value) {
	if (_localEndpoint == value) {
		return;
	}
	_localEndpoint = std::move(value);
	Save();
}

void Settings::setLocalModel(QString value) {
	if (_localModel == value) {
		return;
	}
	_localModel = std::move(value);
	Save();
}

void Settings::setBridgeEndpoint(QString value) {
	value = value.trimmed();
	if (_bridgeEndpoint == value) {
		return;
	}
	_bridgeEndpoint = std::move(value);
	Save();
}

void Settings::setBridgeApiToken(QString value) {
	value = value.trimmed();
	if (_bridgeApiToken == value) {
		return;
	}
	_bridgeApiToken = std::move(value);
	Save();
}

void Settings::setBridgeProjectId(QString value) {
	value = value.trimmed();
	if (value.isEmpty()) {
		value = u"proj_ayugram"_q;
	}
	if (_bridgeProjectId == value) {
		return;
	}
	_bridgeProjectId = std::move(value);
	Save();
}

void Settings::setBridgeProfileName(QString value) {
	value = value.trimmed();
	if (_bridgeProfileName == value) {
		return;
	}
	_bridgeProfileName = std::move(value);
	Save();
}

void Settings::setLocalTimeoutSeconds(int value) {
	value = std::clamp(value, 30, 1800);
	if (_localTimeoutSeconds == value) {
		return;
	}
	_localTimeoutSeconds = value;
	Save();
}

void Settings::setReplyMaxTokens(int value) {
	value = std::clamp(value, 128, 4096);
	if (_replyMaxTokens == value) {
		return;
	}
	_replyMaxTokens = value;
	Save();
}

void Settings::setBackgroundMaxTokens(int value) {
	value = std::clamp(value, 256, 8192);
	if (_backgroundMaxTokens == value) {
		return;
	}
	_backgroundMaxTokens = value;
	Save();
}

void Settings::setEndpoint(QString value) {
	if (_endpoint == value) {
		return;
	}
	_endpoint = std::move(value);
	Save();
}

void Settings::setApiKey(QString value) {
	if (_apiKey == value) {
		return;
	}
	_apiKey = std::move(value);
	Save();
}

void Settings::setApiKeys(std::vector<QString> value) {
	value.erase(
		std::remove_if(begin(value), end(value), [](const QString &key) {
			return key.trimmed().isEmpty();
		}),
		end(value));
	for (auto &key : value) {
		key = key.trimmed();
	}
	if (_apiKeys == value) {
		return;
	}
	_apiKeys = std::move(value);
	_apiKey = _apiKeys.empty() ? QString() : _apiKeys.front();
	Save();
}

void Settings::setModel(QString value) {
	value = NormalizeGeminiModel(std::move(value));
	if (_model == value) {
		return;
	}
	_model = std::move(value);
	Save();
}

void Settings::setInstructions(QString value) {
	if (_instructions == value) {
		return;
	}
	_instructions = std::move(value);
	Save();
}

void Settings::setSummaryPeerId(PeerId value) {
	if (_summaryPeerId == value.value) {
		return;
	}
	_summaryPeerId = value.value;
	Save();
}

void Settings::setSummaryEveryHours(int value) {
	value = std::clamp(value, 1, 168);
	if (_summaryEveryHours == value) {
		return;
	}
	_summaryEveryHours = value;
	Save();
}

void Settings::setImportantTopics(QString value) {
	if (_importantTopics == value) {
		return;
	}
	_importantTopics = std::move(value);
	Save();
}

void Settings::setLastSummaryAt(PeerId peerId, TimeId value) {
	if (_lastSummaries[peerId.value] == value) {
		return;
	}
	_lastSummaries[peerId.value] = value;
	Save();
}

void Settings::setLastStatus(QString value) {
	if (_lastStatus == value) {
		return;
	}
	_lastStatus = std::move(value);
	Save();
}

void Settings::setPeerMode(PeerId peerId, Mode mode) {
	if (mode == Mode::Off) {
		if (!_peerModes.erase(peerId.value)) {
			return;
		}
	} else {
		const auto i = _peerModes.find(peerId.value);
		if (i != end(_peerModes) && i->second == mode) {
			return;
		}
		_peerModes[peerId.value] = mode;
	}
	Save();
}

void Settings::setPeerPrompt(PeerId peerId, QString value) {
	value = value.trimmed();
	if (value.isEmpty()) {
		if (!_peerPrompts.erase(peerId.value)) {
			return;
		}
	} else {
		const auto i = _peerPrompts.find(peerId.value);
		if (i != end(_peerPrompts) && i->second == value) {
			return;
		}
		_peerPrompts[peerId.value] = std::move(value);
	}
	Save();
}

void Settings::setPeerSettings(PeerId peerId, PeerSettings value) {
	if (!value.enabled) {
		if (!_peerSettings.erase(peerId.value)) {
			return;
		}
	} else {
		NormalizePeerSettings(value);
		_peerSettings[peerId.value] = std::move(value);
	}
	Save();
}

void Settings::setInitiative(PeerId peerId, Initiative value) {
	value.intervalHours = std::clamp(value.intervalHours, 1, 720);
	value.dailyLimit = std::clamp(value.dailyLimit, 1, 20);
	value.quietStartHour = std::clamp(value.quietStartHour, 0, 23);
	value.quietEndHour = std::clamp(value.quietEndHour, 0, 23);
	if (!value.enabled && value.topics.trimmed().isEmpty()) {
		if (!_initiatives.erase(peerId.value)) {
			return;
		}
	} else {
		_initiatives[peerId.value] = std::move(value);
	}
	Save();
}

void Settings::upsertScheduledTask(ScheduledTask value) {
	NormalizeScheduledTask(value);
	if (value.id.isEmpty()) {
		return;
	}
	if (!value.enabled) {
		if (!_scheduledTasks.erase(value.id)) {
			return;
		}
	} else {
		_scheduledTasks[value.id] = std::move(value);
	}
	Save();
}

void Settings::removeScheduledTask(const QString &id) {
	if (_scheduledTasks.erase(id.trimmed())) {
		Save();
	}
}

void to_json(nlohmann::json &json, const Settings &settings) {
	auto peerModes = Json::object();
	for (const auto &[peerId, mode] : settings._peerModes) {
		peerModes[std::to_string(peerId)] = mode;
	}
	auto peerPrompts = Json::object();
	for (const auto &[peerId, value] : settings._peerPrompts) {
		peerPrompts[std::to_string(peerId)] = value;
	}
	auto peerSettings = Json::object();
	for (const auto &[peerId, value] : settings._peerSettings) {
		peerSettings[std::to_string(peerId)] = PeerSettingsJson(value);
	}
	auto initiatives = Json::object();
	for (const auto &[peerId, value] : settings._initiatives) {
		initiatives[std::to_string(peerId)] = {
			{ "enabled", value.enabled },
			{ "intervalHours", value.intervalHours },
			{ "dailyLimit", value.dailyLimit },
			{ "quietStartHour", value.quietStartHour },
			{ "quietEndHour", value.quietEndHour },
			{ "topics", value.topics },
			{ "lastSentAt", value.lastSentAt },
			{ "sentDay", value.sentDay },
			{ "sentToday", value.sentToday },
		};
	}
	auto summaries = Json::object();
	for (const auto &[peerId, value] : settings._lastSummaries) {
		summaries[std::to_string(peerId)] = value;
	}
	auto scheduledTasks = Json::object();
	for (const auto &[id, value] : settings._scheduledTasks) {
		scheduledTasks[id.toStdString()] = ScheduledTaskJson(value);
	}
	json = Json{
		{ "enabled", settings._enabled },
		{ "learnFromHistory", settings._learnFromHistory },
		{ "includeMedia", settings._includeMedia },
		{ "protectSensitiveTopics", settings._protectSensitiveTopics },
		{ "replyDelaySeconds", settings._replyDelaySeconds },
		{ "humanizeDelays", settings._humanizeDelays },
		{ "burstDelayMinSeconds", settings._burstDelayMinSeconds },
		{ "burstDelayMaxSeconds", settings._burstDelayMaxSeconds },
		{ "batchMaxMessages", settings._batchMaxMessages },
		{ "batchMaxWaitSeconds", settings._batchMaxWaitSeconds },
		{ "incomingIdleSeconds", settings._incomingIdleSeconds },
		{ "ownerTypingIdleSeconds", settings._ownerTypingIdleSeconds },
		{ "followupDelaySeconds", settings._followupDelaySeconds },
		{ "typingCharsPerSecond", settings._typingCharsPerSecond },
		{ "interMessageMinMs", settings._interMessageMinMs },
		{ "interMessageMaxMs", settings._interMessageMaxMs },
		{ "historyMessages", settings._historyMessages },
		{ "providerMode", settings._providerMode },
		{ "smartMemory", settings._smartMemory },
		{ "keepLocalLoaded", settings._keepLocalLoaded },
		{ "localThinking", settings._localThinking },
		{ "localEndpoint", settings._localEndpoint },
		{ "localModel", settings._localModel },
		{ "bridgeEndpoint", settings._bridgeEndpoint },
		{ "bridgeApiToken", settings._bridgeApiToken },
		{ "bridgeProjectId", settings._bridgeProjectId },
		{ "bridgeProfileName", settings._bridgeProfileName },
		{ "localTimeoutSeconds", settings._localTimeoutSeconds },
		{ "replyMaxTokens", settings._replyMaxTokens },
		{ "backgroundMaxTokens", settings._backgroundMaxTokens },
		{ "endpoint", settings._endpoint },
		{ "apiKey", settings._apiKey },
		{ "apiKeys", settings._apiKeys },
		{ "model", settings._model },
		{ "instructions", settings._instructions },
		{ "summaryPeerId", settings._summaryPeerId },
		{ "summaryEveryHours", settings._summaryEveryHours },
		{ "importantTopics", settings._importantTopics },
		{ "lastSummaries", summaries },
		{ "lastStatus", settings._lastStatus },
		{ "peerModes", peerModes },
		{ "peerPrompts", peerPrompts },
		{ "peerSettings", peerSettings },
		{ "initiatives", initiatives },
		{ "scheduledTasks", scheduledTasks },
	};
}

void from_json(const nlohmann::json &json, Settings &settings) {
	const auto defaults = Settings();
	settings._enabled = json.value("enabled", defaults._enabled);
	settings._learnFromHistory = json.value(
		"learnFromHistory",
		defaults._learnFromHistory);
	settings._includeMedia = json.value(
		"includeMedia",
		defaults._includeMedia);
	settings._protectSensitiveTopics = json.value(
		"protectSensitiveTopics",
		defaults._protectSensitiveTopics);
	settings._replyDelaySeconds = std::clamp(
		json.value("replyDelaySeconds", defaults._replyDelaySeconds),
		1,
		60);
	settings._humanizeDelays = json.value(
		"humanizeDelays",
		defaults._humanizeDelays);
	settings._burstDelayMinSeconds = std::clamp(
		json.value(
			"burstDelayMinSeconds",
			defaults._burstDelayMinSeconds),
		1,
		120);
	settings._burstDelayMaxSeconds = std::clamp(
		json.value(
			"burstDelayMaxSeconds",
			defaults._burstDelayMaxSeconds),
		settings._burstDelayMinSeconds,
		180);
	settings._batchMaxMessages = std::clamp(
		json.value("batchMaxMessages", defaults._batchMaxMessages),
		1,
		20);
	settings._batchMaxWaitSeconds = std::clamp(
		json.value("batchMaxWaitSeconds", defaults._batchMaxWaitSeconds),
		5,
		300);
	settings._incomingIdleSeconds = std::clamp(
		json.value("incomingIdleSeconds", defaults._incomingIdleSeconds),
		0,
		120);
	settings._ownerTypingIdleSeconds = std::clamp(
		json.value(
			"ownerTypingIdleSeconds",
			defaults._ownerTypingIdleSeconds),
		0,
		300);
	settings._followupDelaySeconds = std::clamp(
		json.value("followupDelaySeconds", defaults._followupDelaySeconds),
		1,
		60);
	settings._typingCharsPerSecond = std::clamp(
		json.value(
			"typingCharsPerSecond",
			defaults._typingCharsPerSecond),
		3,
		50);
	settings._interMessageMinMs = std::clamp(
		json.value(
			"interMessageMinMs",
			defaults._interMessageMinMs),
		100,
		10000);
	settings._interMessageMaxMs = std::clamp(
		json.value(
			"interMessageMaxMs",
			defaults._interMessageMaxMs),
		settings._interMessageMinMs,
		15000);
	settings._historyMessages = std::clamp(
		json.value("historyMessages", defaults._historyMessages),
		5,
		400);
	settings._providerMode = json.value(
		"providerMode",
		defaults._providerMode);
	settings._smartMemory = json.value("smartMemory", defaults._smartMemory);
	settings._keepLocalLoaded = json.value(
		"keepLocalLoaded",
		defaults._keepLocalLoaded);
	settings._localThinking = json.value(
		"localThinking",
		defaults._localThinking);
	settings._localEndpoint = json.value(
		"localEndpoint",
		defaults._localEndpoint);
	settings._localModel = json.value("localModel", defaults._localModel);
	settings._bridgeEndpoint = json.value(
		"bridgeEndpoint",
		defaults._bridgeEndpoint).trimmed();
	settings._bridgeApiToken = json.value(
		"bridgeApiToken",
		defaults._bridgeApiToken).trimmed();
	settings._bridgeProjectId = json.value(
		"bridgeProjectId",
		defaults._bridgeProjectId).trimmed();
	if (settings._bridgeProjectId.isEmpty()) {
		settings._bridgeProjectId = defaults._bridgeProjectId;
	}
	settings._bridgeProfileName = json.value(
		"bridgeProfileName",
		defaults._bridgeProfileName).trimmed();
	settings._localTimeoutSeconds = std::clamp(
		json.value("localTimeoutSeconds", defaults._localTimeoutSeconds),
		30,
		1800);
	if (settings._localTimeoutSeconds <= 45) {
		settings._localTimeoutSeconds = 180;
	}
	settings._replyMaxTokens = std::clamp(
		json.value("replyMaxTokens", defaults._replyMaxTokens),
		128,
		4096);
	settings._backgroundMaxTokens = std::clamp(
		json.value("backgroundMaxTokens", defaults._backgroundMaxTokens),
		256,
		8192);
	settings._endpoint = json.value("endpoint", defaults._endpoint);
	settings._apiKey = json.value("apiKey", defaults._apiKey);
	settings._apiKeys = json.value(
		"apiKeys",
		std::vector<QString>());
	if (settings._apiKeys.empty() && !settings._apiKey.isEmpty()) {
		settings._apiKeys.push_back(settings._apiKey);
	}
	settings._model = NormalizeGeminiModel(
		json.value("model", defaults._model));
	settings._instructions = json.value("instructions", defaults._instructions);
	settings._summaryPeerId = json.value(
		"summaryPeerId",
		defaults._summaryPeerId);
	settings._summaryEveryHours = std::clamp(
		json.value("summaryEveryHours", defaults._summaryEveryHours),
		1,
		168);
	settings._importantTopics = json.value(
		"importantTopics",
		defaults._importantTopics);
	settings._lastSummaries.clear();
	if (json.contains("lastSummaries") && json["lastSummaries"].is_object()) {
		for (const auto &[key, value] : json["lastSummaries"].items()) {
			settings._lastSummaries.emplace(
				std::stoull(key),
				value.get<TimeId>());
		}
	}
	settings._lastStatus = json.value("lastStatus", defaults._lastStatus);
	settings._peerModes.clear();
	if (json.contains("peerModes") && json["peerModes"].is_object()) {
		for (const auto &[key, value] : json["peerModes"].items()) {
			const auto mode = value.get<Mode>();
			if (mode != Mode::Off) {
				settings._peerModes.emplace(std::stoull(key), mode);
			}
		}
	}
	settings._peerPrompts.clear();
	if (json.contains("peerPrompts") && json["peerPrompts"].is_object()) {
		for (const auto &[key, value] : json["peerPrompts"].items()) {
			const auto prompt = value.get<QString>().trimmed();
			if (!prompt.isEmpty()) {
				settings._peerPrompts.emplace(std::stoull(key), prompt);
			}
		}
	}
	settings._peerSettings.clear();
	if (json.contains("peerSettings") && json["peerSettings"].is_object()) {
		for (const auto &[key, value] : json["peerSettings"].items()) {
			auto defaults = settings.peerSettings(
				PeerId(PeerIdHelper(std::stoull(key))));
			auto peerSettings = PeerSettingsFromJson(value, defaults);
			if (peerSettings.enabled) {
				settings._peerSettings.emplace(
					std::stoull(key),
					std::move(peerSettings));
			}
		}
	}
	settings._initiatives.clear();
	if (json.contains("initiatives") && json["initiatives"].is_object()) {
		for (const auto &[key, value] : json["initiatives"].items()) {
			auto initiative = Initiative();
			initiative.enabled = value.value("enabled", false);
			initiative.intervalHours = std::clamp(
				value.value("intervalHours", 24),
				1,
				720);
			initiative.dailyLimit = std::clamp(
				value.value("dailyLimit", 1),
				1,
				20);
			initiative.quietStartHour = std::clamp(
				value.value("quietStartHour", 1),
				0,
				23);
			initiative.quietEndHour = std::clamp(
				value.value("quietEndHour", 9),
				0,
				23);
			initiative.topics = value.value("topics", QString());
			initiative.lastSentAt = value.value("lastSentAt", TimeId(0));
			initiative.sentDay = value.value("sentDay", 0);
			initiative.sentToday = value.value("sentToday", 0);
			settings._initiatives.emplace(std::stoull(key), initiative);
		}
	}
	settings._scheduledTasks.clear();
	if (json.contains("scheduledTasks") && json["scheduledTasks"].is_object()) {
		for (const auto &[key, value] : json["scheduledTasks"].items()) {
			auto task = ScheduledTaskFromJson(
				QString::fromStdString(key),
				value);
			if (!task.id.isEmpty()
				&& task.enabled
				&& task.targetPeerId
				&& task.nextRunAt) {
				settings._scheduledTasks.emplace(task.id, std::move(task));
			}
		}
	}
}

} // namespace Ayu::AiReply
