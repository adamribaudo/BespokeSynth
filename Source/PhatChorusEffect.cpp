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
//  PhatChorusEffect.cpp
//
//  Ported from FSM PhatMan by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.0-or-later)
//

#include "PhatChorusEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "juce_core/juce_core.h"

namespace
{
   constexpr double kPi = 3.14159265358979323846;

   constexpr float kGlideMs = 20; //time constant for smoothing control changes
   //the original pulled a jumped read position back at 0.9995 per sample, at Buzz's 44.1 kHz
   constexpr float kJumpGlideMs = 45.34f;
   constexpr float kMaxTotalFeedback = .995f; //the most the voices may feed back between them
   constexpr float kDormantLevel = 1e-4f; //an inactive voice faded below this is skipped

   //the LFO tables, as built by the original
   constexpr int kTableBits = 15;
   constexpr int kTableSize = 1 << kTableBits;
   constexpr int kTableMask = kTableSize - 1;
   constexpr int kNumTables = 7; //every shape but sine

   std::vector<float> BuildLfoTables()
   {
      const int n = kTableSize;
      std::vector<float> t(kNumTables * n);
      const double rise = n / 12.0; //the saws' quick half-cosine turn takes a twelfth of the cycle
      double accum = 0;
      for (int i = 0; i < n; ++i)
      {
         //the original drew its "weirdo" shapes with a period of 8192 entries in this 32768-entry
         //table (left from a smaller table), so they ran at four times the rate shown; one cycle here
         double x = i * 2 * kPi / n;
         double noise = (gRandom() & 255) / 256.0;
         double fade = i < n / 2 ? 1 : 1 - (i - n / 2) / (n / 2.0);
         accum = accum * .8 + .2 * noise * fade;

         t[0 * n + i] = float(i < n / 2 ? i * 4.0 / n - 1 : 3 - i * 4.0 / n);
         double saw = i < rise ? -cos(i * kPi / rise) : -1 + 2 * (n - i) / (n - rise);
         t[1 * n + i] = float(saw);
         t[2 * n + i] = float(-saw);
         t[4 * n + i] = float(sin(x + .8 * cos(3 * x) + .7 * sin(5 * x)));
         t[5 * n + i] = float(sin(kPi * cos(x) + .1 * accum));
         t[6 * n + i] = float(sin(x + .3 * cos(5 * x) + .4 * cos(6 * x)));
      }
      //"phat": two parabolas, a sine-like curve with flatter peaks
      for (int i = 0; i < n / 2; ++i)
      {
         double phs = double(i - n / 4) / (n / 4);
         t[3 * n + i] = float(phs * phs - 1);
         t[3 * n + n / 2 + i] = float(1 - phs * phs);
      }
      return t;
   }

   const std::vector<float>& LfoTables()
   {
      static const std::vector<float> sTables = BuildLfoTables();
      return sTables;
   }

   float DbToGain(float db)
   {
      if (db <= PhatChorusEffect::kMinDb)
         return 0;
      return powf(10, db / 20);
   }
}

float PhatChorusEffect::DbGain::Get(float db)
{
   if (db != mDb)
   {
      mDb = db;
      mGain = DbToGain(db);
   }
   return mGain;
}

PhatChorusEffect::PhatChorusEffect()
: mLine(int(kBufferMs / 1000 * gSampleRate) + 2)
{
   mTables = LfoTables().data();
}

void PhatChorusEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   float width, height;
   UIBLOCK0();
   UIBLOCK_PUSHSLIDERWIDTH(80);
   INTSLIDER(mNumVoicesSlider, "voices", &mNumVoices, 1, kMaxVoices);
   UIBLOCK_SHIFTRIGHT();
   DROPDOWN(mShapeSelector, "shape", &mShape, 70);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER_DIGITS(mDrySlider, "dry", &mDryDb, kMinDb, 0, 1);
   UIBLOCK_SHIFTRIGHT();
   FLOATSLIDER_DIGITS(mResetPhaseSlider, "phase", &mResetPhase, 0, 360, 0);
   UIBLOCK_SHIFTRIGHT();
   BUTTON(mResetButton, "reset");
   UIBLOCK_NEWLINE();
   mHeaderHeight = yPos;
   for (int i = 0; i < kMaxVoices; ++i)
   {
      Voice& voice = mVoices[i];
      std::string index = ofToString(i);
      DROPDOWN(voice.mIntervalSelector, ("sync" + index).c_str(), (int*)(&voice.mInterval), 40);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(75);
      FLOATSLIDER(voice.mRateSlider, ("rate" + index).c_str(), &voice.mRate, .05f, 26.5f);
      UIBLOCK_SHIFTRIGHT();
      FLOATSLIDER_DIGITS(voice.mDelaySlider, ("delay" + index).c_str(), &voice.mDelayMs, .1f, kMaxDelayMs, 2);
      UIBLOCK_SHIFTRIGHT();
      FLOATSLIDER_DIGITS(voice.mDepthSlider, ("depth" + index).c_str(), &voice.mDepthMs, 0, kMaxDepthMs, 2);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(70);
      FLOATSLIDER_DIGITS(voice.mFeedbackSlider, ("fb" + index).c_str(), &voice.mFeedback, -100, 100, 0);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(75);
      FLOATSLIDER_DIGITS(voice.mStereoSlider, ("stereo" + index).c_str(), &voice.mStereo, -180, 180, 0);
      UIBLOCK_SHIFTRIGHT();
      UIBLOCK_PUSHSLIDERWIDTH(70);
      FLOATSLIDER_DIGITS(voice.mWetSlider, ("wet" + index).c_str(), &voice.mWetDb, kMinDb, 0, 1);
      UIBLOCK_NEWLINE();
      if (i == 0)
         mRowHeight = yPos - mHeaderHeight;
   }
   ENDUIBLOCK(width, height);
   mWidth = width;

   mShapeSelector->AddLabel("sine", kShape_Sine);
   mShapeSelector->AddLabel("triangle", kShape_Triangle);
   mShapeSelector->AddLabel("saw down", kShape_SawDown);
   mShapeSelector->AddLabel("saw up", kShape_SawUp);
   mShapeSelector->AddLabel("phat", kShape_Phat);
   mShapeSelector->AddLabel("weird 1", kShape_Weird1);
   mShapeSelector->AddLabel("weird 2", kShape_Weird2);
   mShapeSelector->AddLabel("weird 3", kShape_Weird3);

   mDrySlider->SetMinValueDisplay("-inf");

   for (auto& voice : mVoices)
   {
      voice.mRateSlider->SetMode(FloatSlider::kLogarithmic);
      voice.mDelaySlider->SetMode(FloatSlider::kSquare);
      voice.mDepthSlider->SetMode(FloatSlider::kSquare);
      voice.mWetSlider->SetMinValueDisplay("-inf");

      //the original's sync settings were counts of ticks (16th notes) per LFO cycle: 1, 2, 3, 4, 6, 8, 16, 32, 48, 64, 128
      voice.mIntervalSelector->AddLabel("free", kInterval_None);
      voice.mIntervalSelector->AddLabel("8", kInterval_8);
      voice.mIntervalSelector->AddLabel("4", kInterval_4);
      voice.mIntervalSelector->AddLabel("3", kInterval_3);
      voice.mIntervalSelector->AddLabel("2", kInterval_2);
      voice.mIntervalSelector->AddLabel("1n", kInterval_1n);
      voice.mIntervalSelector->AddLabel("2n", kInterval_2n);
      voice.mIntervalSelector->AddLabel("4nd", kInterval_4nd);
      voice.mIntervalSelector->AddLabel("4n", kInterval_4n);
      voice.mIntervalSelector->AddLabel("4nt", kInterval_4nt);
      voice.mIntervalSelector->AddLabel("8nd", kInterval_8nd);
      voice.mIntervalSelector->AddLabel("8n", kInterval_8n);
      voice.mIntervalSelector->AddLabel("8nt", kInterval_8nt);
      voice.mIntervalSelector->AddLabel("16n", kInterval_16n);
   }

   UpdateLayout();
}

void PhatChorusEffect::UpdateLayout()
{
   for (int i = 0; i < kMaxVoices; ++i)
   {
      bool showing = i < mNumVoices;
      Voice& voice = mVoices[i];
      voice.mIntervalSelector->SetShowing(showing);
      voice.mRateSlider->SetShowing(showing);
      voice.mDelaySlider->SetShowing(showing);
      voice.mDepthSlider->SetShowing(showing);
      voice.mFeedbackSlider->SetShowing(showing);
      voice.mStereoSlider->SetShowing(showing);
      voice.mWetSlider->SetShowing(showing);
   }
   mHeight = mHeaderHeight + mRowHeight * mNumVoices + 2;
   mLayoutVoices = mNumVoices;
}

void PhatChorusEffect::GetModuleDimensions(float& width, float& height)
{
   if (mLayoutVoices != mNumVoices)
      UpdateLayout();
   width = mWidth;
   height = mHeight;
}

