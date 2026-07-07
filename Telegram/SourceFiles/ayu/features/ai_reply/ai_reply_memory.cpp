// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/ai_reply/ai_reply_memory.h"

#include "ayu/libs/json.hpp"
#include "ayu/libs/json_ext.hpp"
#include "core/application.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/view/history_view_element.h"

#include <QtCore/QRegularExpression>

#include <algorithm>
#include <fstream>
#include <set>

namespace Ayu::AiReply {
namespace {

using Json = nlohmann::json;

constexpr auto kMessagesPerPeer = 20'000;

[[nodiscard]] std::string MemoryPath() {
	return (cWorkingDir() + u"tdata/ayu_ai_memory.json"_q).toStdString();
}

[[nodiscard]] QStringList Words(const QString &text) {
	auto result = QStringList();
	static const auto separator = QRegularExpression(u"[^\\p{L}\\p{N}_]+"_q);
	for (auto word : text.toLower().split(
			separator,
			Qt::SkipEmptyParts)) {
		if (word.size() >= 3 && !result.contains(word)) {
			result.push_back(std::move(word));
		}
	}
	return result;
}

[[nodiscard]] QString SenderName(not_null<HistoryItem*> item) {
	if (item->out()) {
		return u"Владелец аккаунта"_q;
	}
	auto result = item->author()->name().trimmed();
	if (result.isEmpty()) {
		result = item->history()->peer->name().trimmed();
	}
	return result.isEmpty() ? u"Собеседник"_q : result;
}

[[nodiscard]] QString SenderLabel(bool outgoing, const QString &senderName) {
	const auto role = outgoing ? u"Владелец"_q : u"Собеседник"_q;
	const auto name = senderName.trimmed();
	return role + (name.isEmpty() ? QString() : u" ("_q + name + u")"_q);
}

} // namespace

Memory &Memory::Instance() {
	static auto instance = Memory();
	return instance;
}

Memory::Memory() {
	load();
}

Memory::~Memory() {
	save();
}

void Memory::observe(not_null<HistoryItem*> item) {
	if (!item->isRegular() || item->isDeleted()) {
		return;
	}
	const auto text = item->originalText().text.trimmed();
	if (text.isEmpty()) {
		return;
	}
	auto &messages = _messages[item->history()->peer->id.value];
	const auto i = ranges::find(messages, item->id.bare, &Message::id);
	const auto message = Message{
		.id = item->id.bare,
		.date = item->date(),
		.outgoing = item->out(),
		.senderName = SenderName(item),
		.senderId = QString::number(item->author()->id.value),
		.text = text,
	};
	if (i == end(messages)) {
		messages.push_back(message);
	} else if (i->text != text
		|| i->date != message.date
		|| i->senderName != message.senderName
		|| i->senderId != message.senderId) {
		*i = message;
	} else {
		return;
	}
	if (messages.size() > kMessagesPerPeer) {
		messages.erase(
			begin(messages),
			begin(messages) + (messages.size() - kMessagesPerPeer));
	}
	if (++_dirty >= 25 && !_batch) {
		save();
	}
}

void Memory::observeHistory(not_null<History*> history) {
	_batch = true;
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			observe(view->data());
		}
	}
	_batch = false;
	save();
}

QStringList Memory::relevant(
		PeerId peerId,
		const QString &query,
		int limit) const {
	const auto i = _messages.find(peerId.value);
	if (i == end(_messages) || limit <= 0) {
		return {};
	}
	const auto words = Words(query);
	if (words.isEmpty()) {
		return {};
	}
	struct Scored {
		int score = 0;
		TimeId date = 0;
		const Message *message = nullptr;
	};
	auto scored = std::vector<Scored>();
	scored.reserve(i->second.size());
	for (const auto &message : i->second) {
		const auto lower = message.text.toLower();
		auto score = 0;
		for (const auto &word : words) {
			if (lower.contains(word)) {
				score += 1 + std::min(word.size(), 12);
			}
		}
		if (score > 0) {
			scored.push_back({
				.score = score,
				.date = message.date,
				.message = &message,
			});
		}
	}
	ranges::sort(scored, [](const Scored &a, const Scored &b) {
		return (a.score != b.score) ? (a.score > b.score) : (a.date > b.date);
	});
	auto result = QStringList();
	for (const auto &entry : scored) {
		if (result.size() >= limit) {
			break;
		}
		const auto text = SenderLabel(
			entry.message->outgoing,
			entry.message->senderName)
			+ u": "_q
			+ entry.message->text.left(700);
		if (!result.contains(text)) {
			result.push_back(text);
		}
	}
	return result;
}

