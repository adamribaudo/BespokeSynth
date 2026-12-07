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
//  KickSynth.cpp
//
//  Ported from FSM KickXP by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//
//  Controls, in the original's terms:
//    start/end  the sweep's start and end frequency (Hz). The sweep follows
//               start * (end/start)^(x^(2*shape)), where x = time / sweep, so the pitch reaches
//               "end" after "sweep" ms and keeps going past it (down to the pitch limit, if any).
//    dec time   how long the amplitude falls at the "dec slope" rate before switching to the
//               "rel slope" rate. Both slopes are linear and given as the time (ms) they would
//               take to fall from full level to silence.
//    buzz       waveshaping on the positive half-waves, fading by 48 dB over "buzz dec" ms.
//    click      level of a short noisy burst at the attack (and the oscillator's start phase);
//    punch      how far the pitch is pushed up at the attack. Both fade by 48 dB over
//               "click dec" ms (the punch follows the cube of that envelope).
//    limit      when on, a note's pitch sets the lowest frequency the sweep can fall to, as the
//               original's note column did. When off, the pitch is ignored.
//    gate       when on, a note-off ends the decay stage early and starts the release, as a
//               note-off in the original's note column did. When off, note-offs are ignored.
//    voices     how many hits can ring at once (the original's tracks). With 1, a new hit cuts
//               the previous one, fading its last output out so it doesn't click.
//

#include "KickSynth.h"
#include "SynthGlobals.h"
#include "IAudioReceiver.h"
#include "ModularSynth.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include <algorithm>
#include <cmath>

namespace
{
   //the original ran its envelopes in blocks of 32 samples at 44.1kHz; keep that block length in ms
   const double kBlockMs = 32.0 / 44.1;
   //Buzz samples are scaled to +/-32768 and the original's levels assume that
   const float kBuzzScale = 1.0f / 32768;
   const double kTwoPi = 2.0 * M_PI;
   const float kOneOver256 = 1.0f / 256;

   //the click burst: 1024 samples at 44.1kHz, as the original generated it
   const int kThumpLength = 1024;
   const std::array<float, kThumpLength>& GetThumpTable()
   {
      static const std::array<float, kThumpLength> table = []
      {
         std::array<float, kThumpLength> t{};
         for (int i = 0; i < kThumpLength; ++i)
            t[i] = float(sin(1.37 * i + 0.1337 * (kThumpLength - i) * sin(1.1 * i)) * pow(1.0 / 256.0, i / double(kThumpLength)));
         return t;
      }();
      return table;
   }

   float ReadThump(double pos)
   {
      const auto& table = GetThumpTable();
      int index = int(pos);
      float a = float(pos - index);
      float next = index + 1 < kThumpLength ? table[index + 1] : 0;
      return table[index] * (1 - a) + next * a;
   }
}

KickSynth::KickSynth()
: mNoteInputBuffer(this)
{
   GetThumpTable(); //build it here rather than on the audio thread
}

KickSynth::~KickSynth()
{
}

