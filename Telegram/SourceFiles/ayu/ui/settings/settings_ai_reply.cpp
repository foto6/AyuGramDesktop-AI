// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#include "ayu/ui/settings/settings_ai_reply.h"

#include "ayu/features/ai_reply/ai_reply_settings.h"
#include "ayu/ui/settings/ayu_builder.h"
#include "ayu/ui/settings/settings_main.h"
#include "settings/cloud_password/settings_cloud_password_common.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
#include "ui/layers/generic_box.h"
#include "ui/vertical_list.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QDesktopServices>

#include <array>

#include "styles/style_menu_icons.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"

namespace Settings {
namespace {

using namespace AyuBuilder;
using namespace Builder;

[[nodiscard]] rpl::producer<QString> Text(QString value) {
	return rpl::single(std::move(value));
}

[[nodiscard]] QString CompactLabel(QString value, int maxLength = 34) {
	value = value.simplified();
	if (value.isEmpty()) {
		return u"Не настроено"_q;
	}
	if (value.size() <= maxLength) {
		return value;
	}
	const auto keep = (maxLength > 3) ? (maxLength - 3) : maxLength;
	return value.left(keep) + u"..."_q;
}

void AddBoxHint(not_null<Ui::GenericBox*> box, QString text) {
	Ui::AddSkip(box->verticalLayout());
	Ui::AddDividerText(box->verticalLayout(), Text(std::move(text)));
	Ui::AddSkip(box->verticalLayout());
}

void AddBoxSection(not_null<Ui::GenericBox*> box, QString title) {
	Ui::AddSkip(box->verticalLayout());
	Ui::AddSubsectionTitle(box->verticalLayout(), Text(std::move(title)));
}

not_null<Ui::SettingsButton*> AddBoxAction(
		not_null<Ui::GenericBox*> box,
		QString title,
		IconDescriptor icon,
		Fn<void()> callback) {
	const auto &buttonStyle = icon.icon
		? st::settingsButton
		: st::settingsButtonNoIcon;
	const auto button = box->verticalLayout()->add(CreateButtonWithIcon(
		box->verticalLayout(),
		Text(std::move(title)),
		buttonStyle,
		std::move(icon)));
	button->addClickHandler(std::move(callback));
	return button;
}

void ConfigureBox(not_null<Ui::GenericBox*> box) {
	auto &settings = Ayu::AiReply::Settings::Instance();
	box->setTitle(Text(u"Подключение AI"_q));
	AddBoxHint(
		box,
		u"Здесь задаётся общий источник ответов. Для отдельных людей "
		u"можно переопределить модель и профиль из меню чата."_q);

	AddBoxSection(box, u"Локальная модель"_q);
	const auto localEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес локальной Ollama"_q),
		settings.localEndpoint());
	const auto localModel = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Локальная модель"_q),
		settings.localModel());

	AddBoxSection(box, u"AI Web-мост"_q);
	const auto bridgeEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес AI Web-моста"_q),
		settings.bridgeEndpoint());
	const auto bridgeApiToken = CloudPassword::AddPasswordField(
		box->verticalLayout(),
		Text(u"API-токен AI Web-моста"_q),
		settings.bridgeApiToken());
	const auto bridgeProjectId = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Project ID в AI Web-мосте"_q),
		settings.bridgeProjectId());
	const auto bridgeProfileName = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"AI Web-профиль по имени или ID"_q),
		settings.bridgeProfileName());

	AddBoxSection(box, u"Лимиты"_q);
	const auto localTimeout = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Таймаут локалки, секунд"_q),
		QString::number(settings.localTimeoutSeconds()));
	const auto replyMaxTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов обычного ответа"_q),
		QString::number(settings.replyMaxTokens()));
	const auto backgroundMaxTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов сводок и инициативы"_q),
		QString::number(settings.backgroundMaxTokens()));

	AddBoxSection(box, u"OpenAI-совместимое облако"_q);
	const auto endpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес облачного OpenAI-совместимого API"_q),
		settings.endpoint());
	const auto model = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Модель: chatgpt-web/gemini-web или API-модель"_q),
		settings.model());
	auto keysText = QString();
	for (const auto &key : settings.apiKeys()) {
		if (!keysText.isEmpty()) {
			keysText += u"; "_q;
		}
		keysText += key;
	}
	const auto apiKeys = CloudPassword::AddPasswordField(
		box->verticalLayout(),
		Text(u"Облачные API-ключи через точку с запятой"_q),
		keysText);

	AddBoxSection(box, u"Стиль"_q);
	const auto instructions = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::settingLocalPasscodeInputField,
			Ui::InputField::Mode::MultiLine,
			Text(u"Дополнительные инструкции по стилю"_q),
			settings.instructions()),
		style::al_top);

	const auto save = [=] {
		auto &settings = Ayu::AiReply::Settings::Instance();
		settings.setLocalEndpoint(localEndpoint->getLastText().trimmed());
		settings.setLocalModel(localModel->getLastText().trimmed());
		settings.setBridgeEndpoint(bridgeEndpoint->getLastText().trimmed());
		settings.setBridgeApiToken(bridgeApiToken->getLastText().trimmed());
		settings.setBridgeProjectId(bridgeProjectId->getLastText().trimmed());
		settings.setBridgeProfileName(
			bridgeProfileName->getLastText().trimmed());
		settings.setLocalTimeoutSeconds(
			localTimeout->getLastText().toInt());
		settings.setReplyMaxTokens(
			replyMaxTokens->getLastText().toInt());
		settings.setBackgroundMaxTokens(
			backgroundMaxTokens->getLastText().toInt());
		settings.setEndpoint(endpoint->getLastText().trimmed());
		settings.setModel(model->getLastText().trimmed());
		auto keys = std::vector<QString>();
		for (auto key : apiKeys->getLastText().split(
				u';',
				Qt::SkipEmptyParts)) {
			keys.push_back(key.trimmed());
		}
		settings.setApiKeys(std::move(keys));
		settings.setInstructions(instructions->getLastText().trimmed());
		box->closeBox();
	};
	box->addButton(Text(u"Сохранить"_q), save);
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		localEndpoint->setFocusFast();
	});
}

