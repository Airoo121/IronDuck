// Copyright (c) 2013- PPSSPP Project.

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, version 2.0 or later versions.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License 2.0 for more details.

// A copy of the GPL 2.0 should have been included with the program.
// If not, see http://www.gnu.org/licenses/

// Official git repository and contact information can be found at
// https://github.com/hrydgard/ppsspp and http://www.ppsspp.org/.

#include "ppsspp_config.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include "Common/Render/DrawBuffer.h"
#include "Common/UI/Context.h"
#include "Common/UI/View.h"
#include "Common/UI/ViewGroup.h"
#include "Common/UI/UI.h"

#include "Common/System/Display.h"
#include "Common/System/NativeApp.h"
#include "Common/System/System.h"
#include "Common/System/Request.h"
#include "Common/Math/curves.h"
#include "Common/File/VFS/VFS.h"

#include "Common/Data/Color/RGBAUtil.h"
#include "Common/Data/Encoding/Utf8.h"
#include "Common/Data/Text/I18n.h"
#include "Common/UI/ScreenManager.h"
#include "Common/TimeUtil.h"
#include "Common/File/FileUtil.h"
#include "Common/Render/ManagedTexture.h"
#include "Common/StringUtils.h"

#include "Core/Config.h"
#include "Core/System.h"
#include "Core/MIPS/JitCommon/JitCommon.h"
#include "Core/HLE/sceUtility.h"
#include "Core/Util/RecentFiles.h"
#include "GPU/GPUState.h"
#include "GPU/Common/PostShader.h"

#include "UI/ControlMappingScreen.h"
#include "UI/Background.h"
#include "UI/BackgroundAudio.h"
#include "UI/DisplayLayoutScreen.h"
#include "UI/EmuScreen.h"
#include "UI/GameSettingsScreen.h"
#include "UI/MainScreen.h"
#include "Core/RollbackBuildInfo.h"
#include "UI/MiscScreens.h"
#include "UI/MemStickScreen.h"
#include "UI/MiscViews.h"

void HandleCommonMessages(UIMessage message, const char *value, ScreenManager *manager, const Screen *activeScreen) {
	bool isActiveScreen = manager->topScreen() == activeScreen;

	if (message == UIMessage::REQUEST_CLEAR_JIT && PSP_IsInited()) {
		// TODO: This seems to clearly be the wrong place to handle this.
		if (MIPSComp::jit) {
			if (MIPSComp::jit)
				MIPSComp::jit->ClearCache();
		}
		currentMIPS->UpdateCore((CPUCore)g_Config.iCpuCore);
	} else if (message == UIMessage::SHOW_CONTROL_MAPPING && isActiveScreen && std::string(activeScreen->tag()) != "ControlMapping") {
		UpdateUIState(UISTATE_MENU);
		manager->push(new ControlMappingScreen(Path()));
	} else if (message == UIMessage::SHOW_DISPLAY_LAYOUT_EDITOR && isActiveScreen && std::string(activeScreen->tag()) != "DisplayLayout") {
		UpdateUIState(UISTATE_MENU);
		manager->push(new DisplayLayoutScreen(Path()));
	} else if (message == UIMessage::SHOW_SETTINGS && isActiveScreen && std::string(activeScreen->tag()) != "GameSettings") {
		UpdateUIState(UISTATE_MENU);
		manager->push(new GameSettingsScreen(Path()));
	} else if (message == UIMessage::SHOW_LANGUAGE_SCREEN && isActiveScreen) {
		auto sy = GetI18NCategory(I18NCat::SYSTEM);
		auto langScreen = new NewLanguageScreen(sy->T("Language"));
		langScreen->OnChoice.Add([](UI::EventParams &) {
			System_PostUIMessage(UIMessage::RECREATE_VIEWS);
			System_Notify(SystemNotification::UI);
		});
		manager->push(langScreen);
	} else if (message == UIMessage::WINDOW_MINIMIZED) {
		if (!strcmp(value, "true")) {
			gstate_c.skipDrawReason |= SKIPDRAW_WINDOW_MINIMIZED;
		} else {
			gstate_c.skipDrawReason &= ~SKIPDRAW_WINDOW_MINIMIZED;
		}
	}
}

ScreenRenderFlags BackgroundScreen::render(ScreenRenderMode mode) {
	UIContext *uiContext = screenManager()->getUIContext();

	uiContext->PushTransform({ translation_, scale_, alpha_ });

	uiContext->Begin();
	Lin::Vec3 focus;
	screenManager()->getFocusPosition(focus.x, focus.y, focus.z);

	if (!gamePath_.empty()) {
		::DrawGameBackground(*uiContext, gamePath_, focus, 1.0f);
	} else {
		::DrawBackground(*uiContext, 1.0f, focus);
	}

	uiContext->Flush();

	uiContext->PopTransform();

	return ScreenRenderFlags::NONE;
}