std::vector<Memory::TranscriptMessage> Memory::transcript(
		PeerId peerId,
		int limit) const {
	const auto i = _messages.find(peerId.value);
	if (i == end(_messages) || limit <= 0) {
		return {};
	}
	const auto &messages = i->second;
	const auto count = std::min(limit, int(messages.size()));
	auto result = std::vector<TranscriptMessage>();
	result.reserve(count);
	const auto first = messages.size() - size_t(count);
	for (auto index = first; index != messages.size(); ++index) {
		const auto &message = messages[index];
		if (message.text.trimmed().isEmpty()) {
			continue;
		}
		result.push_back({
			.date = message.date,
			.outgoing = message.outgoing,
			.senderName = message.senderName,
			.senderId = message.senderId,
			.text = message.text.left(700),
		});
	}
	return result;
}

QString Memory::summary(PeerId peerId) const {
	const auto i = _summaries.find(peerId.value);
	return (i == end(_summaries)) ? QString() : i->second;
}

void Memory::setSummary(PeerId peerId, QString value) {
	value = value.trimmed();
	if (_summaries[peerId.value] == value) {
		return;
	}
	_summaries[peerId.value] = std::move(value);
	++_dirty;
	save();
}

bool Memory::fullyIndexed(PeerId peerId) const {
	return _fullyIndexed.contains(peerId.value);
}

void Memory::markFullyIndexed(PeerId peerId) {
	if (_fullyIndexed.insert(peerId.value).second) {
		++_dirty;
		save();
	}
}

void Memory::load() {
	auto file = std::ifstream(MemoryPath());
	if (!file.good()) {
		return;
	}
	try {
		auto json = Json();
		file >> json;
		if (json.contains("summaries") && json["summaries"].is_object()) {
			for (const auto &[key, value] : json["summaries"].items()) {
				_summaries.emplace(std::stoull(key), value.get<QString>());
			}
		}
		if (json.contains("messages") && json["messages"].is_object()) {
			for (const auto &[key, list] : json["messages"].items()) {
				auto &messages = _messages[std::stoull(key)];
				for (const auto &value : list) {
					messages.push_back({
						.id = value.value("id", int64(0)),
						.date = value.value("date", TimeId(0)),
						.outgoing = value.value("outgoing", false),
						.senderName = value.value("senderName", QString()),
						.senderId = value.value("senderId", QString()),
						.text = value.value("text", QString()),
					});
				}
			}
		}
		if (json.contains("fullyIndexed") && json["fullyIndexed"].is_array()) {
			for (const auto &value : json["fullyIndexed"]) {
				_fullyIndexed.insert(value.get<uint64>());
			}
		}
	} catch (...) {
		LOG(("AiReply: failed to read memory."));
	}
	_dirty = 0;
}

void Memory::save() {
	if (!_dirty) {
		return;
	}
	auto messages = Json::object();
	for (const auto &[peerId, list] : _messages) {
		auto values = Json::array();
		for (const auto &message : list) {
			values.push_back({
				{ "id", message.id },
				{ "date", message.date },
				{ "outgoing", message.outgoing },
				{ "senderName", message.senderName },
				{ "senderId", message.senderId },
				{ "text", message.text },
			});
		}
		messages[std::to_string(peerId)] = std::move(values);
	}
	auto summaries = Json::object();
	for (const auto &[peerId, value] : _summaries) {
		summaries[std::to_string(peerId)] = value;
	}
	auto indexed = Json::array();
	for (const auto peerId : _fullyIndexed) {
		indexed.push_back(peerId);
	}
	auto file = std::ofstream(MemoryPath());
	file << Json{
		{ "messages", messages },
		{ "summaries", summaries },
		{ "fullyIndexed", indexed },
	}.dump();
	_dirty = 0;
}

} // namespace Ayu::AiReply