void KickSynth::CreateUIControls()
{
   IDrawableModule::CreateUIControls();

   UIBLOCK(3, 3, 130);
   FLOATSLIDER(mVolSlider, "vol", &mVolume, 0, 2);
   INTSLIDER(mNumVoicesSlider, "voices", &mNumVoices, 1, kMaxVoices);
   FLOATSLIDER(mStartFreqSlider, "start", &mStartFreq, 33, 4225);
   FLOATSLIDER(mEndFreqSlider, "end", &mEndFreq, 33, 530);
   FLOATSLIDER(mSweepSlider, "sweep", &mSweepMs, 9, 2200);
   FLOATSLIDER(mShapeSlider, "shape", &mShape, 0, 1);
   FLOATSLIDER(mPunchSlider, "punch", &mPunch, 0, 1);
   CHECKBOX(mPitchLimitCheckbox, "limit", &mUsePitchLimit);
   UIBLOCK_NEWCOLUMN();
   FLOATSLIDER(mDecayTimeSlider, "dec time", &mDecayTimeMs, 4, 1000);
   FLOATSLIDER(mDecaySlopeSlider, "dec slope", &mDecaySlopeMs, 40, 800);
   FLOATSLIDER(mReleaseSlopeSlider, "rel slope", &mReleaseSlopeMs, 40, 800);
   FLOATSLIDER(mBuzzSlider, "buzz", &mBuzz, 0, 1);
   FLOATSLIDER(mBuzzDecaySlider, "buzz dec", &mBuzzDecayMs, 100, 24000);
   FLOATSLIDER(mClickSlider, "click", &mClick, 0, 1);
   FLOATSLIDER(mClickDecaySlider, "click dec", &mClickDecayMs, 50, 12000);
   CHECKBOX(mGateCheckbox, "gate", &mGate);
   ENDUIBLOCK(mWidth, mHeight);

   mStartFreqSlider->SetMode(FloatSlider::kLogarithmic);
   mEndFreqSlider->SetMode(FloatSlider::kLogarithmic);
   mSweepSlider->SetMode(FloatSlider::kLogarithmic);
   mDecayTimeSlider->SetMode(FloatSlider::kSquare);
   mDecaySlopeSlider->SetMode(FloatSlider::kLogarithmic);
   mReleaseSlopeSlider->SetMode(FloatSlider::kLogarithmic);
   mBuzzDecaySlider->SetMode(FloatSlider::kLogarithmic);
   mClickDecaySlider->SetMode(FloatSlider::kLogarithmic);
}

void KickSynth::Process(double time)
{
   PROFILER(KickSynth);

   IAudioReceiver* target = GetTarget();
   if (!mEnabled || target == nullptr)
   {
      mNumPending = 0;
      return;
   }

   mNoteInputBuffer.Process(time);

   const int numChannels = 2;
   SyncOutputBuffer(numChannels);

   int bufferSize = target->GetBuffer()->BufferSize();
   //the original faded the anti-click tail by .98 per sample at 44.1kHz
   float antiClickDecay = powf(.98f, 44100.0f / gSampleRate);

   Clear(gWorkBuffer, bufferSize);
   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      //fire the notes due by this sample, in the order they arrived
      int kept = 0;
      for (int j = 0; j < mNumPending; ++j)
      {
         if (mPending[j].mTime <= time)
            FireNote(mPending[j]);
         else
            mPending[kept++] = mPending[j];
      }
      mNumPending = kept;

      float sample = 0;
      for (auto& voice : mVoices)
      {
         if (voice.mActive)
            sample += voice.Process(mBuzz, mClick, mPunch, antiClickDecay);
      }
      gWorkBuffer[i] = sample * mVolume;

      time += gInvSampleRateMs;
   }

   for (int ch = 0; ch < numChannels; ++ch)
   {
      GetVizBuffer()->WriteChunk(gWorkBuffer, bufferSize, ch);
      Add(target->GetBuffer()->GetChannel(ch), gWorkBuffer, bufferSize);
   }
}

void KickSynth::PlayNote(NoteMessage note)
{
   if (!mEnabled)
      return;

   if (!NoteInputBuffer::IsTimeWithinFrame(note.time) && GetTarget())
   {
      mNoteInputBuffer.QueueNote(note);
      return;
   }

   PendingNote pending;
   pending.mTime = note.time;
   pending.mPitch = note.pitch;
   pending.mVelocity = note.velocity;
   if (mNumPending < kMaxPending)
      mPending[mNumPending++] = pending;
   else
      FireNote(pending);
}