void BackgroundScreen::sendMessage(UIMessage message, const char *value) {
	switch (message) {
	case UIMessage::GAME_SELECTED:
		if (value && strlen(value)) {
			gamePath_ = Path(value);
		} else {
			gamePath_.clear();
		}
		break;
	default:
		break;
	}
}

void UIBaseDialogScreen::sendMessage(UIMessage message, const char *value) {
	if (message == UIMessage::SHOW_SETTINGS && screenManager()->topScreen() == this) {
		screenManager()->push(new GameSettingsScreen(gamePath_));
	} else {
		HandleCommonMessages(message, value, screenManager(), this);
	}
}

void UIBaseScreen::sendMessage(UIMessage message, const char *value) {
	HandleCommonMessages(message, value, screenManager(), this);
}

void UIBaseDialogScreen::AddStandardBack(UI::ViewGroup *parent) {
	using namespace UI;
	auto di = GetI18NCategory(I18NCat::DIALOG);
	parent->Add(new Choice(di->T("Back"), ImageID("I_NAVIGATE_BACK"), new AnchorLayoutParams(190, WRAP_CONTENT, 10, NONE, NONE, 10)))->OnClick.Handle<UIScreen>(this, &UIScreen::OnBack);
}

PromptScreen::PromptScreen(const Path &gamePath, std::string_view message, std::string_view yesButtonText, std::string_view noButtonText, std::function<void(bool)> callback)
	: UIBaseDialogScreen(gamePath), message_(message), callback_(callback) {
	yesButtonText_ = yesButtonText;
	noButtonText_ = noButtonText;
}

void PromptScreen::CreateViews() {
	// Information in the top left.
	// Back button to the bottom left.
	// Scrolling action menu to the right.
	using namespace UI;

	const bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;

	root_ = new AnchorLayout();
	ViewGroup *rightColumnItems;

	if (!portrait) {
		// Horizontal layout.
		root_->Add(new TextView(message_, ALIGN_LEFT | FLAG_WRAP_TEXT, false, new AnchorLayoutParams(WRAP_CONTENT, WRAP_CONTENT, 15, 105, 330, 10)))->SetClip(false);
		rightColumnItems = new LinearLayout(ORIENT_VERTICAL, new AnchorLayoutParams(300, WRAP_CONTENT, NONE, 105, 15, NONE));
		root_->Add(rightColumnItems);
	} else {
		// Vertical layout
		root_->Add(new TextView(message_, ALIGN_LEFT | FLAG_WRAP_TEXT, false, new AnchorLayoutParams(WRAP_CONTENT, WRAP_CONTENT, 15, 15, 55, NONE)))->SetClip(false);
		// Leave space for the version at the bottom.
		rightColumnItems = new LinearLayout(ORIENT_HORIZONTAL, new AnchorLayoutParams(FILL_PARENT, WRAP_CONTENT, 15, NONE, 15, 65));
		root_->Add(rightColumnItems);
	}

	Choice *yesButton = new Choice(yesButtonText_, portrait ? new LinearLayoutParams(1.0f) : nullptr);
	yesButton->SetCentered(portrait);
	yesButton->OnClick.Add([this](UI::EventParams &e) {
		TriggerFinish(DR_OK);
	});
	Choice *noButton = nullptr;
	if (!noButtonText_.empty()) {
		noButton = new Choice(noButtonText_, portrait ? new LinearLayoutParams(1.0f) : nullptr);
		noButton->SetCentered(portrait);
		noButton->OnClick.Add([this](UI::EventParams &e) {
			TriggerFinish(DR_CANCEL);
		});
	}

	// The order of the button depends on the platform, if vertical layout is used.
	// Following UI standards here.
	if (portrait) {
#if PPSSPP_PLATFORM(WINDOWS)
		// On Windows, we put the yes button on the left.
		rightColumnItems->Add(yesButton);
		if (noButton) {
			rightColumnItems->Add(noButton);
		}
#else
		// On other platforms, we put the yes button on the right.
		if (noButton) {
			rightColumnItems->Add(noButton);
		}
		rightColumnItems->Add(yesButton);
#endif
	} else {
		// In horizontal layout, the buttons are placed vertically, we always put the yes button on top.
		rightColumnItems->Add(yesButton);
		if (noButton) {
			rightColumnItems->Add(noButton);
		}
	}

	if (!noButton) {
		// This is an information screen, not a question.
		// Sneak in the version of PPSSPP in the bottom left corner, for debug-reporting user screenshots.
		std::string version = System_GetProperty(SYSPROP_BUILD_VERSION);
		root_->Add(new TextView(version, 0, true, new AnchorLayoutParams(10.0f, NONE, NONE, 10.0f)));
	}
	root_->SetDefaultFocusView(noButton ? noButton : yesButton);
}

