// The calendar area's toolbar: the sidebar button, the date shown, the
// previous / today / next buttons, the view switcher, sync, search and the
// new event button. Native controls laid out by the Layout API; every
// button is also a menu item (View and Calendar menus).
#pragma once

#include <GroupView.h>

#include <string>

class BBitmap;
class BButton;
class BStringView;
class HintField;
class SegmentedControl;

class GlyphButton;

class HeaderView : public BGroupView {
public:
	HeaderView();
	~HeaderView() override;

	void SetTitle(const std::string& bold, const std::string& light);
	void SetMode(const std::string& mode);
	void SetSync(bool running, bool error, const std::string& tip);
	void FocusSearch();
	void ClearSearch();
	// The palette changed (light/dark): the glyphs are drawn again.
	void ColorsChanged();

	void AttachedToWindow() override;
	void MessageReceived(BMessage* message) override;
	void Pulse() override;

private:
	void UpdateIcons();
	void UpdateSyncIcon();

	GlyphButton* fSidebarButton = nullptr;
	BStringView* fTitle = nullptr;
	GlyphButton* fPrevious = nullptr;
	BButton* fToday = nullptr;
	GlyphButton* fNext = nullptr;
	SegmentedControl* fModes = nullptr;
	GlyphButton* fSync = nullptr;
	HintField* fSearch = nullptr;
	GlyphButton* fAdd = nullptr;
	std::string fMode = "week";
	bool fSyncRunning = false;
	bool fSyncError = false;
	float fSyncAngle = 0;
};