void KickSynth::FireNote(const PendingNote& note)
{
   if (note.mVelocity > 0)
   {
      //a free voice if there is one, else one whose envelope has ended, else the oldest
      int numVoices = std::clamp(mNumVoices, 1, kMaxVoices);
      Voice* chosen = nullptr;
      for (int i = 0; i < numVoices && chosen == nullptr; ++i)
      {
         if (!mVoices[i].mActive)
            chosen = &mVoices[i];
      }
      for (int i = 0; i < numVoices && chosen == nullptr; ++i)
      {
         if (mVoices[i].mEnded)
            chosen = &mVoices[i];
      }
      if (chosen == nullptr)
      {
         chosen = &mVoices[0];
         for (int i = 1; i < numVoices; ++i)
         {
            if (mVoices[i].mEnvPhase > chosen->mEnvPhase)
               chosen = &mVoices[i];
         }
      }
      Trigger(*chosen, note.mPitch, note.mVelocity);
   }
   else if (mGate)
   {
      //as the original's note-off: cut the decay stage short and go to the release
      for (auto& voice : mVoices)
      {
         if (voice.mActive && !voice.mEnded && voice.mPitch == note.mPitch && voice.mEnvPhase < voice.mDecaySamples)
            voice.mDecaySamples = voice.mEnvPhase;
      }
   }
}

void KickSynth::Trigger(Voice& voice, int pitch, float velocity)
{
   //continue from the voice's last output and fade that out, rather than jumping to the new hit
   float lastValue = voice.mActive ? voice.mLastValue : 0;
   voice.mAntiClick = ofClamp(lastValue, -64000 * kBuzzScale, 64000 * kBuzzScale);

   //the original's full volume (0x80) was 32000, and it played at half of that
   voice.mVol = .5f * 32000 * kBuzzScale * velocity / 127.0f;
   voice.mStartFreq = mStartFreq;
   voice.mEndFreq = mEndFreq;
   voice.mPitchLimit = mUsePitchLimit ? float(440.0 * pow(2.0, (pitch - 69) / 12.0)) : 0;
   voice.mSweepPerSample = gInvSampleRateMs / mSweepMs;
   voice.mShapePower = mShape * 2;
   voice.mDecaySlope = float(gInvSampleRateMs / mDecaySlopeMs);
   voice.mDecaySamples = mDecayTimeMs / gInvSampleRateMs;
   voice.mReleaseSlope = float(gInvSampleRateMs / mReleaseSlopeMs);
   voice.mBuzzDecayPerSample = float(gInvSampleRateMs / mBuzzDecayMs);
   voice.mClickDecayPerSample = float(gInvSampleRateMs / mClickDecayMs);

   voice.mPitch = pitch;
   voice.mEnvPhase = 0;
   voice.mOscPhase = mClick; //the click amount also sets the start phase, as in the original
   voice.mLeftOver = 0;
   voice.mThumpPos = 0;
   voice.mEnded = false;
   voice.mActive = true;
}

void KickSynth::Voice::StartBlock(float buzzAmount, float clickAmount, float punchAmount)
{
   mLeftOver = std::max(1, int(kBlockMs / gInvSampleRateMs + .5));

   double shapedPoint = pow(mEnvPhase * mSweepPerSample, (double)mShapePower);
   mFrequency = float(mStartFreq * pow((double)mEndFreq / mStartFreq, shapedPoint));
   bool tooHigh = mFrequency > 10000; //a rising sweep ends the hit once it passes 10kHz

   if (mEnvPhase < mDecaySamples)
   {
      mDecAmp = mDecaySlope;
      mAmp = float(1 - mDecaySlope * mEnvPhase);
   }
   else
   {
      float ampAtRelease = float(1 - mDecaySlope * mDecaySamples);
      mDecAmp = mReleaseSlope;
      mAmp = ampAtRelease > 0 ? float(ampAtRelease - mReleaseSlope * (mEnvPhase - mDecaySamples)) : 0;
   }

   if (tooHigh || mAmp <= 0)
   {
      mAmp = 0;
      mDecAmp = 0;
      mEnded = true;
      return;
   }

   mBuzzAmp = 3 * buzzAmount * powf(kOneOver256, float(mEnvPhase * mBuzzDecayPerSample));
   float clickEnv = powf(kOneOver256, float(mEnvPhase * mClickDecayPerSample));
   mClickAmp = clickAmount * clickEnv;
   mFrequency *= 1 + 2 * punchAmount * clickEnv * clickEnv * clickEnv;
   if (mFrequency > 10000)
      mFrequency = 10000;
   if (mFrequency < mPitchLimit)
      mFrequency = mPitchLimit;

   mMulBuzzAmp = powf(kOneOver256, mBuzzDecayPerSample);
   mMulClickAmp = powf(kOneOver256, mClickDecayPerSample);

   mSin = sin(kTwoPi * mOscPhase);
   mCos = cos(kTwoPi * mOscPhase);
   mDSin = sin(kTwoPi * mFrequency / gSampleRate);
   mDCos = cos(kTwoPi * mFrequency / gSampleRate);

   mBuzzOn = mBuzzAmp > .01f;
   mThumpAmp = mAmp;
   mThumpOn = mAmp > .1f && mClickAmp > .001f;
}