void PromptScreen::TriggerFinish(DialogResult result) {
	if (callback_) {
		callback_(result == DR_OK || result == DR_YES);
	}
	UIBaseDialogScreen::TriggerFinish(result);
}

TextureShaderScreen::TextureShaderScreen(std::string_view title) : ListPopupScreen(title) {}

void TextureShaderScreen::CreateViews() {
	auto ps = GetI18NCategory(I18NCat::TEXTURESHADERS);
	ReloadAllPostShaderInfo(screenManager()->getDrawContext());
	
	shaders_ = GetAllTextureShaderInfo();
	for (int i = 0; i < (int)shaders_.size(); ) {
		if (shaders_[i].hidden) {
			shaders_.erase(shaders_.begin() + i);
		} else {
			i++;
		}
	}

	std::vector<std::string> items;
	int selected = -1;
	for (int i = 0; i < (int)shaders_.size(); i++) {
		if (shaders_[i].section == g_Config.sTextureShaderName)
			selected = i;
		items.emplace_back(ps->T(shaders_[i].section, shaders_[i].name));
	}
	adaptor_ = UI::StringVectorListAdaptor(items, selected);

	ListPopupScreen::CreateViews();
}

void TextureShaderScreen::OnCompleted(DialogResult result) {
	if (result != DR_OK)
		return;
	g_Config.sTextureShaderName = shaders_[listView_->GetSelected()].section;
}

NewLanguageScreen::NewLanguageScreen(std::string_view title) : ListPopupScreen(title) {
	// Disable annoying encoding warning
#ifdef _MSC_VER
#pragma warning(disable:4566)
#endif
	auto &langValuesMapping = GetLangValuesMapping();

	std::vector<File::FileInfo> tempLangs;
	g_VFS.GetFileListing("lang", &tempLangs, "ini");
	std::vector<std::string> listing;
	int selected = -1;
	int counter = 0;
	for (size_t i = 0; i < tempLangs.size(); i++) {
		// Skip README
		if (tempLangs[i].name.find("README") != std::string::npos) {
			continue;
		}

		// We only support Arabic on platforms where we have support for the native text rendering
		// APIs, as proper Arabic support is way too difficult to implement ourselves.
#if !(PPSSPP_PLATFORM(WINDOWS) || PPSSPP_PLATFORM(ANDROID))
		if (tempLangs[i].name.find("ar_AE") != std::string::npos) {
			continue;
		}

		if (tempLangs[i].name.find("fa_IR") != std::string::npos) {
			continue;
		}
#endif

		const File::FileInfo &lang = tempLangs[i];
		langs_.push_back(lang);

		std::string code;
		size_t dot = lang.name.find('.');
		if (dot != std::string::npos)
			code = lang.name.substr(0, dot);

		std::string buttonTitle = lang.name;

		if (!code.empty()) {
			auto iter = langValuesMapping.find(code);
			if (iter == langValuesMapping.end()) {
				// No title found, show locale code
				buttonTitle = code;
			} else {
				buttonTitle = iter->second.first;
			}
		}
		if (g_Config.sLanguageIni == code)
			selected = counter;
		listing.push_back(buttonTitle);
		counter++;
	}

	adaptor_ = UI::StringVectorListAdaptor(listing, selected);
}

void NewLanguageScreen::OnCompleted(DialogResult result) {
	if (result != DR_OK)
		return;
	std::string oldLang = g_Config.sLanguageIni;
	std::string iniFile = langs_[listView_->GetSelected()].name;

	std::string_view code, part2;
	if (!SplitStringOnce(iniFile, &code, &part2, '.')) {
		return;
	}

	g_Config.sLanguageIni = code;

	bool iniLoadedSuccessfully = false;
	// Allow the lang directory to be overridden for testing purposes (e.g. Android, where it's hard to
	// test new languages without recompiling the entire app, which is a hassle).
	const Path langOverridePath = GetSysDirectory(DIRECTORY_SYSTEM) / "lang";

	// If we run into the unlikely case that "lang" is actually a file, just use the built-in translations.
	if (!File::Exists(langOverridePath) || !File::IsDirectory(langOverridePath))
		iniLoadedSuccessfully = g_i18nrepo.LoadIni(g_Config.sLanguageIni);
	else
		iniLoadedSuccessfully = g_i18nrepo.LoadIni(g_Config.sLanguageIni, langOverridePath);

	if (iniLoadedSuccessfully) {
		RecreateViews();
		System_Notify(SystemNotification::UI);
	} else {
		// Failed to load the language ini. Shouldn't really happen, but let's just switch back to the old language.
		g_Config.sLanguageIni = oldLang;
	}
}