float PhatChorusEffect::Lfo(int shape, double phase) const
{
   double p = phase - std::floor(phase);
   if (shape <= kShape_Sine || shape >= kNumShapes)
      return std::sin(FTWO_PI * float(p));
   const float* table = mTables + (shape - 1) * kTableSize;
   double scaled = p * kTableSize;
   int index = int(scaled);
   float a = float(scaled - index);
   float from = table[index & kTableMask];
   float to = table[(index + 1) & kTableMask];
   return from + (to - from) * a;
}

void PhatChorusEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(PhatChorusEffect);

   if (!mEnabled)
      return;

   if (mNeedsClear.exchange(false))
      Clear();

   const int bufferSize = buffer->BufferSize();

   //the right channel reads the LFO at its own phase, so a mono signal becomes stereo: widen it to two
   //identical channels (if the buffer has room for a second one) and let the per-channel output split them
   if (buffer->NumActiveChannels() == 1)
   {
      buffer->SetNumActiveChannels(2);
      if (buffer->NumActiveChannels() == 2)
         BufferCopy(buffer->GetChannel(1), buffer->GetChannel(0), bufferSize);
   }
   const int numChannels = buffer->NumActiveChannels();

   for (auto& voice : mVoices)
   {
      if (voice.mInterval != kInterval_None)
         voice.mRate = float(1000 / TheTransport->GetDuration(voice.mInterval)); //one LFO cycle per interval
   }

   const float glideCoef = 1 - std::exp(-float(gInvSampleRateMs) / kGlideMs);
   const float jumpDecay = std::exp(-float(gInvSampleRateMs) / kJumpGlideMs);
   const float samplesPerMs = float(gSampleRateMs);
   const float maxDelaySamps = float(mLine.Size() - 2);

   if (!mGlidesPrimed)
   {
      //start from the current settings, rather than gliding up from zero
      for (int v = 0; v < kMaxVoices; ++v)
      {
         Voice& voice = mVoices[v];
         voice.mDelayGlide.mValue = voice.mDelayMs;
         voice.mDepthGlide.mValue = voice.mDepthMs;
         voice.mFeedbackGlide.mValue = voice.mFeedback / 100;
         voice.mStereoGlide.mValue = voice.mStereo;
         voice.mWetGlide.mValue = voice.mWetGain.Get(voice.mWetDb);
         voice.mActive = v < mNumVoices;
         voice.mLevel.mValue = voice.mActive ? 1 : 0;
         voice.mJump = kJump_Snap;
      }
      mDryGlide.mValue = mDryGain.Get(mDryDb);
      mLastShape = mShape;
      mGlidesPrimed = true;
   }

   if (mResetRequested.exchange(false))
   {
      for (auto& voice : mVoices)
      {
         voice.mPhase = mResetPhase / 360.0;
         voice.mPhase -= std::floor(voice.mPhase);
         voice.mJump = std::max(voice.mJump, int(kJump_Smooth));
      }
   }

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      const int shape = mShape;
      if (shape != mLastShape)
      {
         //a new shape puts every read position somewhere else: glide there rather than jump
         for (auto& voice : mVoices)
            voice.mJump = std::max(voice.mJump, int(kJump_Smooth));
         mLastShape = shape;
      }

      const int numVoices = mNumVoices;
      float totalFeedback = 0;
      for (int v = 0; v < kMaxVoices; ++v)
      {
         Voice& voice = mVoices[v];
         bool active = v < numVoices;
         if (active && !voice.mActive)
         {
            //a voice that comes in starts its LFO from zero, as the original's new tracks did
            voice.mPhase = 0;
            voice.mJump = voice.mLevel.mValue < kDormantLevel ? int(kJump_Snap) : std::max(voice.mJump, int(kJump_Smooth));
         }
         voice.mActive = active;

         //every voice's settings keep following, so a voice that is switched back on starts from them
         voice.mLevel.Follow(active ? 1 : 0, glideCoef);
         voice.mDelayGlide.Follow(voice.mDelayMs, glideCoef);
         voice.mDepthGlide.Follow(voice.mDepthMs, glideCoef);
         voice.mFeedbackGlide.Follow(voice.mFeedback / 100, glideCoef);
         voice.mStereoGlide.Follow(voice.mStereo, glideCoef);
         voice.mWetGlide.Follow(voice.mWetGain.Get(voice.mWetDb), glideCoef);

         totalFeedback += std::abs(voice.mFeedbackGlide.mValue) * voice.mLevel.mValue;
      }
      mDryGlide.Follow(mDryGain.Get(mDryDb), glideCoef);

      //the voices all feed one line, so their feedback is scaled down together when it would add up past unity
      const float feedbackScale = totalFeedback > 1 ? kMaxTotalFeedback / totalFeedback : kMaxTotalFeedback;

      float in = 0;
      for (int ch = 0; ch < numChannels; ++ch)
         in += buffer->GetChannel(ch)[i];
      in /= numChannels;

      float recirculated = in;
      float wet[2]{};
      for (auto& voice : mVoices)
      {
         if (voice.mActive || voice.mLevel.mValue >= kDormantLevel)
         {
            //the read swings between delay and delay + depth
            float swing = voice.mDepthGlide.mValue * samplesPerMs * .5f;
            float center = voice.mDelayGlide.mValue * samplesPerMs + swing;

            float delayed[2];
            for (int side = 0; side < 2; ++side)
            {
               double phase = voice.mPhase;
               if (side == 1)
                  phase += voice.mStereoGlide.mValue / 360.0;
               float target = center + swing * Lfo(shape, phase);

               if (voice.mJump == kJump_Snap)
                  voice.mPosOffset[side] = 0;
               else if (voice.mJump == kJump_Smooth)
                  voice.mPosOffset[side] = voice.mLastPos[side] - target;
               float pos = target + voice.mPosOffset[side];
               voice.mPosOffset[side] *= jumpDecay;
               voice.mLastPos[side] = pos;

               //the line is read before this sample is written, so GetSample(n) is n samples ago
               float delaySamps = ofClamp(pos, 1.0f, maxDelaySamps);
               int sampsAgo = int(delaySamps);
               float a = delaySamps - sampsAgo;
               float sample = (1 - a) * mLine.GetSample(sampsAgo, 0) + a * mLine.GetSample(sampsAgo + 1, 0);
               if (std::isnan(sample))
                  sample = 0;
               delayed[side] = sample;
            }
            voice.mJump = kJump_None;

            float level = voice.mLevel.mValue;
            recirculated += (delayed[0] + delayed[1]) * .5f * voice.mFeedbackGlide.mValue * feedbackScale * level;
            float gain = voice.mWetGlide.mValue * level;
            wet[0] += delayed[0] * gain;
            wet[1] += delayed[1] * gain;
         }

         voice.mPhase += voice.mRate * gInvSampleRateMs / 1000;
         if (voice.mPhase >= 1 || voice.mPhase < 0)
            voice.mPhase -= std::floor(voice.mPhase);
      }

      if (!std::isfinite(recirculated))
         recirculated = 0;
      JUCE_UNDENORMALISE(recirculated);
      mLine.Write(recirculated, 0);

      const float dry = mDryGlide.mValue;
      for (int ch = 0; ch < numChannels; ++ch)
      {
         float* channel = buffer->GetChannel(ch);
         channel[i] = channel[i] * dry + wet[ch & 1];
      }

      time += gInvSampleRateMs;
   }
}

