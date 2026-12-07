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
//  NinjaDelayEffect.cpp
//

#include "NinjaDelayEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include "juce_core/juce_core.h"

#include <cmath>

NinjaDelayEffect::Tap::Tap()
: mBuffer(int(kMaxDelayMs / 1000 * gSampleRate))
{
}

void NinjaDelayEffect::Tap::UpdateFilter()
{
   if (mFilterType == mAppliedFilterType && mCutoff == mAppliedCutoff && mBandwidth == mAppliedBandwidth)
      return;
   mAppliedFilterType = mFilterType;
   mAppliedCutoff = mCutoff;
   mAppliedBandwidth = mBandwidth;

   //keep the corner and the bandwidth safely below nyquist, whatever the sample rate
   const double pi = juce::MathConstants<double>::pi;
   const float highest = static_cast<float>(gSampleRate) * .45f;
   const float cutoff = ofClamp(mCutoff, 1, highest);
   double q = std::sqrt(.5); //lowpass and highpass are butterworth
   if (mFilterType == kFilterType_Bandpass || mFilterType == kFilterType_Notch)
   {
      //the bandwidth is the width in Hz between the -3dB points; this is the Q that gives the
      //biquad exactly that width once the frequency axis is warped by the bilinear transform
      const float bandwidth = ofClamp(mBandwidth, 1, highest);
      q = std::sin(2 * pi * cutoff / gSampleRate) / (2 * std::tan(pi * bandwidth / gSampleRate));
   }

   for (auto& filter : mFilters)
   {
      filter.SetFilterType(mFilterType);
      filter.mF = cutoff;
      filter.mQ = static_cast<float>(q);
      filter.UpdateFilterCoeff();
   }
}

NinjaDelayEffect::NinjaDelayEffect()
{
   //every tap starts as a dotted-eighth echo through a 550Hz highpass; only the first is audible
   //until the others are given a wet level
   mTaps[0].mWet = .75f;
}

void NinjaDelayEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   float width, height;
   UIBLOCK0();
   UIBLOCK_PUSHSLIDERWIDTH(80);
   INTSLIDER(mNumTapsSlider, "taps", &mNumTaps, 1, kMaxTaps);
   UIBLOCK_SHIFTRIGHT();
   CHECKBOX(mDryCheckbox, "dry", &mDry);
   UIBLOCK_NEWLINE();
   mHeaderHeight = yPos;
   for (int i = 0; i < kMaxTaps; ++i)
   {
      Tap& tap = mTaps[i];
      std::string index = ofToString(i);
      DROPDOWN(tap.mIntervalSelector, ("sync" + index).c_str(), (int*)(&tap.mInterval), 40);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(85);
      FLOATSLIDER(tap.mTimeSlider, ("time" + index).c_str(), &tap.mTimeMs, .02f, kMaxDelayMs);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(70);
      FLOATSLIDER(tap.mFeedbackSlider, ("fb" + index).c_str(), &tap.mFeedback, -1, 1);
      UIBLOCK_SHIFTRIGHT();
      DROPDOWN(tap.mFilterTypeSelector, ("filter" + index).c_str(), (int*)(&tap.mFilterType), 45);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(85);
      FLOATSLIDER(tap.mCutoffSlider, ("cutoff" + index).c_str(), &tap.mCutoff, 10, 20000);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(70);
      FLOATSLIDER(tap.mBandwidthSlider, ("bw" + index).c_str(), &tap.mBandwidth, 1, 10000);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(60);
      FLOATSLIDER(tap.mWetSlider, ("wet" + index).c_str(), &tap.mWet, 0, 1);
      UIBLOCK_NEWLINE();
      if (i == 0)
         mRowHeight = yPos - mHeaderHeight;
   }
   ENDUIBLOCK(width, height);
   mWidth = width;

   for (auto& tap : mTaps)
   {
      tap.mTimeSlider->SetMode(FloatSlider::kLogarithmic); //from a few samples (comb resonances) up to seconds
      tap.mCutoffSlider->SetMode(FloatSlider::kLogarithmic);
      tap.mBandwidthSlider->SetMode(FloatSlider::kLogarithmic);

      tap.mIntervalSelector->AddLabel("ms", kInterval_None);
      tap.mIntervalSelector->AddLabel("2", kInterval_2);
      tap.mIntervalSelector->AddLabel("1n", kInterval_1n);
      tap.mIntervalSelector->AddLabel("2n", kInterval_2n);
      tap.mIntervalSelector->AddLabel("4nd", kInterval_4nd);
      tap.mIntervalSelector->AddLabel("4n", kInterval_4n);
      tap.mIntervalSelector->AddLabel("4nt", kInterval_4nt);
      tap.mIntervalSelector->AddLabel("8nd", kInterval_8nd);
      tap.mIntervalSelector->AddLabel("8n", kInterval_8n);
      tap.mIntervalSelector->AddLabel("8nt", kInterval_8nt);
      tap.mIntervalSelector->AddLabel("16nd", kInterval_16nd);
      tap.mIntervalSelector->AddLabel("16n", kInterval_16n);
      tap.mIntervalSelector->AddLabel("16nt", kInterval_16nt);
      tap.mIntervalSelector->AddLabel("32n", kInterval_32n);

      tap.mFilterTypeSelector->AddLabel("lp", kFilterType_Lowpass);
      tap.mFilterTypeSelector->AddLabel("hp", kFilterType_Highpass);
      tap.mFilterTypeSelector->AddLabel("bp", kFilterType_Bandpass);
      tap.mFilterTypeSelector->AddLabel("notch", kFilterType_Notch);
   }

   UpdateLayout();
}