void LogoScreen::Next() {
	if (!switched_) {
		switched_ = true;
		Path gamePath = boot_filename;

		switch (afterLogoScreen_) {
		case AfterLogoScreen::TO_GAME_SETTINGS:
			if (!gamePath.empty()) {
				screenManager()->switchScreen(new EmuScreen(gamePath));
			} else {
				screenManager()->switchScreen(new MainScreen());
			}
			screenManager()->push(new GameSettingsScreen(gamePath));
			break;
		case AfterLogoScreen::MEMSTICK_SCREEN_INITIAL_SETUP:
			screenManager()->switchScreen(new MemStickScreen(true));
			break;
		case AfterLogoScreen::DEFAULT:
		default:
			if (boot_filename.size()) {
				screenManager()->switchScreen(new EmuScreen(gamePath));
			} else {
				screenManager()->switchScreen(new MainScreen());
			}
			break;
		}
	}
}

// The intro: the duck shoots in with its earlier frames behind it, goes too far, and is wound back.
// Then it winks and gives a thumbs up.
static constexpr double INTRO_SECONDS = 4.0, INTRO_FADE = 0.35, WINK = 2.15;

// Parts of assets/ui_images/duck_intro.png: place in the sheet, size, and place in the logo (768 x 768).
struct DuckPart { float u, v, w, h, x, y; };
static constexpr float DUCK_SHEET = 1024.0f, DUCK_CENTER = 384.0f, DUCK_TOP = 143.0f, DUCK_BOTTOM = 687.0f;
static constexpr DuckPart DUCK_FRONT{ 2, 2, 510, 424, 40, 136 }, DUCK_GHOSTS[2]{ { 516, 2, 346, 424, 294, 136 }, { 2, 430, 347, 424, 380, 136 } }, DUCK_EYE{ 516, 430, 113, 70, 250, 254 };
static constexpr DuckPart DUCK_ARROWS[3]{ { 516, 520, 86, 98, 243, 594 }, { 626, 520, 85, 98, 336, 594 }, { 736, 520, 85, 98, 428, 594 } };

static constexpr DuckPart DUCK_LID{ 640, 430, 112, 72, 250, 253 }, DUCK_HAND{ 516, 634, 161, 380, -18, 432 }, DUCK_ARM{ 516, 1008, 161, 4, -18, 806 }, DUCK_STAR{ 720, 640, 124, 124, 0, 0 };

static float IntroPart(double t, double from, double to) { return (float)std::clamp((t - from) / (to - from), 0.0, 1.0); }

DuckWink DuckWinkAt(double t) {
	constexpr double OPEN = 0.6;
	const float u = IntroPart(t, -DUCK_WINK_BEFORE, -0.05) - 1.0f, down = IntroPart(t, OPEN + 0.15, DUCK_WINK_AFTER);
	return {
		IntroPart(t, -0.05, 0.0) * (1.0f - IntroPart(t, OPEN, OPEN + 0.05)),
		sinf(IntroPart(t, 0.0, OPEN - 0.1) * 3.14159f),
		1.0f + 2.7f * u * u * u + 1.7f * u * u - down * down,
	};
}

// How far the duck is from its place, in units of the logo: in from the right, too far, and back.
static float DuckOffset(double t, float outside) {
	constexpr float TOO_FAR = -120.0f;
	if (t < 0.65) {
		const float left = 1.0f - IntroPart(t, 0.1, 0.65);
		return TOO_FAR + (outside - TOO_FAR) * left * left * left;
	}
	const float back = IntroPart(t, 0.85, 1.3);
	return TOO_FAR * (1.0f - back * back * (3.0f - 2.0f * back));
}

LogoScreen::LogoScreen(AfterLogoScreen afterLogoScreen)
	: afterLogoScreen_(afterLogoScreen) {
}

LogoScreen::~LogoScreen() {
	if (duck_) duck_->Release();
}

void LogoScreen::deviceLost() {
	if (duck_) duck_->Release();
	duck_ = nullptr;
	UIBaseScreen::deviceLost();
}

void LogoScreen::update() {
	UIBaseScreen::update();
	// The time begins with the first picture. Without any picture this does not wait forever.
	if (start_ > 0.0 ? time_now_d() - start_ > INTRO_SECONDS : ++frames_ > 1200) Next();
	if (!winked_ && !switched_ && start_ > 0.0 && time_now_d() - start_ > WINK) {
		winked_ = true;
		if (g_Config.bEnableSound && !g_Config.bDisableWinkSound) g_BackgroundAudio.SFX().Play(UI::UISound::INTRO_WINK, Volume100ToMultiplier(g_Config.iUIVolume));
	}
}

void LogoScreen::sendMessage(UIMessage message, const char *value) {
	if (message == UIMessage::REQUEST_GAME_BOOT && screenManager()->topScreen() == this) {
		screenManager()->switchScreen(new EmuScreen(Path(value)));
	}
}