void ConfigureLimitsBox(not_null<Ui::GenericBox*> box) {
	auto &settings = Ayu::AiReply::Settings::Instance();
	box->setTitle(Text(u"Лимиты и таймауты"_q));
	AddBoxHint(
		box,
		u"Эти значения управляют тем, когда AI начинает думать, сколько "
		u"сообщений берёт в контекст и как долго имитирует живую печать."_q);

	const auto localTimeout = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Таймаут локалки, секунд"_q),
		QString::number(settings.localTimeoutSeconds()));
	const auto history = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Последних сообщений в контексте, 5-400"_q),
		QString::number(settings.historyMessages()));
	AddBoxSection(box, u"Ожидание входящих сообщений"_q);
	const auto burstMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: минимум секунд"_q),
		QString::number(settings.burstDelayMinSeconds()));
	const auto burstMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: максимум секунд"_q),
		QString::number(settings.burstDelayMaxSeconds()));
	const auto batchMessages = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Размер пачки / медиа в контексте"_q),
		QString::number(settings.batchMaxMessages()));
	const auto batchWait = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Аварийно отправить, если нет тишины N секунд"_q),
		QString::number(settings.batchMaxWaitSeconds()));
	const auto incomingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Задержка перед AI после последнего сообщения, секунд"_q),
		QString::number(settings.incomingIdleSeconds()));
	const auto ownerTypingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Не отвечать, если ты печатал последние N секунд"_q),
		QString::number(settings.ownerTypingIdleSeconds()));

	AddBoxSection(box, u"Отправка ответа"_q);
	const auto followupDelay = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза перед следующей пачкой, секунд"_q),
		QString::number(settings.followupDelaySeconds()));
	const auto typingSpeed = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Скорость печати, символов в секунду"_q),
		QString::number(settings.typingCharsPerSecond()));
	const auto interMessageMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: минимум мс"_q),
		QString::number(settings.interMessageMinMs()));
	const auto interMessageMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: максимум мс"_q),
		QString::number(settings.interMessageMaxMs()));
	const auto replyMaxTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов обычного ответа"_q),
		QString::number(settings.replyMaxTokens()));
	const auto backgroundMaxTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов сводок и инициативы"_q),
		QString::number(settings.backgroundMaxTokens()));

	box->addButton(Text(u"Сохранить"_q), [=] {
		auto &settings = Ayu::AiReply::Settings::Instance();
		settings.setLocalTimeoutSeconds(
			localTimeout->getLastText().toInt());
		settings.setHistoryMessages(history->getLastText().toInt());
		settings.setBurstDelayMinSeconds(burstMin->getLastText().toInt());
		settings.setBurstDelayMaxSeconds(burstMax->getLastText().toInt());
		settings.setBatchMaxMessages(batchMessages->getLastText().toInt());
		settings.setBatchMaxWaitSeconds(batchWait->getLastText().toInt());
		settings.setIncomingIdleSeconds(
			incomingIdle->getLastText().toInt());
		settings.setOwnerTypingIdleSeconds(
			ownerTypingIdle->getLastText().toInt());
		settings.setFollowupDelaySeconds(followupDelay->getLastText().toInt());
		settings.setTypingCharsPerSecond(typingSpeed->getLastText().toInt());
		settings.setInterMessageMinMs(interMessageMin->getLastText().toInt());
		settings.setInterMessageMaxMs(interMessageMax->getLastText().toInt());
		settings.setReplyMaxTokens(
			replyMaxTokens->getLastText().toInt());
		settings.setBackgroundMaxTokens(
			backgroundMaxTokens->getLastText().toInt());
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		localTimeout->setFocusFast();
	});
}

