#include "UI/RollbackAboutScreen.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/File/VFS/VFS.h"
#include "Common/Math/curves.h"
#include "Common/StringUtils.h"
#include "Common/System/System.h"
#include "Common/TimeUtil.h"
#include "Common/UI/Context.h"
#include "Common/UI/ScreenManager.h"
#include "Common/UI/View.h"
#include "Core/RollbackBuildInfo.h"
#include "Core/RollbackUpdate.h"
#include "Core/RollbackUpdater.h"
#include "Core/System.h"
#include "UI/MiscScreens.h"
#include "UI/RollbackUpdateScreen.h"

namespace {

// Same rolling text as About PPSSPP (drag to scroll), with long paragraphs
// wrapped to the column width.
class RollbackAboutScroller : public UI::View {
public:
	explicit RollbackAboutScroller(UI::LayoutParams *layoutParams) : UI::View(layoutParams) {}

	bool Touch(const TouchInput &touch) override {
		if (touch.id != 0)
			return false;
		if (touch.flags & TouchInputFlags::DOWN) {
			dragYStart_ = touch.y;
			dragYOffsetStart_ = dragOffset_;
		}
		if (touch.flags & TouchInputFlags::UP)
			dragYStart_ = -1.0;
		if ((touch.flags & TouchInputFlags::MOVE) && dragYStart_ >= 0.0)
			dragOffset_ = dragYOffsetStart_ + (touch.y - dragYStart_);
		return true;
	}

	void Draw(UIContext &dc) override {
		Bounds bounds = bounds_.Inset(10.0f, 10.0f);
		if (bounds.w != wrappedWidth_) {
			Wrap(dc, bounds.w - 20.0f);
			wrappedWidth_ = bounds.w;
		}
		dc.Begin();
		const int itemHeight = 36;
		const int contentsHeight = (int)lines_.size() * itemHeight + (int)bounds.h + 200;
		const float t = (float)(startTime_.ElapsedSeconds() * 60.0);
		const float yOffset = fmodf(t - (float)dragOffset_, (float)contentsHeight);
		float y = bounds.h - (yOffset < 0.0f ? yOffset + contentsHeight : yOffset);
		for (const std::string &line : lines_) {
			if (y + itemHeight >= 0.0f && y <= bounds.h && !line.empty()) {
				const float fadeLength = 64.0f;
				const float alpha = linearInOut((int)y, 64, (int)(bounds.h - fadeLength * 2.0f), 64);
				if (alpha > 0.0f) {
					dc.SetFontScale(ease(alpha), ease(alpha));
					dc.DrawText(line, bounds.centerX(), y + bounds.y, colorAlpha(IsHeading(line) ? 0xFF1AC2FF : dc.GetTheme().infoStyle.fgColor, alpha), ALIGN_HCENTER);
					dc.SetFontScale(1.0f, 1.0f);
				}
			}
			y += itemHeight;
		}
		dc.Flush();
	}

private:
	static bool IsHeading(const std::string &line) {
		for (const char *heading : { "SUPPORTED GAME", "FEATURES", "WHAT'S NEXT", "NEED HELP?", "THANKS TO", "LICENSE" }) {
			if (line == heading) return true;
		}
		return false;
	}