float KickSynth::Voice::Process(float buzzAmount, float clickAmount, float punchAmount, float antiClickDecay)
{
   if (!mEnded && mLeftOver <= 0)
      StartBlock(buzzAmount, clickAmount, punchAmount);

   float out = mAntiClick;
   mAntiClick *= antiClickDecay;
   if (fabsf(mAntiClick) < 1e-6f)
      mAntiClick = 0;

   if (mEnded)
   {
      if (mAntiClick == 0)
         mActive = false;
      mLastValue = mActive ? out : 0;
      return out;
   }

   if (mAmp > 0)
   {
      float level = mAmp * mVol;
      float tone = float(level * mSin);
      if (mBuzzOn && mSin > 0)
         tone -= float(level * mBuzzAmp * mSin * mCos);
      out += tone;
   }

   if (mThumpOn && mThumpPos < kThumpLength)
   {
      out += mThumpAmp * mVol * mClickAmp * ReadThump(mThumpPos);
      mThumpAmp -= mDecAmp;
      mClickAmp *= mMulClickAmp;
      mThumpPos += 44100.0 / gSampleRate; //the table is at 44.1kHz
   }

   double sin2 = mSin * mDCos + mCos * mDSin;
   double cos2 = mCos * mDCos - mSin * mDSin;
   mSin = sin2;
   mCos = cos2;
   mAmp -= mDecAmp;
   mBuzzAmp *= mMulBuzzAmp;

   mOscPhase += mFrequency / gSampleRate;
   if (mOscPhase >= 1)
      mOscPhase -= 1;
   mEnvPhase += 1;
   --mLeftOver;

   mLastValue = out;
   return out;
}

void KickSynth::Voice::Kill()
{
   mActive = false;
   mEnded = true;
   mAntiClick = 0;
   mLastValue = 0;
   mAmp = 0;
}

void KickSynth::DrawModule()
{
   if (Minimized() || IsVisible() == false)
      return;

   mVolSlider->Draw();
   mNumVoicesSlider->Draw();
   mStartFreqSlider->Draw();
   mEndFreqSlider->Draw();
   mSweepSlider->Draw();
   mShapeSlider->Draw();
   mPunchSlider->Draw();
   mPitchLimitCheckbox->Draw();
   mDecayTimeSlider->Draw();
   mDecaySlopeSlider->Draw();
   mReleaseSlopeSlider->Draw();
   mBuzzSlider->Draw();
   mBuzzDecaySlider->Draw();
   mClickSlider->Draw();
   mClickDecaySlider->Draw();
   mGateCheckbox->Draw();
}

void KickSynth::CheckboxUpdated(Checkbox* checkbox, double time)
{
   if (checkbox == mEnabledCheckbox && !mEnabled)
   {
      for (auto& voice : mVoices)
         voice.Kill();
      mNumPending = 0;
   }
}

void KickSynth::LoadLayout(const ofxJSONElement& moduleInfo)
{
   mModuleSaveData.LoadString("target", moduleInfo);

   SetUpFromSaveData();
}

void KickSynth::SetUpFromSaveData()
{
   SetTarget(TheSynth->FindModule(mModuleSaveData.GetString("target")));
}
