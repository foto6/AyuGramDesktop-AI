// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "data/data_peer_id.h"

#include <map>
#include <set>
#include <vector>

class History;
class HistoryItem;

namespace Ayu::AiReply {

class Memory {
public:
	struct TranscriptMessage {
		TimeId date = 0;
		bool outgoing = false;
		QString senderName;
		QString senderId;
		QString text;
	};

	[[nodiscard]] static Memory &Instance();

	void observe(not_null<HistoryItem*> item);
	void observeHistory(not_null<History*> history);
	[[nodiscard]] QStringList relevant(
		PeerId peerId,
		const QString &query,
		int limit) const;
	[[nodiscard]] std::vector<TranscriptMessage> transcript(
		PeerId peerId,
		int limit) const;
	[[nodiscard]] QString summary(PeerId peerId) const;
	void setSummary(PeerId peerId, QString value);
	[[nodiscard]] bool fullyIndexed(PeerId peerId) const;
	void markFullyIndexed(PeerId peerId);
	void save();

private:
	struct Message {
		int64 id = 0;
		TimeId date = 0;
		bool outgoing = false;
		QString senderName;
		QString senderId;
		QString text;
	};

	Memory();
	~Memory();
	void load();

	std::map<uint64, std::vector<Message>> _messages;
	std::map<uint64, QString> _summaries;
	std::set<uint64> _fullyIndexed;
	int _dirty = 0;
	bool _batch = false;
};

} // namespace Ayu::AiReply