void ConfigureSummaryBox(not_null<Ui::GenericBox*> box) {
	auto &settings = Ayu::AiReply::Settings::Instance();
	box->setTitle(Text(u"Сводки и важные события"_q));
	AddBoxHint(
		box,
		u"Группа для сводок выбирается из меню нужного чата. Здесь остаются "
		u"только частота и темы, которые надо замечать сразу."_q);
	const auto interval = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Обычная сводка каждые N часов"_q),
		QString::number(settings.summaryEveryHours()));
	const auto topics = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::settingLocalPasscodeInputField,
			Ui::InputField::Mode::MultiLine,
			Text(u"Темы для немедленного уведомления через запятую"_q),
			settings.importantTopics()),
		style::al_top);
	box->addButton(Text(u"Сохранить"_q), [=] {
		auto &settings = Ayu::AiReply::Settings::Instance();
		settings.setSummaryEveryHours(interval->getLastText().toInt());
		settings.setImportantTopics(topics->getLastText().trimmed());
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
}

void BuildSettings(SectionBuilder &builder) {
	auto ayu = AyuSectionBuilder(builder);
	const auto controller = builder.controller();
	const auto &settings = Ayu::AiReply::Settings::Instance();

	builder.addSubsectionTitle(Text(u"AI-ответчик"_q));
	builder.addDividerText(Text(
		u"Главный экран оставлен коротким: включение, стиль, приватность, "
		u"задержки и переходы в подробные окна."_q));
	ayu.addToggle({
		.id = u"ayu/aiReply/enabled"_q,
		.title = Text(u"Включить AI-ответчик"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().enabled();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setEnabled(value);
		},
		.icon = { &st::menuIconBot },
	});

	ayu.addSectionDivider();
	builder.addSubsectionTitle(Text(u"Стиль и память"_q));
	ayu.addToggle({
		.id = u"ayu/aiReply/learnFromHistory"_q,
		.title = Text(u"Подражать моему стилю из переписки"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().learnFromHistory();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setLearnFromHistory(value);
		},
		.icon = { &st::menuIconChats },
	});
	ayu.addToggle({
		.id = u"ayu/aiReply/smartMemory"_q,
		.title = Text(u"Умная локальная память переписок"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().smartMemory();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setSmartMemory(value);
		},
		.icon = { &st::menuIconArchive },
	});

	ayu.addSectionDivider();
	builder.addSubsectionTitle(Text(u"Медиа и приватность"_q));
	ayu.addToggle({
		.id = u"ayu/aiReply/includeMedia"_q,
		.title = Text(u"Передавать AI скачанные медиа и файлы"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().includeMedia();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setIncludeMedia(value);
		},
		.icon = { &st::menuIconFile },
	});
	ayu.addToggle({
		.id = u"ayu/aiReply/protectSensitiveTopics"_q,
		.title = Text(u"Чувствительные темы оставлять черновиком"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().protectSensitiveTopics();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setProtectSensitiveTopics(value);
		},
		.icon = { &st::menuIconSettings },
	});

	ayu.addSectionDivider();
	builder.addSubsectionTitle(Text(u"Задержки и локальная модель"_q));
	ayu.addToggle({
		.id = u"ayu/aiReply/humanizeDelays"_q,
		.title = Text(u"Человеческие случайные задержки"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().humanizeDelays();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setHumanizeDelays(value);
		},
		.icon = { &st::menuIconSchedule },
	});
	ayu.addToggle({
		.id = u"ayu/aiReply/keepLocalLoaded"_q,
		.title = Text(u"Постоянно держать локальную модель в памяти"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().keepLocalLoaded();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setKeepLocalLoaded(value);
		},
		.icon = { &st::menuIconBot },
	});
	ayu.addToggle({
		.id = u"ayu/aiReply/localThinking"_q,
		.title = Text(u"Размышления локальной модели (медленнее)"_q),
		.getter = [] {
			return Ayu::AiReply::Settings::Instance().localThinking();
		},
		.setter = [](bool value) {
			Ayu::AiReply::Settings::Instance().setLocalThinking(value);
		},
		.icon = { &st::menuIconBot },
	});

	const auto delays = std::array{ 1, 5, 10, 15, 20, 30 };
	const auto currentDelay = ranges::find(delays, settings.replyDelaySeconds());
	ayu.addChooseButton({
		.id = u"ayu/aiReply/delay"_q,
		.title = Text(u"Фиксированная задержка без очеловечивания"_q),
		.boxTitle = Text(u"Фиксированная задержка без очеловечивания"_q),
		.initialSelection = (currentDelay == end(delays))
			? 1
			: int(currentDelay - begin(delays)),
		.options = {
			u"1 секунда"_q,
			u"5 секунд"_q,
			u"10 секунд"_q,
			u"15 секунд"_q,
			u"20 секунд"_q,
			u"30 секунд"_q,
		},
		.setter = [](int index) {
			static constexpr auto kValues = std::array{ 1, 5, 10, 15, 20, 30 };
			Ayu::AiReply::Settings::Instance().setReplyDelaySeconds(
				kValues[index]);
		},
		.icon = { &st::menuIconSchedule },
	});

	ayu.addSectionDivider();
	builder.addSubsectionTitle(Text(u"Подключение и управление"_q));
	const auto provider = settings.providerMode();
	const auto connectionLabel
		= provider == Ayu::AiReply::ProviderMode::GeminiWebBridgeOnly
		? CompactLabel(settings.bridgeEndpoint())
		: CompactLabel(settings.model());
	ayu.addChooseButton({
		.id = u"ayu/aiReply/providerMode"_q,
		.title = Text(u"Режим провайдеров"_q),
		.boxTitle = Text(u"Режим провайдеров"_q),
		.initialSelection = int(provider),
		.options = {
			u"Локалка, затем облако"_q,
			u"Только локалка"_q,
			u"Только облако"_q,
			u"AI Web-мост: Gemini / ChatGPT"_q,
		},
		.setter = [](int index) {
			Ayu::AiReply::Settings::Instance().setProviderMode(
				Ayu::AiReply::ProviderMode(index));
		},
		.icon = { &st::menuIconBot },
	});

	ayu.addSectionDivider();
	builder.addButton({
		.id = u"ayu/aiReply/limits"_q,
		.title = Text(u"Лимиты и таймауты"_q),
		.icon = { &st::menuIconSchedule },
		.label = Text(QString::number(settings.localTimeoutSeconds())
			+ u"с / "_q
			+ QString::number(settings.historyMessages())
			+ u" соо / "_q
			+ QString::number(settings.incomingIdleSeconds())
			+ u"с тишины"_q),
		.onClick = [=] {
			controller->show(Box(ConfigureLimitsBox));
		},
	});
	builder.addButton({
		.id = u"ayu/aiReply/provider"_q,
		.title = Text(u"Подключение и модель"_q),
		.icon = { &st::menuIconSettings },
		.label = Text(connectionLabel),
		.onClick = [=] {
			controller->show(Box(ConfigureBox));
		},
	});
	builder.addButton({
		.id = u"ayu/aiReply/coordinator"_q,
		.title = Text(u"Люди, факты и приватность"_q),
		.icon = { &st::menuIconArchive },
		.label = Text(u"Открыть мост"_q),
		.onClick = [=] {
			QDesktopServices::openUrl(settings.bridgeEndpoint());
		},
	});
	builder.addButton({
		.id = u"ayu/aiReply/summaries"_q,
		.title = Text(u"Сводки и важные события"_q),
		.icon = { &st::menuIconArchive },
		.label = Text(settings.summaryPeerId()
			? u"Группа выбрана"_q
			: u"Группа не выбрана"_q),
		.onClick = [=] {
			controller->show(Box(ConfigureSummaryBox));
		},
	});
	builder.addSkip();
	builder.addDividerText(Text(
		u"В личном чате: AyuGram > AI-ответчик. Там задаются режим, "
		u"пресет, промпт, модель, задержки и инициатива именно для этого человека."_q));
	builder.addDividerText(Text(
		u"AI Web-мост запускается отдельно через START.cmd. AyuGram только "
		u"подключается к его публичному API и не хранит браузерные профили внутри себя."_q));
	builder.addDividerText(Text(
		u"Последний статус: "_q + settings.lastStatus()));
}

const auto kMeta = BuildHelper({
	.id = AyuAiReply::Id(),
	.parentId = AyuMain::Id(),
	.title = u"AI-ответчик"_q,
	.icon = &st::menuIconBot,
}, [](SectionBuilder &builder) {
	builder.addSkip();
	BuildSettings(builder);
	builder.addSkip();
});

} // namespace

