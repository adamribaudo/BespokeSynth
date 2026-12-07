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
// Ported from Elak Dist 2 by Johan Larsby (Jeskola Buzz machine, LGPL-2.0-or-later)
//
//  Dist2Effect.h
//
//  A lo-fi "scatter" distortion: at a fixed interval it disturbs single samples. "replace"
//  swaps a sample for a random positive value, "halve" halves it and adds or subtracts a
//  random value, "rectify" flips the positive half of the wave negative for the first half
//  of every interval. Short intervals give gritty, aliased noise; longer ones a buzzing
//  comb of clicks.
//

#pragma once

#include <array>

#include "IAudioEffect.h"
#include "ChannelBuffer.h"
#include "Slider.h"
#include "DropdownList.h"

class Dist2Effect : public IAudioEffect, public IFloatSliderListener, public IDropdownListener
{
public:
   Dist2Effect();

   static IAudioEffect* Create() { return new Dist2Effect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override { mEnabled = enabled; }
   float GetEffectAmount() override;
   std::string GetType() override { return "elak-dist2"; }

   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override;
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override;

private:
   enum class Kind
   {
      kReplace,
      kHalve,
      kRectify
   };

   //IDrawableModule
   void DrawModule() override;

   void UpdateAmountShowing();

   Kind mKind{ Kind::kReplace };
   float mIntervalMs{ 2000.0f / 44100 }; //the original's interval of 1 (a scatter every 2nd sample) at Buzz's usual 44.1kHz
   //the original defaulted to 512 out of 32768 (-36dB), where a replaced sample is all but silent and the amount
   //is inaudible on a full-level sound; the range here starts where it begins to be heard
   float mAmountDb{ -6 };
   float mAmountLinear{ 0 };
   float mAmountLinearDb{ 1000 }; //the dB mAmountLinear was computed for; out of range, so the first sample computes it

   DropdownList* mKindSelector{ nullptr };
   FloatSlider* mIntervalSlider{ nullptr };
   FloatSlider* mAmountSlider{ nullptr };

   std::array<int, ChannelBuffer::kMaxNumChannels> mCount{}; //samples since the last scatter, per channel
};
