// This is the source code of AyuGram for Desktop.
//
// We do not and cannot prevent the use of our code,
// but be respectful and credit the original author.
//
// Copyright @Radolyn, 2026
#pragma once

#include "settings/settings_common.h"
#include "settings/settings_common_session.h"
#include "data/data_peer_id.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Settings {

class AyuAiReply : public Section<AyuAiReply> {
public:
	AyuAiReply(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;

private:
	void setupContent();

};

[[nodiscard]] Type AyuAiReplyId();
void FillAiPeerPromptBox(not_null<Ui::GenericBox*> box, PeerId peerId);
void FillAiPeerSettingsBox(not_null<Ui::GenericBox*> box, PeerId peerId);
void FillAiInitiativeBox(not_null<Ui::GenericBox*> box, PeerId peerId);

} // namespace Settings
