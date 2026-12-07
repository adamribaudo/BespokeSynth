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
//  ChorusEffect.cpp
//

#include "ChorusEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include <cmath>

#include "juce_core/juce_core.h"

namespace
{
   const float kGlideMs = 20; //time constant for smoothing control changes
}

ChorusEffect::Voice::Voice()
: mBuffer(int(kBufferMs / 1000 * gSampleRate))
{
}

ChorusEffect::ChorusEffect()
: mInputBuffer(int(kBufferMs / 1000 * gSampleRate))
{
}

void ChorusEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   UIBLOCK0();
   UIBLOCK_PUSHSLIDERWIDTH(100);
   INTSLIDER(mNumVoicesSlider, "voices", &mNumVoices, 1, kMaxVoices);
   UIBLOCK_SHIFTRIGHT();
   DROPDOWN(mShapeSelector, "shape", (int*)(&mShape), 60);
   UIBLOCK_NEWLINE();
   FLOATSLIDER(mDelaySlider, "delay", &mDelayMs, .1f, kMaxDelayMs);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER(mDepthSlider, "depth", &mDepthMs, 0, kMaxDepthMs);
   UIBLOCK_NEWLINE();
   FLOATSLIDER(mRateSlider, "rate", &mRate, 0, 16);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER(mFeedbackSlider, "feedback", &mFeedback, -.99f, .99f);
   UIBLOCK_NEWLINE();
   FLOATSLIDER_DIGITS(mVoicePhaseSlider, "phase", &mVoicePhase, 0, 360, 0);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER_DIGITS(mStereoPhaseSlider, "stereo", &mStereoPhase, 0, 360, 0);
   UIBLOCK_NEWLINE();
   FLOATSLIDER(mSpreadSlider, "spread", &mSpreadMs, 0, kMaxSpreadMs);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER(mMixSlider, "mix", &mMix, 0, 1);
   ENDUIBLOCK(mWidth, mHeight);

   mShapeSelector->AddLabel("sine", kShape_Sine);
   mShapeSelector->AddLabel("triangle", kShape_Triangle);

   mDelaySlider->SetMode(FloatSlider::kSquare);
   mDepthSlider->SetMode(FloatSlider::kSquare);
   mRateSlider->SetMode(FloatSlider::kSquare);
}

void ChorusEffect::GetModuleDimensions(float& width, float& height)
{
   width = mWidth;
   height = mHeight;
}

//unipolar LFO (0-1) at a phase in cycles. the triangle is lined up with the sine (both start
//at the midpoint, rising, and peak a quarter of the way in), so a change of shape glides smoothly
float ChorusEffect::Lfo(double phase, float triangleAmount)
{
   float p = float(phase - std::floor(phase));
   float sine = .5f + .5f * std::sin(FTWO_PI * p);
   float q = p + .25f;
   if (q >= 1)
      q -= 1;
   float triangle = 1 - std::abs(2 * q - 1);
   return sine + (triangle - sine) * triangleAmount;
}

void ChorusEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(ChorusEffect);

   if (!mEnabled)
      return;

   const int bufferSize = buffer->BufferSize();

   //the right channel reads the LFO at its own phase, so a mono signal becomes stereo: widen it to two
   //identical channels (if the buffer has room for a second one) and let the per-channel processing split them
   if (buffer->NumActiveChannels() == 1)
   {
      buffer->SetNumActiveChannels(2);
      if (buffer->NumActiveChannels() == 2)
         BufferCopy(buffer->GetChannel(1), buffer->GetChannel(0), bufferSize);
   }
   const int numChannels = buffer->NumActiveChannels();

   mInputBuffer.SetNumChannels(numChannels);
   for (auto& voice : mVoices)
      voice.mBuffer.SetNumChannels(numChannels);

   const float coef = 1 - std::exp(-float(gInvSampleRateMs) / kGlideMs);
   const float maxDelaySamps = mInputBuffer.Size() - 2;

   if (!mGlidesPrimed)
   {
      //start from the current settings, rather than gliding up from zero
      mDelayGlide.mValue = mDelayMs;
      mDepthGlide.mValue = mDepthMs;
      mVoicePhaseGlide.mValue = mVoicePhase;
      mStereoPhaseGlide.mValue = mStereoPhase;
      mSpreadGlide.mValue = mSpreadMs;
      mFeedbackGlide.mValue = mFeedback;
      mMixGlide.mValue = mMix;
      mTriangleGlide.mValue = mShape == kShape_Triangle ? 1 : 0;
      for (int v = 0; v < kMaxVoices; ++v)
         mVoices[v].mLevel.mValue = v < mNumVoices ? 1 : 0;
      mGlidesPrimed = true;
   }

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      mDelayGlide.Follow(mDelayMs, coef);
      mDepthGlide.Follow(mDepthMs, coef);
      mVoicePhaseGlide.Follow(mVoicePhase, coef);
      mStereoPhaseGlide.Follow(mStereoPhase, coef);
      mSpreadGlide.Follow(mSpreadMs, coef);
      mFeedbackGlide.Follow(mFeedback, coef);
      mMixGlide.Follow(mMix, coef);
      mTriangleGlide.Follow(mShape == kShape_Triangle ? 1 : 0, coef);
      //every voice keeps running so a voice that is switched back on fades in with a live delay line;
      //only its contribution to the output follows the voice count
      for (int v = 0; v < kMaxVoices; ++v)
         mVoices[v].mLevel.Follow(v < mNumVoices ? 1 : 0, coef);

      const float wet = mMixGlide.mValue;
      const float feedback = mFeedbackGlide.mValue;

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float in = buffer->GetChannel(ch)[i];
         float out = in * (1 - wet);

         double channelPhase = mLfoPhase;
         if (ch == 1)
            channelPhase += mStereoPhaseGlide.mValue / 360.0;

         for (int v = 0; v < kMaxVoices; ++v)
         {
            Voice& voice = mVoices[v];
            float lfo = Lfo(channelPhase + v * mVoicePhaseGlide.mValue / 360.0, mTriangleGlide.mValue);
            float delayMs = mDelayGlide.mValue + v * mSpreadGlide.mValue + mDepthGlide.mValue * lfo;
            float delaySamps = ofClamp(delayMs / float(gInvSampleRateMs), 1.0f, maxDelaySamps);

            //both lines are read before this sample is written, so GetSample(n) is n samples ago
            int sampsAgo = int(delaySamps);
            float a = delaySamps - sampsAgo;
            float delayedIn = (1 - a) * mInputBuffer.GetSample(sampsAgo, ch) + a * mInputBuffer.GetSample(sampsAgo + 1, ch);
            float delayedOut = (1 - a) * voice.mBuffer.GetSample(sampsAgo, ch) + a * voice.mBuffer.GetSample(sampsAgo + 1, ch);
            if (std::isnan(delayedIn))
               delayedIn = 0;
            if (std::isnan(delayedOut))
               delayedOut = 0;

            float voiceOut = delayedIn + delayedOut * feedback;
            JUCE_UNDENORMALISE(voiceOut);
            voice.mBuffer.Write(voiceOut, ch);

            out += voiceOut * wet * voice.mLevel.mValue;
         }

         mInputBuffer.Write(in, ch);
         buffer->GetChannel(ch)[i] = out;
      }

      mLfoPhase += mRate * gInvSampleRateMs / 1000;
      if (mLfoPhase >= 1)
         mLfoPhase -= std::floor(mLfoPhase);

      time += gInvSampleRateMs;
   }
}

void ChorusEffect::DrawModule()
{
   if (!mEnabled)
      return;

   mNumVoicesSlider->Draw();
   mShapeSelector->Draw();
   mDelaySlider->Draw();
   mDepthSlider->Draw();
   mRateSlider->Draw();
   mFeedbackSlider->Draw();
   mVoicePhaseSlider->Draw();
   mStereoPhaseSlider->Draw();
   mSpreadSlider->Draw();
   mMixSlider->Draw();
}

float ChorusEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   return mMix;
}

void ChorusEffect::Clear()
{
   mInputBuffer.ClearBuffer();
   for (auto& voice : mVoices)
      voice.mBuffer.ClearBuffer();
   mGlidesPrimed = false;
}

void ChorusEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
      Clear();
}

void ChorusEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
      Clear();
}
