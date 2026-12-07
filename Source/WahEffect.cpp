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
//  WahEffect.cpp
//
//  Ported from FSM WahMan Pro 2 by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//

#include "WahEffect.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include "juce_core/juce_core.h"

#include <algorithm>
#include <cmath>

namespace
{
   //the original's cutoff ran 0-240 in steps of 1/48 octave up from 264 Hz (so 264 Hz to 8448 Hz),
   //and the LFO swept it in the same units; the vocal filters read the same 0-240 as a vowel morph
   constexpr float kBaseCutoffHz = 264;
   constexpr float kUnitsPerOctave = 48;
   constexpr float kCutoffRange = 240;
   constexpr float kMaxCutoffHz = kBaseCutoffHz * 32; //8448 Hz, the top of the cutoff control

   //the filters' frequency limits, as in the original, plus a ceiling below nyquist at low sample rates
   constexpr float kFloorHz = 33;
   constexpr float kCeilingHz = 20000;
   constexpr float kMaxNyquistFraction = .49f;

   constexpr float kOutputGain = 2; //the original doubled the filter output
   constexpr double kPhaseWrapCycles = 512; //the original's LFO phase wrapped every 1024 pi radians
   constexpr float kGlideMs = 20; //smooths resonance changes
}

void WahEffect::Biquad::SetParametricEQ(double freq, double q, double peakGain, double gain)
{
   //Zoelzer's peaking filter as in FSM's DSPChips: unity far from freq, peakGain at freq, all scaled by gain
   const double pi = juce::MathConstants<double>::pi;
   freq = ofClamp(float(freq), 1, float(gSampleRate) * kMaxNyquistFraction);
   const double k = std::tan(pi * freq / gSampleRate);
   const double kk = k * k;
   const double vkdq = peakGain * k / q;
   const double oda0 = 1 / (1 + k / q + kk);
   mB0 = float(gain * oda0 * (1 + vkdq + kk));
   mB1 = float(gain * oda0 * 2 * (kk - 1));
   mB2 = float(gain * oda0 * (1 - vkdq + kk));
   mA1 = float(oda0 * 2 * (kk - 1));
   mA2 = float(oda0 * (1 - k / q + kk));
}

void WahEffect::Biquad::SetLowpass(double freq, double q, double gain)
{
   //the bilinear transform of 1 / (1 + a s + b s^2), with a and b derived from q, as the original
   //wrote out in its 2-pole and 4-pole lowpasses
   const double pi = juce::MathConstants<double>::pi;
   freq = ofClamp(float(freq), 1, float(gSampleRate) * kMaxNyquistFraction);
   const double fb = std::sqrt(q * q - 1) / q;
   const double fa = 2 * fb * (1 - fb);
   const double ncf = 1 / std::tan(pi * freq / gSampleRate);
   const double a = fa * ncf;
   const double b = fb * ncf * ncf;
   const double a0 = 1 / (1 + a + b);
   mB0 = float(gain * a0);
   mB1 = 2 * mB0;
   mB2 = mB0;
   mA1 = float(a0 * (2 - b - b));
   mA2 = float(a0 * (1 - a + b));
}

float WahEffect::BiquadState::Process(const Biquad& coeffs, float in)
{
   float out = coeffs.mB0 * in + coeffs.mB1 * mX1 + coeffs.mB2 * mX2 - coeffs.mA1 * mY1 - coeffs.mA2 * mY2;
   JUCE_UNDENORMALISE(out);
   mX2 = mX1;
   mX1 = in;
   mY2 = mY1;
   mY1 = out;
   return out;
}

WahEffect::WahEffect()
{
}

void WahEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   UIBLOCK(3, 3, 110);
   DROPDOWN(mFilterTypeSelector, "type", (int*)(&mFilterType), 110);
   FLOATSLIDER(mCutoffSlider, "cutoff", &mCutoff, kBaseCutoffHz, kMaxCutoffHz);
   FLOATSLIDER(mResonanceSlider, "res", &mResonance, 0, 1);
   FLOATSLIDER(mInertiaSlider, "inertia", &mInertiaMs, 0, 100);
   FLOATSLIDER(mResTrackSlider, "restrack", &mResTrack, 0, 1);
   UIBLOCK_NEWCOLUMN();
   DROPDOWN(mLfoShapeSelector, "shape", (int*)(&mLfoShape), 110);
   DROPDOWN(mSyncSelector, "sync", (int*)(&mSync), 110);
   FLOATSLIDER_DIGITS(mRateSlider, "rate", &mRate, .05f, 26, 3);
   FLOATSLIDER(mDepthSlider, "depth", &mDepth, 0, 5);
   FLOATSLIDER_DIGITS(mPhaseSlider, "phase", &mPhase, 0, 360, 0);
   ENDUIBLOCK(mWidth, mHeight);

   mFilterTypeSelector->AddLabel("2pole lp", kFilter_Lowpass2);
   mFilterTypeSelector->AddLabel("2pole peak", kFilter_Peak2);
   mFilterTypeSelector->AddLabel("2pole peak 2", kFilter_Peak2b);
   mFilterTypeSelector->AddLabel("4pole lp", kFilter_Lowpass4);
   mFilterTypeSelector->AddLabel("4pole peak", kFilter_Peak4);
   mFilterTypeSelector->AddLabel("4pole peak 2", kFilter_Peak4b);
   mFilterTypeSelector->AddLabel("vocal 1", kFilter_Vocal1);
   mFilterTypeSelector->AddLabel("vocal 2", kFilter_Vocal2);

   mLfoShapeSelector->AddLabel("sine", kShape_Sine);
   mLfoShapeSelector->AddLabel("saw up", kShape_SawUp);
   mLfoShapeSelector->AddLabel("saw down", kShape_SawDown);
   mLfoShapeSelector->AddLabel("square", kShape_Square);
   mLfoShapeSelector->AddLabel("triangle", kShape_Triangle);
   mLfoShapeSelector->AddLabel("weird 1", kShape_Weird1);
   mLfoShapeSelector->AddLabel("weird 2", kShape_Weird2);
   mLfoShapeSelector->AddLabel("weird 3", kShape_Weird3);
   mLfoShapeSelector->AddLabel("weird 4", kShape_Weird4);
   mLfoShapeSelector->AddLabel("steps up", kShape_StepsUp);
   mLfoShapeSelector->AddLabel("steps down", kShape_StepsDown);
   mLfoShapeSelector->AddLabel("upsaws up", kShape_UpSawsUp);
   mLfoShapeSelector->AddLabel("upsaws down", kShape_UpSawsDown);
   mLfoShapeSelector->AddLabel("dnsaws up", kShape_DownSawsUp);
   mLfoShapeSelector->AddLabel("dnsaws down", kShape_DownSawsDown);
   mLfoShapeSelector->AddLabel("s&h 1", kShape_SampleHold1);
   mLfoShapeSelector->AddLabel("s&h 2", kShape_SampleHold2);

   //"free" runs at the rate slider; the rest lock the LFO cycle to the transport. the original's
   //tick-synced rates were 1 to 128 ticks, a tick being a 16th
   mSyncSelector->AddLabel("free", kInterval_Free);
   mSyncSelector->AddLabel("32n", kInterval_32n);
   mSyncSelector->AddLabel("16n", kInterval_16n);
   mSyncSelector->AddLabel("8nt", kInterval_8nt);
   mSyncSelector->AddLabel("8n", kInterval_8n);
   mSyncSelector->AddLabel("8nd", kInterval_8nd);
   mSyncSelector->AddLabel("4nt", kInterval_4nt);
   mSyncSelector->AddLabel("4n", kInterval_4n);
   mSyncSelector->AddLabel("4nd", kInterval_4nd);
   mSyncSelector->AddLabel("2n", kInterval_2n);
   mSyncSelector->AddLabel("1n", kInterval_1n);
   mSyncSelector->AddLabel("2", kInterval_2);
   mSyncSelector->AddLabel("3", kInterval_3);
   mSyncSelector->AddLabel("4", kInterval_4);
   mSyncSelector->AddLabel("8", kInterval_8);
   mSyncSelector->AddLabel("16", kInterval_16);

   //the original's cutoff and LFO rate were exponential in their byte values
   mCutoffSlider->SetMode(FloatSlider::kLogarithmic);
   mRateSlider->SetMode(FloatSlider::kLogarithmic);
   mInertiaSlider->SetMode(FloatSlider::kSquare);
}

void WahEffect::Reset()
{
   for (auto& state : mState1)
      state.Clear();
   for (auto& state : mState2)
      state.Clear();
   mPrimed = false;
}

