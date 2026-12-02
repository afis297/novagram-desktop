/*
This file is part of Novagram Desktop Client.
*/
#pragma once

#include "ui/layers/box_content.h"
#include "ui/layers/show.h"
#include "data/data_msg_id.h"

namespace Window {
class SessionController;
} // namespace Window

namespace Novagram::Tags {

void ShowTagsBox(Window::SessionController *controller);
void ShowTagsBox(std::shared_ptr<Ui::Show> show);
void ShowEditMessageTagsBox(Window::SessionController *controller, MsgId msgId);
void ShowEditMessageTagsBox(std::shared_ptr<Ui::Show> show, MsgId msgId);

} // namespace Novagram::Tags