void NinjaDelayEffect::UpdateLayout()
{
   for (int i = 0; i < kMaxTaps; ++i)
   {
      bool showing = i < mNumTaps;
      Tap& tap = mTaps[i];
      tap.mIntervalSelector->SetShowing(showing);
      tap.mTimeSlider->SetShowing(showing);
      tap.mFeedbackSlider->SetShowing(showing);
      tap.mFilterTypeSelector->SetShowing(showing);
      tap.mCutoffSlider->SetShowing(showing);
      tap.mBandwidthSlider->SetShowing(showing);
      tap.mWetSlider->SetShowing(showing);
   }
   mHeight = mHeaderHeight + mRowHeight * mNumTaps + 2;
   mLayoutTaps = mNumTaps;
}

void NinjaDelayEffect::GetModuleDimensions(float& width, float& height)
{
   if (mLayoutTaps != mNumTaps)
      UpdateLayout();
   width = mWidth;
   height = mHeight;
}

void NinjaDelayEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(NinjaDelayEffect);

   if (!mEnabled)
      return;

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();
   const int numTaps = mNumTaps;

   for (int t = 0; t < numTaps; ++t)
   {
      Tap& tap = mTaps[t];
      tap.mBuffer.SetNumChannels(numChannels);
      if (tap.mInterval != kInterval_None)
         tap.mTimeMs = TheTransport->GetDuration(tap.mInterval);
      if (!tap.mDelayRamp.HasValue(time))
         tap.mDelayRamp.SetValue(tap.mTimeMs);
      else if (tap.mDelayRamp.Target(time) != tap.mTimeMs)
         tap.mDelayRamp.Start(time, tap.mTimeMs, time + 30); //glide to a new time rather than jump, which would click
   }

   std::array<float, kMaxTaps> delaySamps{};
   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      for (int t = 0; t < numTaps; ++t)
      {
         Tap& tap = mTaps[t];
         tap.UpdateFilter();
         //a modulated time follows the modulator directly; otherwise glide
         float delayMs = tap.mTimeSlider->GetModulator() != nullptr ? tap.mTimeMs : tap.mDelayRamp.Value(time);
         //GetSample(n) is the sample written n samples ago, read before this sample's write
         delaySamps[t] = ofClamp(delayMs / gInvSampleRateMs, 1, tap.mBuffer.Size() - 2);
      }

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float in = buffer->GetChannel(ch)[i];
         float out = mDry ? in : 0;
         for (int t = 0; t < numTaps; ++t)
         {
            Tap& tap = mTaps[t];
            int sampsAgo = int(delaySamps[t]);
            float a = delaySamps[t] - sampsAgo;
            float delayed = (1 - a) * tap.mBuffer.GetSample(sampsAgo, ch) + a * tap.mBuffer.GetSample(sampsAgo + 1, ch);
            if (std::isnan(delayed))
               delayed = 0;

            //the filter sits in the loop: what is heard and what is fed back are both filtered,
            //so each repeat is filtered once more than the one before it
            float filtered = tap.mFilters[ch].Filter(delayed);
            JUCE_UNDENORMALISE(filtered);

            float recirculated = in + filtered * tap.mFeedback;
            JUCE_UNDENORMALISE(recirculated);
            tap.mBuffer.Write(recirculated, ch);

            out += filtered * tap.mWet;
         }
         buffer->GetChannel(ch)[i] = out;
      }

      time += gInvSampleRateMs;
   }
}

void NinjaDelayEffect::DrawModule()
{
   if (!mEnabled)
      return;

   if (mLayoutTaps != mNumTaps)
      UpdateLayout();
   mNumTapsSlider->Draw();
   mDryCheckbox->Draw();
   for (int i = 0; i < mNumTaps; ++i)
   {
      Tap& tap = mTaps[i];
      tap.mIntervalSelector->Draw();
      tap.mTimeSlider->Draw();
      tap.mFeedbackSlider->Draw();
      tap.mFilterTypeSelector->Draw();
      tap.mCutoffSlider->Draw();
      tap.mBandwidthSlider->Draw();
      tap.mWetSlider->Draw();
   }
}

float NinjaDelayEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   float amount = 0;
   for (int i = 0; i < mNumTaps; ++i)
      amount = MAX(amount, mTaps[i].mWet);
   return amount;
}

void NinjaDelayEffect::ClearTap(int tap)
{
   mTaps[tap].mBuffer.ClearBuffer();
   for (auto& filter : mTaps[tap].mFilters)
      filter.Clear();
}

void NinjaDelayEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
   {
      for (int i = 0; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void NinjaDelayEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
   {
      for (int i = 0; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void NinjaDelayEffect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
   for (auto& tap : mTaps)
   {
      if (slider == tap.mTimeSlider)
         tap.mInterval = kInterval_None; //moving the time takes the tap out of sync, as in the delay effect
   }
}

void NinjaDelayEffect::IntSliderUpdated(IntSlider* slider, int oldVal, double time)
{
   if (slider == mNumTapsSlider)
   {
      //a tap that comes back starts empty, not with echoes left from before it was removed
      for (int i = mNumTaps; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void NinjaDelayEffect::DropdownUpdated(DropdownList* list, int oldVal, double time)
{
}
