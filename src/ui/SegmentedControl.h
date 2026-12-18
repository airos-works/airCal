// A row of mutually exclusive buttons (one of a few views), drawn with
// BControlLook so it matches the system's buttons in every palette and at
// every scale. Keyboard: Tab focuses it, the arrow keys move the choice.
#pragma once

#include <Invoker.h>
#include <View.h>

#include <string>
#include <vector>

class SegmentedControl : public BView, public BInvoker {
public:
	// message is sent on every change, with "index" (int32) added.
	SegmentedControl(const char* name, const std::vector<std::string>& labels,
		BMessage* message);

	int32 Selected() const { return fSelected; }
	void SetSelected(int32 index);	// no message
	void SetLabelToolTip(int32 index, const std::string& tip);

	void AttachedToWindow() override;
	void Draw(BRect update) override;
	void MouseDown(BPoint where) override;
	void MouseUp(BPoint where) override;
	void MouseMoved(BPoint where, uint32 transit, const BMessage* drag) override;
	void KeyDown(const char* bytes, int32 count) override;
	void MakeFocus(bool focus = true) override;
	void WindowActivated(bool active) override;
	BSize MinSize() override;
	BSize MaxSize() override;
	BSize PreferredSize() override;

private:
	BRect SegmentFrame(int32 index) const;
	int32 SegmentAt(BPoint where) const;
	void Choose(int32 index);

	std::vector<std::string> fLabels;
	std::vector<std::string> fTips;
	int32 fSelected = 0;
	int32 fPressed = -1;
	int32 fHover = -1;
};
