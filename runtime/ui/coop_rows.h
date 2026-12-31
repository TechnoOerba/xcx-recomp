// The co-op add-on's network rows of the Game tab, under Co-op players: Open to other computers, Port and Address
// (ui/coop_rows.cpp, docs/coop-with-friends.md). Present path only (ImGui).
#pragma once

extern "C" {
#include "ui_text.h"
}

// The rows, between opt_begin and opt_end. off: the note they are grayed with, UI_TEXT_COUNT when they are not.
void coop_rows_draw(UiTextId off);
// Leave the squad: gray outside a squad, whatever the Online mode row says. True when it was pressed.
bool coop_leave_row(void);
// Its question, after opt_end so that OpenPopup and BeginPopupModal use the same ID stack. True while it is up.
bool coop_leave_window(bool open);
// Port's or Address's text entry is up. On Windows that is a window of its own, so the menu takes no input meanwhile.
bool coop_rows_waiting(void);
