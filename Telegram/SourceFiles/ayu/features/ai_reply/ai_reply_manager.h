// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "base/weak_ptr.h"
#include "base/timer.h"
#include "data/data_msg_id.h"

#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class HistoryItem;
class QNetworkAccessManager;
class QNetworkReply;

namespace Main {
class Session;
} // namespace Main

namespace Ayu::AiReply {

struct TaskAttachment;

class Manager final : public base::has_weak_ptr {
public:
	explicit Manager(not_null<Main::Session*> session);
	~Manager();

private:
	void handleNewItem(not_null<HistoryItem*> item, bool allowOld = false);
	void schedulePending(FullMsgId incomingId, bool followup);
	void requestPending(PeerId peerId, crl::time batchStartedAt);
	void promoteQueued(PeerId peerId);
	void requestReply(FullMsgId incomingId);
	void requestReplyAfterReplyLoaded(FullMsgId incomingId);
	void handleReply(
		FullMsgId incomingId,
		not_null<QNetworkReply*> reply,
		bool local,
		bool nativeGemini,
		uint64 generation);
	void handleBridgeCreated(
		FullMsgId incomingId,
		QString endpoint,
		not_null<QNetworkReply*> reply,
		uint64 generation);
	void pollBridgeReply(
		FullMsgId incomingId,
		QString endpoint,
		QString taskId,
		uint64 generation,
		int attempt = 0);
	void handleBridgePoll(
		FullMsgId incomingId,
		QString endpoint,
		QString taskId,
		not_null<QNetworkReply*> reply,
		uint64 generation,
		int attempt);
	void acknowledgeBridge(QString endpoint, QString taskId);
	void retryReply(FullMsgId incomingId, crl::time delay);
	void applyReply(
		FullMsgId incomingId,
		std::vector<QString> texts,
		bool forceDraft);
	void sendReplyPart(
		PeerId peerId,
		std::shared_ptr<std::vector<QString>> texts,
		int index,
		uint64 sequence);
	void clearPending(FullMsgId incomingId);
	void warmLocal();
	void backgroundTick();
	void sendImportantSummary(not_null<HistoryItem*> item);
	void requestDailySummary(PeerId peerId);
	void requestInitiative(PeerId peerId);
	void indexHistory(PeerId peerId, MsgId offsetId = MsgId(), int page = 0);
	void requestLocalBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done);
	void requestBridgeBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done);
	void requestAnyBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done);
	void enqueueLocalReply(PeerId peerId);
	void processLocalQueue();
	void sendToPeer(PeerId peerId, QString text);
	bool handleControlMessage(not_null<HistoryItem*> item);
	void sendControlHelp(PeerId controlPeerId);
	void processScheduledTasks();
	void executeScheduledTask(QString taskId);
	bool sendScheduledMedia(
		PeerId peerId,
		const std::vector<TaskAttachment> &attachments,
		QString caption);

	struct BackgroundTask {
		QString key;
		PeerId peerId;
		QString prompt;
		Fn<void(QString)> done;
	};

	const not_null<Main::Session*> _session;
	std::unique_ptr<QNetworkAccessManager> _network;
	base::Timer _backgroundTimer;
	std::map<uint64, FullMsgId> _pending;
	std::map<uint64, FullMsgId> _inFlight;
	std::map<uint64, FullMsgId> _queuedAfterCurrent;
	std::map<uint64, int> _batchMessageCounts;
	std::map<uint64, int> _queuedMessageCounts;
	std::map<uint64, crl::time> _batchStartedAt;
	std::map<uint64, crl::time> _queuedStartedAt;
	std::map<uint64, crl::time> _lastIncomingAt;
	std::map<uint64, crl::time> _queuedLastIncomingAt;
	std::map<uint64, int> _replyLoadAttempts;
	std::map<uint64, int> _requestAttempts;
	std::map<uint64, bool> _usingLocal;
	std::map<uint64, int> _keyIndexes;
	std::map<uint64, uint64> _generations;
	std::map<uint64, uint64> _sendSequences;
	std::map<uint64, int> _autoSentPending;
	std::optional<FullMsgId> _localReplyInFlight;
	std::deque<uint64> _localReplyQueue;
	std::set<uint64> _localReplyQueued;
	std::deque<BackgroundTask> _backgroundQueue;
	std::set<QString> _backgroundTaskKeys;
	std::optional<BackgroundTask> _activeBackgroundTask;
	QNetworkReply *_activeBackgroundReply = nullptr;
	bool _backgroundPreempted = false;
	std::set<uint64> _backgroundInFlight;
	std::set<uint64> _indexing;
	std::set<FullMsgId> _importantSent;

};

} // namespace Ayu::AiReply