bool LogoScreen::key(const KeyInput &key) {
	if (key.deviceId != DEVICE_ID_MOUSE && (key.flags & KeyInputFlags::DOWN)) {
		Next();
		return true;
	}
	return false;
}

bool LogoScreen::touch(const TouchInput &touch) {
	if (touch.flags & TouchInputFlags::DOWN) {
		Next();
		return true;
	}
	return false;
}

void LogoScreen::DrawForeground(UIContext &dc) {
	if (!duck_ && !duckFailed_) {
		duck_ = CreateTextureFromFile(dc.GetDrawContext(), "ui_images/duck_intro.png", ImageFileType::PNG, false);
		duckFailed_ = !duck_;
	}
	if (start_ <= 0.0) start_ = time_now_d();
	const double t = time_now_d() - start_;
	const Bounds &bounds = GetLayoutBounds(dc);
	const Bounds &full = dc.GetBounds();
	const float all = 1.0f - IntroPart(t, INTRO_SECONDS - INTRO_FADE, INTRO_SECONDS);

	dc.Begin();

	// Duck, arrows, name and three lines, centered as one group.
	const float duckHeight = std::min(bounds.h * 0.46f, bounds.w * 0.62f), scale = duckHeight / (DUCK_BOTTOM - DUCK_TOP);
	const float nameHeight = duckHeight * 0.30f, line = std::clamp(bounds.h * 0.052f, 22.0f, 30.0f);
	const float top = bounds.centerY() - (duckHeight + nameHeight * 1.5f + line * 2.0f) * 0.5f;
	const float outside = (full.w * 0.5f) / scale + 350.0f;

	if (duck_) {
		dc.GetDrawContext()->BindTexture(0, duck_);
		const auto piece = [&](const DuckPart &p, float x, float y, float w, float h, uint32_t color) {
			dc.Draw()->DrawTexRect(x, y, x + w, y + h, p.u / DUCK_SHEET, p.v / DUCK_SHEET, (p.u + p.w) / DUCK_SHEET, (p.v + p.h) / DUCK_SHEET, color);
		};
		const auto left = [&](float x) { return bounds.centerX() + (x - DUCK_CENTER) * scale; };
		const auto above = [&](float y) { return top + (y - DUCK_TOP) * scale; };
		const auto part = [&](const DuckPart &p, float offset, uint32_t color) { piece(p, left(p.x + offset), above(p.y), p.w * scale, p.h * scale, color); };
		// The older a frame, the later it follows.
		part(DUCK_GHOSTS[1], DuckOffset(t - 0.16, outside), colorAlpha(0xFFFFFFFF, all));
		part(DUCK_GHOSTS[0], DuckOffset(t - 0.08, outside), colorAlpha(0xFFFFFFFF, all));
		part(DUCK_FRONT, DuckOffset(t, outside), colorAlpha(0xFFFFFFFF, all));
		// The eye lights up when the duck is back in its place.
		const float flash = IntroPart(t, 1.3, 1.4) * (1.0f - IntroPart(t, 1.4, 1.75));
		if (flash > 0.0f) part(DUCK_EYE, DuckOffset(t, outside), colorAlpha(0xFFFFFFFF, flash * all));
		const DuckWink wink = DuckWinkAt(t - WINK);
		if (wink.lid > 0.0f) part(DUCK_LID, 0.0f, colorAlpha(0xFFFFFFFF, wink.lid * all));
		// Two sparks fly up with the wink.
		if (wink.spark > 0.01f) {
			const float at[2][3] = { { 182.0f, 177.0f, 0.95f }, { 119.0f, 251.0f, 0.5f } };
			for (const float *s : at) {
				const float size = DUCK_STAR.w * s[2] * wink.spark * scale;
				piece(DUCK_STAR, left(s[0]) - size * 0.5f, above(s[1]) - size * 0.5f, size, size, colorAlpha(0xFFFFFFFF, all));
			}
		}
		// The hand comes up from below, a little too high at first, and goes down again.
		if (wink.hand > 0.0f) {
			const float low = (bounds.y2() + 40.0f - above(DUCK_HAND.y)) * (1.0f - wink.hand) + 6.0f * scale * sinf((float)(t - WINK) * 9.0f);
			const float y = above(DUCK_HAND.y) + low, armY = y + (DUCK_ARM.y - DUCK_HAND.y) * scale;
			piece(DUCK_HAND, left(DUCK_HAND.x), y, DUCK_HAND.w * scale, DUCK_HAND.h * scale, colorAlpha(0xFFFFFFFF, all));
			if (armY < full.y2()) piece(DUCK_ARM, left(DUCK_ARM.x), armY, DUCK_ARM.w * scale, full.y2() - armY, colorAlpha(0xFFFFFFFF, all));
		}
		// The arrows light up one after another while the duck goes back.
		static constexpr uint32_t COLORS[3] = { 0xFF1AC2FF, 0xFF2AA2CF, 0xFF357A8A };
		const float arrows = IntroPart(t, 0.65, 0.85);
		for (int i = 0; i < 3; ++i) {
			const double on = 0.85 + 0.15 * (2 - i);
			const float light = IntroPart(t, on, on + 0.05) * (1.0f - IntroPart(t, on + 0.1, on + 0.3));
			part(DUCK_ARROWS[i], 0.0f, colorAlpha(colorBlend(0xFFE0F6FF, COLORS[i], light), arrows * all));
		}
		dc.Flush();
		dc.RebindTexture();
	}

	const float name = IntroPart(t, 1.3, 1.65), lines = IntroPart(t, 1.6, 1.95) * all;
	{
		const FontStyle *big = UI::GetTextStyle(dc, UI::TextSize::Big);
		float w = 0.0f, h = 0.0f;
		dc.SetFontStyle(*big);
		dc.MeasureText(*big, 1.0f, 1.0f, ROLLBACK_BRAND_NAME, &w, &h);
		const float textScale = w > 0.0f && h > 0.0f ? std::min(nameHeight / h, (bounds.w - 32.0f) / w) : 1.0f;
		dc.SetFontScale(textScale, textScale);
		dc.DrawText(ROLLBACK_BRAND_NAME, bounds.centerX(), top + duckHeight + nameHeight * 0.85f + 14.0f * (1.0f - name) * (1.0f - name), colorAlpha(0xFFFFFFFF, name * all), ALIGN_CENTER);
		dc.SetFontScale(1.0f, 1.0f);
	}
	dc.SetFontStyle(*UI::GetTextStyle(dc, UI::TextSize::Small));
	const float y = top + duckHeight + nameHeight * 1.5f + line * 0.5f;
	dc.DrawText(ROLLBACK_APP_VERSION, bounds.centerX(), y, colorAlpha(0xFF1AC2FF, lines), ALIGN_CENTER);
	dc.DrawText(ROLLBACK_TAGLINE, bounds.centerX(), y + line, colorAlpha(0xFFFBF5E2, lines), ALIGN_CENTER);
	// PPSSPP is GPL 2.0 or later, and with aemu_postoffice, libkirk and xBRZ (GPL 3.0) the whole app is
	// GPL 3.0 or later. A modified version must keep such a notice.
	const bool tall = bounds.h > bounds.w;  // two short lines, beside the arm
	dc.DrawText(tall ? "Based on PPSSPP\nFree Software under GPL 3.0+" : "Based on PPSSPP - Free Software under GPL 3.0+", bounds.x2() - 16.0f, bounds.y2() - 12.0f, colorAlpha(0xFFDAC68C, lines), ALIGN_RIGHT | ALIGN_BOTTOM);
	dc.SetFontStyle(dc.GetTheme().uiFont);
	dc.Flush();
}

