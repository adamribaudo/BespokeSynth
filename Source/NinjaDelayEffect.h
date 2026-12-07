/**
    bespoke synth, a software modular synthesizer
    Copyright (C) 2026 Ryan Challinor (contact: awwbees@gmail.com)

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
**/
//
//  NinjaDelayEffect.h
//
//  Up to eight independent delay taps, each with a filter inside its feedback loop: every
//  repeat passes through the tap's lowpass, highpass, bandpass or notch filter again, so the
//  echoes get progressively thinner, darker or more resonant as they decay. Each tap has its
//  own time (in ms or synced to the transport), feedback (negative feedback inverts each
//  repeat), filter and wet level, plus a dry pass-through. Very short times turn a tap into a
//  filtered comb resonator.
//  Modelled on the feature set of Jeskola Ninja Delay (Oskari Tammelin) for Jeskola Buzz;
//  written from scratch for Bespoke.
//

#pragma once

#include <array>

#include "IAudioEffect.h"
#include "RollingBuffer.h"
#include "BiquadFilter.h"
#include "Slider.h"
#include "Checkbox.h"
#include "DropdownList.h"
#include "Transport.h"
#include "Ramp.h"

class NinjaDelayEffect : public IAudioEffect, public IFloatSliderListener, public IIntSliderListener, public IDropdownListener
{
public:
   NinjaDelayEffect();

   static IAudioEffect* Create() { return new NinjaDelayEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "jeskola-ninja-delay"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override;
   void IntSliderUpdated(IntSlider* slider, int oldVal, double time) override;
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override;

   static constexpr int kMaxTaps = 8;
   static constexpr float kMaxDelayMs = 5000;

private:
   //IDrawableModule
   void DrawModule() override;
   void GetModuleDimensions(float& width, float& height) override;

   void UpdateLayout(); //shows the rows of the taps in use; follows mNumTaps however it changed (UI, load, modulation)
   void ClearTap(int tap);

   struct Tap
   {
      Tap();
      void UpdateFilter(); //recomputes the loop filter, only when its type, cutoff or bandwidth moved

      RollingBuffer mBuffer;
      std::array<BiquadFilter, ChannelBuffer::kMaxNumChannels> mFilters;
      float mTimeMs{ 375 };
      NoteInterval mInterval{ kInterval_8nd };
      float mFeedback{ .75f };
      float mWet{ 0 };
      FilterType mFilterType{ kFilterType_Highpass };
      float mCutoff{ 550 };
      float mBandwidth{ 100 };
      FilterType mAppliedFilterType{ kFilterType_Off };
      float mAppliedCutoff{ -1 };
      float mAppliedBandwidth{ -1 };
      Ramp mDelayRamp;
      DropdownList* mIntervalSelector{ nullptr };
      FloatSlider* mTimeSlider{ nullptr };
      FloatSlider* mFeedbackSlider{ nullptr };
      FloatSlider* mWetSlider{ nullptr };
      DropdownList* mFilterTypeSelector{ nullptr };
      FloatSlider* mCutoffSlider{ nullptr };
      FloatSlider* mBandwidthSlider{ nullptr };
   };

   std::array<Tap, kMaxTaps> mTaps;
   int mNumTaps{ 1 };
   bool mDry{ true };
   IntSlider* mNumTapsSlider{ nullptr };
   Checkbox* mDryCheckbox{ nullptr };
   float mHeaderHeight{ 0 };
   float mRowHeight{ 0 };
   int mLayoutTaps{ -1 }; //the tap count UpdateLayout last laid out
};
