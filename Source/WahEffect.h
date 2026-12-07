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
//  WahEffect.h
//
//  Ported from FSM WahMan Pro 2 by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//
//  A wah: a resonant filter whose cutoff is swept by an LFO (seventeen shapes, free-running
//  in Hz or locked to the transport) around a base cutoff, through an inertia that limits how
//  fast the cutoff can move. Eight filters: 2-pole and 4-pole lowpasses and peaking filters,
//  and two "vocal" filters, pairs of formant peaks that morph between vowels as the cutoff
//  moves. Resonance can be made to fall away at low cutoffs (restrack).
//

#pragma once

#include <array>
#include <atomic>

#include "IAudioEffect.h"
#include "Slider.h"
#include "DropdownList.h"
#include "Transport.h"

class WahEffect : public IAudioEffect, public IFloatSliderListener, public IDropdownListener
{
public:
   WahEffect();

   static IAudioEffect* Create() { return new WahEffect(); }

   void CreateUIControls() override;
   bool IsEnabled() const override { return mEnabled; }

   //IAudioEffect
   void ProcessAudio(double time, ChannelBuffer* buffer) override;
   void SetEnabled(bool enabled) override;
   float GetEffectAmount() override;
   std::string GetType() override { return "fsm-wahpro2"; }

   void CheckboxUpdated(Checkbox* checkbox, double time) override;
   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override {}
   void DropdownUpdated(DropdownList* list, int oldVal, double time) override {}

private:
   //IDrawableModule
   void DrawModule() override;

   enum FilterType
   {
      kFilter_Lowpass2,
      kFilter_Peak2,
      kFilter_Peak2b,
      kFilter_Lowpass4,
      kFilter_Peak4,
      kFilter_Peak4b,
      kFilter_Vocal1,
      kFilter_Vocal2
   };

   enum LfoShape
   {
      kShape_Sine,
      kShape_SawUp,
      kShape_SawDown,
      kShape_Square,
      kShape_Triangle,
      kShape_Weird1,
      kShape_Weird2,
      kShape_Weird3,
      kShape_Weird4,
      kShape_StepsUp,
      kShape_StepsDown,
      kShape_UpSawsUp,
      kShape_UpSawsDown,
      kShape_DownSawsUp,
      kShape_DownSawsDown,
      kShape_SampleHold1,
      kShape_SampleHold2
   };

   //CBiquad from FSM's DSPChips: the coefficients, shared by every channel...
   struct Biquad
   {
      void SetParametricEQ(double freq, double q, double peakGain, double gain);
      void SetLowpass(double freq, double q, double gain); //the bilinear lowpass the original wrote out by hand

      float mB0{ 1 }, mB1{ 0 }, mB2{ 0 }, mA1{ 0 }, mA2{ 0 };
   };

   //...and the state, one per channel
   struct BiquadState
   {
      float Process(const Biquad& coeffs, float in);
      void Clear() { mX1 = mX2 = mY1 = mY2 = 0; }

      float mX1{ 0 }, mX2{ 0 }, mY1{ 0 }, mY2{ 0 };
   };

   //a value that follows its target with a short one-pole glide, so that jumps don't click
   struct Glide
   {
      void Follow(float target, float coef) { mValue += (target - mValue) * coef; }
      float mValue{ 0 };
   };

   void Reset();
   void UpdateCoefficients(FilterType type, float cutoffPos, float resonance, float resTrack);
   float LfoValue(double cycles) const;

   Biquad mFilter1;
   Biquad mFilter2;
   std::array<BiquadState, ChannelBuffer::kMaxNumChannels> mState1;
   std::array<BiquadState, ChannelBuffer::kMaxNumChannels> mState2;
   FilterType mAppliedFilterType{ kFilter_Vocal1 };
   float mCurCutoff{ 0 }; //the cutoff after inertia, in the original's units: 48 per octave, 0 = 264 Hz
   double mFreePhase{ 0 }; //LFO position in cycles, 0-512 (the original's phase wrapped every 512 cycles)
   Glide mResGlide;
   Glide mResTrackGlide;
   bool mPrimed{ false };
   std::atomic<bool> mNeedsReset{ true };

   FilterType mFilterType{ kFilter_Vocal1 };
   float mCutoff{ 1493.4f };
   float mResonance{ .5f };
   float mResTrack{ 0 };
   float mInertiaMs{ 10.14f }; //milliseconds for the cutoff to travel an octave
   LfoShape mLfoShape{ kShape_Sine };
   NoteInterval mSync{ kInterval_Free };
   float mRate{ .1098f };
   float mDepth{ 1.25f }; //octaves, peak to peak
   float mPhase{ 0 }; //degrees

   DropdownList* mFilterTypeSelector{ nullptr };
   FloatSlider* mCutoffSlider{ nullptr };
   FloatSlider* mResonanceSlider{ nullptr };
   FloatSlider* mInertiaSlider{ nullptr };
   FloatSlider* mResTrackSlider{ nullptr };
   DropdownList* mLfoShapeSelector{ nullptr };
   DropdownList* mSyncSelector{ nullptr };
   FloatSlider* mRateSlider{ nullptr };
   FloatSlider* mDepthSlider{ nullptr };
   FloatSlider* mPhaseSlider{ nullptr };
};
