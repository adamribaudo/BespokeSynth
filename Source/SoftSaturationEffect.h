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
//  SoftSaturationEffect.h
//
//  Ported from Graue SoftSat (Jeskola Buzz machine, public domain)
//
//  A saturating limiter: the signal passes untouched below a knee, bends smoothly above it and
//  can never exceed the threshold, which is the output ceiling. Hardness places the knee: low
//  hardness starts bending early and gently, high hardness stays clean up to just under the
//  ceiling and then turns over sharply, close to a hard clip.
//

#pragma once

#include "IAudioEffect.h"
#include "Slider.h"
#include "Checkbox.h"

class SoftSaturationEffect : public IAudioEffect, public IFloatSliderListener
{
public:
   SoftSaturationEffect();

   static IAudioEffect* Create() { return new SoftSaturationEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override { mEnabled = enabled; }
   float GetEffectAmount() override;
   std::string GetType() override { return "graue-softsat"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override;

private:
   //IDrawableModule
   void DrawModule() override;

   float mThresholdDb{ 0 }; //output ceiling; 0 dB is full scale, as 32768 was in Buzz
   float mHardness{ .5f }; //0-1, shown as the original showed it (value / 2048)
   bool mMakeup{ false }; //raise the output so the ceiling sits at full scale whatever the threshold
   FloatSlider* mThresholdSlider{ nullptr };
   FloatSlider* mHardnessSlider{ nullptr };
   Checkbox* mMakeupCheckbox{ nullptr };
};
