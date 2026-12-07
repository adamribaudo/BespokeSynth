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
//  SprayEffect.cpp
//
//  Ported from FSM SprayMan by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//

#include "SprayEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include "juce_core/juce_core.h"

#include <algorithm>
#include <cmath>

namespace
{
   //the original counted these in samples at Buzz's 44.1 kHz; here they are times, so they hold at any rate
   constexpr float kMinOffsetMs = 1.814f; //80 samples: the least a grain lags the input
   constexpr float kDetuneHeadroomMs = 340.1f; //15000 samples: lag added per unit of sharp detune, so a sharp grain doesn't catch up with the input
   constexpr float kEnvLengthPadMs = 453.5f; //20000 samples (DELAY_MAX), part of the grain level formula
   constexpr float kStartupSpreadMs = 453.5f; //20000 samples: the spread of the grains' first starts
   constexpr float kStartupIdleMs = 92.88f; //4096 samples: the idle stage every grain sits through first

   constexpr float kBufferSeconds = 4; //room for the longest scatter plus an octave-down grain drifting back over three 1 s stages

   //feedback path: a 100 Hz low shelf at -20 dB, and a limiter that pulls the feedback down fast when it
   //nears full scale and lets it back up once it is quiet (32000 and 1000 of Buzz's 32768, 0.9 and 1.01 per
   //sample at 44.1 kHz)
   constexpr float kShelfFreq = 100;
   constexpr float kShelfQ = 1;
   constexpr float kShelfGain = .1f;
   constexpr float kLimiterCeiling = 32000.0f / 32768;
   constexpr float kLimiterFloor = 1000.0f / 32768;
   constexpr float kLimiterDownDbPerMs = -40.36f;
   constexpr float kLimiterUpDbPerMs = 3.811f;

   constexpr float kAmpGlideMs = 5; //smooths the grain level when grains, gap or envelope times jump
}

void SprayEffect::LowShelf::Set(float freq, float q, float gain, float sampleRate)
{
   //Zoelzer's shelving filter, as in FSM's DSPChips
   float sq = sqrtf(2 * gain);
   float omega = FTWO_PI * freq / sampleRate;
   float k = tanf(omega * .5f);
   float kk = k * k;
   float vkk = gain * kk;
   float oda0 = 1 / (1 + k / q + kk);
   mB0 = oda0 * (1 + sq * k + vkk);
   mB1 = oda0 * (2 * (vkk - 1));
   mB2 = oda0 * (1 - sq * k + vkk);
   mA1 = oda0 * (2 * (kk - 1));
   mA2 = oda0 * (1 - k / q + kk);
}

float SprayEffect::LowShelf::Process(float in)
{
   float out = mB0 * in + mB1 * mX1 + mB2 * mX2 - mA1 * mY1 - mA2 * mY2;
   if (fabsf(out) <= 3e-10f) //the original's 0.00001 of Buzz's 32768, which keeps the recursion out of denormals
      out = 0;
   mX2 = mX1;
   mX1 = in;
   mY2 = mY1;
   mY1 = out;
   return out;
}

void SprayEffect::LowShelf::Clear()
{
   mX1 = mX2 = mY1 = mY2 = 0;
}

SprayEffect::SprayEffect()
{
   int size = 1;
   while (size < kBufferSeconds * gSampleRate)
      size *= 2;
   for (auto& channel : mBuffer)
      channel.assign(size, 0.0f);
   mBufferMask = size - 1;
}

void SprayEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   UIBLOCK(3, 3, 110);
   INTSLIDER(mGrainsSlider, "grains", &mNumGrains, 1, kMaxGrains);
   FLOATSLIDER(mGapSlider, "gap", &mGapMs, .5f, 500);
   FLOATSLIDER(mScatterSlider, "scatter", &mScatterMs, 1, 500);
   FLOATSLIDER(mAttackSlider, "attack", &mAttackMs, 1, 1000);
   FLOATSLIDER(mSustainSlider, "sustain", &mSustainMs, 1, 1000);
   FLOATSLIDER(mReleaseSlider, "release", &mReleaseMs, 1, 1000);
   UIBLOCK_NEWCOLUMN();
   FLOATSLIDER(mFullnessSlider, "fullness", &mFullness, 0, 100);
   FLOATSLIDER(mDetuneSlider, "detune", &mDetuneCents, 0, 50);
   FLOATSLIDER(mPanSlider, "pan", &mPan, -1, 1);
   FLOATSLIDER(mSpreadSlider, "spread", &mSpread, 0, 1);
   FLOATSLIDER(mFeedbackSlider, "feedback", &mFeedback, 0, .99f);
   FLOATSLIDER(mDrySlider, "dry", &mDry, 0, 1);
   FLOATSLIDER(mWetSlider, "wet", &mWet, 0, 1);
   ENDUIBLOCK(mWidth, mHeight);

   //the original's byte parameters ran along exponential curves (and its levels in dB)
   mGapSlider->SetMode(FloatSlider::kLogarithmic);
   mScatterSlider->SetMode(FloatSlider::kLogarithmic);
   mAttackSlider->SetMode(FloatSlider::kLogarithmic);
   mSustainSlider->SetMode(FloatSlider::kLogarithmic);
   mReleaseSlider->SetMode(FloatSlider::kLogarithmic);
   mDrySlider->SetMode(FloatSlider::kSquare);
   mWetSlider->SetMode(FloatSlider::kSquare);
}