class CreditsScroller : public UI::View {
public:
	CreditsScroller(UI::LayoutParams *layoutParams) : UI::View(layoutParams) {}
	bool Touch(const TouchInput &touch) override {
		if (touch.id != 0)
			return false;
		if (touch.flags & TouchInputFlags::DOWN) {
			dragYStart_ = touch.y;
			dragYOffsetStart_ = dragOffset_;
		}
		if (touch.flags & TouchInputFlags::UP) {
			dragYStart_ = -1.0f;
		}
		if (touch.flags & TouchInputFlags::MOVE) {
			if (dragYStart_ >= 0.0f) {
				dragOffset_ = dragYOffsetStart_ + (touch.y - dragYStart_);
			}
		}
		return true;
	}
	void Draw(UIContext &dc) override;
private:
	Instant startTime_ = Instant::Now();
	double dragYStart_ = -1.0;
	double dragOffset_ = 0.0;
	double dragYOffsetStart_ = 0.0;
};

std::string_view CreditsScreen::GetTitle() const {
	auto mm = GetI18NCategory(I18NCat::MAINMENU);
	return mm->T("About PPSSPP");
}

void CreditsScreen::CreateDialogViews(UI::ViewGroup *parent) {
	using namespace UI;

	auto di = GetI18NCategory(I18NCat::DIALOG);
	auto cr = GetI18NCategory(I18NCat::PSPCREDITS);
	auto mm = GetI18NCategory(I18NCat::MAINMENU);

	const bool portrait = GetDeviceOrientation() == DeviceOrientation::Portrait;

	const bool gold = System_GetPropertyBool(SYSPROP_APP_GOLD);

	/*
	if (System_GetPropertyBool(SYSPROP_APP_GOLD)) {
		root_->Add(new ShinyIcon(ImageID("I_ICON_GOLD"), new AnchorLayoutParams(WRAP_CONTENT, WRAP_CONTENT, 10, 10, NONE, NONE, false)))->SetScale(1.5f);
	} else {
		root_->Add(new ImageView(ImageID("I_ICON"), "", IS_DEFAULT, new AnchorLayoutParams(WRAP_CONTENT, WRAP_CONTENT, 10, 10, NONE, NONE, false)))->SetScale(1.5f);
	}*/

	constexpr float columnWidth = 265.0f;

	LinearLayout *left;
	LinearLayout *right;
	if (portrait) {
		parent->Add(new CreditsScroller(new LinearLayoutParams(1.0f)));

		LinearLayout *columns = parent->Add(new LinearLayout(ORIENT_HORIZONTAL));

		left = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, WRAP_CONTENT, Margins(10))));
		columns->Add(new Spacer(ORIENT_VERTICAL, new LinearLayoutParams(1.0f)));
		right = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, WRAP_CONTENT, Margins(10))));
	} else {
		LinearLayout *columns = parent->Add(new LinearLayout(ORIENT_HORIZONTAL, new LinearLayoutParams(1.0f)));

		left = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, FILL_PARENT, Margins(10))));
		left->Add(new Spacer(0.0f, new LinearLayoutParams(1.0f)));
		columns->Add(new CreditsScroller(new LinearLayoutParams(WRAP_CONTENT, FILL_PARENT, 1.0f)));
		right = columns->Add(new LinearLayout(ORIENT_VERTICAL, new LinearLayoutParams(columnWidth, FILL_PARENT, Margins(10))));
		right->Add(new Spacer(0.0f, new LinearLayoutParams(1.0f)));
	}

	// No "Buy PPSSPP Gold" here: it does not pay for this app.
	left->Add(new Choice(cr->T("PPSSPP Forums"), ImageID("I_LINK_OUT")))->OnClick.Add([](UI::EventParams &e) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://forums.ppsspp.org");
	});
	left->Add(new Choice(cr->T("Discord"), ImageID("I_LOGO_DISCORD")))->OnClick.Add([](UI::EventParams &e) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://discord.gg/5NJB6dD");
	});
	left->Add(new Choice("www.ppsspp.org", ImageID("I_LINK_OUT")))->OnClick.Add([](UI::EventParams &e) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org");
	});
	right->Add(new Choice(cr->T("Privacy Policy"), ImageID("I_LINK_OUT")))->OnClick.Add([](UI::EventParams &e) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://www.ppsspp.org/privacy");
	});
	right->Add(new Choice(cr->T("@PPSSPP_emu"), ImageID("I_LOGO_X")))->OnClick.Add([](UI::EventParams &e) {
		System_LaunchUrl(LaunchUrlType::BROWSER_URL, "https://x.com/PPSSPP_emu");
	});

	if (System_GetPropertyBool(SYSPROP_SUPPORTS_SHARE_TEXT)) {
		right->Add(new Choice(cr->T("Share PPSSPP"), ImageID("I_SHARE")))->OnClick.Add([](UI::EventParams &e) {
			auto cr = GetI18NCategory(I18NCat::PSPCREDITS);
			System_ShareText(cr->T("CheckOutPPSSPP", "Check out PPSSPP, the awesome PSP emulator: https://www.ppsspp.org/"));
		});
	}
}

