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
//  ChorusEffect.h
//
//  Up to three chorus voices, each a short delay swept by a sine or triangle LFO, with its
//  own feedback path (negative feedback inverts each pass). The voices sit at offset points
//  of the LFO cycle and can each be given a little more delay than the last; the right
//  channel reads the LFO at its own phase offset, so a mono input comes out stereo.
//  Modelled on the feature set of WhiteNoise Chorus for Jeskola Buzz; written from scratch
//  for Bespoke.
//

#pragma once

#include <array>

#include "IAudioEffect.h"
#include "RollingBuffer.h"
#include "Slider.h"
#include "Checkbox.h"
#include "DropdownList.h"

class ChorusEffect : public IAudioEffect, public IFloatSliderListener, public IIntSliderListener, public IDropdownListener
{
public:
   ChorusEffect();

   static IAudioEffect* Create() { return new ChorusEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "whitenoise-chorus"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override {}
   void IntSliderUpdated(IntSlider* slider, int oldVal, double time) override {}
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override {}

   static constexpr int kMaxVoices = 3;
   static constexpr float kMaxDelayMs = 50;
   static constexpr float kMaxDepthMs = 50;
   static constexpr float kMaxSpreadMs = 10;
   //longest delay any voice can reach (delay + depth + spread for the last voice), plus headroom
   static constexpr float kBufferMs = kMaxDelayMs + kMaxDepthMs + kMaxSpreadMs * (kMaxVoices - 1) + 10;

private:
   //IDrawableModule
   void DrawModule() override;
   void GetModuleDimensions(float& width, float& height) override;

   void Clear();
   static float Lfo(double phase, float triangleAmount);

   enum Shape
   {
      kShape_Sine,
      kShape_Triangle
   };

   //a value that follows its target with a short one-pole glide, so that jumps don't click
   struct Glide
   {
      void Follow(float target, float coef) { mValue += (target - mValue) * coef; }
      float mValue{ 0 };
   };

   struct Voice
   {
      Voice();

      RollingBuffer mBuffer; //this voice's output, for its feedback path
      Glide mLevel; //fades a voice in or out as the voice count changes
   };

   RollingBuffer mInputBuffer;
   std::array<Voice, kMaxVoices> mVoices;
   double mLfoPhase{ 0 }; //in cycles, 0-1
   bool mGlidesPrimed{ false };

   int mNumVoices{ 1 };
   Shape mShape{ kShape_Sine };
   float mDelayMs{ .35f };
   float mDepthMs{ 1.25f };
   float mRate{ 1.25f };
   float mVoicePhase{ 45 }; //degrees
   float mStereoPhase{ 90 }; //degrees
   float mSpreadMs{ 0 };
   float mFeedback{ .5f };
   float mMix{ .5f };

   Glide mDelayGlide;
   Glide mDepthGlide;
   Glide mVoicePhaseGlide;
   Glide mStereoPhaseGlide;
   Glide mSpreadGlide;
   Glide mFeedbackGlide;
   Glide mMixGlide;
   Glide mTriangleGlide; //0 = sine, 1 = triangle

   IntSlider* mNumVoicesSlider{ nullptr };
   DropdownList* mShapeSelector{ nullptr };
   FloatSlider* mDelaySlider{ nullptr };
   FloatSlider* mDepthSlider{ nullptr };
   FloatSlider* mRateSlider{ nullptr };
   FloatSlider* mFeedbackSlider{ nullptr };
   FloatSlider* mVoicePhaseSlider{ nullptr };
   FloatSlider* mStereoPhaseSlider{ nullptr };
   FloatSlider* mSpreadSlider{ nullptr };
   FloatSlider* mMixSlider{ nullptr };
};
