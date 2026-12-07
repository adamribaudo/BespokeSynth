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
//  ExciterEffect.h
//
//  Ported from Oomek Exciter by Radoslaw Dutkiewicz (Jeskola Buzz machine, GPL-3.0-or-later)
//
//  A harmonic exciter: a one-pole highpass ("pre") picks out the top of the signal, which is
//  driven into a soft saturator to grow new harmonics; a second one-pole highpass ("post")
//  keeps only the upper part of what the saturator made, and that is added to the untouched
//  input at the "amount" level, brightening the sound without boosting what was already there.
//

#pragma once

#include <array>

#include "IAudioEffect.h"
#include "Slider.h"
#include "Checkbox.h"

class ExciterEffect : public IAudioEffect, public IFloatSliderListener
{
public:
   ExciterEffect();

   static IAudioEffect* Create() { return new ExciterEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "oomek-exciter"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override;

   static constexpr float kAmountMinDb = -60; //the bottom of the amount slider is silence (-inf)

private:
   //IDrawableModule
   void DrawModule() override;

   void UpdateTargets(); //converts the slider values to gains and coefficients, only when they moved
   void Reset();

   //controls, in real units
   float mDriveDb{ 18.06f }; //gain into the saturator; Buzz default 60 (drlv .5 -> x8)
   float mPreHz{ 5349 }; //Buzz default 0x80 (coefficient .5333 at 44.1kHz)
   float mPostHz{ 2019 }; //Buzz default 0x3C (coefficient .25 at 44.1kHz)
   float mAmountDb{ -6.02f }; //Buzz default 0x3C (amlv .5)
   FloatSlider* mDriveSlider{ nullptr };
   FloatSlider* mPreSlider{ nullptr };
   FloatSlider* mPostSlider{ nullptr };
   FloatSlider* mAmountSlider{ nullptr };

   //what the controls ask for, and the gliding values the audio actually uses
   float mDriveTarget{ 0 };
   float mPreTarget{ 0 };
   float mPostTarget{ 0 };
   float mAmountTarget{ 0 };
   float mDriveGain{ 0 };
   float mPreCoeff{ 0 };
   float mPostCoeff{ 0 };
   float mAmountGain{ 0 };
   bool mPrimed{ false }; //false until the gliding values have jumped to their first targets

   //the values UpdateTargets last converted
   float mAppliedDriveDb{ 0 };
   float mAppliedPreHz{ 0 };
   float mAppliedPostHz{ 0 };
   float mAppliedAmountDb{ 0 };
   int mAppliedSampleRate{ 0 };

   //per channel state of the two one-pole lowpasses whose complement is the highpass
   std::array<float, ChannelBuffer::kMaxNumChannels> mPreLowpass{};
   std::array<float, ChannelBuffer::kMaxNumChannels> mPostLowpass{};
};
