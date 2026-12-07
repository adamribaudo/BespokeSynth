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
//  PhatChorusEffect.h
//
//  Ported from FSM PhatMan by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.0-or-later)
//
//  A multi-voice stereo chorus/ensemble. The input is summed to mono into one short delay line;
//  up to eight voices each read it back at a delay swept by their own LFO (one of eight shapes,
//  shared by all voices), the right channel reading the LFO at its own phase offset, so a mono
//  input comes out stereo. Each voice has its own rate (free or synced to the transport), delay,
//  depth, feedback into the shared line (negative feedback inverts each pass; the voices' total is
//  kept below unity) and wet level, plus a global dry level and an LFO phase reset.
//

#pragma once

#include <array>
#include <atomic>

#include "IAudioEffect.h"
#include "RollingBuffer.h"
#include "Slider.h"
#include "Checkbox.h"
#include "DropdownList.h"
#include "ClickButton.h"
#include "Transport.h"

class PhatChorusEffect : public IAudioEffect, public IFloatSliderListener, public IIntSliderListener, public IDropdownListener, public IButtonListener
{
public:
   PhatChorusEffect();

   static IAudioEffect* Create() { return new PhatChorusEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "fsm-phatman"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override;
   void IntSliderUpdated(IntSlider* slider, int oldVal, double time) override {}
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override {}
   void ButtonClicked(ClickButton* button, double time) override;

   static constexpr int kMaxVoices = 8;
   static constexpr float kMaxDelayMs = 10;
   static constexpr float kMaxDepthMs = 10;
   static constexpr float kMinDb = -60; //the bottom of the level sliders, which is silence
   //the longest read is delay + depth; the rest is headroom
   static constexpr float kBufferMs = kMaxDelayMs + kMaxDepthMs + 5;

private:
   //IDrawableModule
   void DrawModule() override;
   void GetModuleDimensions(float& width, float& height) override;

   void UpdateLayout(); //shows the rows of the voices in use; follows mNumVoices however it changed (UI, load, modulation)
   void Clear();
   float Lfo(int shape, double phase) const; //bipolar (-1 to 1), phase in cycles

   enum Shape
   {
      kShape_Sine,
      kShape_Triangle,
      kShape_SawDown,
      kShape_SawUp,
      kShape_Phat,
      kShape_Weird1,
      kShape_Weird2,
      kShape_Weird3,
      kNumShapes
   };

   //what to do with a voice's read position on the next sample
   enum Jump
   {
      kJump_None,
      kJump_Smooth, //the LFO jumped (phase reset, new shape): glide from where the read was
      kJump_Snap //the voice is starting from silence: read at the new position straight away
   };

   //a value that follows its target with a short one-pole glide, so that jumps don't click
   struct Glide
   {
      void Follow(float target, float coef) { mValue += (target - mValue) * coef; }
      float mValue{ 0 };
   };

   //a dB slider value as a linear gain, recomputed only when the value changes
   struct DbGain
   {
      float Get(float db);
      float mDb{ 1 }; //no slider reaches above 0 dB, so the first Get() always computes
      float mGain{ 1 };
   };

   struct Voice
   {
      NoteInterval mInterval{ kInterval_None };
      float mRate{ .065f }; //Hz
      float mDelayMs{ 2 };
      float mDepthMs{ 1 };
      float mFeedback{ 0 }; //percent
      float mStereo{ -90 }; //degrees
      float mWetDb{ 0 };

      double mPhase{ 0 }; //in cycles, 0-1
      bool mActive{ false };
      int mJump{ kJump_Snap };
      std::array<float, 2> mLastPos{}; //read position (samples ago) of the last sample, left and right
      std::array<float, 2> mPosOffset{}; //what is left of a jump in read position, decaying away

      Glide mDelayGlide;
      Glide mDepthGlide;
      Glide mFeedbackGlide; //-1 to 1
      Glide mStereoGlide;
      Glide mWetGlide; //linear gain
      Glide mLevel; //fades a voice in or out as the voice count changes
      DbGain mWetGain;

      DropdownList* mIntervalSelector{ nullptr };
      FloatSlider* mRateSlider{ nullptr };
      FloatSlider* mDelaySlider{ nullptr };
      FloatSlider* mDepthSlider{ nullptr };
      FloatSlider* mFeedbackSlider{ nullptr };
      FloatSlider* mStereoSlider{ nullptr };
      FloatSlider* mWetSlider{ nullptr };
   };

   RollingBuffer mLine; //the mono delay line all voices read and feed back into
   std::array<Voice, kMaxVoices> mVoices;
   const float* mTables{ nullptr }; //the LFO shapes other than sine, shared by all instances
   bool mGlidesPrimed{ false };
   int mLastShape{ kShape_Phat };
   std::atomic<bool> mNeedsClear{ false };
   std::atomic<bool> mResetRequested{ false };

   int mNumVoices{ 1 };
   int mShape{ kShape_Phat };
   float mDryDb{ 0 };
   float mResetPhase{ 0 }; //degrees
   Glide mDryGlide;
   DbGain mDryGain;

   IntSlider* mNumVoicesSlider{ nullptr };
   DropdownList* mShapeSelector{ nullptr };
   FloatSlider* mDrySlider{ nullptr };
   FloatSlider* mResetPhaseSlider{ nullptr };
   ClickButton* mResetButton{ nullptr };
   float mHeaderHeight{ 0 };
   float mRowHeight{ 0 };
   int mLayoutVoices{ -1 }; //the voice count UpdateLayout last laid out
};