	void Wrap(UIContext &dc, float maxWidth) {
		const std::string version = std::string(ROLLBACK_APP_NAME) + " " + ROLLBACK_APP_VERSION;
		const std::vector<std::string> paragraphs = {
			version,
			"Rollback netcode for PSP fighting games",
			"",
			"IronDuck is an unofficial fork of the PPSSPP emulator. It adds GGPO-based rollback netcode, so online matches feel smoother and more responsive.",
			"",
			"Before v1.0.8 it was called RollbackPSPTekken.",
			"",
			"",
			"SUPPORTED GAME",
			"Tekken 6 USA (ULUS10466)",
			"",
			"",
			"FEATURES",
			"Rollback netcode with automatic input delay",
			"Quick Match: finds an opponent with a good ping",
			"Player Lobby: 2 to 10 players, the winner stays",
			"Spectating: watch the battles in your lobby",
			"Server list with your own ping",
			"Rollback over the internet, LAN or VPN",
			"Rank overlay and all multiplayer stages",
			"Video recording and Instant Replay",
			"Windows and Android",
			"",
			"",
			"WHAT'S NEXT",
			"Tekken 6 is only the start. We are looking forward to bringing rollback to more PSP fighting games.",
			"",
			"",
			"NEED HELP?",
			"Use Report a Problem in the app. It makes a .zip file that you can send to us.",
			"",
			"",
			"Developed and maintained by",
			"Airoo101",
			"",
			"With development assistance from",
			"Claude (Anthropic)",
			"",
			"",
			"THANKS TO",
			"Henrik Rydg\xC3\xA5rd (hrydgard) and the entire PPSSPP development team, for creating and maintaining the original open-source emulator that made this project possible.",
			"",
			"Original PPSSPP:",
			"https://www.ppsspp.org/",
			"",
			"Rollback networking: GGPO by Tony Cannon and GroundStorm Studios",
			"https://github.com/pond3r/ggpo",
			"",
			"Relay for online play: aemu_postoffice by Kethen",
			"https://github.com/kethen/aemu_postoffice",
			"",
			"All other parts and their licenses: press Licenses.",
			"",
			"",
			"LICENSE",
			"IronDuck is free software under the GNU General Public License, version 3.0 or later. You may share and change it under the same license.",
			"",
			"It comes with ABSOLUTELY NO WARRANTY, to the extent permitted by law.",
			"",
			"Source code:",
			std::string("https://github.com/") + RollbackUpdate::GITHUB_REPO,
			"",
			"",
			"IronDuck is an independent, unofficial project. It is not affiliated with or endorsed by the PPSSPP team, Sony Interactive Entertainment or Bandai Namco Entertainment. PSP is a trademark of Sony Interactive Entertainment, TEKKEN is a trademark of Bandai Namco Entertainment.",
			"",
			"No game is included. Only play games that you own.",
		};
		const FontStyle &font = dc.GetFontStyle();
		lines_.clear();
		for (const std::string &paragraph : paragraphs) {
			if (paragraph.empty()) {
				lines_.emplace_back();
				continue;
			}
			std::string line;
			size_t start = 0;
			while (start < paragraph.size()) {
				size_t end = paragraph.find(' ', start);
				if (end == std::string::npos) end = paragraph.size();
				const std::string word = paragraph.substr(start, end - start);
				const std::string candidate = line.empty() ? word : line + " " + word;
				float w = 0.0f, h = 0.0f;
				dc.MeasureText(font, 1.0f, 1.0f, candidate, &w, &h);
				if (w > maxWidth && !line.empty()) {
					lines_.push_back(line);
					line = word;
				} else {
					line = candidate;
				}
				start = end + 1;
			}
			if (!line.empty()) lines_.push_back(line);
		}
	}

