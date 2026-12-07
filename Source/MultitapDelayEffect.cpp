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
//  MultitapDelayEffect.cpp
//

#include "MultitapDelayEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include "juce_core/juce_core.h"

MultitapDelayEffect::Tap::Tap()
: mBuffer(int(kMaxDelayMs / 1000 * gSampleRate))
{
}

MultitapDelayEffect::MultitapDelayEffect()
{
   //the first tap starts as a dotted-eighth echo; the rest are silent until given a wet level
   mTaps[0].mInterval = kInterval_8nd;
   mTaps[0].mWet = .3f;
   for (int i = 1; i < kMaxTaps; ++i)
      mTaps[i].mTimeMs = 125 * (i + 1);
}

void MultitapDelayEffect::CreateUIControls()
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
      FLOATSLIDER(tap.mTimeSlider, ("time" + index).c_str(), &tap.mTimeMs, 1, kMaxDelayMs);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(70);
      FLOATSLIDER(tap.mFeedbackSlider, ("fb" + index).c_str(), &tap.mFeedback, -1, 1);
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
      tap.mTimeSlider->SetMode(FloatSlider::kSquare);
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
   }

   UpdateLayout();
}

void MultitapDelayEffect::UpdateLayout()
{
   for (int i = 0; i < kMaxTaps; ++i)
   {
      bool showing = i < mNumTaps;
      Tap& tap = mTaps[i];
      tap.mIntervalSelector->SetShowing(showing);
      tap.mTimeSlider->SetShowing(showing);
      tap.mFeedbackSlider->SetShowing(showing);
      tap.mWetSlider->SetShowing(showing);
   }
   mHeight = mHeaderHeight + mRowHeight * mNumTaps + 2;
   mLayoutTaps = mNumTaps;
}

void MultitapDelayEffect::GetModuleDimensions(float& width, float& height)
{
   if (mLayoutTaps != mNumTaps)
      UpdateLayout();
   width = mWidth;
   height = mHeight;
}

void MultitapDelayEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(MultitapDelayEffect);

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
         //a modulated time follows the modulator directly; otherwise glide
         float delayMs = tap.mTimeSlider->GetModulator() != nullptr ? tap.mTimeMs : tap.mDelayRamp.Value(time);
         //GetSample(n) is the sample written n samples ago for n >= 1 (n = 0 is the oldest), so read at the delay itself, at least 1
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

            float recirculated = in + delayed * tap.mFeedback;
            JUCE_UNDENORMALISE(recirculated);
            tap.mBuffer.Write(recirculated, ch);

            out += delayed * tap.mWet;
         }
         buffer->GetChannel(ch)[i] = out;
      }

      time += gInvSampleRateMs;
   }
}

void MultitapDelayEffect::DrawModule()
{
   if (!mEnabled)
      return;

   if (mLayoutTaps != mNumTaps)
      UpdateLayout();
   mNumTapsSlider->Draw();
   mDryCheckbox->Draw();
   for (int i = 0; i < mNumTaps; ++i)
   {
      mTaps[i].mIntervalSelector->Draw();
      mTaps[i].mTimeSlider->Draw();
      mTaps[i].mFeedbackSlider->Draw();
      mTaps[i].mWetSlider->Draw();
   }
}

float MultitapDelayEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   float amount = 0;
   for (int i = 0; i < mNumTaps; ++i)
      amount = MAX(amount, mTaps[i].mWet);
   return amount;
}

void MultitapDelayEffect::ClearTap(int tap)
{
   mTaps[tap].mBuffer.ClearBuffer();
}

void MultitapDelayEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
   {
      for (int i = 0; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void MultitapDelayEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
   {
      for (int i = 0; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void MultitapDelayEffect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
   for (auto& tap : mTaps)
   {
      if (slider == tap.mTimeSlider)
         tap.mInterval = kInterval_None; //moving the time takes the tap out of sync, as in the delay effect
   }
}

void MultitapDelayEffect::IntSliderUpdated(IntSlider* slider, int oldVal, double time)
{
   if (slider == mNumTapsSlider)
   {
      //a tap that comes back starts empty, not with echoes left from before it was removed
      for (int i = mNumTaps; i < kMaxTaps; ++i)
         ClearTap(i);
   }
}

void MultitapDelayEffect::DropdownUpdated(DropdownList* list, int oldVal, double time)
{
}
