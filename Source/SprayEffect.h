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
//  SprayEffect.h
//
//  Ported from FSM SprayMan by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//
//  A granular "spray" of the live input: up to 24 grains each read the recent input back from a
//  delay line at a random lag (scatter), with a random small detune (detune) or an octave or two
//  down (fullness), shaped by a quarter-sine attack, a flat sustain and a quarter-cosine release,
//  then rest for a random gap before the next grain. Each grain lands at a random stereo position
//  around pan, spread wide. The summed grains can be fed back into the delay line through a low
//  shelf cut and a limiter, so the cloud keeps smearing itself.
//

#pragma once

#include <array>
#include <atomic>
#include <vector>

#include "IAudioEffect.h"
#include "Slider.h"
#include "Checkbox.h"

class SprayEffect : public IAudioEffect, public IFloatSliderListener, public IIntSliderListener
{
public:
   SprayEffect();

   static IAudioEffect* Create() { return new SprayEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "fsm-sprayman"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override {}
   void IntSliderUpdated(IntSlider* slider, int oldVal, double time) override {}

   static constexpr int kMaxGrains = 24;

private:
   //IDrawableModule
   void DrawModule() override;

   enum GrainStage
   {
      kStage_Attack,
      kStage_Sustain,
      kStage_Release,
      kStage_Startup, //a silent wait before a grain's first life, so the grains don't all start together
      kStage_Parked //finished, and not respawned because the grain count is below this grain
   };

   struct Grain
   {
      int mStage{ kStage_Startup };
      float mStagePos{ 0 }; //0-1 through the current stage
      int mWait{ 0 }; //samples of silence before the stage starts running
      double mOffset{ 0 }; //how many samples behind the input the grain reads
      double mRunningDetune{ 0 }; //extra lag gathered so far from the detune
      float mDetune{ 0 }; //lag gained per sample: 0 is the input pitch, .5 an octave down, negative is sharp
      float mPan{ .5f }; //share of the grain sent to the left channel
   };

   //the feedback path's filter: CBiquad's SetLowShelf and ProcessSampleSafe from FSM's DSPChips
   struct LowShelf
   {
      void Set(float freq, float q, float gain, float sampleRate);
      float Process(float in);
      void Clear();

      float mA1{ 0 }, mA2{ 0 }, mB0{ 1 }, mB1{ 0 }, mB2{ 0 };
      float mX1{ 0 }, mX2{ 0 }, mY1{ 0 }, mY2{ 0 };
   };

   void Reset();
   void SpawnGrain(Grain& grain);

   std::array<std::vector<float>, ChannelBuffer::kMaxNumChannels> mBuffer;
   int mBufferMask{ 0 };
   int mWritePos{ 0 };
   int mBufferChannels{ 1 }; //channels that currently hold input history
   std::array<Grain, kMaxGrains> mGrains;
   LowShelf mFeedbackFilter;
   float mLimiter{ 1 };
   float mAmp{ -1 }; //glided per-grain level; negative until the first sample sets it
   std::atomic<bool> mNeedsReset{ true };

   int mNumGrains{ 12 };
   float mGapMs{ 2.585f };
   float mScatterMs{ 77.51f };
   float mAttackMs{ 27.88f };
   float mSustainMs{ 39.83f };
   float mReleaseMs{ 24.46f };
   float mFullness{ 0 };
   float mDetuneCents{ 8.33f };
   float mPan{ 0 };
   float mSpread{ .5f };
   float mFeedback{ 0 };
   float mDry{ 1 };
   float mWet{ 1 };

   IntSlider* mGrainsSlider{ nullptr };
   FloatSlider* mGapSlider{ nullptr };
   FloatSlider* mScatterSlider{ nullptr };
   FloatSlider* mAttackSlider{ nullptr };
   FloatSlider* mSustainSlider{ nullptr };
   FloatSlider* mReleaseSlider{ nullptr };
   FloatSlider* mFullnessSlider{ nullptr };
   FloatSlider* mDetuneSlider{ nullptr };
   FloatSlider* mPanSlider{ nullptr };
   FloatSlider* mSpreadSlider{ nullptr };
   FloatSlider* mFeedbackSlider{ nullptr };
   FloatSlider* mDrySlider{ nullptr };
   FloatSlider* mWetSlider{ nullptr };
};
