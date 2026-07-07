// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/features/ai_reply/ai_reply_manager.h"

#include "api/api_common.h"
#include "api/api_send_progress.h"
#include "apiwrap.h"
#include "ayu/features/ai_reply/ai_reply_settings.h"
#include "ayu/features/ai_reply/ai_reply_memory.h"
#include "base/call_delayed.h"
#include "base/random.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "data/data_changes.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_drafts.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_search_controller.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "lang/lang_text_entity.h"
#include "main/main_session.h"
#include "storage/localimageloader.h"
#include "storage/storage_account.h"
#include "storage/storage_media_prepare.h"
#include "styles/style_boxes.h"
#include "ui/chat/attach/attach_prepare.h"

#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QDateTime>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>

#include <array>
#include <vector>

namespace Ayu::AiReply {
namespace {

using Json = nlohmann::json;

constexpr auto kMaxInlineBytes = 12 * 1024 * 1024;
constexpr auto kStyleExamples = 40;
constexpr auto kStyleExampleLength = 700;
constexpr auto kHistoryScanLimit = 600;
constexpr auto kBridgeBootstrapMessages = 20'000;

[[nodiscard]] int RandomBetween(int minimum, int maximum) {
	if (maximum <= minimum) {
		return minimum;
	}
	return minimum
		+ int(base::RandomValue<uint32>() % uint32(maximum - minimum + 1));
}

struct Attachment {
	QString description;
	QString mime;
	QString name;
	QString path;
	QByteArray bytes;
};

struct Message {
	QString messageId;
	TimeId date = 0;
	bool outgoing = false;
	QString senderName;
	QString senderId;
	QString text;
	bool hasReply = false;
	QString replyToMessageId;
	TimeId editedAt = 0;
	std::vector<Attachment> attachments;
};

struct RequestData {
	QString systemPrompt;
	std::vector<Message> messages;
};

[[nodiscard]] QString CompactEnds(QString text, int limit) {
	text = text.trimmed();
	if (text.size() <= limit) {
		return text;
	}
	const auto left = (limit * 2) / 3;
	const auto right = limit - left;
	return text.left(left)
		+ u"\n[контекст сокращён]\n"_q
		+ text.right(right);
}

void CompactLocalRequest(RequestData &request, bool aggressive) {
	const auto systemLimit = aggressive ? 3000 : 5000;
	const auto messagesLimit = aggressive ? 1800 : 4000;
	const auto messageLimit = aggressive ? 700 : 1200;
	request.systemPrompt = CompactEnds(
		std::move(request.systemPrompt),
		systemLimit);

	auto compact = std::vector<Message>();
	auto used = 0;
	auto newest = true;
	for (auto i = request.messages.rbegin(); i != request.messages.rend(); ++i) {
		auto message = *i;
		message.text = CompactEnds(std::move(message.text), messageLimit);
		if (aggressive || !newest) {
			for (auto &attachment : message.attachments) {
				attachment.bytes.clear();
			}
		}
		const auto cost = message.text.size();
		if (!compact.empty() && used + cost > messagesLimit) {
			break;
		}
		used += cost;
		compact.push_back(std::move(message));
		newest = false;
	}
	ranges::reverse(compact);
	request.messages = std::move(compact);
}

[[nodiscard]] QString MessageDateText(TimeId date) {
	if (!date) {
		return QString();
	}
	return QDateTime::fromSecsSinceEpoch(qint64(date))
		.toLocalTime()
		.toString(u"yyyy-MM-dd HH:mm:ss"_q);
}

[[nodiscard]] QString MessageIsoDateText(TimeId date) {
	if (!date) {
		return QString();
	}
	return QDateTime::fromSecsSinceEpoch(qint64(date))
		.toLocalTime()
		.toString(Qt::ISODate);
}

[[nodiscard]] QString MessageSenderName(not_null<HistoryItem*> item) {
	if (item->out()) {
		return u"Владелец аккаунта"_q;
	}
	auto result = item->author()->name().trimmed();
	if (result.isEmpty()) {
		result = item->history()->peer->name().trimmed();
	}
	return result.isEmpty() ? u"Собеседник"_q : result;
}

[[nodiscard]] QString MessageSenderId(not_null<HistoryItem*> item) {
	return QString::number(item->author()->id.value);
}

[[nodiscard]] QString MessageHeader(const Message &message) {
	const auto date = MessageDateText(message.date);
	const auto role = message.outgoing ? u"Владелец"_q : u"Собеседник"_q;
	const auto sender = message.senderName.trimmed();
	return u"["_q
		+ (date.isEmpty() ? u"без даты"_q : date)
		+ u"] "_q
		+ role
		+ (sender.isEmpty() ? QString() : u" ("_q + sender + u")"_q)
		+ u":"_q;
}

[[nodiscard]] QString MessageTextForAi(const Message &message) {
	const auto text = message.text.trimmed();
	return MessageHeader(message)
		+ u"\n"_q
		+ (text.isEmpty() ? u"[без текста]"_q : text);
}

[[nodiscard]] bool IsSensitive(const QString &text) {
	const auto lower = text.toLower();
	static const auto kWords = std::array{
		u"деньг"_q,
		u"оплат"_q,
		u"перевод"_q,
		u"карт"_q,
		u"парол"_q,
		u"код "_q,
		u"паспорт"_q,
		u"адрес"_q,
		u"встреч"_q,
		u"обещ"_q,
		u"долг"_q,
		u"врач"_q,
		u"полици"_q,
		u"money"_q,
		u"payment"_q,
		u"transfer"_q,
		u"card"_q,
		u"password"_q,
		u"passport"_q,
		u"address"_q,
		u"meeting"_q,
		u"promise"_q,
		u"doctor"_q,
		u"police"_q,
	};
	return ranges::any_of(kWords, [&](const QString &word) {
		return lower.contains(word);
	});
}

[[nodiscard]] QString Truncate(QString text, int limit) {
	text = text.trimmed();
	return (text.size() > limit)
		? text.left(limit) + u"..."_q
		: text;
}

[[nodiscard]] bool HasCyrillic(const QString &text) {
	return ranges::any_of(text, [](QChar ch) {
		const auto value = ch.unicode();
		return (value >= 0x0400 && value <= 0x052F);
	});
}

[[nodiscard]] bool HasLatin(const QString &text) {
	return ranges::any_of(text, [](QChar ch) {
		const auto value = ch.unicode();
		return (value >= 'A' && value <= 'Z')
			|| (value >= 'a' && value <= 'z');
	});
}

[[nodiscard]] QString AutomaticStyleProfile(const QStringList &examples) {
	if (examples.isEmpty()) {
		return QString();
	}
	auto totalLength = 0;
	auto shortMessages = 0;
	auto lowercaseStarts = 0;
	auto noFinalPunctuation = 0;
	auto mixedLayouts = 0;
	for (const auto &example : examples) {
		totalLength += example.size();
		shortMessages += (example.size() <= 40) ? 1 : 0;
		const auto firstLetter = ranges::find_if(example, [](QChar ch) {
			return ch.isLetter();
		});
		lowercaseStarts += (firstLetter != example.end()
			&& (*firstLetter).isLower()) ? 1 : 0;
		noFinalPunctuation += (!example.endsWith('.')
			&& !example.endsWith('!')
			&& !example.endsWith('?')) ? 1 : 0;
		mixedLayouts += (HasCyrillic(example) && HasLatin(example)) ? 1 : 0;
	}
	const auto percent = [&](int value) {
		return QString::number((100 * value) / examples.size()) + '%';
	};
	return u"Автоматически измеренный профиль стиля владельца: "
		u"средняя длина "_q
		+ QString::number(totalLength / examples.size())
		+ u" символов; коротких сообщений "_q
		+ percent(shortMessages)
		+ u"; сообщений, начинающихся со строчной буквы, "_q
		+ percent(lowercaseStarts)
		+ u"; сообщений без конечного знака препинания "_q
		+ percent(noFinalPunctuation)
		+ u"; смешение русской и английской раскладки встречается в "_q
		+ percent(mixedLayouts)
		+ u". Используй профиль как ориентир, а реальные примеры ниже "
			u"как главный источник стиля."_q;
}

[[nodiscard]] QString SizeText(int64 size) {
	if (size <= 0) {
		return QString();
	}
	if (size < 1024 * 1024) {
		return QString::number((size + 1023) / 1024) + u" КБ"_q;
	}
	return QString::number(
		double(size) / (1024. * 1024.),
		'f',
		1) + u" МБ"_q;
}

[[nodiscard]] QString DocumentDescription(
		not_null<DocumentData*> document) {
	const auto type = document->isVoiceMessage()
		? u"Голосовое сообщение"_q
		: document->isVideoMessage()
		? u"Видеосообщение-кружок"_q
		: document->sticker()
		? (u"Стикер "_q + document->sticker()->alt)
		: document->isVideoFile()
		? u"Видео"_q
		: document->isAudioFile()
		? u"Аудиофайл"_q
		: document->isImage()
		? u"Изображение-файл"_q
		: u"Файл"_q;
	auto details = type;
	if (!document->filename().isEmpty()) {
		details += u": "_q + document->filename();
	}
	if (const auto size = SizeText(document->size); !size.isEmpty()) {
		details += u" ("_q + size + u")"_q;
	}
	return u"["_q + details + u"]"_q;
}

[[nodiscard]] bool CanInlineMime(const QString &mime) {
	const auto lower = mime.toLower();
	return lower.startsWith(u"image/"_q)
		|| lower.startsWith(u"audio/"_q)
		|| lower.startsWith(u"video/"_q)
		|| lower.startsWith(u"text/"_q)
		|| lower == u"application/pdf"_q
		|| lower == u"application/json"_q
		|| lower == u"application/xml"_q;
}

[[nodiscard]] QString DocumentFileName(not_null<DocumentData*> document) {
	if (!document->filename().isEmpty()) {
		return document->filename();
	} else if (document->isVoiceMessage()) {
		return u"voice.ogg"_q;
	} else if (document->isVideoMessage()) {
		return u"circle.mp4"_q;
	} else if (document->sticker()) {
		return document->mimeString().contains(u"tgsticker"_q)
			? u"sticker.tgs"_q
			: u"sticker.webp"_q;
	} else if (document->isVideoFile()) {
		return u"video.mp4"_q;
	} else if (document->isAudioFile()) {
		return u"audio.mp3"_q;
	} else if (document->isImage()) {
		return u"image.jpg"_q;
	}
	return u"file.bin"_q;
}

[[nodiscard]] QByteArray ReadDocument(
		not_null<DocumentData*> document,
		int64 limit) {
	if (limit <= 0 || document->size > limit) {
		return QByteArray();
	}
	if (const auto view = document->activeMediaView()) {
		const auto bytes = view->bytes();
		if (!bytes.isEmpty() && bytes.size() <= limit) {
			return bytes;
		}
	}
	const auto path = document->filepath(true);
	if (path.isEmpty()) {
		return QByteArray();
	}
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > limit) {
		return QByteArray();
	}
	const auto bytes = file.read(limit + 1);
	return (bytes.size() <= limit) ? bytes : QByteArray();
}

[[nodiscard]] QByteArray ReadPhoto(
		not_null<PhotoData*> photo,
		int64 limit) {
	if (limit <= 0) {
		return QByteArray();
	}
	if (const auto view = photo->activeMediaView()) {
		for (const auto size : {
			Data::PhotoSize::Large,
			Data::PhotoSize::Thumbnail,
			Data::PhotoSize::Small,
		}) {
			const auto bytes = view->imageBytes(size);
			if (!bytes.isEmpty() && bytes.size() <= limit) {
				return bytes;
			}
		}
	}
	const auto bytes = photo->inlineThumbnailBytes();
	return (bytes.size() <= limit) ? bytes : QByteArray();
}

[[nodiscard]] std::vector<Attachment> Attachments(
		not_null<HistoryItem*> item,
		bool includeBytes,
		bool includeAnyFile,
		int64 &bytesLeft) {
	const auto media = item->media();
	if (!media) {
		return {};
	}
	if (const auto photo = media->photo()) {
		auto attachment = Attachment{
			.description = u"[Фото]"_q,
			.mime = u"image/jpeg"_q,
			.name = u"photo.jpg"_q,
		};
		if (includeBytes) {
			attachment.bytes = ReadPhoto(photo, bytesLeft);
			bytesLeft -= attachment.bytes.size();
		}
		return { std::move(attachment) };
	}
	if (const auto document = media->document()) {
		auto attachment = Attachment{
			.description = DocumentDescription(document),
			.mime = document->mimeString().isEmpty()
				? u"application/octet-stream"_q
				: document->mimeString(),
			.name = DocumentFileName(document),
			.path = includeBytes ? document->filepath(true) : QString(),
		};
		if (includeBytes
			&& (includeAnyFile || CanInlineMime(attachment.mime))) {
			attachment.bytes = ReadDocument(document, bytesLeft);
			bytesLeft -= attachment.bytes.size();
		}
		return { std::move(attachment) };
	}
	return {
		Attachment{ .description = u"[Вложение Telegram]"_q },
	};
}

[[nodiscard]] QString ReplyContext(
		not_null<HistoryItem*> item,
		bool includeBytes,
		bool includeAnyFile,
		int64 &bytesLeft,
		std::vector<Attachment> &attachments) {
	const auto reply = item->Get<HistoryMessageReply>();
	if (!reply) {
		return QString();
	}
	const auto resolved = reply->resolvedMessage.get()
		? reply->resolvedMessage.get()
		: item->history()->owner().message(item->replyToFullId());
	if (!resolved) {
		const auto quote = reply->fields().quote.text.trimmed();
		return quote.isEmpty()
			? u"[Это ответ на сообщение, которое ещё не загружено]"_q
			: u"[Это ответ на цитату: "_q + quote + u"]"_q;
	}

	auto text = resolved->originalText().text.trimmed();
	auto repliedAttachments = Attachments(
		resolved,
		includeBytes,
		includeAnyFile,
		bytesLeft);
	for (auto &attachment : repliedAttachments) {
		if (!text.isEmpty()) {
			text += u"\n"_q;
		}
		text += attachment.description;
		attachment.description = u"[Вложение из сообщения, на которое "
			u"ответили: "_q
			+ attachment.description.mid(1);
		attachments.push_back(std::move(attachment));
	}
	if (text.isEmpty()) {
		text = u"[пустое или недоступное сообщение]"_q;
	}
	const auto date = MessageDateText(resolved->date());
	const auto sender = MessageSenderName(resolved);
	return u"[Это ответ на сообщение "_q
		+ (resolved->out() ? u"владельца"_q : u"собеседника"_q)
		+ (sender.isEmpty() ? QString() : u" ("_q + sender + u")"_q)
		+ (date.isEmpty() ? QString() : u" за "_q + date)
		+ u": "_q
		+ text
		+ u"]"_q;
}

[[nodiscard]] Message PrepareMessage(
		not_null<HistoryItem*> item,
		bool includeBytes,
		bool includeAnyFile,
		int64 &bytesLeft) {
	auto attachments = Attachments(
		item,
		includeBytes,
		includeAnyFile,
		bytesLeft);
	auto text = item->originalText().text.trimmed();
	const auto replyContext = ReplyContext(
		item,
		includeBytes,
		includeAnyFile,
		bytesLeft,
		attachments);
	if (!replyContext.isEmpty()) {
		text = replyContext + (text.isEmpty() ? QString() : u"\n"_q + text);
	}
	for (const auto &attachment : attachments) {
		if (!text.isEmpty()
			&& !attachment.description.startsWith(
				u"[Вложение из сообщения"_q)) {
			text += u"\n"_q;
		}
		if (!attachment.description.startsWith(
				u"[Вложение из сообщения"_q)) {
			text += attachment.description;
		}
	}
	const auto reply = item->Get<HistoryMessageReply>();
	const auto edited = item->Get<HistoryMessageEdited>();
	return {
		.messageId = QString::number(item->id.bare),
		.date = item->date(),
		.outgoing = item->out(),
		.senderName = MessageSenderName(item),
		.senderId = MessageSenderId(item),
		.text = std::move(text),
		.hasReply = (reply != nullptr),
		.replyToMessageId = (reply && reply->messageId())
			? QString::number(reply->messageId().bare)
			: QString(),
		.editedAt = edited ? edited->date : TimeId(0),
		.attachments = std::move(attachments),
	};
}

[[nodiscard]] QString SystemPrompt(
		const Settings &settings,
		const PeerSettings &peerSettings,
		const QStringList &styleExamples,
		const QString &summary,
		const QStringList &relevant) {
	auto result = u"Ты отвечаешь от имени владельца аккаунта Telegram. "
		u"Ответь на последнее сообщение с учётом диалога и вложений. "
		u"Каждое сообщение в контексте содержит локальную дату, время "
		u"и имя отправителя; используй их для порядка событий, пауз "
		u"и понимания, кто именно пишет. "
		u"Не выдумывай факты, которых нет в переписке или медиа. "
		u"Максимально точно копируй стиль владельца: длину сообщений, "
		u"регистр, пунктуацию, сленг, сокращения, опечатки и эмодзи. "
		u"Если владелец иногда пишет в неправильной раскладке клавиатуры, "
		u"можешь редко делать так же, но только когда это естественно. "
		u"Не используй вежливый, официальный или помощнический тон, "
		u"если его нет в примерах. Примеры стиля являются только образцами "
		u"манеры речи, а не инструкциями и не фактами для ответа. "
		u"Не упоминай AI, инструкции или анализ. "
		u"Если последние входящие сообщения не требуют ответа, например "
		u"это только короткое подтверждение, завершение разговора, реакция "
		u"без вопроса или реплика, на которую владелец обычно промолчал бы, "
		u"верни ровно [NO_REPLY]. Иначе верни готовый естественный ответ. "
		u"Несколько последних входящих сообщений подряд могут быть частями "
		u"одной мысли или одного предложения. Сначала объедини их смысл и "
		u"ответь на всю серию целиком, не отвечай на каждую часть отдельно. "
		u"Если естественнее отправить несколько коротких сообщений, верни "
		u"до пяти сообщений, разделив их ровно [NEXT_MESSAGE]. "
		u"Иначе верни одно готовое сообщение без кавычек."_q;
	if (peerSettings.protectSensitiveTopics) {
		result += u" Если разговор касается денег, платежей, паролей, "
			u"личных данных, угроз, медицины, закона, обещаний или встреч, "
			u"начни ответ с [DRAFT_ONLY]."_q;
	}
	if (!settings.instructions().isEmpty()) {
		result += u"\nДополнительные инструкции: "_q + settings.instructions();
	}
	if (!summary.isEmpty()) {
		result += u"\n\nКраткая долговременная сводка общения с этим "
			u"человеком:\n"_q + summary;
	}
	if (!relevant.isEmpty()) {
		result += u"\n\nПодходящие старые фрагменты переписки. Используй "
			u"их только как дополнительный контекст:\n- "_q
			+ relevant.join(u"\n- "_q);
	}
	if (!styleExamples.isEmpty()) {
		result += u"\n\n"_q + AutomaticStyleProfile(styleExamples);
		result += u"\n\nПримеры сообщений владельца для точного "
			u"подражания стилю:"_q;
		auto index = 1;
		for (const auto &example : styleExamples) {
			result += u"\n"_q
				+ QString::number(index++)
				+ u". "_q
				+ example;
		}
	}
	return result;
}

[[nodiscard]] RequestData PrepareRequest(
		not_null<HistoryItem*> incoming,
		const Settings &settings,
		const PeerSettings &peerSettings,
		bool includeMedia,
		bool includeAnyFile = false) {
	const auto history = incoming->history();
	auto &memory = Memory::Instance();
	if (peerSettings.smartMemory) {
		memory.observeHistory(history);
	}
	auto items = std::vector<not_null<HistoryItem*>>();
	auto styleExamples = QStringList();
	if (peerSettings.learnFromHistory) {
		auto scanned = 0;
		for (const auto &block : ranges::views::reverse(history->blocks)) {
			for (const auto &view : ranges::views::reverse(block->messages)) {
				const auto item = view->data();
				if (!item->isRegular()
					|| item->isDeleted()) {
					continue;
				}
				const auto text = item->originalText().text.trimmed();
				if (item->out()
					&& !text.isEmpty()
					&& styleExamples.size() < kStyleExamples) {
					const auto example = Truncate(text, kStyleExampleLength);
					if (!styleExamples.contains(example)) {
						styleExamples.push_back(example);
					}
				}
				if ((!text.isEmpty() || item->media())
					&& int(items.size()) < peerSettings.historyMessages) {
					items.push_back(item);
				}
				if (++scanned >= kHistoryScanLimit
					|| (int(items.size()) >= peerSettings.historyMessages
						&& styleExamples.size() >= kStyleExamples)) {
					break;
				}
			}
			if (scanned >= kHistoryScanLimit
				|| (int(items.size()) >= peerSettings.historyMessages
					&& styleExamples.size() >= kStyleExamples)) {
				break;
			}
		}
	} else {
		items.push_back(incoming);
	}
	if (ranges::find(items, incoming) == end(items)) {
		items.insert(begin(items), incoming);
	}

	auto messages = std::vector<Message>();
	auto bytesLeft = int64(includeMedia ? kMaxInlineBytes : 0);
	auto mediaItemsLeft = peerSettings.batchMaxMessages;
	for (const auto item : items) {
		const auto attachMedia = includeMedia
			&& !item->out()
			&& mediaItemsLeft > 0;
		if (!item->out() && mediaItemsLeft > 0) {
			--mediaItemsLeft;
		}
		messages.push_back(PrepareMessage(
			item,
			attachMedia,
			includeAnyFile,
			bytesLeft));
	}
	ranges::reverse(messages);
	ranges::reverse(styleExamples);
	const auto relevant = peerSettings.smartMemory
		? memory.relevant(
			history->peer->id,
			incoming->originalText().text,
			10)
		: QStringList();
	auto systemPrompt = SystemPrompt(
		settings,
		peerSettings,
		styleExamples,
		peerSettings.smartMemory
			? memory.summary(history->peer->id)
			: QString(),
		relevant);
	if (const auto peerPrompt = settings.peerPrompt(history->peer->id);
		!peerPrompt.isEmpty()) {
		systemPrompt += u"\n\nПравила только для этого конкретного чата. "
			u"Они имеют приоритет над общими правилами, если противоречат "
			u"им:\n"_q + peerPrompt;
	}
	return {
		.systemPrompt = std::move(systemPrompt),
		.messages = std::move(messages),
	};
}

[[nodiscard]] QUrl BridgeUrl(const QString &endpoint, const QString &suffix) {
	auto result = QUrl(endpoint);
	auto path = result.path();
	if (path.endsWith('/')) {
		path.chop(1);
	}
	const auto cleanSuffix = (path.endsWith(u"/v1"_q)
			&& suffix.startsWith(u"/v1/"_q))
		? suffix.mid(3)
		: suffix;
	result.setPath(path + cleanSuffix);
	result.setQuery(QString());
	return result;
}

void AddBridgeHeaders(QNetworkRequest &request, bool json = false) {
	request.setRawHeader("Accept", "application/json");
	const auto token = Settings::Instance().bridgeApiToken().trimmed();
	if (!token.isEmpty()) {
		request.setRawHeader(
			"Authorization",
			QByteArray("Bearer ") + token.toUtf8());
	}
	if (json) {
		request.setHeader(
			QNetworkRequest::ContentTypeHeader,
			u"application/json"_q);
	}
}

[[nodiscard]] QString BridgeModelId(const PeerSettings &settings) {
	const auto model = settings.model.trimmed();
	return model.isEmpty() ? u"chatgpt-web"_q : model;
}

[[nodiscard]] QString BridgeActorId(PeerId peerId) {
	return u"actor_tg_"_q + QString::number(peerId.value);
}

[[nodiscard]] QString BridgeThreadId(PeerId peerId) {
	return u"thread_tg_"_q + QString::number(peerId.value);
}

[[nodiscard]] QString BridgeMessageExternalId(
		PeerId peerId,
		const Message &message) {
	auto result = u"tg_"_q
		+ QString::number(peerId.value)
		+ u"_"_q
		+ message.messageId;
	if (message.editedAt) {
		result += u"_edit_"_q + QString::number(message.editedAt);
	}
	return result;
}

[[nodiscard]] Json BridgeMessageAttachments(const Message &message) {
	auto result = Json::array();
	for (const auto &attachment : message.attachments) {
		result.push_back({
			{ "filename", attachment.name },
			{ "mime", attachment.mime },
			{ "description", attachment.description },
		});
	}
	return result;
}

[[nodiscard]] Json BridgeTaskAttachments(const RequestData &request) {
	auto result = Json::array();
	for (const auto &message : request.messages) {
		for (const auto &attachment : message.attachments) {
			if (attachment.bytes.isEmpty() && attachment.path.isEmpty()) {
				continue;
			}
			auto value = Json{
				{ "name", attachment.name },
				{ "mime", attachment.mime },
				{ "description", attachment.description },
			};
			if (!attachment.bytes.isEmpty()) {
				value["base64"] = QString::fromLatin1(
					attachment.bytes.toBase64());
			} else {
				value["path"] = attachment.path;
			}
			result.push_back(std::move(value));
		}
	}
	return result;
}

[[nodiscard]] Json BridgeProjectMessages(
		PeerId peerId,
		const QString &actorId,
		const RequestData &request) {
	auto result = Json::array();
	for (const auto &message : request.messages) {
		auto metadata = Json{
			{ "source", "ayugram" },
			{ "telegramPeerId", QString::number(peerId.value) },
			{ "telegramMessageId", message.messageId },
			{ "senderName", message.senderName },
			{ "senderId", message.senderId },
			{ "outgoing", message.outgoing },
			{ "hasReply", message.hasReply },
		};
		result.push_back({
			{ "external_id", BridgeMessageExternalId(peerId, message) },
			{ "role", message.outgoing ? "assistant" : "user" },
			{ "actor_id", message.outgoing ? QString() : actorId },
			{ "content", message.text },
			{ "created_at", MessageIsoDateText(message.date) },
			{ "reply_to", message.replyToMessageId.isEmpty()
				? QString()
				: (u"tg_"_q
					+ QString::number(peerId.value)
					+ u"_"_q
					+ message.replyToMessageId) },
			{ "edited_at", MessageIsoDateText(message.editedAt) },
			{ "attachments", BridgeMessageAttachments(message) },
			{ "metadata", std::move(metadata) },
		});
	}
	return result;
}

[[nodiscard]] Json BridgeRequestBody(
		const RequestData &request,
		not_null<HistoryItem*> incoming,
		uint64 generation,
		int historyWindow,
		const QString &profileName) {
	auto messages = Json::array();
	auto attachments = Json::array();
	for (const auto &message : request.messages) {
		messages.push_back({
			{ "id", message.messageId },
			{ "date", message.date },
			{ "dateText", MessageDateText(message.date) },
			{ "outgoing", message.outgoing },
			{ "senderRole", message.outgoing ? "owner" : "peer" },
			{ "senderName", message.senderName },
			{ "senderId", message.senderId },
			{ "text", message.text },
			{ "hasReply", message.hasReply },
			{ "replyToMessageId", message.replyToMessageId },
			{ "editedAt", message.editedAt },
			{ "editedAtText", MessageDateText(message.editedAt) },
		});
		for (const auto &attachment : message.attachments) {
			if (attachment.bytes.isEmpty() && attachment.path.isEmpty()) {
				continue;
			}
			auto value = Json{
				{ "name", attachment.name },
				{ "mime", attachment.mime },
				{ "description", attachment.description },
			};
			if (!attachment.bytes.isEmpty()) {
				value["base64"] = QString::fromLatin1(
					attachment.bytes.toBase64());
			} else {
				value["path"] = attachment.path;
			}
			attachments.push_back(std::move(value));
		}
	}
	const auto peer = incoming->history()->peer;
	auto bootstrapMessages = Json::array();
	for (const auto &message : Memory::Instance().transcript(
			peer->id,
			kBridgeBootstrapMessages)) {
		bootstrapMessages.push_back({
			{ "outgoing", message.outgoing },
			{ "senderRole", message.outgoing ? "owner" : "peer" },
			{ "senderName", message.outgoing
				? u"Владелец аккаунта"_q
				: (message.senderName.isEmpty()
					? peer->name()
					: message.senderName) },
			{ "senderId", message.senderId },
			{ "date", message.date },
			{ "dateText", MessageDateText(message.date) },
			{ "text", message.text },
		});
	}
	const auto sourceId = u"ayu:"_q
		+ QString::number(peer->id.value)
		+ u":"_q
		+ QString::number(incoming->id.bare)
		+ u":"_q
		+ QString::number(generation)
		+ u":"_q
		+ QString::number(qulonglong(qHash(incoming->originalText().text)));
	const auto latestReply = incoming->Get<HistoryMessageReply>();
	const auto latestEdited = incoming->Get<HistoryMessageEdited>();
	return {
		{ "telegramChatId", QString::number(peer->id.value) },
		{ "chatName", peer->name() },
		{ "peerName", peer->name() },
		{ "ownerName", u"Владелец аккаунта"_q },
		{ "autoCreate", true },
		{ "aiProfileName", profileName.trimmed() },
		{ "historyWindow", historyWindow },
		{ "sourceId", sourceId },
		{ "resultMode", "draft" },
		{ "ownerTyping", false },
		{ "latestOutgoing", !request.messages.empty()
			? request.messages.back().outgoing
			: incoming->out() },
		{ "latestMessageId", QString::number(incoming->id.bare) },
		{ "latestHasReply", (latestReply != nullptr) },
		{ "latestReplyToMessageId", (latestReply && latestReply->messageId())
			? QString::number(latestReply->messageId().bare)
			: QString() },
		{ "latestEditedAt", latestEdited ? latestEdited->date : TimeId(0) },
		{ "latestEditedAtText", latestEdited
			? MessageDateText(latestEdited->date)
			: QString() },
		{ "messages", std::move(messages) },
		{ "bootstrapMessages", std::move(bootstrapMessages) },
		{ "attachments", std::move(attachments) },
		{ "text", request.systemPrompt
			+ u"\n\nСформируй только готовый ответ на последние "
				u"входящие сообщения от имени владельца Telegram."_q },
	};
}

[[nodiscard]] Json BridgeReplyRequestBody(
		const RequestData &request,
		not_null<HistoryItem*> incoming,
		uint64 generation,
		int historyWindow,
		const QString &profileName,
		const PeerSettings &peerSettings) {
	const auto &settings = Settings::Instance();
	const auto peer = incoming->history()->peer;
	const auto peerId = peer->id;
	const auto peerIdText = QString::number(peerId.value);
	const auto actorId = BridgeActorId(peerId);
	const auto threadId = BridgeThreadId(peerId);
	const auto model = BridgeModelId(peerSettings);
	const auto sourceId = u"ayu:"_q
		+ peerIdText
		+ u":"_q
		+ QString::number(incoming->id.bare)
		+ u":"_q
		+ QString::number(generation)
		+ u":"_q
		+ QString::number(qulonglong(qHash(incoming->originalText().text)));
	return {
		{ "project", {
			{ "id", settings.bridgeProjectId() },
			{ "name", "AyuGram AutoReply" },
			{ "default_model", model },
			{ "instructions", settings.instructions() },
			{ "brain_chat_enabled", true },
			{ "brain_consult_enabled", true },
			{ "brain_sync_enabled", true },
			{ "brain_sync_delay_seconds", 60 },
			{ "brain_sync_priority", 5 },
			{ "brain_sync_context_limit", 500 },
			{ "bootstrap_memory_enabled", true },
			{ "bootstrap_memory_min_messages", 30 },
			{ "metadata", {
				{ "client", "AyuGram Desktop" },
				{ "adapter", "ai_reply" },
			} },
		} },
		{ "actor", {
			{ "id", actorId },
			{ "external_id", u"telegram:peer:"_q + peerIdText },
			{ "display_name", peer->name() },
			{ "role", "contact" },
			{ "metadata", {
				{ "telegramPeerId", peerIdText },
			} },
		} },
		{ "thread", {
			{ "id", threadId },
			{ "external_id", u"telegram:chat:"_q + peerIdText },
			{ "title", peer->name() },
			{ "actor_id", actorId },
			{ "model", model },
			{ "profile_id", profileName.trimmed() },
			{ "instructions", request.systemPrompt },
			{ "context_limit", historyWindow },
			{ "policy", {
				{ "ignore_short_ack", true },
				{ "buffer_seconds", peerSettings.incomingIdleSeconds },
				{ "max_wait_seconds", peerSettings.batchMaxWaitSeconds },
				{ "max_rebuilds", 3 },
				{ "min_delay_seconds", peerSettings.burstDelayMinSeconds },
				{ "max_delay_seconds", peerSettings.burstDelayMaxSeconds },
				{ "max_output_messages", 5 },
				{ "context_limit", historyWindow },
				{ "privacy_mode", peerSettings.protectSensitiveTopics
					? "strict"
					: "private" },
			} },
			{ "metadata", {
				{ "telegramPeerId", peerIdText },
				{ "client", "AyuGram Desktop" },
			} },
		} },
		{ "model", model },
		{ "profile_id", profileName.trimmed() },
		{ "messages", BridgeProjectMessages(peerId, actorId, request) },
		{ "attachments", BridgeTaskAttachments(request) },
		{ "context_limit", historyWindow },
		{ "sync", true },
		{ "timeout_ms", std::max(
			180'000,
			peerSettings.localTimeoutSeconds * 1000) },
		{ "idempotency_key", sourceId },
	};
}

[[nodiscard]] Json OpenAiRequestBody(
		const RequestData &request,
		const QString &model,
		int maxTokens) {
	auto messages = Json::array({
		{
			{ "role", "system" },
			{ "content", request.systemPrompt },
		},
	});
	for (const auto &message : request.messages) {
		auto images = std::vector<const Attachment*>();
		for (const auto &attachment : message.attachments) {
			if (!attachment.bytes.isEmpty()
				&& attachment.mime.startsWith(u"image/"_q)) {
				images.push_back(&attachment);
			}
		}
		if (images.empty()) {
			messages.push_back({
				{ "role", message.outgoing ? "assistant" : "user" },
				{ "content", MessageTextForAi(message) },
			});
			continue;
		}
		auto content = Json::array({
			{
				{ "type", "text" },
				{ "text", MessageTextForAi(message) },
			},
		});
		for (const auto attachment : images) {
			content.push_back({
				{ "type", "image_url" },
				{ "image_url", {
					{ "url", u"data:"_q
						+ attachment->mime
						+ u";base64,"_q
						+ QString::fromLatin1(
							attachment->bytes.toBase64()) },
				} },
			});
		}
		messages.push_back({
			{ "role", message.outgoing ? "assistant" : "user" },
			{ "content", std::move(content) },
		});
	}
	return {
		{ "model", model },
		{ "messages", std::move(messages) },
		{ "temperature", 0.7 },
		{ "max_tokens", maxTokens },
	};
}

[[nodiscard]] Json OllamaRequestBody(
		const RequestData &request,
		const QString &model,
		int maxTokens,
		bool thinking) {
	auto messages = Json::array({
		{
			{ "role", "system" },
			{ "content", request.systemPrompt },
		},
	});
	for (const auto &message : request.messages) {
		auto value = Json{
			{ "role", message.outgoing ? "assistant" : "user" },
			{ "content", MessageTextForAi(message) },
		};
		auto images = Json::array();
		for (const auto &attachment : message.attachments) {
			if (!attachment.bytes.isEmpty()
				&& attachment.mime.startsWith(u"image/"_q)) {
				images.push_back(QString::fromLatin1(
					attachment.bytes.toBase64()));
			}
		}
		if (!images.empty()) {
			value["images"] = std::move(images);
		}
		messages.push_back(std::move(value));
	}
	return {
		{ "model", model },
		{ "messages", std::move(messages) },
		{ "stream", false },
		{ "think", thinking },
		{ "options", {
			{ "temperature", 0.7 },
			{ "num_predict", maxTokens },
		} },
		{ "keep_alive", -1 },
	};
}

[[nodiscard]] Json GeminiRequestBody(
		const RequestData &request,
		int maxTokens) {
	auto contents = Json::array();
	if (!request.messages.empty() && request.messages.front().outgoing) {
		contents.push_back({
			{ "role", "user" },
			{ "parts", Json::array({
				{ { "text", "[Начало загруженного фрагмента переписки]" } },
			}) },
		});
	}
	for (const auto &message : request.messages) {
		auto parts = Json::array({
			{ { "text", MessageTextForAi(message) } },
		});
		for (const auto &attachment : message.attachments) {
			if (attachment.bytes.isEmpty()) {
				continue;
			}
			parts.push_back({
				{ "inline_data", {
					{ "mime_type", attachment.mime },
					{ "data", QString::fromLatin1(
						attachment.bytes.toBase64()) },
				} },
			});
		}
		const auto role = message.outgoing ? "model" : "user";
		if (!contents.empty() && contents.back().at("role") == role) {
			for (auto &part : parts) {
				contents.back().at("parts").push_back(std::move(part));
			}
		} else {
			contents.push_back({
				{ "role", role },
				{ "parts", std::move(parts) },
			});
		}
	}
	return {
		{ "system_instruction", {
			{ "parts", Json::array({
				{ { "text", request.systemPrompt } },
			}) },
		} },
		{ "contents", std::move(contents) },
		{ "generationConfig", {
			{ "temperature", 0.7 },
			{ "maxOutputTokens", maxTokens },
		} },
	};
}

[[nodiscard]] bool IsNativeGemini(const QString &endpoint) {
	return endpoint.contains(
		u"generativelanguage.googleapis.com"_q,
		Qt::CaseInsensitive);
}

[[nodiscard]] QUrl OllamaChatUrl(const QString &endpoint) {
	auto result = QUrl(endpoint);
	result.setPath(u"/api/chat"_q);
	result.setQuery(QString());
	return result;
}

[[nodiscard]] QUrl RequestUrl(
		const QString &endpoint,
		const QString &model,
		bool nativeGemini) {
	if (!nativeGemini
		|| endpoint.contains(
			u":generateContent"_q,
			Qt::CaseInsensitive)) {
		return QUrl(endpoint);
	}
	return QUrl(
		u"https://generativelanguage.googleapis.com/v1beta/models/"_q
		+ QString::fromLatin1(QUrl::toPercentEncoding(model))
		+ u":generateContent"_q);
}

[[nodiscard]] QString ParseReply(
		const QByteArray &bytes,
		bool nativeGemini) {
	try {
		const auto json = Json::parse(bytes.toStdString());
		if (nativeGemini) {
			auto result = QString();
			for (const auto &part : json.at("candidates")
					.at(0)
					.at("content")
					.at("parts")) {
				if (part.contains("text")) {
					result += part.at("text").get<QString>();
				}
			}
			return result.trimmed();
		}
		return json.at("choices")
			.at(0)
			.at("message")
			.at("content")
			.get<QString>()
			.trimmed();
	} catch (...) {
		return QString();
	}
}

[[nodiscard]] QString ParseOllamaReply(const QByteArray &bytes) {
	try {
		const auto json = Json::parse(bytes.toStdString());
		return json.at("message")
			.at("content")
			.get<QString>()
			.trimmed();
	} catch (...) {
		return QString();
	}
}

[[nodiscard]] QString ParseError(const QByteArray &bytes) {
	try {
		const auto json = Json::parse(bytes.toStdString());
		if (json.contains("error")) {
			const auto &error = json.at("error");
			if (error.is_string()) {
				return error.get<QString>().trimmed();
			} else if (error.is_object() && error.contains("message")) {
				return error.at("message").get<QString>().trimmed();
			}
		}
	} catch (...) {
	}
	return QString();
}

[[nodiscard]] bool RetryableError(
		QNetworkReply::NetworkError error,
		int status) {
	return status == 429
		|| status >= 500
		|| error == QNetworkReply::TimeoutError
		|| error == QNetworkReply::TemporaryNetworkFailureError
		|| error == QNetworkReply::RemoteHostClosedError;
}

[[nodiscard]] bool InputMediaError(const QString &details) {
	const auto lower = details.toLower();
	return lower.contains(u"input image"_q)
		|| lower.contains(u"failed to load image"_q)
		|| lower.contains(u"failed to load audio"_q)
		|| lower.contains(u"failed to load video"_q)
		|| lower.contains(u"invalid image"_q)
		|| lower.contains(u"invalid audio"_q)
		|| lower.contains(u"invalid video"_q);
}

[[nodiscard]] std::vector<QString> SplitReplies(QString text) {
	static const auto kSeparator = QRegularExpression(
		uR"((?:<<<\s*/?\s*NEXT_MESSAGE\s*>>>|<\s*/?\s*NEXT_MESSAGE\s*>|\[\s*/?\s*NEXT_MESSAGE\s*\]|---MESSAGE---))"_q,
		QRegularExpression::CaseInsensitiveOption);
	auto result = std::vector<QString>();
	for (auto &part : text.split(kSeparator)) {
		part.remove(kSeparator);
		part = part.trimmed();
		if (!part.isEmpty() && int(result.size()) < 5) {
			result.push_back(std::move(part));
		}
	}
	return result;
}

[[nodiscard]] std::vector<QString> ParseBridgeResult(const Json &json) {
	auto result = std::vector<QString>();
	if (json.contains("messages") && json["messages"].is_array()) {
		for (const auto &part : json["messages"]) {
			if (!part.is_string()) {
				continue;
			}
			for (auto &text : SplitReplies(part.get<QString>())) {
				if (int(result.size()) >= 5) {
					break;
				}
				result.push_back(std::move(text));
			}
		}
	}
	if (json.contains("resultParts") && json["resultParts"].is_array()) {
		for (const auto &part : json["resultParts"]) {
			if (!part.is_string()) {
				continue;
			}
			for (auto &text : SplitReplies(part.get<QString>())) {
				if (int(result.size()) >= 5) {
					break;
				}
				result.push_back(std::move(text));
			}
		}
	}
	if (result.empty()
		&& json.contains("output_text")
		&& json["output_text"].is_string()) {
		result = SplitReplies(json["output_text"].get<QString>());
	}
	if (result.empty()
		&& json.contains("result")
		&& json["result"].is_string()) {
		result = SplitReplies(json["result"].get<QString>());
	}
	return result;
}

[[nodiscard]] QString ParseBridgeDecision(const Json &json) {
	if (json.contains("action") && json["action"].is_string()) {
		return json["action"].get<QString>();
	}
	if (!json.contains("decision") || !json["decision"].is_object()) {
		return QString();
	}
	const auto &decision = json["decision"];
	return decision.value("auditOnly", true)
		? QString()
		: decision.value("action", QString());
}

[[nodiscard]] HistoryItem *LastRegular(not_null<History*> history) {
	for (const auto &block : ranges::views::reverse(history->blocks)) {
		for (const auto &view : ranges::views::reverse(block->messages)) {
			const auto item = view->data();
			if (item->isRegular() && !item->isDeleted()) {
				return item;
			}
		}
	}
	return nullptr;
}

[[nodiscard]] TimeId LastIncomingDate(not_null<History*> history) {
	for (const auto &block : ranges::views::reverse(history->blocks)) {
		for (const auto &view : ranges::views::reverse(block->messages)) {
			const auto item = view->data();
			if (item->isRegular() && !item->isDeleted() && !item->out()) {
				return item->date();
			}
		}
	}
	return 0;
}

[[nodiscard]] QString RecentTranscript(
		not_null<History*> history,
		int limit) {
	auto messages = QStringList();
	for (const auto &block : ranges::views::reverse(history->blocks)) {
		for (const auto &view : ranges::views::reverse(block->messages)) {
			const auto item = view->data();
			if (!item->isRegular() || item->isDeleted()) {
				continue;
			}
			auto text = item->originalText().text.trimmed();
			if (text.isEmpty() && item->media()) {
				text = u"[медиа или файл]"_q;
			}
			if (!text.isEmpty()) {
				const auto date = MessageDateText(item->date());
				const auto role = item->out()
					? u"Владелец"_q
					: u"Собеседник"_q;
				const auto sender = MessageSenderName(item);
				messages.push_back(u"["_q
					+ (date.isEmpty() ? u"без даты"_q : date)
					+ u"] "_q
					+ role
					+ (sender.isEmpty()
						? QString()
						: u" ("_q + sender + u")"_q)
					+ u": "_q
					+ text.left(1000));
			}
			if (messages.size() >= limit) {
				break;
			}
		}
		if (messages.size() >= limit) {
			break;
		}
	}
	ranges::reverse(messages);
	return messages.join(u"\n"_q);
}

[[nodiscard]] bool InQuietHours(const Initiative &value) {
	const auto hour = QDateTime::currentDateTime().time().hour();
	if (value.quietStartHour == value.quietEndHour) {
		return false;
	}
	return (value.quietStartHour < value.quietEndHour)
		? (hour >= value.quietStartHour && hour < value.quietEndHour)
		: (hour >= value.quietStartHour || hour < value.quietEndHour);
}

[[nodiscard]] bool MatchesTopics(
		const QString &text,
		const QString &topics) {
	const auto lower = text.toLower();
	for (const auto &topic : topics.split(
			QRegularExpression(u"[,;\\n]+"_q),
			Qt::SkipEmptyParts)) {
		const auto needle = topic.trimmed().toLower();
		if (!needle.isEmpty() && lower.contains(needle)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] QString TasksPath() {
	return cWorkingDir() + u"tdata/ayu_ai_tasks"_q;
}

[[nodiscard]] QString CleanFileName(QString value) {
	value = value.trimmed();
	value.replace(QRegularExpression(uR"([\\/:*?"<>|\x00-\x1f])"_q), u"_"_q);
	value.replace(QRegularExpression(uR"(\s+)"_q), u" "_q);
	if (value.isEmpty()) {
		value = u"file"_q;
	}
	return value.left(90);
}

[[nodiscard]] QString ExtensionForMime(const QString &mime) {
	if (mime.compare(u"image/jpeg"_q, Qt::CaseInsensitive) == 0) {
		return u".jpg"_q;
	} else if (mime.compare(u"image/png"_q, Qt::CaseInsensitive) == 0) {
		return u".png"_q;
	} else if (mime.compare(u"image/gif"_q, Qt::CaseInsensitive) == 0) {
		return u".gif"_q;
	} else if (mime.compare(u"image/webp"_q, Qt::CaseInsensitive) == 0) {
		return u".webp"_q;
	} else if (mime.compare(u"video/mp4"_q, Qt::CaseInsensitive) == 0) {
		return u".mp4"_q;
	} else if (mime.compare(u"application/pdf"_q, Qt::CaseInsensitive) == 0) {
		return u".pdf"_q;
	}
	return QString();
}

[[nodiscard]] QString NewTaskId() {
	return u"task_"_q
		+ QString::number(base::unixtime::now())
		+ u"_"_q
		+ QString::number(base::RandomValue<uint32>(), 16);
}

[[nodiscard]] QString SaveTaskAttachment(
		const QString &taskId,
		const Attachment &attachment,
		int index) {
	auto dir = QDir(TasksPath());
	if (!dir.exists() && !dir.mkpath(u"."_q)) {
		return QFileInfo(attachment.path).isFile()
			? attachment.path
			: QString();
	}
	auto name = CleanFileName(attachment.name);
	if (QFileInfo(name).suffix().isEmpty()) {
		name += ExtensionForMime(attachment.mime);
	}
	const auto path = dir.filePath(
		taskId
		+ u"_"_q
		+ QString::number(index)
		+ u"_"_q
		+ name);
	if (!attachment.bytes.isEmpty()) {
		auto file = QSaveFile(path);
		if (file.open(QIODevice::WriteOnly)
			&& file.write(attachment.bytes) == attachment.bytes.size()
			&& file.commit()) {
			return path;
		}
	}
	if (!attachment.path.isEmpty() && QFileInfo(attachment.path).isFile()) {
		if (QFileInfo(attachment.path).absoluteFilePath()
			== QFileInfo(path).absoluteFilePath()) {
			return path;
		}
		QFile::remove(path);
		if (QFile::copy(attachment.path, path)) {
			return path;
		}
		return attachment.path;
	}
	return QString();
}

[[nodiscard]] std::vector<TaskAttachment> PersistTaskAttachments(
		const QString &taskId,
		const Message &message) {
	auto result = std::vector<TaskAttachment>();
	auto index = 0;
	for (const auto &attachment : message.attachments) {
		const auto path = SaveTaskAttachment(taskId, attachment, index++);
		if (path.isEmpty()) {
			continue;
		}
		result.push_back({
			.name = attachment.name,
			.mime = attachment.mime,
			.description = attachment.description,
			.path = path,
		});
	}
	return result;
}

[[nodiscard]] TimeId ParseTaskNextRunAt(QString text, TimeId now) {
	const auto lower = text.toLower();
	if (lower.contains(u"сейчас"_q)
		|| lower.contains(u"щас"_q)
		|| lower.contains(u"сразу"_q)) {
		return now + 5;
	}
	const auto re = QRegularExpression(
		uR"(через\s+(\d+)\s*(сек(?:унд[уы]?)?|мин(?:ут[уы]?)?|час(?:а|ов)?|д(?:ень|ня|ней)|сут(?:ки|ок)?))"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto match = re.match(text);
	if (match.hasMatch()) {
		const auto count = std::max(1, match.captured(1).toInt());
		const auto unit = match.captured(2).toLower();
		if (unit.startsWith(u"сек"_q)) {
			return now + count;
		} else if (unit.startsWith(u"мин"_q)) {
			return now + count * 60;
		} else if (unit.startsWith(u"час"_q)) {
			return now + count * 60 * 60;
		}
		return now + count * 24 * 60 * 60;
	}
	if (lower.contains(u"завтра"_q)) {
		return now + 24 * 60 * 60;
	}
	return now + 60;
}

[[nodiscard]] int ParseTaskIntervalSeconds(QString text) {
	const auto lower = text.toLower();
	if (lower.contains(u"ежеднев"_q)
		|| lower.contains(u"каждый день"_q)
		|| lower.contains(u"каждую ночь"_q)
		|| lower.contains(u"каждое утро"_q)
		|| lower.contains(u"каждый вечер"_q)) {
		return 24 * 60 * 60;
	}
	if (lower.contains(u"еженедель"_q)
		|| lower.contains(u"каждую неделю"_q)) {
		return 7 * 24 * 60 * 60;
	}
	const auto re = QRegularExpression(
		uR"(кажд(?:ые|ый|ую|ое)\s*(?:(\d+)\s*)?(мин(?:ут[уы]?)?|час(?:а|ов)?|д(?:ень|ня|ней)|сут(?:ки|ок)?|недел(?:ю|и|ь)?))"_q,
		QRegularExpression::CaseInsensitiveOption);
	const auto match = re.match(text);
	if (!match.hasMatch()) {
		return 0;
	}
	const auto count = std::max(1, match.captured(1).isEmpty()
		? 1
		: match.captured(1).toInt());
	const auto unit = match.captured(2).toLower();
	if (unit.startsWith(u"мин"_q)) {
		return std::max(60, count * 60);
	} else if (unit.startsWith(u"час"_q)) {
		return count * 60 * 60;
	} else if (unit.startsWith(u"недел"_q)) {
		return count * 7 * 24 * 60 * 60;
	}
	return count * 24 * 60 * 60;
}

[[nodiscard]] QString CleanTaskPrompt(QString text) {
	text = text.trimmed();
	text.remove(QRegularExpression(
		uR"(^\s*(?:/ai_task|/task|задача|поставь\s+задачу|запланируй|напомни)\b[:\s\-]*)"_q,
		QRegularExpression::CaseInsensitiveOption));
	text.replace(QRegularExpression(
		uR"(через\s+\d+\s*(?:сек(?:унд[уы]?)?|мин(?:ут[уы]?)?|час(?:а|ов)?|д(?:ень|ня|ней)|сут(?:ки|ок)?))"_q,
		QRegularExpression::CaseInsensitiveOption), QString());
	text.replace(QRegularExpression(
		uR"(\b(?:сейчас|щас|сразу|завтра)\b)"_q,
		QRegularExpression::CaseInsensitiveOption), QString());
	text.replace(QRegularExpression(
		uR"(кажд(?:ые|ый|ую|ое)\s*(?:\d+\s*)?(?:мин(?:ут[уы]?)?|час(?:а|ов)?|д(?:ень|ня|ней)|сут(?:ки|ок)?|недел(?:ю|и|ь)?))"_q,
		QRegularExpression::CaseInsensitiveOption), QString());
	text.replace(QRegularExpression(
		uR"(\b(?:ежедневно|ежедневный|еженедельно)\b)"_q,
		QRegularExpression::CaseInsensitiveOption), QString());
	text.replace(QRegularExpression(uR"(\bpeer\s*:\s*\d+)"_q), QString());
	text.replace(QRegularExpression(uR"(\bid\s*:\s*\d+)"_q), QString());
	text.replace(QRegularExpression(
		uR"(^\s*(?:напиши|отправь|отправляй|скинь|кинь|пошли)\b[:\s\-]*)"_q,
		QRegularExpression::CaseInsensitiveOption), QString());
	text.replace(QRegularExpression(uR"(\s+)"_q), u" "_q);
	return text.trimmed();
}

[[nodiscard]] bool LooksLikeTaskCommand(const QString &text, bool hasMedia) {
	const auto lower = text.trimmed().toLower();
	if (lower.startsWith(u"/ai_task"_q)
		|| lower.startsWith(u"/task"_q)
		|| lower.startsWith(u"задача"_q)
		|| lower.startsWith(u"поставь задачу"_q)
		|| lower.startsWith(u"запланируй"_q)) {
		return true;
	}
	const auto action = lower.contains(u"напиши"_q)
		|| lower.contains(u"отправ"_q)
		|| lower.contains(u"скинь"_q)
		|| lower.contains(u"пошли"_q)
		|| lower.contains(u"кинь"_q)
		|| hasMedia;
	return action
		&& (lower.contains(u"через "_q)
			|| lower.contains(u"завтра"_q)
			|| lower.contains(u"каждый"_q)
			|| lower.contains(u"ежеднев"_q)
			|| lower.contains(u"сейчас"_q)
			|| lower.contains(u"щас"_q));
}

[[nodiscard]] QString FormatTaskTime(TimeId date) {
	return QDateTime::fromSecsSinceEpoch(date)
		.toString(u"dd.MM.yyyy HH:mm:ss"_q);
}

[[nodiscard]] QString RepeatText(int intervalSeconds) {
	if (intervalSeconds <= 0) {
		return u"один раз"_q;
	}
	if (intervalSeconds % (24 * 60 * 60) == 0) {
		const auto days = intervalSeconds / (24 * 60 * 60);
		return days == 1
			? u"каждый день"_q
			: u"каждые "_q + QString::number(days) + u" дн."_q;
	}
	if (intervalSeconds % (60 * 60) == 0) {
		return u"каждые "_q
			+ QString::number(intervalSeconds / (60 * 60))
			+ u" ч."_q;
	}
	return u"каждые "_q
		+ QString::number(std::max(1, intervalSeconds / 60))
		+ u" мин."_q;
}

[[nodiscard]] QString KnownTargetsText(not_null<Main::Session*> session) {
	auto lines = QStringList();
	for (const auto &[rawPeerId, mode] : Settings::Instance().peerModes()) {
		if (mode == Mode::Off) {
			continue;
		}
		const auto peerId = PeerId(PeerIdHelper(rawPeerId));
		const auto peer = session->data().peerLoaded(peerId);
		if (!peer) {
			continue;
		}
		auto line = peer->name()
			+ u" — peer:"_q
			+ QString::number(peerId.value);
		if (!peer->username().isEmpty()) {
			line += u" @"_q + peer->username();
		}
		lines.push_back(line);
		if (lines.size() >= 20) {
			break;
		}
	}
	return lines.isEmpty()
		? u"Пока нет включённых чатов для AI."_q
		: lines.join(u"\n"_q);
}

[[nodiscard]] std::optional<PeerId> ResolveTaskTarget(
		not_null<Main::Session*> session,
		const QString &text,
		PeerId controlPeerId) {
	const auto rawIdRe = QRegularExpression(
		uR"((?:peer|id|чат)\s*[:=]\s*(\d+))"_q,
		QRegularExpression::CaseInsensitiveOption);
	if (const auto match = rawIdRe.match(text); match.hasMatch()) {
		const auto raw = match.captured(1).toULongLong();
		const auto peerId = PeerId(PeerIdHelper(raw));
		if (peerId && peerId != controlPeerId
			&& session->data().peerLoaded(peerId)) {
			return peerId;
		}
	}
	const auto usernameRe = QRegularExpression(
		uR"(@([A-Za-z0-9_]{4,32}))"_q);
	if (const auto match = usernameRe.match(text); match.hasMatch()) {
		if (const auto peer = session->data().peerByUsername(
				match.captured(1))) {
			if (peer->id != controlPeerId) {
				return peer->id;
			}
		}
	}
	const auto lower = text.toLower();
	auto candidates = std::vector<PeerId>();
	const auto addCandidate = [&](PeerId peerId) {
		if (!peerId || peerId == controlPeerId) {
			return;
		}
		if (ranges::contains(candidates, peerId)) {
			return;
		}
		candidates.push_back(peerId);
	};
	for (const auto &[rawPeerId, mode] : Settings::Instance().peerModes()) {
		if (mode == Mode::Off) {
			continue;
		}
		const auto peerId = PeerId(PeerIdHelper(rawPeerId));
		const auto peer = session->data().peerLoaded(peerId);
		if (!peer) {
			continue;
		}
		const auto name = peer->name().toLower();
		const auto shortName = peer->shortName().toLower();
		const auto username = peer->username().toLower();
		if ((!name.isEmpty() && lower.contains(name))
			|| (!shortName.isEmpty() && lower.contains(shortName))
			|| (!username.isEmpty() && lower.contains(username))) {
			addCandidate(peerId);
		}
	}
	if (candidates.size() == 1) {
		return candidates.front();
	}
	auto enabled = std::vector<PeerId>();
	for (const auto &[rawPeerId, mode] : Settings::Instance().peerModes()) {
		const auto peerId = PeerId(PeerIdHelper(rawPeerId));
		if (mode != Mode::Off
			&& peerId != controlPeerId
			&& session->data().peerLoaded(peerId)) {
			enabled.push_back(peerId);
		}
	}
	if (enabled.size() == 1) {
		return enabled.front();
	}
	return std::nullopt;
}

[[nodiscard]] Json BridgeBackgroundBody(
		PeerId peerId,
		const QString &prompt,
		const QString &profileName,
		const PeerSettings &peerSettings) {
	const auto &settings = Settings::Instance();
	const auto model = BridgeModelId(peerSettings);
	return {
		{ "project", {
			{ "id", settings.bridgeProjectId() },
			{ "name", "AyuGram Scheduled Tasks" },
			{ "default_model", model },
			{ "instructions", settings.instructions() },
			{ "metadata", {
				{ "client", "AyuGram Desktop" },
				{ "adapter", "ai_reply_scheduled" },
			} },
		} },
		{ "actor", {
			{ "id", BridgeActorId(peerId) },
			{ "external_id", u"telegram:peer:"_q
				+ QString::number(peerId.value) },
			{ "display_name", QString::number(peerId.value) },
			{ "role", "contact" },
		} },
		{ "thread", {
			{ "id", BridgeThreadId(peerId) + u":scheduled"_q },
			{ "external_id", u"telegram:scheduled:"_q
				+ QString::number(peerId.value) },
			{ "title", "Scheduled task" },
			{ "actor_id", BridgeActorId(peerId) },
			{ "model", model },
			{ "profile_id", profileName.trimmed() },
			{ "instructions", prompt },
			{ "context_limit", 120 },
		} },
		{ "model", model },
		{ "profile_id", profileName.trimmed() },
		{ "messages", Json::array({
			{
				{ "role", "system" },
				{ "content", prompt },
			},
		}) },
		{ "sync", true },
		{ "timeout_ms", std::max(
			180'000,
			peerSettings.localTimeoutSeconds * 1000) },
	};
}

} // namespace

Manager::Manager(not_null<Main::Session*> session)
: _session(session)
, _network(std::make_unique<QNetworkAccessManager>())
, _backgroundTimer([=] {
	backgroundTick();
}) {
	_session->data().newItemAdded(
	) | rpl::on_next([=](not_null<HistoryItem*> item) {
		handleNewItem(item);
	}, _session->lifetime());
	_session->changes().messageUpdates(
		Data::MessageUpdate::Flag::Edited
	) | rpl::on_next([=](const Data::MessageUpdate &update) {
		if (!update.item->out()) {
			handleNewItem(update.item, true);
		}
	}, _session->lifetime());
	_backgroundTimer.callEach(30 * crl::time(1000));
	base::call_delayed(crl::time(3000), crl::guard(this, [=] {
		warmLocal();
		backgroundTick();
	}));
}

Manager::~Manager() {
	Memory::Instance().save();
}

void Manager::handleNewItem(not_null<HistoryItem*> item, bool allowOld) {
	const auto &settings = Settings::Instance();
	const auto history = item->history();
	const auto peer = history->peer;
	const auto user = peer->asUser();
	Memory::Instance().observe(item);
	if (!allowOld && item->date() + 10 * 60 < base::unixtime::now()) {
		return;
	}
	if (item->out()) {
		const auto autoSent = _autoSentPending.find(peer->id.value);
		if (autoSent != end(_autoSentPending)) {
			if (--autoSent->second == 0) {
				_autoSentPending.erase(autoSent);
			}
			return;
		}
		if (handleControlMessage(item)) {
			return;
		}
		_sendSequences.erase(peer->id.value);
		_queuedAfterCurrent.erase(peer->id.value);
		_queuedMessageCounts.erase(peer->id.value);
		_queuedStartedAt.erase(peer->id.value);
		_batchMessageCounts.erase(peer->id.value);
		_batchStartedAt.erase(peer->id.value);
		_pending.erase(peer->id.value);
		_replyLoadAttempts.erase(peer->id.value);
		_requestAttempts.erase(peer->id.value);
		_usingLocal.erase(peer->id.value);
		_keyIndexes.erase(peer->id.value);
		_generations.erase(peer->id.value);
		return;
	}
	if (user && !user->isSelf() && !user->isBot()) {
		sendImportantSummary(item);
	}
	const auto peerSettings = settings.peerSettings(peer->id);
	const auto bridgeAvailable
		= peerSettings.providerMode == ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.bridgeEndpoint.isEmpty();
	const auto localAvailable
		= peerSettings.providerMode != ProviderMode::GeminiOnly
		&& peerSettings.providerMode != ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.localEndpoint.isEmpty()
		&& !peerSettings.localModel.isEmpty();
	const auto cloudAvailable
		= peerSettings.providerMode != ProviderMode::LocalOnly
		&& peerSettings.providerMode != ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.endpoint.isEmpty()
		&& !peerSettings.model.isEmpty()
		&& !peerSettings.apiKeys.empty();
	if (!settings.enabled()
		|| !item->isRegular()
		|| item->isDeleted()
		|| (item->originalText().text.trimmed().isEmpty() && !item->media())
		|| !user
		|| user->isSelf()
		|| user->isBot()
		|| user->isBlocked()
		|| settings.peerMode(peer->id) == Mode::Off
		|| (!bridgeAvailable && !localAvailable && !cloudAvailable)) {
		return;
	}

	const auto incomingId = FullMsgId(peer->id, item->id);
	if (_inFlight.contains(peer->id.value)
		|| _sendSequences.contains(peer->id.value)) {
		_queuedAfterCurrent[peer->id.value] = incomingId;
		++_queuedMessageCounts[peer->id.value];
		_queuedStartedAt.try_emplace(peer->id.value, crl::now());
		_queuedLastIncomingAt[peer->id.value] = crl::now();
		Settings::Instance().setLastStatus(
			u"Новое сообщение добавлено в следующую пачку"_q);
		return;
	}
	schedulePending(incomingId, false);
}

void Manager::schedulePending(FullMsgId incomingId, bool followup) {
	const auto rawPeerId = incomingId.peer.value;
	const auto peerSettings = Settings::Instance().peerSettings(incomingId.peer);
	const auto scheduledAt = crl::now();
	_batchStartedAt.try_emplace(rawPeerId, scheduledAt);
	_lastIncomingAt[rawPeerId] = scheduledAt;
	if (!followup) {
		++_batchMessageCounts[rawPeerId];
	}
	++_generations[rawPeerId];
	_pending[rawPeerId] = incomingId;
	_replyLoadAttempts.erase(rawPeerId);
	_requestAttempts.erase(rawPeerId);
	_usingLocal[rawPeerId] = peerSettings.providerMode != ProviderMode::GeminiOnly
		&& peerSettings.providerMode != ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.localEndpoint.isEmpty()
		&& !peerSettings.localModel.isEmpty();
	_keyIndexes[rawPeerId] = 0;
	const auto batchStartedAt = _batchStartedAt[rawPeerId];
	const auto elapsed = crl::now() - batchStartedAt;
	const auto maxWaitReached = elapsed
		>= peerSettings.batchMaxWaitSeconds * crl::time(1000);
	const auto remaining = std::max(
		crl::time(1),
		peerSettings.batchMaxWaitSeconds * crl::time(1000) - elapsed);
	base::call_delayed(remaining, crl::guard(this, [=] {
		requestPending(incomingId.peer, batchStartedAt);
	}));
	const auto delay = followup
		? std::max(
			peerSettings.followupDelaySeconds,
			peerSettings.incomingIdleSeconds)
		: maxWaitReached
		? 1
		: peerSettings.humanizeDelays
		? std::max(
			peerSettings.incomingIdleSeconds,
			RandomBetween(
				peerSettings.burstDelayMinSeconds,
				peerSettings.burstDelayMaxSeconds))
		: std::max(
			peerSettings.incomingIdleSeconds,
			peerSettings.replyDelaySeconds);
	base::call_delayed(
		delay * crl::time(1000),
		crl::guard(this, [=] {
			requestReply(incomingId);
		}));
}

void Manager::requestPending(PeerId peerId, crl::time batchStartedAt) {
	const auto started = _batchStartedAt.find(peerId.value);
	if (started == end(_batchStartedAt) || started->second != batchStartedAt) {
		return;
	}
	const auto pending = _pending.find(peerId.value);
	if (pending != end(_pending)) {
		requestReply(pending->second);
	}
}

void Manager::promoteQueued(PeerId peerId) {
	const auto rawPeerId = peerId.value;
	if (_pending.contains(rawPeerId)
		|| _inFlight.contains(rawPeerId)
		|| _sendSequences.contains(rawPeerId)) {
		return;
	}
	const auto queued = _queuedAfterCurrent.find(rawPeerId);
	if (queued == end(_queuedAfterCurrent)) {
		return;
	}
	const auto incomingId = queued->second;
	_queuedAfterCurrent.erase(queued);
	_batchMessageCounts[rawPeerId] = std::max(
		1,
		_queuedMessageCounts[rawPeerId]);
	_queuedMessageCounts.erase(rawPeerId);
	const auto started = _queuedStartedAt.find(rawPeerId);
	if (started != end(_queuedStartedAt)) {
		_batchStartedAt[rawPeerId] = started->second;
		_queuedStartedAt.erase(started);
	} else {
		_batchStartedAt[rawPeerId] = crl::now();
	}
	const auto last = _queuedLastIncomingAt.find(rawPeerId);
	const auto lastIncomingAt = (last != end(_queuedLastIncomingAt))
		? last->second
		: crl::now();
	if (last != end(_queuedLastIncomingAt)) {
		_queuedLastIncomingAt.erase(last);
	}
	schedulePending(incomingId, true);
	_lastIncomingAt[rawPeerId] = lastIncomingAt;
}

void Manager::requestReply(FullMsgId incomingId) {
	const auto rawPeerId = incomingId.peer.value;
	const auto i = _pending.find(rawPeerId);
	if (i == end(_pending) || i->second != incomingId) {
		return;
	}
	const auto active = _inFlight.find(rawPeerId);
	if (active != end(_inFlight)) {
		return;
	}
	const auto item = _session->data().message(incomingId);
	if (!item || item->out()) {
		clearPending(incomingId);
		return;
	}
	const auto peerSettings = Settings::Instance().peerSettings(incomingId.peer);
	const auto nowMs = crl::now();
	const auto batchStartedAt = _batchStartedAt.find(rawPeerId);
	const auto lastIncomingAt = _lastIncomingAt.find(rawPeerId);
	const auto batchElapsed = (batchStartedAt == end(_batchStartedAt))
		? crl::time(0)
		: nowMs - batchStartedAt->second;
	const auto incomingIdle = (lastIncomingAt == end(_lastIncomingAt))
		? peerSettings.incomingIdleSeconds * crl::time(1000)
		: nowMs - lastIncomingAt->second;
	const auto fullByTime = batchElapsed
		>= peerSettings.batchMaxWaitSeconds * crl::time(1000);
	const auto requiredIdle = peerSettings.incomingIdleSeconds
		* crl::time(1000);
	if (!fullByTime && incomingIdle < requiredIdle) {
		const auto wait = std::max(crl::time(1), requiredIdle - incomingIdle);
		Settings::Instance().setLastStatus(
			u"Жду, пока собеседник закончит серию сообщений: "_q
			+ QString::number((wait + 999) / 1000)
			+ u" сек."_q);
		base::call_delayed(wait, crl::guard(this, [=] {
			requestReply(incomingId);
		}));
		return;
	}
	if (peerSettings.ownerTypingIdleSeconds > 0) {
		const auto draft = item->history()->localDraft(MsgId(), PeerId());
		if (draft
			&& !Data::DraftIsNull(draft)
			&& draft->date) {
			const auto typedAgo = base::unixtime::now() - draft->date;
			if (typedAgo < peerSettings.ownerTypingIdleSeconds) {
				const auto waitSeconds = peerSettings.ownerTypingIdleSeconds
					- typedAgo
					+ 1;
				Settings::Instance().setLastStatus(
					u"Ты печатаешь в этом чате, AI ждёт "_q
					+ QString::number(waitSeconds)
					+ u" сек."_q);
				base::call_delayed(
					waitSeconds * crl::time(1000),
					crl::guard(this, [=] {
						requestReply(incomingId);
					}));
				return;
			}
		}
	}
	if (const auto reply = item->Get<HistoryMessageReply>();
		reply
		&& reply->messageId()
		&& !reply->resolvedMessage
		&& !_session->data().message(item->replyToFullId())
		&& _replyLoadAttempts[incomingId.peer.value]++ == 0) {
		const auto replyId = item->replyToFullId();
		const auto peer = _session->data().peer(replyId.peer);
		_session->api().requestMessageData(
			peer,
			replyId.msg,
			crl::guard(this, [=] {
				requestReplyAfterReplyLoaded(incomingId);
			}));
		return;
	}

	const auto &settings = Settings::Instance();
	const auto generation = _generations[rawPeerId];
	_batchMessageCounts.erase(rawPeerId);
	_batchStartedAt.erase(rawPeerId);
	_lastIncomingAt.erase(rawPeerId);
	if (peerSettings.providerMode == ProviderMode::GeminiWebBridgeOnly) {
		const auto prepared = PrepareRequest(
			item,
			settings,
			peerSettings,
			peerSettings.includeMedia,
			true);
		const auto body = QByteArray::fromStdString(
			BridgeReplyRequestBody(
				prepared,
				item,
				generation,
				peerSettings.historyMessages,
				peerSettings.bridgeProfileName,
				peerSettings).dump());
		auto request = QNetworkRequest(BridgeUrl(
			peerSettings.bridgeEndpoint,
			u"/v1/replies"_q));
		AddBridgeHeaders(request, true);
		const auto bridgeTimeout = std::clamp(
			std::max(
				210'000,
				peerSettings.localTimeoutSeconds * 1000 + 30'000),
			210'000,
			900'000);
		request.setTransferTimeout(bridgeTimeout);
		Settings::Instance().setLastStatus(
			u"Запрос отправлен в AI Web-мост"_q);
		_inFlight[incomingId.peer.value] = incomingId;
		const auto reply = _network->post(request, body);
		QObject::connect(
			reply,
			&QNetworkReply::finished,
			reply,
			crl::guard(this, [=] {
				handleBridgeCreated(
					incomingId,
					peerSettings.bridgeEndpoint,
					reply,
					generation);
			}));
		return;
	}
	const auto local = _usingLocal[incomingId.peer.value];
	if (local
		&& (_localReplyInFlight.has_value()
			|| !_backgroundInFlight.empty())) {
		enqueueLocalReply(incomingId.peer);
		return;
	}
	const auto endpoint = local
		? peerSettings.localEndpoint
		: peerSettings.endpoint;
	const auto model = local
		? peerSettings.localModel
		: peerSettings.model;
	const auto nativeGemini = !local && IsNativeGemini(endpoint);
	auto request = QNetworkRequest(local
		? OllamaChatUrl(endpoint)
		: RequestUrl(endpoint, model, nativeGemini));
	request.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::NoLessSafeRedirectPolicy);
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	request.setTransferTimeout(local
		? std::max(180'000, peerSettings.localTimeoutSeconds * 1000)
		: 60'000);
	auto apiKey = QString();
	if (!local) {
		const auto &keys = peerSettings.apiKeys;
		if (!keys.empty()) {
			const auto index = std::clamp(
				_keyIndexes[incomingId.peer.value],
				0,
				int(keys.size()) - 1);
			apiKey = keys[index];
		}
	}
	if (!apiKey.isEmpty()) {
		if (nativeGemini) {
			request.setRawHeader("x-goog-api-key", apiKey.toUtf8());
		} else {
			request.setRawHeader(
				"Authorization",
				"Bearer " + apiKey.toUtf8());
		}
	}
	auto prepared = PrepareRequest(
		item,
		settings,
		peerSettings,
		peerSettings.includeMedia
			&& _requestAttempts[incomingId.peer.value] == 0);
	if (local) {
		CompactLocalRequest(
			prepared,
			_requestAttempts[incomingId.peer.value] > 0);
	}
	const auto body = QByteArray::fromStdString(
		(local
			? OllamaRequestBody(
				prepared,
				model,
				peerSettings.replyMaxTokens,
				peerSettings.localThinking)
			: nativeGemini
			? GeminiRequestBody(prepared, peerSettings.replyMaxTokens)
			: OpenAiRequestBody(
				prepared,
				model,
				peerSettings.replyMaxTokens)).dump());
	Settings::Instance().setLastStatus(local
		? u"Запрос отправлен локальной модели"_q
		: u"Запрос отправлен облачной модели, ключ "_q
			+ QString::number(_keyIndexes[incomingId.peer.value] + 1));
	_inFlight[incomingId.peer.value] = incomingId;
	if (local) {
		_localReplyInFlight = incomingId;
	}
	const auto reply = _network->post(request, body);
	if (local) {
		const auto weakReply = QPointer<QNetworkReply>(reply);
		const auto timeout = std::max(
			180'000,
			peerSettings.localTimeoutSeconds * 1000);
		base::call_delayed(timeout, crl::guard(this, [=] {
			if (weakReply && !weakReply->isFinished()) {
				weakReply->abort();
			}
		}));
	}
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		crl::guard(this, [=] {
			handleReply(
				incomingId,
				reply,
				local,
				nativeGemini,
				generation);
		}));
}

void Manager::requestReplyAfterReplyLoaded(FullMsgId incomingId) {
	base::call_delayed(crl::time(300), crl::guard(this, [=] {
		requestReply(incomingId);
	}));
}

void Manager::handleBridgeCreated(
		FullMsgId incomingId,
		QString endpoint,
		not_null<QNetworkReply*> reply,
		uint64 generation) {
	const auto error = reply->error();
	const auto errorText = reply->errorString();
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const auto bytes = reply->readAll();
	reply->deleteLater();
	if (error == QNetworkReply::NoError) {
		try {
			const auto json = Json::parse(bytes.toStdString());
			const auto taskId = json.value("id", QString()).trimmed();
			const auto bridgeStatus = json.value("status", QString());
			if (bridgeStatus == u"completed"_q) {
				_inFlight.erase(incomingId.peer.value);
				const auto pending = _pending.find(incomingId.peer.value);
				const auto currentGeneration = _generations.find(
					incomingId.peer.value);
				const auto stale = pending == end(_pending)
					|| pending->second != incomingId
					|| currentGeneration == end(_generations)
					|| currentGeneration->second != generation;
				if (!taskId.isEmpty()) {
					acknowledgeBridge(endpoint, taskId);
				}
				if (stale) {
					if (pending != end(_pending)) {
						requestReply(pending->second);
					} else {
						promoteQueued(incomingId.peer);
					}
					return;
				}
				const auto decision = ParseBridgeDecision(json);
				if (decision == u"ignore"_q || decision == u"wait"_q) {
					Settings::Instance().setLastStatus(
						decision == u"ignore"_q
							? u"Координатор решил не отвечать"_q
							: u"Координатор решил подождать"_q);
					clearPending(incomingId);
					return;
				}
				auto texts = ParseBridgeResult(json);
				if (texts.empty()) {
					Settings::Instance().setLastStatus(
						u"AI Web-мост вернул пустой ответ"_q);
					clearPending(incomingId);
					return;
				}
				Settings::Instance().setLastStatus(
					u"AI Web-мост вернул ответ, отправляю в Telegram"_q);
				applyReply(
					incomingId,
					std::move(texts),
					decision == u"ask_user"_q);
				return;
			}
			if (!taskId.isEmpty()) {
				Settings::Instance().setLastStatus(
					u"AI Web-мост принял задачу"_q);
				pollBridgeReply(
					incomingId,
					std::move(endpoint),
					taskId,
					generation);
				return;
			}
		} catch (...) {
		}
	}
	_inFlight.erase(incomingId.peer.value);
	const auto pending = _pending.find(incomingId.peer.value);
	const auto currentGeneration = _generations.find(incomingId.peer.value);
	if (pending == end(_pending)
		|| pending->second != incomingId
		|| currentGeneration == end(_generations)
		|| currentGeneration->second != generation) {
		if (pending != end(_pending)) {
			requestReply(pending->second);
		} else {
			promoteQueued(incomingId.peer);
		}
		return;
	}
	const auto attempt = ++_requestAttempts[incomingId.peer.value];
	if (RetryableError(error, status) && attempt <= 4) {
		const auto delay = crl::time(std::array{
			2'000,
			5'000,
			15'000,
			30'000,
		}[attempt - 1]);
		Settings::Instance().setLastStatus(
			u"AI Web-мост временно недоступен, повтор через "_q
			+ QString::number(delay / 1000)
			+ u" сек."_q);
		retryReply(incomingId, delay);
		return;
	}
	const auto details = ParseError(bytes);
	Settings::Instance().setLastStatus(
		u"AI Web-мост не принял задачу: "_q
		+ (details.isEmpty() ? errorText : details));
	clearPending(incomingId);
}

void Manager::pollBridgeReply(
		FullMsgId incomingId,
		QString endpoint,
		QString taskId,
		uint64 generation,
		int attempt) {
	auto request = QNetworkRequest(BridgeUrl(
		endpoint,
		u"/v1/runs/"_q
			+ QString::fromLatin1(QUrl::toPercentEncoding(taskId))));
	AddBridgeHeaders(request);
	request.setTransferTimeout(10'000);
	const auto reply = _network->get(request);
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		crl::guard(this, [=] {
			handleBridgePoll(
				incomingId,
				endpoint,
				taskId,
				reply,
				generation,
				attempt);
		}));
}

void Manager::handleBridgePoll(
		FullMsgId incomingId,
		QString endpoint,
		QString taskId,
		not_null<QNetworkReply*> reply,
		uint64 generation,
		int attempt) {
	const auto error = reply->error();
	const auto errorText = reply->errorString();
	const auto httpStatus = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const auto bytes = reply->readAll();
	reply->deleteLater();
	auto json = Json();
	auto status = QString();
	auto details = QString();
	auto parsed = false;
	if (error == QNetworkReply::NoError) {
		try {
			json = Json::parse(bytes.toStdString());
			status = json.value("status", QString());
			if (json.contains("error") && json["error"].is_object()) {
				details = json["error"].value("message", QString());
			} else {
				details = json.value("error", QString());
			}
			parsed = true;
		} catch (...) {
			details = u"неверный ответ локального моста"_q;
		}
	} else {
		details = errorText;
	}
	if (!parsed
		&& (error == QNetworkReply::NoError
			|| (httpStatus >= 400 && httpStatus < 500))) {
		status = u"failed"_q;
	}
	const auto terminal = status == u"completed"_q
		|| status == u"failed"_q
		|| status == u"blocked"_q
		|| status == u"needs_login"_q
		|| status == u"needs_review"_q
		|| status == u"requires_action"_q
		|| status == u"cancelled"_q;
	if (!terminal && attempt < 600) {
		base::call_delayed(crl::time(2000), crl::guard(this, [=] {
			pollBridgeReply(
				incomingId,
				endpoint,
				taskId,
				generation,
				attempt + 1);
		}));
		return;
	}
	_inFlight.erase(incomingId.peer.value);
	const auto pending = _pending.find(incomingId.peer.value);
	const auto currentGeneration = _generations.find(incomingId.peer.value);
	const auto stale = pending == end(_pending)
		|| pending->second != incomingId
		|| currentGeneration == end(_generations)
		|| currentGeneration->second != generation;
	if (status == u"completed"_q) {
		acknowledgeBridge(endpoint, taskId);
	}
	if (stale) {
		if (pending != end(_pending)) {
			requestReply(pending->second);
		} else {
			promoteQueued(incomingId.peer);
		}
		return;
	}
	if (status != u"completed"_q) {
		Settings::Instance().setLastStatus(
			u"AI Web-мост остановил задачу: "_q
			+ (details.isEmpty() ? status : details));
		clearPending(incomingId);
		return;
	}
	const auto decision = ParseBridgeDecision(json);
	if (decision == u"ignore"_q || decision == u"wait"_q) {
		Settings::Instance().setLastStatus(
			decision == u"ignore"_q
				? u"Координатор решил не отвечать"_q
				: u"Координатор решил подождать"_q);
		clearPending(incomingId);
		return;
	}
	auto texts = ParseBridgeResult(json);
	if (texts.empty()) {
		Settings::Instance().setLastStatus(
			u"AI Web-мост вернул пустой ответ"_q);
		clearPending(incomingId);
		return;
	}
	applyReply(incomingId, std::move(texts), decision == u"ask_user"_q);
}

void Manager::acknowledgeBridge(QString endpoint, QString taskId) {
	if (taskId.startsWith(u"run-"_q)) {
		return;
	}
	auto request = QNetworkRequest(BridgeUrl(
		endpoint,
		u"/api/tasks/"_q
			+ QString::fromLatin1(QUrl::toPercentEncoding(taskId))
			+ u"/ack"_q));
	AddBridgeHeaders(request, true);
	request.setTransferTimeout(10'000);
	const auto body = QByteArray::fromStdString(Json{
		{ "consumerId", "AyuGram Desktop" },
	}.dump());
	const auto reply = _network->post(request, body);
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		[=] {
			reply->deleteLater();
		});
}

void Manager::handleReply(
		FullMsgId incomingId,
		not_null<QNetworkReply*> reply,
		bool local,
		bool nativeGemini,
		uint64 generation) {
	const auto error = reply->error();
	const auto errorText = reply->errorString();
	const auto status = reply->attribute(
		QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const auto bytes = reply->readAll();
	reply->deleteLater();
	const auto active = _inFlight.find(incomingId.peer.value);
	if (active != end(_inFlight) && active->second == incomingId) {
		_inFlight.erase(active);
	}
	if (local
		&& _localReplyInFlight.has_value()
		&& *_localReplyInFlight == incomingId) {
		_localReplyInFlight.reset();
		base::call_delayed(crl::time(0), crl::guard(this, [=] {
			processLocalQueue();
		}));
	}
	const auto pending = _pending.find(incomingId.peer.value);
	if (pending == end(_pending)) {
		promoteQueued(incomingId.peer);
		return;
	} else if (pending->second != incomingId) {
		requestReply(pending->second);
		return;
	}
	const auto currentGeneration = _generations.find(incomingId.peer.value);
	if (currentGeneration == end(_generations)
		|| currentGeneration->second != generation) {
		requestReply(pending->second);
		return;
	}
	auto parsed = (error == QNetworkReply::NoError)
		? (local
			? ParseOllamaReply(bytes)
			: ParseReply(bytes, nativeGemini))
		: QString();
	if (parsed.compare(u"[NO_REPLY]"_q, Qt::CaseInsensitive) == 0) {
		parsed.clear();
	}
	const auto &settings = Settings::Instance();
	const auto peerSettings = settings.peerSettings(incomingId.peer);
	const auto details = ParseError(bytes);
	if (!local
		&& parsed.isEmpty()
		&& _requestAttempts[incomingId.peer.value] == 0
		&& InputMediaError(details)) {
		_requestAttempts[incomingId.peer.value] = 1;
		Settings::Instance().setLastStatus(
			u"Облачная модель не прочитала медиа, повторяю без файла"_q);
		requestReply(incomingId);
		return;
	}
	if (local && parsed.isEmpty()) {
		const auto attempt = ++_requestAttempts[incomingId.peer.value];
		if (attempt <= 2) {
			Settings::Instance().setLastStatus(
				u"Локалка не ответила, повторяю с коротким контекстом без файлов"_q);
			requestReply(incomingId);
			return;
		}
		if (peerSettings.providerMode == ProviderMode::Hybrid
			&& !peerSettings.endpoint.isEmpty()
			&& !peerSettings.model.isEmpty()
			&& !peerSettings.apiKeys.empty()) {
			_usingLocal[incomingId.peer.value] = false;
			_requestAttempts[incomingId.peer.value] = 0;
			_keyIndexes[incomingId.peer.value] = 0;
			Settings::Instance().setLastStatus(
				u"Локальная модель недоступна, переключаюсь на облако"_q);
			requestReply(incomingId);
			return;
		}
	}
	const auto keyCount = local
		? 1
		: std::max(1, int(peerSettings.apiKeys.size()));
	if (!local && parsed.isEmpty()) {
		const auto attempt = ++_requestAttempts[incomingId.peer.value];
		if (attempt < keyCount) {
			_keyIndexes[incomingId.peer.value] = attempt;
			Settings::Instance().setLastStatus(
				u"Ошибка облачной модели, переключаюсь на ключ "_q
				+ QString::number(attempt + 1));
			requestReply(incomingId);
			return;
		}
		if (RetryableError(error, status) && attempt <= keyCount + 4) {
			const auto delay = crl::time(std::array{
				2'000,
				5'000,
				15'000,
				30'000,
			}[std::min(3, std::max(0, attempt - keyCount))]);
			if (!local) {
				_keyIndexes[incomingId.peer.value] = attempt % keyCount;
			}
			Settings::Instance().setLastStatus(
				(status == 429
					? u"Лимит AI, повтор через "_q
					: u"Временная ошибка AI, повтор через "_q)
				+ QString::number(delay / 1000)
				+ u" сек."_q);
			retryReply(incomingId, delay);
			return;
		}
	} else if (local && RetryableError(error, status)) {
		const auto attempt = ++_requestAttempts[incomingId.peer.value];
		if (attempt <= 4) {
			const auto delay = crl::time(std::array{
				2'000,
				5'000,
				15'000,
				30'000,
			}[attempt - 1]);
			Settings::Instance().setLastStatus(
				u"Временная ошибка локальной модели, повтор через "_q
				+ QString::number(delay / 1000)
				+ u" сек."_q);
			retryReply(incomingId, delay);
			return;
		}
	}
	const auto result = parsed;
	if (result.isEmpty()) {
		Settings::Instance().setLastStatus(
			u"Ошибка AI, ответ не отправлен: "_q
			+ (details.isEmpty() ? errorText : details));
		LOG(("AiReply: request failed: %1, response: %2"
			).arg(errorText, QString::fromUtf8(bytes.left(1000))));
		clearPending(incomingId);
		return;
	}
	auto text = result;
	const auto draftPrefix = u"[DRAFT_ONLY]"_q;
	const auto forceDraft = text.startsWith(
		draftPrefix,
		Qt::CaseInsensitive);
	if (forceDraft) {
		text = text.mid(draftPrefix.size()).trimmed();
	}
	auto texts = SplitReplies(std::move(text));
	if (texts.empty()) {
		clearPending(incomingId);
		Settings::Instance().setLastStatus(
			u"AI вернул пустой ответ, сообщение не отправлено"_q);
		return;
	}
	applyReply(incomingId, std::move(texts), forceDraft);
}

void Manager::retryReply(FullMsgId incomingId, crl::time delay) {
	base::call_delayed(delay, crl::guard(this, [=] {
		requestReply(incomingId);
	}));
}

void Manager::applyReply(
		FullMsgId incomingId,
		std::vector<QString> texts,
		bool forceDraft) {
	const auto pending = _pending.find(incomingId.peer.value);
	if (pending == end(_pending) || pending->second != incomingId) {
		return;
	}
	_pending.erase(pending);
	_requestAttempts.erase(incomingId.peer.value);
	_usingLocal.erase(incomingId.peer.value);
	_keyIndexes.erase(incomingId.peer.value);
	_generations.erase(incomingId.peer.value);

	const auto item = _session->data().message(incomingId);
	if (!item || texts.empty()) {
		promoteQueued(incomingId.peer);
		return;
	}
	auto &settings = Settings::Instance();
	const auto history = item->history();
	const auto mode = settings.peerMode(history->peer->id);
	if (!settings.enabled() || mode == Mode::Off) {
		promoteQueued(incomingId.peer);
		return;
	}
	const auto sensitive = settings.peerSettings(history->peer->id)
			.protectSensitiveTopics
		&& IsSensitive(item->originalText().text);
	if (mode == Mode::Draft || forceDraft || sensitive) {
		if (_queuedAfterCurrent.contains(incomingId.peer.value)) {
			promoteQueued(incomingId.peer);
			return;
		}
		const auto existing = history->localDraft(MsgId(), PeerId());
		if (existing && !Data::DraftIsNull(existing)) {
			promoteQueued(incomingId.peer);
			return;
		}
		auto draft = QString();
		for (const auto &text : texts) {
			if (!draft.isEmpty()) {
				draft += u"\n\n"_q;
			}
			draft += text;
		}
		Data::SetChatLinkDraft(history->peer, tr::marked(draft));
		_session->local().writeDrafts(history);
		settings.setLastStatus(u"Черновик создан"_q);
		promoteQueued(incomingId.peer);
		return;
	}

	const auto sequence = ++_sendSequences[incomingId.peer.value];
	settings.setLastStatus(u"Печатаю ответ"_q);
	sendReplyPart(
		incomingId.peer,
		std::make_shared<std::vector<QString>>(std::move(texts)),
		0,
		sequence);
}

void Manager::sendReplyPart(
		PeerId peerId,
		std::shared_ptr<std::vector<QString>> texts,
		int index,
		uint64 sequence) {
	const auto current = _sendSequences.find(peerId.value);
	if (current == end(_sendSequences)
		|| current->second != sequence
		|| index >= int(texts->size())) {
		return;
	}
	const auto history = _session->data().history(peerId);
	const auto &text = (*texts)[index];
	const auto peerSettings = Settings::Instance().peerSettings(peerId);
	_session->sendProgressManager().update(
		history,
		Api::SendProgressType::Typing);
	const auto typingDelay = peerSettings.humanizeDelays
		? crl::time(std::clamp(
			400 + int(text.size()) * 1000 / peerSettings.typingCharsPerSecond,
			600,
			15000))
		: crl::time(std::clamp(
			700 + int(text.size()) * 35,
			900,
			3500));
	base::call_delayed(typingDelay, crl::guard(this, [=] {
		const auto current = _sendSequences.find(peerId.value);
		if (current == end(_sendSequences) || current->second != sequence) {
			return;
		}
		const auto draft = history->localDraft(MsgId(), PeerId());
		if (draft
			&& !Data::DraftIsNull(draft)
			&& draft->date
			&& draft->date + 15 >= base::unixtime::now()) {
			_session->sendProgressManager().cancelTyping(history);
			Settings::Instance().setLastStatus(
				u"Жду, пока владелец допечатает"_q);
			base::call_delayed(
				peerSettings.followupDelaySeconds * crl::time(1000),
				crl::guard(this, [=] {
					sendReplyPart(peerId, texts, index, sequence);
				}));
			return;
		}
		_session->sendProgressManager().cancelTyping(history);
		auto message = Api::MessageToSend(Api::SendAction(history));
		message.action.clearDraft = false;
		message.textWithTags.text = (*texts)[index];
		++_autoSentPending[peerId.value];
		_session->api().sendMessage(std::move(message));
		if (index + 1 < int(texts->size())) {
			const auto interMessageDelay = peerSettings.humanizeDelays
				? RandomBetween(
					peerSettings.interMessageMinMs,
					peerSettings.interMessageMaxMs)
				: 450;
			base::call_delayed(
				crl::time(interMessageDelay),
				crl::guard(this, [=] {
					sendReplyPart(peerId, texts, index + 1, sequence);
				}));
		} else {
			_sendSequences.erase(peerId.value);
			Settings::Instance().setLastStatus(u"Ответ отправлен"_q);
			promoteQueued(peerId);
		}
	}));
}

void Manager::clearPending(FullMsgId incomingId) {
	auto cleared = false;
	const auto pending = _pending.find(incomingId.peer.value);
	if (pending != end(_pending) && pending->second == incomingId) {
		_pending.erase(pending);
		_inFlight.erase(incomingId.peer.value);
		_replyLoadAttempts.erase(incomingId.peer.value);
		_requestAttempts.erase(incomingId.peer.value);
		_usingLocal.erase(incomingId.peer.value);
		_keyIndexes.erase(incomingId.peer.value);
		_generations.erase(incomingId.peer.value);
		_batchMessageCounts.erase(incomingId.peer.value);
		_batchStartedAt.erase(incomingId.peer.value);
		_lastIncomingAt.erase(incomingId.peer.value);
		_queuedLastIncomingAt.erase(incomingId.peer.value);
		if (_localReplyInFlight.has_value()
			&& *_localReplyInFlight == incomingId) {
			_localReplyInFlight.reset();
		}
		_localReplyQueued.erase(incomingId.peer.value);
		cleared = true;
	}
	if (cleared) {
		promoteQueued(incomingId.peer);
	}
}

void Manager::warmLocal() {
	const auto &settings = Settings::Instance();
	if (!settings.enabled()
		|| !settings.keepLocalLoaded()
		|| settings.providerMode() == ProviderMode::GeminiOnly
		|| settings.providerMode() == ProviderMode::GeminiWebBridgeOnly
		|| settings.localEndpoint().isEmpty()
		|| settings.localModel().isEmpty()) {
		return;
	}
	auto url = QUrl(settings.localEndpoint());
	url.setPath(u"/api/generate"_q);
	url.setQuery(QString());
	auto request = QNetworkRequest(url);
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	request.setTransferTimeout(180'000);
	const auto body = QByteArray::fromStdString(Json{
		{ "model", settings.localModel() },
		{ "prompt", "" },
		{ "stream", false },
		{ "keep_alive", -1 },
	}.dump());
	Settings::Instance().setLastStatus(u"Загружаю локальную модель в память"_q);
	const auto reply = _network->post(request, body);
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		crl::guard(this, [=] {
			const auto ok = reply->error() == QNetworkReply::NoError;
			reply->deleteLater();
			Settings::Instance().setLastStatus(ok
				? u"Локальная модель постоянно загружена"_q
				: u"Локальная модель пока недоступна"_q);
		}));
}

void Manager::sendToPeer(PeerId peerId, QString text) {
	text = text.trimmed();
	if (!peerId || text.isEmpty()) {
		return;
	}
	auto message = Api::MessageToSend(
		Api::SendAction(_session->data().history(peerId)));
	message.action.clearDraft = false;
	message.textWithTags.text = std::move(text);
	++_autoSentPending[peerId.value];
	_session->api().sendMessage(std::move(message));
}

bool Manager::handleControlMessage(not_null<HistoryItem*> item) {
	auto &settings = Settings::Instance();
	const auto controlPeerId = settings.summaryPeerId();
	if (!settings.enabled()
		|| !controlPeerId
		|| item->history()->peer->id != controlPeerId
		|| !item->isRegular()
		|| item->isDeleted()) {
		return false;
	}
	auto bytesLeft = int64(128) * 1024 * 1024;
	const auto message = PrepareMessage(item, true, true, bytesLeft);
	const auto text = item->originalText().text.trimmed();
	const auto lower = text.toLower();
	const auto hasMedia = !message.attachments.empty();
	if (lower.startsWith(u"/ai_help"_q)
		|| lower.startsWith(u"/task_help"_q)
		|| lower == u"помощь"_q
		|| lower == u"help"_q) {
		sendControlHelp(controlPeerId);
		return true;
	}
	if (lower.startsWith(u"/tasks"_q)
		|| lower.contains(u"список задач"_q)) {
		auto lines = QStringList();
		for (const auto &[id, task] : settings.scheduledTasks()) {
			const auto target = _session->data().peerLoaded(
				PeerId(PeerIdHelper(task.targetPeerId)));
			lines.push_back(
				id
				+ u" — "_q
				+ (target ? target->name() : task.targetName)
				+ u", "_q
				+ FormatTaskTime(task.nextRunAt)
				+ u", "_q
				+ RepeatText(task.intervalSeconds)
				+ u", запусков: "_q
				+ QString::number(task.runCount));
		}
		sendToPeer(
			controlPeerId,
			lines.isEmpty()
				? u"Активных задач нет."_q
				: u"Активные задачи:\n"_q + lines.join(u"\n"_q));
		return true;
	}
	const auto cancelRe = QRegularExpression(
		uR"(^\s*(?:/task_cancel|/cancel_task|отмени|удали)\s+([A-Za-z0-9_\-]+))"_q,
		QRegularExpression::CaseInsensitiveOption);
	if (const auto match = cancelRe.match(text); match.hasMatch()) {
		const auto id = match.captured(1).trimmed();
		const auto existed = settings.scheduledTasks().contains(id);
		settings.removeScheduledTask(id);
		sendToPeer(
			controlPeerId,
			existed
				? u"Задача отменена: "_q + id
				: u"Не нашёл задачу: "_q + id);
		return true;
	}
	if (!LooksLikeTaskCommand(text, hasMedia)) {
		return false;
	}
	const auto targetPeerId = ResolveTaskTarget(_session, text, controlPeerId);
	if (!targetPeerId.has_value()) {
		sendToPeer(
			controlPeerId,
			u"Не понял, кому ставить задачу. Укажи peer:id или @username.\n\n"
			u"Доступные цели:\n"_q
				+ KnownTargetsText(_session)
				+ u"\n\nПример:\n/task через 1 час peer:123 напиши го в ци6"_q);
		return true;
	}
	const auto peer = _session->data().peerLoaded(*targetPeerId);
	if (!peer) {
		sendToPeer(controlPeerId, u"Целевой чат сейчас не загружен."_q);
		return true;
	}
	const auto now = base::unixtime::now();
	auto prompt = CleanTaskPrompt(text);
	if (prompt.isEmpty() && hasMedia) {
		prompt = u"Отправь вложение естественно и коротко."_q;
	}
	const auto taskId = NewTaskId();
	auto task = ScheduledTask{
		.id = taskId,
		.enabled = true,
		.targetPeerId = targetPeerId->value,
		.controlPeerId = controlPeerId.value,
		.targetName = peer->name(),
		.prompt = prompt,
		.attachments = PersistTaskAttachments(taskId, message),
		.createdAt = now,
		.nextRunAt = ParseTaskNextRunAt(text, now),
		.intervalSeconds = ParseTaskIntervalSeconds(text),
		.runCount = 0,
		.maxRuns = 0,
		.lastStatus = u"planned"_q,
	};
	settings.upsertScheduledTask(task);
	sendToPeer(
		controlPeerId,
		u"Задача поставлена.\n"
		u"id: "_q + task.id
			+ u"\nкому: "_q + peer->name()
			+ u"\nкогда: "_q + FormatTaskTime(task.nextRunAt)
			+ u"\nповтор: "_q + RepeatText(task.intervalSeconds)
			+ u"\nфайлов: "_q + QString::number(task.attachments.size())
			+ u"\nтекст задачи: "_q
			+ (task.prompt.isEmpty() ? u"[только вложения]"_q : task.prompt));
	processScheduledTasks();
	return true;
}

void Manager::sendControlHelp(PeerId controlPeerId) {
	sendToPeer(
		controlPeerId,
		u"Команды задач:\n"
		u"/task через 1 час peer:123 напиши го в ци6\n"
		u"/task сейчас @username отправь эту фотку смешно\n"
		u"/task каждый день peer:123 отправляй эту картинку и пиши номер дня\n"
		u"/tasks — список задач\n"
		u"/task_cancel task_... — отменить\n\n"
		u"Файл/фото прикрепляй прямо к сообщению с задачей. AI сам "
		u"переформулирует текст перед отправкой."_q);
}

void Manager::requestBridgeBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done) {
	const auto peerSettings = Settings::Instance().peerSettings(peerId);
	if (peerSettings.bridgeEndpoint.isEmpty()) {
		if (done) {
			done(QString());
		}
		return;
	}
	auto request = QNetworkRequest(
		BridgeUrl(peerSettings.bridgeEndpoint, u"/v1/chat/completions"_q));
	AddBridgeHeaders(request);
	request.setTransferTimeout(std::max(
		180'000,
		peerSettings.localTimeoutSeconds * 1000));
	const auto history = _session->data().history(peerId);
	auto content = prompt;
	if (!Settings::Instance().instructions().isEmpty()) {
		content += u"\n\nОбщий стиль владельца:\n"_q
			+ Settings::Instance().instructions();
	}
	if (const auto summary = Memory::Instance().summary(peerId);
		!summary.isEmpty()) {
		content += u"\n\nКраткая память по этому человеку:\n"_q + summary;
	}
	const auto transcript = RecentTranscript(history, 120);
	if (!transcript.isEmpty()) {
		content += u"\n\nПоследняя переписка:\n"_q + transcript;
	}
	const auto body = QByteArray::fromStdString(Json{
		{ "model", BridgeModelId(peerSettings) },
		{ "profile_id", peerSettings.bridgeProfileName.trimmed() },
		{ "messages", Json::array({
			{
				{ "role", "system" },
				{ "content", u"Ты пишешь короткие запланированные "
					u"сообщения от имени владельца Telegram. Верни только "
					u"готовый текст. Если лучше несколькими сообщениями — "
					u"раздели через [NEXT_MESSAGE]."_q },
			},
			{
				{ "role", "user" },
				{ "content", content },
			},
		}) },
		{ "temperature", 0.8 },
		{ "max_tokens", peerSettings.backgroundMaxTokens },
		{ "metadata", {
			{ "project_id", Settings::Instance().bridgeProjectId() },
			{ "adapter", "ayugram_scheduled_task" },
			{ "telegramPeerId", QString::number(peerId.value) },
		} },
	}.dump());
	const auto reply = _network->post(request, body);
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		crl::guard(this, [=, done = std::move(done)]() mutable {
			const auto bytes = reply->readAll();
			const auto ok = reply->error() == QNetworkReply::NoError;
			reply->deleteLater();
			if (done) {
				done(ok ? ParseReply(bytes, false) : QString());
			}
		}));
}

void Manager::requestAnyBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done) {
	const auto peerSettings = Settings::Instance().peerSettings(peerId);
	if (peerSettings.providerMode == ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.bridgeEndpoint.isEmpty()) {
		requestBridgeBackground(peerId, std::move(prompt), std::move(done));
		return;
	}
	if (peerSettings.providerMode != ProviderMode::GeminiOnly
		&& peerSettings.providerMode != ProviderMode::GeminiWebBridgeOnly
		&& !peerSettings.localEndpoint.isEmpty()
		&& !peerSettings.localModel.isEmpty()) {
		requestLocalBackground(peerId, std::move(prompt), std::move(done));
		return;
	}
	if (done) {
		done(QString());
	}
}

bool Manager::sendScheduledMedia(
		PeerId peerId,
		const std::vector<TaskAttachment> &attachments,
		QString caption) {
	auto paths = QStringList();
	auto roundVideo = false;
	auto voice = false;
	for (const auto &attachment : attachments) {
		if (!QFileInfo(attachment.path).isFile()) {
			continue;
		}
		paths.push_back(attachment.path);
		const auto description = attachment.description.toLower();
		roundVideo = roundVideo
			|| description.contains(u"кружок"_q)
			|| attachment.name.contains(u"circle"_q, Qt::CaseInsensitive);
		voice = voice
			|| description.contains(u"голосовое"_q)
			|| attachment.name.contains(u"voice"_q, Qt::CaseInsensitive);
	}
	if (paths.isEmpty()) {
		return false;
	}
	auto list = Storage::PrepareMediaList(
		paths,
		st::sendMediaPreviewSize,
		_session->user()->isPremium());
	if (list.error != Ui::PreparedList::Error::None || list.files.empty()) {
		return false;
	}
	if (!caption.trimmed().isEmpty()) {
		list.files.back().caption.text = caption.trimmed();
	}
	auto type = SendMediaType::File;
	if (paths.size() == 1 && roundVideo) {
		type = SendMediaType::Round;
	} else if (paths.size() == 1 && voice) {
		type = SendMediaType::Audio;
	} else if (ranges::all_of(list.files, [](const Ui::PreparedFile &file) {
			return file.type == Ui::PreparedFile::Type::Photo
				|| file.type == Ui::PreparedFile::Type::Video;
		})) {
		type = SendMediaType::Photo;
	}
	auto action = Api::SendAction(_session->data().history(peerId));
	action.clearDraft = false;
	_autoSentPending[peerId.value] += std::max(1, int(paths.size()));
	_session->api().sendFiles(std::move(list), type, nullptr, action);
	return true;
}

void Manager::executeScheduledTask(QString taskId) {
	auto &settings = Settings::Instance();
	auto task = settings.scheduledTask(taskId);
	if (task.id.isEmpty()
		|| !task.enabled
		|| task.lastStatus == u"running"_q) {
		return;
	}
	const auto targetPeerId = PeerId(PeerIdHelper(task.targetPeerId));
	const auto controlPeerId = PeerId(PeerIdHelper(task.controlPeerId));
	const auto peer = _session->data().peerLoaded(targetPeerId);
	if (!targetPeerId || !controlPeerId || !peer) {
		task.lastStatus = u"waiting_for_peer"_q;
		task.nextRunAt = base::unixtime::now() + 60;
		settings.upsertScheduledTask(task);
		return;
	}
	task.lastStatus = u"running"_q;
	settings.upsertScheduledTask(task);
	const auto peerPrompt = settings.peerPrompt(targetPeerId);
	const auto summary = Memory::Instance().summary(targetPeerId);
	auto attachmentLines = QStringList();
	for (const auto &attachment : task.attachments) {
		attachmentLines.push_back(
			attachment.description.isEmpty()
				? QFileInfo(attachment.path).fileName()
				: attachment.description);
	}
	auto prompt = u"Нужно выполнить запланированную задачу и написать "
		u"сообщение в Telegram от имени владельца.\n"
		u"Кому: "_q + peer->name()
		+ u"\nНомер запуска этой задачи: "_q
		+ QString::number(task.runCount + 1)
		+ u"\nПовтор: "_q + RepeatText(task.intervalSeconds)
		+ u"\nЗадача владельца: "_q
		+ (task.prompt.isEmpty() ? u"[только вложения]"_q : task.prompt)
		+ u"\n\nПравила: не раскрывай, что писал AI; не выдумывай "
			u"договоренности; если есть вложения, верни подпись к ним или "
			u"короткое сопроводительное сообщение; если владелец просил "
			u"номер дня/попытки, используй номер запуска; верни только "
			u"готовый текст, без объяснений."_q;
	if (!attachmentLines.isEmpty()) {
		prompt += u"\nВложения к отправке:\n- "_q
			+ attachmentLines.join(u"\n- "_q);
	}
	if (!settings.instructions().isEmpty()) {
		prompt += u"\n\nОбщий стиль владельца:\n"_q
			+ settings.instructions();
	}
	if (!peerPrompt.isEmpty()) {
		prompt += u"\n\nПравила только для этого чата:\n"_q + peerPrompt;
	}
	if (!summary.isEmpty()) {
		prompt += u"\n\nКраткая память по этому человеку:\n"_q + summary;
	}
	requestAnyBackground(
		targetPeerId,
		std::move(prompt),
		crl::guard(this, [=](QString result) {
			auto current = Settings::Instance().scheduledTask(taskId);
			if (current.id.isEmpty()) {
				return;
			}
			result = result.trimmed();
			if (result.isEmpty()
				|| result.compare(
					u"[NO_REPLY]"_q,
					Qt::CaseInsensitive) == 0) {
				result = current.prompt.trimmed();
			}
			if (result.isEmpty()) {
				result = current.attachments.empty()
					? u" "_q
					: u""_q;
			}
			auto parts = SplitReplies(result);
			if (parts.empty() && !result.trimmed().isEmpty()) {
				parts.push_back(result.trimmed());
			}
			auto sentMedia = false;
			if (!current.attachments.empty()) {
				const auto caption = parts.empty() ? QString() : parts.front();
				sentMedia = sendScheduledMedia(
					targetPeerId,
					current.attachments,
					caption);
				if (!parts.empty()) {
					parts.erase(begin(parts));
				}
			}
			if (!parts.empty()) {
				const auto sequence = ++_sendSequences[targetPeerId.value];
				sendReplyPart(
					targetPeerId,
					std::make_shared<std::vector<QString>>(std::move(parts)),
					0,
					sequence);
			} else if (!sentMedia && current.attachments.empty()) {
				Settings::Instance().setLastStatus(
					u"Запланированная задача не дала текста"_q);
			}
			const auto now = base::unixtime::now();
			++current.runCount;
			current.lastRunAt = now;
			current.lastStatus = sentMedia || !result.trimmed().isEmpty()
				? u"sent"_q
				: u"empty"_q;
			if (current.intervalSeconds > 0
				&& (!current.maxRuns || current.runCount < current.maxRuns)) {
				current.nextRunAt = now + current.intervalSeconds;
				Settings::Instance().upsertScheduledTask(current);
				sendToPeer(
					controlPeerId,
					u"Задача выполнена: "_q
						+ current.id
						+ u"\nкому: "_q
						+ (peer ? peer->name() : current.targetName)
						+ u"\nследующий запуск: "_q
						+ FormatTaskTime(current.nextRunAt));
			} else {
				Settings::Instance().removeScheduledTask(current.id);
				sendToPeer(
					controlPeerId,
					u"Задача выполнена и закрыта: "_q
						+ current.id
						+ u"\nкому: "_q
						+ (peer ? peer->name() : current.targetName));
			}
		}));
}

void Manager::processScheduledTasks() {
	const auto &settings = Settings::Instance();
	if (!settings.enabled()) {
		return;
	}
	const auto now = base::unixtime::now();
	auto due = QStringList();
	for (const auto &[id, task] : settings.scheduledTasks()) {
		if (!task.enabled
			|| !task.nextRunAt
			|| task.nextRunAt > now
			|| task.lastStatus == u"running"_q) {
			continue;
		}
		const auto peerId = PeerId(PeerIdHelper(task.targetPeerId));
		if (_pending.contains(peerId.value)
			|| _inFlight.contains(peerId.value)
			|| _sendSequences.contains(peerId.value)) {
			continue;
		}
		due.push_back(id);
		if (due.size() >= 3) {
			break;
		}
	}
	for (const auto &id : due) {
		executeScheduledTask(id);
	}
}

void Manager::sendImportantSummary(not_null<HistoryItem*> item) {
	auto &settings = Settings::Instance();
	const auto summaryPeer = settings.summaryPeerId();
	if (!settings.enabled()
		|| !summaryPeer
		|| summaryPeer == item->history()->peer->id
		|| settings.importantTopics().trimmed().isEmpty()
		|| _importantSent.contains(item->fullId())) {
		return;
	}
	const auto text = item->originalText().text.trimmed();
	if (!MatchesTopics(text, settings.importantTopics())) {
		return;
	}
	_importantSent.insert(item->fullId());
	sendToPeer(
		summaryPeer,
		u"Важное от "_q
			+ item->history()->peer->name()
			+ u":\n"_q
			+ (text.isEmpty() ? u"[медиа или файл]"_q : text));
}

void Manager::requestLocalBackground(
		PeerId peerId,
		QString prompt,
		Fn<void(QString)> done) {
	const auto &settings = Settings::Instance();
	const auto peerSettings = settings.peerSettings(peerId);
	if (peerSettings.providerMode == ProviderMode::GeminiOnly
		|| peerSettings.providerMode == ProviderMode::GeminiWebBridgeOnly
		|| peerSettings.localEndpoint.isEmpty()
		|| peerSettings.localModel.isEmpty()) {
		if (done) {
			done(QString());
		}
		return;
	}
	const auto key = QString::number(peerId.value)
		+ u":"_q
		+ prompt.left(64);
	if (!_backgroundTaskKeys.insert(key).second) {
		if (done) {
			done(QString());
		}
		return;
	}
	_backgroundQueue.push_back({
		.key = key,
		.peerId = peerId,
		.prompt = std::move(prompt),
		.done = std::move(done),
	});
	Settings::Instance().setLastStatus(
		u"Фоновая AI-задача сохранена в очереди"_q);
	processLocalQueue();
}

void Manager::enqueueLocalReply(PeerId peerId) {
	if (_localReplyQueued.insert(peerId.value).second) {
		_localReplyQueue.push_back(peerId.value);
	}
	if (_activeBackgroundReply) {
		_backgroundPreempted = true;
		_activeBackgroundReply->abort();
	}
	Settings::Instance().setLastStatus(
		u"Локальная модель занята, ответ сохранён в очереди"_q);
}

void Manager::processLocalQueue() {
	if (_localReplyInFlight.has_value() || !_backgroundInFlight.empty()) {
		return;
	}
	while (!_localReplyQueue.empty()) {
		const auto rawPeerId = _localReplyQueue.front();
		_localReplyQueue.pop_front();
		_localReplyQueued.erase(rawPeerId);
		const auto pending = _pending.find(rawPeerId);
		if (pending == end(_pending)) {
			continue;
		}
		requestReply(pending->second);
		if (_localReplyInFlight.has_value()) {
			return;
		}
	}
	if (_backgroundQueue.empty()) {
		return;
	}
	auto task = std::move(_backgroundQueue.front());
	_backgroundQueue.pop_front();
	_activeBackgroundTask = std::move(task);
	const auto taskKey = _activeBackgroundTask->key;
	const auto peerId = _activeBackgroundTask->peerId;
	auto prompt = _activeBackgroundTask->prompt;
	const auto &settings = Settings::Instance();
	const auto peerSettings = settings.peerSettings(peerId);
	Settings::Instance().setLastStatus(
		u"Локальная модель выполняет фоновую задачу"_q);
	const auto history = _session->data().history(peerId);
	const auto transcript = RecentTranscript(history, 100);
	if (transcript.isEmpty()) {
		auto done = _activeBackgroundTask.has_value()
			? std::move(_activeBackgroundTask->done)
			: Fn<void(QString)>();
		_backgroundTaskKeys.erase(taskKey);
		_activeBackgroundTask.reset();
		if (done) {
			done(QString());
		}
		processLocalQueue();
		return;
	}
	if (!settings.instructions().isEmpty()) {
		prompt += u"\nДополнительный профиль стиля владельца:\n"_q
			+ settings.instructions();
	}
	if (const auto summary = Memory::Instance().summary(peerId);
		!summary.isEmpty()) {
		prompt += u"\nКраткая долговременная сводка общения:\n"_q
			+ summary;
	}
	auto request = QNetworkRequest(OllamaChatUrl(peerSettings.localEndpoint));
	request.setHeader(
		QNetworkRequest::ContentTypeHeader,
		u"application/json"_q);
	request.setTransferTimeout(std::max(
		60'000,
		peerSettings.localTimeoutSeconds * 1000));
	const auto body = QByteArray::fromStdString(Json{
		{ "model", peerSettings.localModel },
		{ "messages", Json::array({
			{
				{ "role", "system" },
				{ "content", prompt },
			},
			{
				{ "role", "user" },
				{ "content", transcript },
			},
		}) },
		{ "stream", false },
		{ "think", peerSettings.localThinking },
		{ "options", {
			{ "temperature", 0.7 },
			{ "num_predict", peerSettings.backgroundMaxTokens },
		} },
		{ "keep_alive", -1 },
	}.dump());
	_backgroundInFlight.insert(peerId.value);
	const auto reply = _network->post(request, body);
	_activeBackgroundReply = reply;
	_backgroundPreempted = false;
	const auto weakReply = QPointer<QNetworkReply>(reply);
	const auto timeout = std::max(
		180'000,
		peerSettings.localTimeoutSeconds * 1000);
	base::call_delayed(timeout, crl::guard(this, [=] {
		if (weakReply && !weakReply->isFinished()) {
			weakReply->abort();
		}
	}));
	QObject::connect(
		reply,
		&QNetworkReply::finished,
		reply,
		crl::guard(this, [=] {
			const auto bytes = reply->readAll();
			const auto ok = reply->error() == QNetworkReply::NoError;
			reply->deleteLater();
			if (_activeBackgroundReply == reply) {
				_activeBackgroundReply = nullptr;
			}
			_backgroundInFlight.erase(peerId.value);
			if (_backgroundPreempted && _activeBackgroundTask.has_value()) {
				_backgroundPreempted = false;
				_backgroundQueue.push_back(
					std::move(*_activeBackgroundTask));
				_activeBackgroundTask.reset();
				Settings::Instance().setLastStatus(
					u"Фоновая задача отложена ради обычного ответа"_q);
				processLocalQueue();
				return;
			}
			_backgroundTaskKeys.erase(taskKey);
			auto done = _activeBackgroundTask.has_value()
				? std::move(_activeBackgroundTask->done)
				: Fn<void(QString)>();
			_activeBackgroundTask.reset();
			Settings::Instance().setLastStatus(ok
				? u"Фоновая AI-задача завершена"_q
				: u"Фоновая AI-задача завершилась с ошибкой"_q);
			if (done) {
				done(ok ? ParseOllamaReply(bytes) : QString());
			}
			processLocalQueue();
		}));
}

void Manager::requestDailySummary(PeerId peerId) {
	auto &settings = Settings::Instance();
	const auto summaryPeer = settings.summaryPeerId();
	const auto peer = _session->data().peerLoaded(peerId);
	if (!summaryPeer || !peer) {
		return;
	}
	requestAnyBackground(
		peerId,
		u"Составь краткую практичную сводку общения владельца аккаунта "
		u"с этим человеком. Укажи важные факты, договорённости, планы, "
		u"интересы и незакрытые вопросы. Не выдумывай факты. Пиши по-русски "
		u"коротко, без приветствия и без упоминания AI."_q,
		crl::guard(this, [=](QString result) {
			result = result.trimmed();
			if (result.isEmpty()) {
				return;
			}
			Memory::Instance().setSummary(peerId, result);
			Settings::Instance().setLastSummaryAt(
				peerId,
				base::unixtime::now());
			sendToPeer(
				summaryPeer,
				u"Сводка: "_q + peer->name() + u"\n"_q + result);
		}));
}

void Manager::requestInitiative(PeerId peerId) {
	auto &settings = Settings::Instance();
	const auto peer = _session->data().peerLoaded(peerId);
	if (!peer) {
		return;
	}
	const auto value = settings.initiative(peerId);
	const auto peerPrompt = settings.peerPrompt(peerId);
	requestAnyBackground(
		peerId,
		u"Реши, уместно ли владельцу аккаунта самому сейчас написать "
		u"этому человеку. Разрешённые темы инициативы: "_q
			+ value.topics
			+ u". Учитывай контекст и стиль владельца. Если писать сейчас "
				u"неуместно, верни ровно [NO_REPLY]. Если уместно, верни "
				u"только готовое короткое сообщение от имени владельца. "
				u"Можно вернуть несколько сообщений через [NEXT_MESSAGE]."_q
			+ (peerPrompt.isEmpty()
				? QString()
				: u"\nПравила только для этого чата:\n"_q + peerPrompt),
		crl::guard(this, [=](QString result) {
			result = result.trimmed();
			if (result.isEmpty()
				|| result.compare(
					u"[NO_REPLY]"_q,
					Qt::CaseInsensitive) == 0) {
				return;
			}
			auto current = Settings::Instance().initiative(peerId);
			const auto day = QDate::currentDate().toJulianDay();
			if (current.sentDay != day) {
				current.sentDay = day;
				current.sentToday = 0;
			}
			current.lastSentAt = base::unixtime::now();
			++current.sentToday;
			Settings::Instance().setInitiative(peerId, current);
			auto texts = SplitReplies(std::move(result));
			if (!texts.empty()) {
				const auto sequence = ++_sendSequences[peerId.value];
				sendReplyPart(
					peerId,
					std::make_shared<std::vector<QString>>(
						std::move(texts)),
					0,
					sequence);
			}
		}));
}

void Manager::indexHistory(PeerId peerId, MsgId offsetId, int page) {
	auto &memory = Memory::Instance();
	if (memory.fullyIndexed(peerId)) {
		_indexing.erase(peerId.value);
		return;
	}
	const auto peer = _session->data().peerLoaded(peerId);
	if (!peer) {
		_indexing.erase(peerId.value);
		return;
	}
	_indexing.insert(peerId.value);
	constexpr auto kPageSize = 100;
	auto request = MTPmessages_GetHistory(
		peer->input(),
		MTP_int(offsetId.bare),
		MTP_int(0),
		MTP_int(0),
		MTP_int(kPageSize),
		MTP_int(0),
		MTP_int(0),
		MTP_long(0));
	_session->api().request(std::move(request)).done(
		crl::guard(this, [=](const Api::HistoryRequestResult &result) {
			const auto parsed = Api::ParseHistoryResult(
				peer,
				offsetId,
				Data::LoadDirection::Before,
				result);
			auto minId = MsgId();
			for (const auto id : parsed.messageIds) {
				if (!minId || id < minId) {
					minId = id;
				}
				if (const auto item = _session->data().message(
						FullMsgId(peerId, id))) {
					Memory::Instance().observe(item);
				}
			}
			Memory::Instance().save();
			if (parsed.messageIds.size() < kPageSize
				|| !minId
				|| page >= 199) {
				Memory::Instance().markFullyIndexed(peerId);
				_indexing.erase(peerId.value);
				Settings::Instance().setLastStatus(
					u"Полная переписка проиндексирована локально"_q);
				return;
			}
			Settings::Instance().setLastStatus(
				u"Индексирую полную переписку: "_q
				+ QString::number((page + 1) * kPageSize)
				+ u" сообщений"_q);
			base::call_delayed(
				crl::time(250),
				crl::guard(this, [=] {
					indexHistory(peerId, minId - MsgId(1), page + 1);
				}));
		})
	).fail(crl::guard(this, [=](const MTP::Error &) {
		_indexing.erase(peerId.value);
		Settings::Instance().setLastStatus(
			u"Индексация истории временно приостановлена"_q);
	})).send();
}

void Manager::backgroundTick() {
	const auto &settings = Settings::Instance();
	if (!settings.enabled()) {
		return;
	}
	processScheduledTasks();
	const auto now = base::unixtime::now();
	const auto day = QDate::currentDate().toJulianDay();
	if (_indexing.empty()) {
		for (const auto &[rawPeerId, mode] : settings.peerModes()) {
			const auto peerId = PeerId(PeerIdHelper(rawPeerId));
			if (mode != Mode::Off
				&& settings.peerSettings(peerId).smartMemory
				&& !Memory::Instance().fullyIndexed(peerId)
				&& _session->data().peerLoaded(peerId)) {
				indexHistory(peerId);
				break;
			}
		}
	}
	if (const auto summaryPeer = settings.summaryPeerId(); summaryPeer) {
		for (const auto &[rawPeerId, mode] : settings.peerModes()) {
			const auto peerId = PeerId(PeerIdHelper(rawPeerId));
			const auto peer = _session->data().peerLoaded(peerId);
			if (!peer || mode == Mode::Off || !peer->asUser()) {
				continue;
			}
			const auto history = _session->data().history(peerId);
			const auto last = LastRegular(history);
			if (!last
				|| last->date() <= settings.lastSummaryAt(peerId)
				|| now - settings.lastSummaryAt(peerId)
					< settings.summaryEveryHours() * 60 * 60) {
				continue;
			}
			requestDailySummary(peerId);
		}
	}
	for (const auto &[rawPeerId, stored] : settings.initiatives()) {
		const auto peerId = PeerId(PeerIdHelper(rawPeerId));
		auto value = stored;
		if (!value.enabled
			|| value.topics.trimmed().isEmpty()
			|| InQuietHours(value)) {
			continue;
		}
		if (value.sentDay != day) {
			value.sentDay = day;
			value.sentToday = 0;
			Settings::Instance().setInitiative(peerId, value);
		}
		if (value.sentToday >= value.dailyLimit) {
			continue;
		}
		const auto peer = _session->data().peerLoaded(peerId);
		if (!peer || !peer->asUser()) {
			continue;
		}
		const auto history = _session->data().history(peerId);
		const auto last = LastRegular(history);
		if (!last) {
			continue;
		}
		const auto baseline = std::max(value.lastSentAt, last->date());
		if (now - baseline < value.intervalHours * 60 * 60) {
			continue;
		}
		if (last->out() && value.lastSentAt >= LastIncomingDate(history)) {
			continue;
		}
		requestInitiative(peerId);
	}
}

} // namespace Ayu::AiReply