void PhatChorusEffect::DrawModule()
{
   if (!mEnabled)
      return;

   if (mLayoutVoices != mNumVoices)
      UpdateLayout();
   mNumVoicesSlider->Draw();
   mShapeSelector->Draw();
   mDrySlider->Draw();
   mResetPhaseSlider->Draw();
   mResetButton->Draw();
   for (int i = 0; i < mNumVoices; ++i)
   {
      Voice& voice = mVoices[i];
      voice.mIntervalSelector->Draw();
      voice.mRateSlider->Draw();
      voice.mDelaySlider->Draw();
      voice.mDepthSlider->Draw();
      voice.mFeedbackSlider->Draw();
      voice.mStereoSlider->Draw();
      voice.mWetSlider->Draw();
   }
}

float PhatChorusEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   float amount = 0;
   for (int i = 0; i < mNumVoices && i < kMaxVoices; ++i)
      amount = MAX(amount, DbToGain(mVoices[i].mWetDb));
   return amount;
}

void PhatChorusEffect::Clear()
{
   mLine.ClearBuffer();
   mGlidesPrimed = false;
}

void PhatChorusEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
      mNeedsClear = true; //done on the audio thread when next enabled, so it can't race the processing
}

void PhatChorusEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
      mNeedsClear = true;
}

void PhatChorusEffect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
   for (auto& voice : mVoices)
   {
      if (slider == voice.mRateSlider)
         voice.mInterval = kInterval_None; //moving the rate takes the voice out of sync
   }
}

void PhatChorusEffect::ButtonClicked(ClickButton* button, double time)
{
   if (button == mResetButton)
      mResetRequested = true;
}