	std::vector<std::string> lines_;
	float wrappedWidth_ = -1.0f;
	Instant startTime_ = Instant::Now();
	double dragYStart_ = -1.0;
	double dragOffset_ = 0.0;
	double dragYOffsetStart_ = 0.0;
};

// One text of assets/licenses.
class LicenseTextScreen : public UISimpleBaseDialogScreen {
public:
	explicit LicenseTextScreen(std::string_view file) : UISimpleBaseDialogScreen(Path(), SimpleDialogFlags::ContentsCanScroll), file_(file) {}
	const char *tag() const override { return "LicenseText"; }

protected:
	std::string_view GetTitle() const override { return std::string_view(file_).substr(0, file_.rfind('.')); }
	void CreateDialogViews(UI::ViewGroup *parent) override {
		using namespace UI;
		std::vector<uint8_t> data;
		g_VFS.ReadFileInto("licenses/" + file_, &data);
		const std::string text(data.begin(), data.end());
		// One view for each paragraph: a single view of a whole license would be too tall to draw.
		for (size_t start = 0; start < text.size();) {
			size_t end = text.find("\n\n", start);
			if (end == std::string::npos) end = text.size();
			if (end > start)
				parent->Add(new TextView(text.substr(start, end - start), FLAG_WRAP_TEXT, true, new LinearLayoutParams(FILL_PARENT, WRAP_CONTENT, Margins(10, 6))));
			start = end + 2;
		}
	}

private:
	std::string file_;
};

class LicensesScreen : public UISimpleBaseDialogScreen {
public:
	LicensesScreen() : UISimpleBaseDialogScreen(Path(), SimpleDialogFlags::ContentsCanScroll) {}
	const char *tag() const override { return "Licenses"; }

protected:
	std::string_view GetTitle() const override { return "Licenses"; }
	void CreateDialogViews(UI::ViewGroup *parent) override {
		using namespace UI;
		std::vector<File::FileInfo> files;
		g_VFS.GetFileListing("licenses", &files, "txt");
		// GPL 3.0 is the license of the app itself, so it comes first.
		std::sort(files.begin(), files.end(), [](const File::FileInfo &a, const File::FileInfo &b) {
			const bool first = startsWith(a.name, "GPL"), second = startsWith(b.name, "GPL");
			return first != second ? first : strcasecmp(a.name.c_str(), b.name.c_str()) < 0;
		});
		for (const File::FileInfo &file : files) {
			const std::string name = file.name;
			parent->Add(new Choice(name.substr(0, name.rfind('.'))))->OnClick.Add([this, name](EventParams &) {
				screenManager()->push(new LicenseTextScreen(name));
			});
		}
	}
};

}  // namespace

void RollbackAboutScreen::CreateDialogViews(UI::ViewGroup *parent) {
	using namespace UI;
	const bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;
	constexpr float columnWidth = 265.0f;

	LinearLayout *left;
	LinearLayout *right;
	if (portrait) {
		parent->Add(new RollbackAboutScroller(new LinearLayoutParams(1.0f)));
		LinearLayout *columns = parent->Add(new LinearLayout(ORIENT_HORIZONTAL));
		// Half of the width each: two columns of a fixed width lie on each other on a narrow screen.
		left = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(0.0f, WRAP_CONTENT, 1.0f, Margins(10))));
		right = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(0.0f, WRAP_CONTENT, 1.0f, Margins(10))));
	} else {
		LinearLayout *columns = parent->Add(new LinearLayout(ORIENT_HORIZONTAL, new LinearLayoutParams(1.0f)));
		left = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, FILL_PARENT, Margins(10))));
		left->Add(new Spacer(0.0f, new LinearLayoutParams(1.0f)));
		columns->Add(new RollbackAboutScroller(new LinearLayoutParams(WRAP_CONTENT, FILL_PARENT, 1.0f)));
		right = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, FILL_PARENT, Margins(10))));
		right->Add(new Spacer(0.0f, new LinearLayoutParams(1.0f)));
	}

	left->Add(new Choice("www.ppsspp.org", ImageID("I_LINK_OUT")))->OnClick.Add([](EventParams &) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org/");
	});
	// The original PPSSPP credits and license.
	left->Add(new Choice("About PPSSPP", ImageID("I_INFO")))->OnClick.Add([this](EventParams &) {
		screenManager()->push(new CreditsScreen());
	});
	right->Add(new Choice("Licenses", ImageID("I_INFO")))->OnClick.Add([this](EventParams &) {
		screenManager()->push(new LicensesScreen());
	});
	right->Add(new Choice("Releases", ImageID("I_LINK_OUT")))->OnClick.Add([](EventParams &) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, std::string("https://github.com/") + RollbackUpdate::GITHUB_REPO + "/releases");
	});
	if (RollbackUpdater::Supported()) {
		right->Add(new Choice("Check for Updates", ImageID("I_DOWNLOAD")))->OnClick.Add([this](EventParams &) {
			RollbackUpdater::StartManualCheck();
			screenManager()->push(new RollbackUpdateScreen());
		});
	}
}

void RollbackAboutScreen::update() {
	UISimpleBaseDialogScreen::update();
	UpdateUIState(UISTATE_MENU);
}