void SprayEffect::Reset()
{
   for (auto& channel : mBuffer)
      std::fill(channel.begin(), channel.end(), 0.0f);
   mWritePos = 0;
   for (auto& grain : mGrains)
   {
      grain = Grain();
      grain.mWait = int(ofRandom(kStartupSpreadMs) / gInvSampleRateMs);
   }
   mFeedbackFilter.Clear();
   mLimiter = 1;
   mAmp = -1;
}

void SprayEffect::SpawnGrain(Grain& grain)
{
   //a random stereo position in a window "spread" wide that sits around "pan"
   float pan = (mPan + 1) / 2; //0 left, 1 right
   float left = (1 - pan) * (1 - mSpread);
   float right = 1 - pan * (1 - mSpread);
   grain.mPan = ofRandom(left, right);

   grain.mOffset = (kMinOffsetMs + ofRandom(mScatterMs)) / gInvSampleRateMs;
   grain.mWait = int(ofRandom(mGapMs) / gInvSampleRateMs);

   float maxDetune = 1 - powf(2, -mDetuneCents / 1200);
   grain.mDetune = ofRandom(maxDetune) * ((gRandom() & 1) ? -1 : 1);
   if (grain.mDetune < 0)
   {
      //a sharp grain reads faster than the input arrives: start it far enough back to last its whole life
      float lifeMs = mAttackMs + mSustainMs + mReleaseMs;
      grain.mOffset -= grain.mDetune * std::max(kDetuneHeadroomMs, lifeMs) / gInvSampleRateMs;
   }

   //fullness: below 50%, that share of grains drop an octave; from 50% up, a third of it drops an
   //octave and another third two octaves (reading at half or a quarter of the input's speed)
   float roll = ofRandom(100);
   if (mFullness < 50)
   {
      if (roll < mFullness)
         grain.mDetune += .5f;
   }
   else
   {
      if (roll < mFullness / 3)
         grain.mDetune += .5f;
      else if (roll < mFullness * 2 / 3)
         grain.mDetune += .75f;
   }

   grain.mRunningDetune = 0;
   grain.mStage = kStage_Attack;
   grain.mStagePos = 0;
}

void SprayEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(SprayEffect);

   if (!mEnabled)
      return;

   if (mNeedsReset.exchange(false))
      Reset();

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();
   const int mask = mBufferMask;
   const float maxReadAgo = float(mBufferMask - 1);

   if (numChannels > mBufferChannels)
   {
      //a channel that just appeared starts from the history the others have, not from silence or old audio
      for (int ch = mBufferChannels; ch < numChannels; ++ch)
         mBuffer[ch] = mBuffer[0];
   }
   mBufferChannels = numChannels;

   mFeedbackFilter.Set(kShelfFreq, kShelfQ, kShelfGain, gSampleRate);
   const float limiterDown = powf(10, kLimiterDownDbPerMs * gInvSampleRateMs / 20);
   const float limiterUp = powf(10, kLimiterUpDbPerMs * gInvSampleRateMs / 20);
   const float ampGlide = 1 - expf(-gInvSampleRateMs / kAmpGlideMs);

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      for (int ch = 0; ch < numChannels; ++ch)
         mBuffer[ch][mWritePos] = buffer->GetChannel(ch)[i];

      const int numGrains = mNumGrains;

      //per-grain level, as the original balanced it against envelope length, gap and grain count
      float envLengthMs = 1 / (1 / mAttackMs + 1 / mSustainMs + 1 / mReleaseMs) + kEnvLengthPadMs;
      float ampTarget = envLengthMs / ((envLengthMs + mGapMs / 2) * sqrtf(float(numGrains)));
      if (mAmp < 0)
         mAmp = ampTarget;
      else
         mAmp += (ampTarget - mAmp) * ampGlide;

      float wet[ChannelBuffer::kMaxNumChannels]{};
      for (int g = 0; g < kMaxGrains; ++g)
      {
         Grain& grain = mGrains[g];

         if (grain.mStagePos >= 1)
         {
            grain.mStagePos = 0;
            ++grain.mStage;
            if (grain.mStage > kStage_Release)
               grain.mStage = kStage_Parked;
         }
         if (grain.mStage == kStage_Parked)
         {
            //grains above the count finish their current life, then rest here until the count grows again
            if (g >= numGrains)
               continue;
            SpawnGrain(grain);
         }
         if (grain.mWait > 0)
         {
            --grain.mWait;
            continue;
         }

         float stageMs;
         float env;
         switch (grain.mStage)
         {
            case kStage_Attack:
               stageMs = mAttackMs;
               env = sinf(grain.mStagePos * FPI * .5f);
               break;
            case kStage_Sustain:
               stageMs = mSustainMs;
               env = 1;
               break;
            case kStage_Release:
               stageMs = mReleaseMs;
               env = cosf(grain.mStagePos * FPI * .5f);
               break;
            default:
               stageMs = kStartupIdleMs;
               env = 0;
               break;
         }
         grain.mStagePos += float(gInvSampleRateMs / stageMs);
         if (grain.mStage == kStage_Startup)
            continue;

         float readAgo = ofClamp(float(grain.mOffset + grain.mRunningDetune), 1, maxReadAgo);
         int ago = int(readAgo);
         float a = readAgo - ago;
         int newer = (mWritePos - ago) & mask;
         int older = (newer - 1) & mask;
         float gain = mAmp * env;
         for (int ch = 0; ch < numChannels; ++ch)
         {
            float sample = (1 - a) * mBuffer[ch][newer] + a * mBuffer[ch][older];
            float share;
            if (numChannels == 1)
               share = .5f; //what each side of the original's stereo output got, whatever the pan
            else
               share = ch == 0 ? grain.mPan : (ch == 1 ? 1 - grain.mPan : .5f);
            wet[ch] += gain * share * sample;
         }

         grain.mRunningDetune += grain.mDetune;
      }

      float feedbackIn = 0;
      for (int ch = 0; ch < numChannels; ++ch)
      {
         if (std::isnan(wet[ch]) || std::isinf(wet[ch]))
            wet[ch] = 0;
         feedbackIn += wet[ch];
      }
      feedbackIn /= numChannels;

      float feedback = mFeedbackFilter.Process(feedbackIn * mFeedback * mLimiter);
      if (std::isnan(feedback) || std::isinf(feedback))
      {
         mFeedbackFilter.Clear();
         feedback = 0;
      }
      if (fabsf(feedback) > kLimiterCeiling)
         mLimiter *= limiterDown;
      if (fabsf(feedback) < kLimiterFloor && mLimiter < 1)
         mLimiter = std::min(1.0f, mLimiter * limiterUp);

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float recirculated = mBuffer[ch][mWritePos] + feedback; //the mono feedback goes back into every channel, as into the original's one buffer
         JUCE_UNDENORMALISE(recirculated);
         mBuffer[ch][mWritePos] = recirculated;

         float in = buffer->GetChannel(ch)[i];
         buffer->GetChannel(ch)[i] = in * mDry + wet[ch] * mWet;
      }

      mWritePos = (mWritePos + 1) & mask;
   }
}

void SprayEffect::DrawModule()
{
   if (!mEnabled)
      return;

   mGrainsSlider->Draw();
   mGapSlider->Draw();
   mScatterSlider->Draw();
   mAttackSlider->Draw();
   mSustainSlider->Draw();
   mReleaseSlider->Draw();
   mFullnessSlider->Draw();
   mDetuneSlider->Draw();
   mPanSlider->Draw();
   mSpreadSlider->Draw();
   mFeedbackSlider->Draw();
   mDrySlider->Draw();
   mWetSlider->Draw();
}

float SprayEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   return mWet;
}

void SprayEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
      mNeedsReset = true; //done on the audio thread when next enabled, so it can't race the processing
}

void SprayEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
      mNeedsReset = true;
}
