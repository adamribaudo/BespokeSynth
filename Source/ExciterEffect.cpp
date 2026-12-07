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
//  ExciterEffect.cpp
//
//  Ported from Oomek Exciter by Radoslaw Dutkiewicz (Jeskola Buzz machine, GPL-3.0-or-later)
//

#include "ExciterEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include "juce_core/juce_core.h"

#include <cmath>

namespace
{
   //Buzz clipped its input at 32x full scale (+-32768 * 32); kept as a safety limit
   constexpr float kInputClip = 32;
   //how long a slider change takes to settle, so that moving a gain or a corner does not click
   constexpr float kGlideMs = 5;

   float DbToGain(float db)
   {
      return std::pow(10.0f, db / 20);
   }

   //coefficient of the one-pole lowpass y += (x - y) * c whose pole sits at hz. The original
   //stored c itself, so its corners moved with the sample rate; this places the same pole at
   //any rate, and gives the original's c at 44.1kHz
   float OnePoleCoeff(float hz)
   {
      const double pi = juce::MathConstants<double>::pi;
      return static_cast<float>(1 - std::exp(-2 * pi * hz / gSampleRate));
   }

   void Glide(float& current, float target, float glide, FloatSlider* slider)
   {
      //a modulated control follows its modulator directly; a moved one glides
      if (slider->GetModulator() != nullptr)
         current = target;
      else
         current += (target - current) * glide;
   }
}

ExciterEffect::ExciterEffect()
{
}

void ExciterEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   UIBLOCK(3, 3, 120);
   FLOATSLIDER_DIGITS(mDriveSlider, "drive", &mDriveDb, -18, 30, 1);
   FLOATSLIDER(mPreSlider, "pre", &mPreHz, 20, 20000);
   FLOATSLIDER(mPostSlider, "post", &mPostHz, 20, 20000);
   FLOATSLIDER_DIGITS(mAmountSlider, "amount", &mAmountDb, kAmountMinDb, 6.02f, 1);
   ENDUIBLOCK(mWidth, mHeight);

   mPreSlider->SetMode(FloatSlider::kLogarithmic);
   mPostSlider->SetMode(FloatSlider::kLogarithmic);
   mAmountSlider->SetMinValueDisplay("-inf");
}

void ExciterEffect::UpdateTargets()
{
   const bool rateChanged = mAppliedSampleRate != gSampleRate; //also true on the first call
   mAppliedSampleRate = gSampleRate;

   if (rateChanged || mDriveDb != mAppliedDriveDb)
   {
      mAppliedDriveDb = mDriveDb;
      mDriveTarget = DbToGain(mDriveDb);
   }
   if (rateChanged || mPreHz != mAppliedPreHz)
   {
      mAppliedPreHz = mPreHz;
      mPreTarget = OnePoleCoeff(mPreHz);
   }
   if (rateChanged || mPostHz != mAppliedPostHz)
   {
      mAppliedPostHz = mPostHz;
      mPostTarget = OnePoleCoeff(mPostHz);
   }
   if (rateChanged || mAmountDb != mAppliedAmountDb)
   {
      mAppliedAmountDb = mAmountDb;
      mAmountTarget = mAmountDb <= kAmountMinDb ? 0 : DbToGain(mAmountDb);
   }
}

void ExciterEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(ExciterEffect);

   if (!mEnabled)
      return;

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();
   const float glide = 1 - std::exp(-1 / (kGlideMs / 1000 * gSampleRate));

   //a channel that comes back starts from silence, not from where it stopped
   for (int ch = numChannels; ch < ChannelBuffer::kMaxNumChannels; ++ch)
   {
      mPreLowpass[ch] = 0;
      mPostLowpass[ch] = 0;
   }

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);
      UpdateTargets();

      if (!mPrimed)
      {
         mDriveGain = mDriveTarget;
         mPreCoeff = mPreTarget;
         mPostCoeff = mPostTarget;
         mAmountGain = mAmountTarget;
         mPrimed = true;
      }
      else
      {
         Glide(mDriveGain, mDriveTarget, glide, mDriveSlider);
         Glide(mPreCoeff, mPreTarget, glide, mPreSlider);
         Glide(mPostCoeff, mPostTarget, glide, mPostSlider);
         Glide(mAmountGain, mAmountTarget, glide, mAmountSlider);
      }

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float* samples = buffer->GetChannel(ch);
         const float in = ofClamp(samples[i], -kInputClip, kInputClip);

         //highpass before the saturator: the input minus a one-pole lowpass of it
         float& preLowpass = mPreLowpass[ch];
         preLowpass += (in - preLowpass) * mPreCoeff;
         JUCE_UNDENORMALISE(preLowpass);
         const float driven = (in - preLowpass) * mDriveGain;

         //soft saturator, heading for +-1 (full scale) as the drive rises
         const float shaped = 2 * driven / (1 + 2 * std::abs(driven));

         //highpass after it, keeping only the upper harmonics it made
         float& postLowpass = mPostLowpass[ch];
         postLowpass += (shaped - postLowpass) * mPostCoeff;
         JUCE_UNDENORMALISE(postLowpass);

         samples[i] = in + (shaped - postLowpass) * mAmountGain;
      }
   }
}

void ExciterEffect::DrawModule()
{
   if (!mEnabled)
      return;

   mDriveSlider->Draw();
   mPreSlider->Draw();
   mPostSlider->Draw();
   mAmountSlider->Draw();
}

float ExciterEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   return ofClamp(mAmountDb <= kAmountMinDb ? 0 : DbToGain(mAmountDb), 0, 1);
}

void ExciterEffect::Reset()
{
   mPreLowpass.fill(0);
   mPostLowpass.fill(0);
   mPrimed = false;
}

void ExciterEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
      Reset();
}

void ExciterEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
      Reset();
}

void ExciterEffect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
}