rpl::producer<QString> AyuAiReply::title() {
	return Text(u"AI-ответчик"_q);
}

AyuAiReply::AyuAiReply(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

void AyuAiReply::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kMeta.build);
	Ui::ResizeFitChild(this, content);
}

Type AyuAiReplyId() {
	return AyuAiReply::Id();
}

void FillAiPeerPromptBox(
		not_null<Ui::GenericBox*> box,
		PeerId peerId) {
	const auto &settings = Ayu::AiReply::Settings::Instance();
	box->setTitle(Text(u"Промпт этого чата"_q));
	AddBoxHint(
		box,
		u"Коротко опиши, кто этот человек и как с ним общаться. "
		u"Это правило применяется только к выбранному чату."_q);
	const auto prompt = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::settingLocalPasscodeInputField,
			Ui::InputField::Mode::MultiLine,
			Text(u"Например: это близкий друг, отвечай максимально коротко"_q),
			settings.peerPrompt(peerId)),
		style::al_top);
	box->addButton(Text(u"Сохранить"_q), [=] {
		Ayu::AiReply::Settings::Instance().setPeerPrompt(
			peerId,
			prompt->getLastText());
		box->closeBox();
	});
	box->addButton(Text(u"Очистить промпт"_q), [=] {
		Ayu::AiReply::Settings::Instance().setPeerPrompt(peerId, QString());
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
	box->setFocusCallback([=] {
		prompt->setFocusFast();
	});
}

void FillAiInitiativeBox(
	not_null<Ui::GenericBox*> box,
	PeerId peerId);

void ApplyAiPeerPreset(
		PeerId peerId,
		QString preset) {
	auto &settings = Ayu::AiReply::Settings::Instance();
	auto value = settings.peerSettings(peerId);
	value.enabled = true;
	value.learnFromHistory = true;
	value.smartMemory = true;
	value.includeMedia = true;
	value.humanizeDelays = true;
	if (preset == u"cautious"_q) {
		settings.setPeerMode(peerId, Ayu::AiReply::Mode::Draft);
		value.protectSensitiveTopics = true;
		value.incomingIdleSeconds = 15;
		value.ownerTypingIdleSeconds = 25;
		value.batchMaxMessages = 4;
		value.batchMaxWaitSeconds = 60;
		value.historyMessages = 30;
	} else if (preset == u"quiet"_q) {
		settings.setPeerMode(peerId, Ayu::AiReply::Mode::Auto);
		value.protectSensitiveTopics = true;
		value.includeMedia = false;
		value.incomingIdleSeconds = 20;
		value.ownerTypingIdleSeconds = 30;
		value.batchMaxMessages = 3;
		value.batchMaxWaitSeconds = 90;
		value.historyMessages = 20;
	} else if (preset == u"games"_q) {
		settings.setPeerMode(peerId, Ayu::AiReply::Mode::Auto);
		value.protectSensitiveTopics = false;
		value.includeMedia = true;
		value.incomingIdleSeconds = 6;
		value.ownerTypingIdleSeconds = 12;
		value.batchMaxMessages = 6;
		value.batchMaxWaitSeconds = 35;
		value.historyMessages = 40;
		const auto gamePrompt = u"Если зовут играть, особенно в ци6, CS, "
			u"тарков, раст или вар тандер, отвечай быстро, коротко и "
			u"по делу. На \"го\" можно соглашаться без длинных объяснений."_q;
		const auto current = settings.peerPrompt(peerId);
		if (!current.contains(gamePrompt)) {
			settings.setPeerPrompt(
				peerId,
				current.isEmpty()
					? gamePrompt
					: current + u"\n\n"_q + gamePrompt);
		}
	} else {
		settings.setPeerMode(peerId, Ayu::AiReply::Mode::Auto);
		value.protectSensitiveTopics = false;
		value.includeMedia = true;
		value.incomingIdleSeconds = 10;
		value.ownerTypingIdleSeconds = 15;
		value.batchMaxMessages = 5;
		value.batchMaxWaitSeconds = 45;
		value.historyMessages = 30;
	}
	settings.setPeerSettings(peerId, std::move(value));
}

void FillAiPeerTimingBox(
		not_null<Ui::GenericBox*> box,
		PeerId peerId) {
	auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
	box->setTitle(Text(u"Задержки и пачки"_q));
	AddBoxHint(
		box,
		u"Настройка для одного чата: когда начинать ответ после серии "
		u"сообщений и как разбивать отправку, чтобы не выглядеть мгновенным ботом."_q);

	const auto humanize = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Человеческие случайные задержки"_q,
		value.humanizeDelays,
		st::defaultBoxCheckbox));
	const auto delay = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Фиксированная задержка без очеловечивания, секунд"_q),
		QString::number(value.replyDelaySeconds));
	AddBoxSection(box, u"Серия сообщений"_q);
	const auto burstMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: минимум секунд"_q),
		QString::number(value.burstDelayMinSeconds));
	const auto burstMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: максимум секунд"_q),
		QString::number(value.burstDelayMaxSeconds));
	const auto batchMessages = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Размер пачки / медиа в контексте"_q),
		QString::number(value.batchMaxMessages));
	const auto batchWait = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Аварийно отправить, если нет тишины N секунд"_q),
		QString::number(value.batchMaxWaitSeconds));
	const auto incomingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Задержка перед AI после последнего сообщения, секунд"_q),
		QString::number(value.incomingIdleSeconds));
	const auto ownerTypingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Не отвечать, если ты печатал последние N секунд"_q),
		QString::number(value.ownerTypingIdleSeconds));
	AddBoxSection(box, u"Печать и отправка"_q);
	const auto followupDelay = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза перед следующей пачкой, секунд"_q),
		QString::number(value.followupDelaySeconds));
	const auto typingSpeed = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Скорость печати, символов в секунду"_q),
		QString::number(value.typingCharsPerSecond));
	const auto interMessageMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: минимум мс"_q),
		QString::number(value.interMessageMinMs));
	const auto interMessageMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: максимум мс"_q),
		QString::number(value.interMessageMaxMs));

	box->addButton(Text(u"Сохранить"_q), [=] {
		auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
		value.enabled = true;
		value.humanizeDelays = humanize->checked();
		value.replyDelaySeconds = delay->getLastText().toInt();
		value.burstDelayMinSeconds = burstMin->getLastText().toInt();
		value.burstDelayMaxSeconds = burstMax->getLastText().toInt();
		value.batchMaxMessages = batchMessages->getLastText().toInt();
		value.batchMaxWaitSeconds = batchWait->getLastText().toInt();
		value.incomingIdleSeconds = incomingIdle->getLastText().toInt();
		value.ownerTypingIdleSeconds = ownerTypingIdle->getLastText().toInt();
		value.followupDelaySeconds = followupDelay->getLastText().toInt();
		value.typingCharsPerSecond = typingSpeed->getLastText().toInt();
		value.interMessageMinMs = interMessageMin->getLastText().toInt();
		value.interMessageMaxMs = interMessageMax->getLastText().toInt();
		Ayu::AiReply::Settings::Instance().setPeerSettings(
			peerId,
			std::move(value));
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
}

void FillAiPeerConnectionBox(
		not_null<Ui::GenericBox*> box,
		PeerId peerId) {
	auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
	box->setTitle(Text(u"Модель и AI-профиль"_q));
	AddBoxHint(
		box,
		u"Эти параметры переопределяют общий источник AI только для одного "
		u"чата. Удобно держать отдельный ChatGPT/Gemini-профиль под важного человека."_q);

	AddBoxSection(box, u"Провайдер"_q);
	const auto provider = std::make_shared<
		Ui::RadioenumGroup<Ayu::AiReply::ProviderMode>>(value.providerMode);
	const auto selectedProvider = std::make_shared<Ayu::AiReply::ProviderMode>(
		value.providerMode);
	provider->setChangedCallback([=](Ayu::AiReply::ProviderMode value) {
		*selectedProvider = value;
	});
	const auto addProvider = [&](
			Ayu::AiReply::ProviderMode value,
			const QString &text) {
		box->addRow(
			object_ptr<Ui::Radioenum<Ayu::AiReply::ProviderMode>>(
				box,
				provider,
				value,
				text,
				st::settingsSendType),
			st::settingsSendTypePadding);
	};
	addProvider(
		Ayu::AiReply::ProviderMode::Hybrid,
		u"Локалка, затем облако"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::LocalOnly,
		u"Только локалка"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::GeminiOnly,
		u"Только облако"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::GeminiWebBridgeOnly,
		u"AI Web-мост Gemini / ChatGPT"_q);

	AddBoxSection(box, u"Контекст и лимиты"_q);
	const auto thinking = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Размышления локальной модели"_q,
		value.localThinking,
		st::defaultBoxCheckbox));
	const auto history = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Последних сообщений в контексте, 5-400"_q),
		QString::number(value.historyMessages));
	const auto replyTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов ответа"_q),
		QString::number(value.replyMaxTokens));
	const auto backgroundTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов инициативы и сводок"_q),
		QString::number(value.backgroundMaxTokens));
	const auto localTimeout = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Таймаут локалки, секунд"_q),
		QString::number(value.localTimeoutSeconds));

	AddBoxSection(box, u"Локальная модель"_q);
	const auto localEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес локальной Ollama"_q),
		value.localEndpoint);
	const auto localModel = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Локальная модель"_q),
		value.localModel);

	AddBoxSection(box, u"AI Web-мост"_q);
	const auto bridgeEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес AI Web-моста"_q),
		value.bridgeEndpoint);
	const auto bridgeProfileName = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"AI Web-профиль по имени или ID"_q),
		value.bridgeProfileName);

	AddBoxSection(box, u"OpenAI-совместимое облако"_q);
	const auto endpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес облачного OpenAI-совместимого API"_q),
		value.endpoint);
	const auto model = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Модель: chatgpt-web/gemini-web или API-модель"_q),
		value.model);
	auto keysText = QString();
	for (const auto &key : value.apiKeys) {
		if (!keysText.isEmpty()) {
			keysText += u"; "_q;
		}
		keysText += key;
	}
	const auto apiKeys = CloudPassword::AddPasswordField(
		box->verticalLayout(),
		Text(u"Облачные API-ключи через точку с запятой"_q),
		keysText);

	box->addButton(Text(u"Сохранить"_q), [=] {
		auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
		value.enabled = true;
		value.providerMode = *selectedProvider;
		value.localThinking = thinking->checked();
		value.historyMessages = history->getLastText().toInt();
		value.replyMaxTokens = replyTokens->getLastText().toInt();
		value.backgroundMaxTokens = backgroundTokens->getLastText().toInt();
		value.localTimeoutSeconds = localTimeout->getLastText().toInt();
		value.localEndpoint = localEndpoint->getLastText();
		value.localModel = localModel->getLastText();
		value.bridgeEndpoint = bridgeEndpoint->getLastText();
		value.bridgeProfileName = bridgeProfileName->getLastText();
		value.endpoint = endpoint->getLastText();
		value.model = model->getLastText();
		value.apiKeys.clear();
		for (auto key : apiKeys->getLastText().split(
				u';',
				Qt::SkipEmptyParts)) {
			value.apiKeys.push_back(key.trimmed());
		}
		Ayu::AiReply::Settings::Instance().setPeerSettings(
			peerId,
			std::move(value));
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
}

void FillAiPeerSettingsBox(
		not_null<Ui::GenericBox*> box,
		PeerId peerId) {
	auto &settings = Ayu::AiReply::Settings::Instance();
	const auto value = settings.peerSettings(peerId);
	box->setTitle(Text(u"Настройки AI этого чата"_q));
	AddBoxHint(
		box,
		u"Все ниже относится только к выбранному человеку или группе. "
		u"Общие настройки моста при этом не меняются."_q);

	{
		AddBoxSection(box, u"Режим"_q);
		const auto separate = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Использовать отдельные настройки этого чата"_q,
			value.enabled,
			st::defaultBoxCheckbox));

		const auto mode = std::make_shared<
			Ui::RadioenumGroup<Ayu::AiReply::Mode>>(
			settings.peerMode(peerId));
		const auto selectedMode = std::make_shared<Ayu::AiReply::Mode>(
			settings.peerMode(peerId));
		mode->setChangedCallback([=](Ayu::AiReply::Mode value) {
			*selectedMode = value;
		});
		const auto addMode = [&](Ayu::AiReply::Mode value, const QString &text) {
			box->addRow(
				object_ptr<Ui::Radioenum<Ayu::AiReply::Mode>>(
					box,
					mode,
					value,
					text,
					st::settingsSendType),
				st::settingsSendTypePadding);
		};
		addMode(Ayu::AiReply::Mode::Off, u"Выключен"_q);
		addMode(Ayu::AiReply::Mode::Draft, u"Только черновик"_q);
		addMode(Ayu::AiReply::Mode::Auto, u"Автоответ"_q);

		AddBoxSection(box, u"Что учитывать"_q);
		const auto learn = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Подражать стилю из переписки"_q,
			value.learnFromHistory,
			st::defaultBoxCheckbox));
		const auto media = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Передавать медиа и файлы"_q,
			value.includeMedia,
			st::defaultBoxCheckbox));
		const auto memory = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Использовать умную память"_q,
			value.smartMemory,
			st::defaultBoxCheckbox));
		const auto sensitive = box->addRow(object_ptr<Ui::Checkbox>(
			box,
			u"Чувствительные темы оставлять черновиком"_q,
			value.protectSensitiveTopics,
			st::defaultBoxCheckbox));

		const auto saveBasic = [=] {
			auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
			value.enabled = separate->checked();
			value.learnFromHistory = learn->checked();
			value.includeMedia = media->checked();
			value.smartMemory = memory->checked();
			value.protectSensitiveTopics = sensitive->checked();
			Ayu::AiReply::Settings::Instance().setPeerMode(
				peerId,
				*selectedMode);
			Ayu::AiReply::Settings::Instance().setPeerSettings(
				peerId,
				std::move(value));
		};

		AddBoxSection(box, u"Быстрые пресеты"_q);
		AddBoxAction(
			box,
			u"Пресет: обычное общение"_q,
			{ &st::menuIconBot },
			[=] {
				saveBasic();
				ApplyAiPeerPreset(peerId, u"normal"_q);
				box->closeBox();
			});
		AddBoxAction(
			box,
			u"Пресет: игры и быстрые сборы"_q,
			{ &st::menuIconChatBubble },
			[=] {
				saveBasic();
				ApplyAiPeerPreset(peerId, u"games"_q);
				box->closeBox();
			});
		AddBoxAction(
			box,
			u"Пресет: молчун"_q,
			{ &st::menuIconArchive },
			[=] {
				saveBasic();
				ApplyAiPeerPreset(peerId, u"quiet"_q);
				box->closeBox();
			});
		AddBoxAction(
			box,
			u"Пресет: осторожно, больше черновиков"_q,
			{ &st::menuIconSettings },
			[=] {
				saveBasic();
				ApplyAiPeerPreset(peerId, u"cautious"_q);
				box->closeBox();
			});

		AddBoxSection(box, u"Подробные настройки"_q);
		AddBoxAction(
			box,
			u"Задержки и пачки сообщений"_q,
			{ &st::menuIconSchedule },
			[=] {
				saveBasic();
				box->getDelegate()->show(Box([=](not_null<Ui::GenericBox*> inner) {
					FillAiPeerTimingBox(inner, peerId);
				}));
			});
		AddBoxAction(
			box,
			u"Модель и AI-профиль"_q,
			{ &st::menuIconBot },
			[=] {
				saveBasic();
				box->getDelegate()->show(Box([=](not_null<Ui::GenericBox*> inner) {
					FillAiPeerConnectionBox(inner, peerId);
				}));
			});
		AddBoxAction(
			box,
			u"Промпт этого чата"_q,
			{ &st::menuIconChats },
			[=] {
				saveBasic();
				box->getDelegate()->show(Box([=](not_null<Ui::GenericBox*> inner) {
					FillAiPeerPromptBox(inner, peerId);
				}));
			});
		AddBoxAction(
			box,
			u"Инициативные сообщения"_q,
			{ &st::menuIconSchedule },
			[=] {
				saveBasic();
				box->getDelegate()->show(Box([=](not_null<Ui::GenericBox*> inner) {
					FillAiInitiativeBox(inner, peerId);
				}));
			});

		box->addButton(Text(u"Сохранить"_q), [=] {
			saveBasic();
			box->closeBox();
		});
		box->addButton(Text(u"К общим"_q), [=] {
			auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
			value.enabled = false;
			Ayu::AiReply::Settings::Instance().setPeerSettings(
				peerId,
				std::move(value));
			box->closeBox();
		});
		box->addButton(Text(u"Отмена"_q), [=] {
			box->closeBox();
		});
		return;
	}

	const auto separate = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Использовать отдельные настройки этого чата"_q,
		value.enabled,
		st::defaultBoxCheckbox));

	const auto mode = std::make_shared<Ui::RadioenumGroup<Ayu::AiReply::Mode>>(
		settings.peerMode(peerId));
	const auto selectedMode = std::make_shared<Ayu::AiReply::Mode>(
		settings.peerMode(peerId));
	mode->setChangedCallback([=](Ayu::AiReply::Mode value) {
		*selectedMode = value;
	});
	const auto addMode = [&](Ayu::AiReply::Mode value, const QString &text) {
		box->addRow(
			object_ptr<Ui::Radioenum<Ayu::AiReply::Mode>>(
				box,
				mode,
				value,
				text,
				st::settingsSendType),
			st::settingsSendTypePadding);
	};
	addMode(Ayu::AiReply::Mode::Off, u"Режим: выключен"_q);
	addMode(Ayu::AiReply::Mode::Draft, u"Режим: только черновик"_q);
	addMode(Ayu::AiReply::Mode::Auto, u"Режим: автоответ"_q);

	const auto provider = std::make_shared<
		Ui::RadioenumGroup<Ayu::AiReply::ProviderMode>>(value.providerMode);
	const auto selectedProvider = std::make_shared<Ayu::AiReply::ProviderMode>(
		value.providerMode);
	provider->setChangedCallback([=](Ayu::AiReply::ProviderMode value) {
		*selectedProvider = value;
	});
	const auto addProvider = [&](
			Ayu::AiReply::ProviderMode value,
			const QString &text) {
		box->addRow(
			object_ptr<Ui::Radioenum<Ayu::AiReply::ProviderMode>>(
				box,
				provider,
				value,
				text,
				st::settingsSendType),
			st::settingsSendTypePadding);
	};
	addProvider(
		Ayu::AiReply::ProviderMode::Hybrid,
		u"Провайдер: локалка, затем облако"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::LocalOnly,
		u"Провайдер: только локалка"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::GeminiOnly,
		u"Провайдер: только облако"_q);
	addProvider(
		Ayu::AiReply::ProviderMode::GeminiWebBridgeOnly,
		u"Провайдер: AI Web-мост Gemini / ChatGPT"_q);

	const auto learn = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Подражать стилю из переписки"_q,
		value.learnFromHistory,
		st::defaultBoxCheckbox));
	const auto media = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Передавать медиа и файлы"_q,
		value.includeMedia,
		st::defaultBoxCheckbox));
	const auto memory = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Использовать умную память"_q,
		value.smartMemory,
		st::defaultBoxCheckbox));
	const auto thinking = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Размышления локальной модели"_q,
		value.localThinking,
		st::defaultBoxCheckbox));
	const auto sensitive = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Чувствительные темы оставлять черновиком"_q,
		value.protectSensitiveTopics,
		st::defaultBoxCheckbox));
	const auto humanize = box->addRow(object_ptr<Ui::Checkbox>(
		box,
		u"Человеческие случайные задержки"_q,
		value.humanizeDelays,
		st::defaultBoxCheckbox));

	const auto delay = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Фиксированная задержка без очеловечивания, секунд"_q),
		QString::number(value.replyDelaySeconds));
	const auto burstMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: минимум секунд"_q),
		QString::number(value.burstDelayMinSeconds));
	const auto burstMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Ожидание серии сообщений: максимум секунд"_q),
		QString::number(value.burstDelayMaxSeconds));
	const auto batchMessages = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Размер пачки / медиа в контексте"_q),
		QString::number(value.batchMaxMessages));
	const auto batchWait = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Аварийно отправить, если нет тишины N секунд"_q),
		QString::number(value.batchMaxWaitSeconds));
	const auto incomingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Задержка перед AI после последнего сообщения, секунд"_q),
		QString::number(value.incomingIdleSeconds));
	const auto ownerTypingIdle = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Не отвечать, если ты печатал последние N секунд"_q),
		QString::number(value.ownerTypingIdleSeconds));
	const auto followupDelay = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза перед следующей пачкой, секунд"_q),
		QString::number(value.followupDelaySeconds));
	const auto typingSpeed = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Скорость печати, символов в секунду"_q),
		QString::number(value.typingCharsPerSecond));
	const auto interMessageMin = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: минимум мс"_q),
		QString::number(value.interMessageMinMs));
	const auto interMessageMax = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Пауза между сообщениями: максимум мс"_q),
		QString::number(value.interMessageMaxMs));
	const auto history = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Последних сообщений в контексте, 5-400"_q),
		QString::number(value.historyMessages));
	const auto replyTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов ответа"_q),
		QString::number(value.replyMaxTokens));
	const auto backgroundTokens = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Лимит токенов инициативы и сводок"_q),
		QString::number(value.backgroundMaxTokens));
	const auto localTimeout = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Таймаут локалки, секунд"_q),
		QString::number(value.localTimeoutSeconds));
	const auto localEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес локальной Ollama"_q),
		value.localEndpoint);
	const auto localModel = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Локальная модель"_q),
		value.localModel);
	const auto bridgeEndpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес AI Web-моста"_q),
		value.bridgeEndpoint);
	const auto bridgeProfileName = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"AI Web-профиль по имени или ID"_q),
		value.bridgeProfileName);
	const auto endpoint = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Адрес облачного OpenAI-совместимого API"_q),
		value.endpoint);
	const auto model = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Модель: chatgpt-web/gemini-web или API-модель"_q),
		value.model);
	auto keysText = QString();
	for (const auto &key : value.apiKeys) {
		if (!keysText.isEmpty()) {
			keysText += u"; "_q;
		}
		keysText += key;
	}
	const auto apiKeys = CloudPassword::AddPasswordField(
		box->verticalLayout(),
		Text(u"Облачные API-ключи через точку с запятой"_q),
		keysText);
	const auto prompt = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::settingLocalPasscodeInputField,
			Ui::InputField::Mode::MultiLine,
			Text(u"Отдельный промпт и правила этого чата"_q),
			settings.peerPrompt(peerId)),
		style::al_top);

	box->addButton(Text(u"Сохранить"_q), [=] {
		auto &settings = Ayu::AiReply::Settings::Instance();
		auto value = settings.peerSettings(peerId);
		value.enabled = separate->checked();
		value.providerMode = *selectedProvider;
		value.learnFromHistory = learn->checked();
		value.includeMedia = media->checked();
		value.smartMemory = memory->checked();
		value.localThinking = thinking->checked();
		value.protectSensitiveTopics = sensitive->checked();
		value.humanizeDelays = humanize->checked();
		value.replyDelaySeconds = delay->getLastText().toInt();
		value.burstDelayMinSeconds = burstMin->getLastText().toInt();
		value.burstDelayMaxSeconds = burstMax->getLastText().toInt();
		value.batchMaxMessages = batchMessages->getLastText().toInt();
		value.batchMaxWaitSeconds = batchWait->getLastText().toInt();
		value.incomingIdleSeconds = incomingIdle->getLastText().toInt();
		value.ownerTypingIdleSeconds = ownerTypingIdle->getLastText().toInt();
		value.followupDelaySeconds = followupDelay->getLastText().toInt();
		value.typingCharsPerSecond = typingSpeed->getLastText().toInt();
		value.interMessageMinMs = interMessageMin->getLastText().toInt();
		value.interMessageMaxMs = interMessageMax->getLastText().toInt();
		value.historyMessages = history->getLastText().toInt();
		value.replyMaxTokens = replyTokens->getLastText().toInt();
		value.backgroundMaxTokens = backgroundTokens->getLastText().toInt();
		value.localTimeoutSeconds = localTimeout->getLastText().toInt();
		value.localEndpoint = localEndpoint->getLastText();
		value.localModel = localModel->getLastText();
		value.bridgeEndpoint = bridgeEndpoint->getLastText();
		value.bridgeProfileName = bridgeProfileName->getLastText();
		value.endpoint = endpoint->getLastText();
		value.model = model->getLastText();
		value.apiKeys.clear();
		for (auto key : apiKeys->getLastText().split(
				u';',
				Qt::SkipEmptyParts)) {
			value.apiKeys.push_back(key.trimmed());
		}
		settings.setPeerMode(peerId, *selectedMode);
		settings.setPeerPrompt(peerId, prompt->getLastText());
		settings.setPeerSettings(peerId, std::move(value));
		box->closeBox();
	});
	box->addButton(Text(u"Использовать общие параметры"_q), [=] {
		auto value = Ayu::AiReply::Settings::Instance().peerSettings(peerId);
		value.enabled = false;
		Ayu::AiReply::Settings::Instance().setPeerSettings(
			peerId,
			std::move(value));
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
}

void FillAiInitiativeBox(
		not_null<Ui::GenericBox*> box,
	PeerId peerId) {
	auto value = Ayu::AiReply::Settings::Instance().initiative(peerId);
	box->setTitle(Text(u"Инициативные сообщения"_q));
	AddBoxHint(
		box,
		u"AI может сам предложить написать человеку позже, но только по "
		u"разрешённым темам и в заданных лимитах."_q);
	AddBoxSection(box, u"Темы"_q);
	const auto topics = box->addRow(
		object_ptr<Ui::InputField>(
			box->verticalLayout(),
			st::settingLocalPasscodeInputField,
			Ui::InputField::Mode::MultiLine,
			Text(u"Темы: например ци6, тарков, гулять"_q),
			value.topics),
		style::al_top);
	AddBoxSection(box, u"Расписание"_q);
	const auto interval = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Проверять уместность каждые N часов"_q),
		QString::number(value.intervalHours));
	const auto limit = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Максимум сообщений в сутки"_q),
		QString::number(value.dailyLimit));
	const auto quietStart = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Тихие часы начинаются, 0-23"_q),
		QString::number(value.quietStartHour));
	const auto quietEnd = CloudPassword::AddWrappedField(
		box->verticalLayout(),
		Text(u"Тихие часы заканчиваются, 0-23"_q),
		QString::number(value.quietEndHour));
	box->addButton(Text(u"Сохранить и включить"_q), [=] {
		auto value = Ayu::AiReply::Settings::Instance().initiative(peerId);
		value.enabled = true;
		value.topics = topics->getLastText().trimmed();
		value.intervalHours = interval->getLastText().toInt();
		value.dailyLimit = limit->getLastText().toInt();
		value.quietStartHour = quietStart->getLastText().toInt();
		value.quietEndHour = quietEnd->getLastText().toInt();
		Ayu::AiReply::Settings::Instance().setInitiative(peerId, value);
		box->closeBox();
	});
	box->addButton(Text(u"Выключить"_q), [=] {
		auto value = Ayu::AiReply::Settings::Instance().initiative(peerId);
		value.enabled = false;
		Ayu::AiReply::Settings::Instance().setInitiative(peerId, value);
		box->closeBox();
	});
	box->addButton(Text(u"Отмена"_q), [=] {
		box->closeBox();
	});
}

} // namespace Settings
