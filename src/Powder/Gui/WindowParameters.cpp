#include "WindowParameters.hpp"
#include "prefs/GlobalPrefs.h"

namespace Powder::Gui
{
	Point WindowParameters::GetScaledWindowSize() const
	{
		int32_t scale = frameType == FrameType::fixed ? fixedScale : 1;
		return { windowSize.X * scale, windowSize.Y * scale };
	}

	WindowParameters::NeedToChange WindowParameters::GetNeedToChange(const WindowParameters &newWindowParameters) const
	{
		auto needToChange = NeedToChange::nothing;
		auto raiseLevel = [&](NeedToChange newNeedToChange) {
			needToChange = std::max(needToChange, newNeedToChange);
		};
		// TODO-REDO_UI: verify that these are as good as possible, i.e. they don't change things that don't need to be changed
		if (windowSize                  != newWindowParameters.windowSize                 ) raiseLevel(NeedToChange::window);
		if (frameType                   != newWindowParameters.frameType                  ) raiseLevel(NeedToChange::window);
		if (fullscreenChangeResolution  != newWindowParameters.fullscreenChangeResolution ) raiseLevel(NeedToChange::window);
		if (blurryScaling               != newWindowParameters.blurryScaling              ) raiseLevel(NeedToChange::window);
		if (fixedScale                  != newWindowParameters.fixedScale                 ) raiseLevel(NeedToChange::settings);
		if (fullscreenForceIntegerScale != newWindowParameters.fullscreenForceIntegerScale) raiseLevel(NeedToChange::settings);
		return needToChange;
	}

	void WindowParameters::SetPrefs() const
	{
		auto &prefs = GlobalPrefs::Ref();
		GlobalPrefs::DeferWrite dw(prefs);
		prefs.Set("Resizable"          , frameType == Gui::WindowParameters::FrameType::resizable );
		prefs.Set("Fullscreen"         , frameType == Gui::WindowParameters::FrameType::fullscreen);
		prefs.Set("AltFullscreen"      , fullscreenChangeResolution                               );
		prefs.Set("ForceIntegerScaling", fullscreenForceIntegerScale                              );
		prefs.Set("Scale"              , fixedScale                                               );
		prefs.Set("BlurryScaling"      , blurryScaling                                            );
	}
}