void CreditsScreen::update() {
	UISimpleBaseDialogScreen::update();
	UpdateUIState(UISTATE_MENU);
}

void CreditsScroller::Draw(UIContext &dc) {
	auto cr = GetI18NCategory(I18NCat::PSPCREDITS);

	std::string specialthanksMaxim = "Maxim ";
	specialthanksMaxim += cr->T("specialthanksMaxim", "for his amazing Atrac3+ decoder work");

	std::string specialthanksKeithGalocy = "Keith Galocy ";
	specialthanksKeithGalocy += cr->T("specialthanksKeithGalocy", "at NVIDIA (hardware, advice)");

	std::string specialthanksOrphis = "Orphis (";
	specialthanksOrphis += cr->T("build server");
	specialthanksOrphis += ')';

	std::string specialthanksangelxwind = "angelxwind (";
	specialthanksangelxwind += cr->T("iOS builds");
	specialthanksangelxwind += ')';

	std::string specialthanksW_MS = "W.MS (";
	specialthanksW_MS += cr->T("iOS builds");
	specialthanksW_MS += ')';

	std::string specialthankssolarmystic = "solarmystic (";
	specialthankssolarmystic += cr->T("testing");
	specialthankssolarmystic += ')';

	std::string_view credits[] = {
		System_GetPropertyBool(SYSPROP_APP_GOLD) ? "PPSSPP Gold" : "PPSSPP",
		"",
		cr->T("title", "A fast and portable PSP emulator"),
		"",
		"",
		cr->T("created", "Created by"),
		"Henrik Rydg\xc3\xa5rd",
		"",
		"",
		cr->T("contributors", "Contributors:"),
		"unknownbrackets",
		"oioitff",
		"xsacha",
		"raven02",
		"tpunix",
		"orphis",
		"sum2012",
		"mikusp",
		"aquanull",
		"The Dax",
		"bollu",
		"tmaul",
		"artart78",
		"ced2911",
		"soywiz",
		"kovensky",
		"xele",
		"chaserhjk",
		"evilcorn",
		"daniel dressler",
		"makotech222",
		"CPkmn",
		"mgaver",
		"jeid3",
		"cinaera/BeaR",
		"jtraynham",
		"Kingcom",
		"arnastia",
		"lioncash",
		"JulianoAmaralChaves",
		"vnctdj",
		"kaienfr",
		"shenweip",
		"Danyal Zia",
		"Igor Calabria",
		"Coldbird",
		"Kyhel",
		"xebra",
		"LunaMoo",
		"zminhquanz",
		"ANR2ME",
		"adenovan",
		"iota97",
		"Lubos",
		"stenzek",  // For retroachievements integration
		"fp64",
		"",
		cr->T("specialthanks", "Special thanks to:"),
		specialthanksMaxim,
		specialthanksKeithGalocy,
		specialthanksOrphis,
		specialthanksangelxwind,
		specialthanksW_MS,
		specialthankssolarmystic,
		cr->T("all the forum mods"),
		"",
		cr->T("this translation by", ""),   // Empty string as this is the original :)
		cr->T("translators1", ""),
		cr->T("translators2", ""),
		cr->T("translators3", ""),
		cr->T("translators4", ""),
		cr->T("translators5", ""),
		cr->T("translators6", ""),
		"",
		cr->T("written", "Written in C++ for speed and portability"),
		"",
		"",
		cr->T("tools", "Free tools used:"),
#if PPSSPP_PLATFORM(ANDROID)
		"Android SDK + NDK",
#endif
#if defined(SDL)
		"SDL",
#endif
		"CMake",
		"freetype2",
		"zlib",
		"rcheevos",
		"SPIRV-Cross",
		"armips",
		"Basis Universal",
		"cityhash",
		"zstd",
		"glew",
		"libchdr",
		"xxhash",
		"naett-http",
		"PSP SDK",
		"",
		"",
		cr->T("website", "Check out the website:"),
		"www.ppsspp.org",
		cr->T("list", "compatibility lists, forums, and development info"),
		"",
		"",
		cr->T("check", "Also check out Dolphin, the best Wii/GC emu around:"),
		"https://www.dolphin-emu.org",
		"",
		"",
		cr->T("info1", "PPSSPP is only intended to play games you own."),
		cr->T("info2", "Please make sure that you own the rights to any games"),
		cr->T("info3", "you play by owning the UMD or by buying the digital"),
		cr->T("info4", "download from the PSN store on your real PSP."),
		"",
		"",
		cr->T("info5", "PSP is a trademark by Sony, Inc."),
	};

	// TODO: This is kinda ugly, done on every frame...
	char temp[256];
	if (System_GetPropertyBool(SYSPROP_APP_GOLD)) {
		snprintf(temp, sizeof(temp), "PPSSPP Gold %s", PPSSPP_GIT_VERSION);
	} else {
		snprintf(temp, sizeof(temp), "PPSSPP %s", PPSSPP_GIT_VERSION);
	}
	credits[0] = (const char *)temp;

	dc.Begin();

	Bounds &bounds = bounds_;
	bounds = bounds.Inset(10.f, 10.f);
	const int numItems = ARRAY_SIZE(credits);
	int itemHeight = 36;
	int contentsHeight = numItems * itemHeight + bounds.h + 200;

	const float t = (float)(startTime_.ElapsedSeconds() * 60.0);

	const float yOffset = fmodf(t - dragOffset_, (float)contentsHeight);

	float y = bounds.h - yOffset;
	for (int i = 0; i < numItems; i++, y += itemHeight) {
		if (y + itemHeight < 0.0f)
			continue;
		if (y > bounds.h)
			continue;
		float fadeLength = 64.0f;
		float alpha = linearInOut(y, 64, bounds.h - fadeLength * 2.0f, 64);
		uint32_t textColor = colorAlpha(dc.GetTheme().infoStyle.fgColor, alpha);

		if (alpha > 0.0f) {
			dc.SetFontScale(ease(alpha), ease(alpha));
			dc.DrawText(credits[i], bounds.centerX(), y + bounds.y, textColor, ALIGN_HCENTER);
			dc.SetFontScale(1.0f, 1.0f);
		}
	}

	dc.Flush();
}