//the LFO, -1 to 1 for most shapes, at a position in cycles
float WahEffect::LfoValue(double cycles) const
{
   const double pi = juce::MathConstants<double>::pi;
   cycles -= std::floor(cycles / kPhaseWrapCycles) * kPhaseWrapCycles;
   const double frac = cycles - std::floor(cycles);
   const double phase = frac * 2 * pi;
   const double eighths = frac * 8;
   const double step = std::floor(eighths) - 4; //-4 to 3: eight steps a cycle
   const double tooth = eighths - std::floor(eighths); //0 to 1, eight rising teeth a cycle, one per step
   const double downTooth = tooth > 0 ? 1 - tooth : 0;

   switch (mLfoShape)
   {
      case kShape_Sine: return float(std::sin(phase));
      case kShape_SawUp: return float(2 * frac - 1);
      case kShape_SawDown: return float(1 - 2 * frac);
      case kShape_Square: return frac < .5 ? 1.0f : -1.0f;
      case kShape_Triangle: return float(frac < .5 ? 4 * frac - 1 : 3 - 4 * frac);
      case kShape_Weird1: return float(std::sin(phase + pi / 4 * std::sin(phase)));
      case kShape_Weird2: return float(std::sin(phase + pi / 6 * std::sin(2 * phase)));
      case kShape_Weird3: return float(std::sin(2 * phase + pi * std::cos(3 * phase)));
      case kShape_Weird4: return float(.5 * std::sin(2 * phase) + .5 * std::cos(3 * phase));
      case kShape_StepsUp: return float(.25 * step);
      case kShape_StepsDown: return float(-.25 * step);
      case kShape_UpSawsUp: return float(.125 * step + .5 * tooth);
      case kShape_UpSawsDown: return float(-.125 * step + .5 * tooth);
      case kShape_DownSawsUp: return float(.125 * step + .5 * downTooth);
      case kShape_DownSawsDown: return float(-.125 * step + .5 * downTooth);
      case kShape_SampleHold1:
      {
         //a fixed pseudo-random sequence, sixteen values a cycle, repeating every 512 cycles
         const double n = std::floor(cycles * 16);
         return float(.5 * std::sin(19123 * n + 40 * std::sin(12 * n)));
      }
      case kShape_SampleHold2:
         return float(.5 * std::sin(1239543 * std::floor(cycles * 8) + 40 * std::sin(15 * std::floor(cycles * 32))));
   }
   return 0;
}

//the original's eight CalcCoeffs functions. cutoffPos is in its units (48 per octave, 0 = 264 Hz),
//resonance is 0-240
void WahEffect::UpdateCoefficients(FilterType type, float cutoffPos, float resonance, float resTrack)
{
   const float maxFreq = std::min(kCeilingHz, float(gSampleRate) * kMaxNyquistFraction);
   auto clampFreq = [maxFreq](float freq)
   {
      return ofClamp(freq, kFloorHz, maxFreq);
   };
   //restrack (the original's "Theviderness factor"): resonance is scaled by (freq / 20 kHz) ^ restrack,
   //so with restrack up it falls away as the filter goes down
   auto resScale = [resTrack](float freq)
   {
      return powf(freq / kCeilingHz, resTrack);
   };

   if (type == kFilter_Vocal1 || type == kFilter_Vocal2)
   {
      //two formant peaks that move between three vowels: the first at cutoff 0, the second at the
      //middle, the third at the top (and on past them, when the LFO pushes beyond the range)
      auto threeSel = [cutoffPos](float a, float b, float c)
      {
         if (cutoffPos < kCutoffRange / 2)
            return a + (b - a) * cutoffPos / (kCutoffRange / 2);
         return b + (c - b) * (cutoffPos - kCutoffRange / 2) / (kCutoffRange / 2);
      };
      const bool vocal1 = type == kFilter_Vocal1;
      const float freq1 = clampFreq(threeSel(270, 400, vocal1 ? 800 : 650));
      const float freq2 = clampFreq(threeSel(2140, vocal1 ? 800 : 1700, vocal1 ? 1150 : 1080));
      const float res1 = resonance * resScale(freq1);
      const float res2 = resonance * resScale(freq2);
      const float qDivisor = vocal1 ? 48 : 56;
      const float peakDivisor = vocal1 ? 24 : 16;
      mFilter1.SetParametricEQ(freq1, 2 + res1 / qDivisor, 6 + res1 / peakDivisor, .3f);
      mFilter2.SetParametricEQ(freq2, 2 + res2 / qDivisor, 6 + res2 / peakDivisor, .3f);
      return;
   }

   const float freq = clampFreq(kBaseCutoffHz * powf(2, cutoffPos / kUnitsPerOctave));
   const float res = resonance * resScale(freq);
   switch (type)
   {
      case kFilter_Lowpass2:
      {
         const float q = 1.01f + 5 * res / 240;
         mFilter1.SetLowpass(freq, q, 1 / sqrtf(q));
         break;
      }
      case kFilter_Peak2:
      {
         const float peak = 1.01f + 30 * res / 240;
         mFilter1.SetParametricEQ(freq, 10, peak, 1 / sqrtf(peak));
         break;
      }
      case kFilter_Peak2b:
         //the gain follows the unscaled resonance, as in the original
         mFilter1.SetParametricEQ(freq, 1 + res / 6, 32, .2f / (1 + (240 - resonance) / 180));
         break;
      case kFilter_Lowpass4:
      {
         const float q = sqrtf(1.01f + 5 * res / 240);
         mFilter1.SetLowpass(freq, q, 1);
         mFilter2.SetLowpass(freq * .7f, q, .35f);
         break;
      }
      case kFilter_Peak4:
         mFilter1.SetParametricEQ(freq, 1 + res / 12, 6 + res / 30, .4f / (1 + (240 - res) / 120));
         mFilter2.SetParametricEQ(freq / (1 + res / 240), 1 + res / 12, 6 + res / 30, .4f);
         break;
      case kFilter_Peak4b:
         mFilter1.SetParametricEQ(freq, 8, 9, .5f);
         mFilter2.SetParametricEQ(freq / (3.5f - 2 * res / 240), 8, 9, .4f);
         break;
      default:
         break;
   }
}

void WahEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(WahEffect);

   if (!mEnabled)
      return;

   if (mNeedsReset.exchange(false))
      Reset();

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();
   const float glideCoef = 1 - std::exp(-float(gInvSampleRateMs) / kGlideMs);

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      const FilterType type = mFilterType;
      if (type != mAppliedFilterType)
      {
         //as in the original, the new filter starts from silence rather than from the old one's state
         for (auto& state : mState1)
            state.Clear();
         for (auto& state : mState2)
            state.Clear();
         mAppliedFilterType = type;
      }

      if (!mPrimed)
      {
         mResGlide.mValue = mResonance;
         mResTrackGlide.mValue = mResTrack;
      }
      else
      {
         mResGlide.Follow(mResonance, glideCoef);
         mResTrackGlide.Follow(mResTrack, glideCoef);
      }

      //the LFO: free-running at the rate, or locked to the transport's position in the bar
      double cycles;
      const NoteInterval sync = mSync;
      if (sync == kInterval_Free)
      {
         cycles = mFreePhase;
         mFreePhase += mRate * gInvSampleRateMs / 1000;
      }
      else
      {
         cycles = TheTransport->GetMeasureTime(time) / TheTransport->GetMeasureFraction(sync);
         mFreePhase = cycles; //so that switching to free carries on from here
      }
      mFreePhase -= std::floor(mFreePhase / kPhaseWrapCycles) * kPhaseWrapCycles;
      const float lfo = LfoValue(cycles + mPhase / 360);

      //the cutoff the LFO asks for, which the actual cutoff follows no faster than the inertia allows
      const float base = kUnitsPerOctave * std::log2(std::max(mCutoff, 1.0f) / kBaseCutoffHz);
      const float dest = base + kUnitsPerOctave * mDepth * lfo / 2;
      if (!mPrimed || mInertiaMs <= 0)
      {
         mCurCutoff = dest;
      }
      else
      {
         const float maxStep = kUnitsPerOctave * float(gInvSampleRateMs) / mInertiaMs;
         if (std::abs(dest - mCurCutoff) <= maxStep)
            mCurCutoff = dest;
         else
            mCurCutoff += std::copysign(maxStep, dest - mCurCutoff);
      }
      mPrimed = true;

      UpdateCoefficients(type, mCurCutoff, kCutoffRange * mResGlide.mValue, mResTrackGlide.mValue);

      const bool twoStage = type >= kFilter_Lowpass4;
      for (int ch = 0; ch < numChannels; ++ch)
      {
         float out = mState1[ch].Process(mFilter1, buffer->GetChannel(ch)[i]);
         if (twoStage)
            out = mState2[ch].Process(mFilter2, out);
         out *= kOutputGain;
         if (std::isnan(out) || std::isinf(out))
         {
            mState1[ch].Clear();
            mState2[ch].Clear();
            out = 0;
         }
         buffer->GetChannel(ch)[i] = out;
      }

      time += gInvSampleRateMs;
   }
}

void WahEffect::DrawModule()
{
   if (!mEnabled)
      return;

   mFilterTypeSelector->Draw();
   mCutoffSlider->Draw();
   mResonanceSlider->Draw();
   mInertiaSlider->Draw();
   mResTrackSlider->Draw();
   mLfoShapeSelector->Draw();
   mSyncSelector->Draw();
   mRateSlider->Draw();
   mDepthSlider->Draw();
   mPhaseSlider->Draw();
}

float WahEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   return 1; //all wet, as the original; the effect chain's mix sets the dry/wet balance
}

void WahEffect::SetEnabled(bool enabled)
{
   mEnabled = enabled;
   if (!enabled)
      mNeedsReset = true; //done on the audio thread when next enabled, so it can't race the processing
}

void WahEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
      mNeedsReset = true;
}
