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
//  KickSynth.h
//
//  Ported from FSM KickXP by Krzysztof Foltman (Jeskola Buzz machine, LGPL-2.1-or-later)
//
//  A synthesized kick drum. Each note-on fires a sine whose pitch sweeps from "start" down
//  (or up) to "end" and beyond, with a linear two-stage amplitude envelope (a decay slope for
//  "dec time", then a release slope), a waveshaped "buzz" on the positive half-waves, a short
//  noisy "click" burst and a "punch" that briefly raises the pitch at the attack. Velocity sets
//  the level. A retriggered voice fades out its previous output instead of jumping, so hits
//  don't click. Slopes and decays are given as times in ms; see the .cpp for what each means.
//

#pragma once

#include <array>

#include "IAudioSource.h"
#include "INoteReceiver.h"
#include "IDrawableModule.h"
#include "Slider.h"
#include "Checkbox.h"

class KickSynth : public IAudioSource, public INoteReceiver, public IDrawableModule, public IFloatSliderListener, public IIntSliderListener
{
public:
   KickSynth();
   ~KickSynth();
   static IDrawableModule* Create() { return new KickSynth(); }
   static bool AcceptsAudio() { return false; }
   static bool AcceptsNotes() { return true; }
   static bool AcceptsPulses() { return false; }

   void CreateUIControls() override;

   //IAudioSource
   void Process(double time) override;
   void SetEnabled(bool enabled) override { mEnabled = enabled; }

   //INoteReceiver
   void PlayNote(NoteMessage note) override;
   void SendCC(int control, int value, int voiceIdx = -1) override {}

   void FloatSliderUpdated(FloatSlider* slider, float oldVal, double time) override {}
   void IntSliderUpdated(IntSlider* slider, int oldVal, double time) override {}
   void CheckboxUpdated(Checkbox* checkbox, double time) override;

   void LoadLayout(const ofxJSONElement& moduleInfo) override;
   void SetUpFromSaveData() override;

   bool IsEnabled() const override { return mEnabled; }

   static constexpr int kMaxVoices = 8; //the original's maximum track count

private:
   //IDrawableModule
   void DrawModule() override;

   struct Voice
   {
      float Process(float buzzAmount, float clickAmount, float punchAmount, float antiClickDecay);
      void StartBlock(float buzzAmount, float clickAmount, float punchAmount);
      void Kill();

      bool mActive{ false };
      int mPitch{ -1 };

      //latched when the voice is triggered, as in the original
      float mVol{ 0 };
      float mStartFreq{ 0 };
      float mEndFreq{ 0 };
      float mPitchLimit{ 0 };
      double mSweepPerSample{ 0 }; //the pitch sweep position (1 = at "end") gained per sample
      float mShapePower{ 0 };
      float mDecaySlope{ 0 }; //amplitude lost per sample during the decay stage
      double mDecaySamples{ 0 }; //length of the decay stage
      float mReleaseSlope{ 0 }; //amplitude lost per sample during the release stage
      float mBuzzDecayPerSample{ 0 }; //exponent of 1/256 gained per sample
      float mClickDecayPerSample{ 0 };

      //running state
      double mEnvPhase{ 0 }; //samples since the trigger
      double mOscPhase{ 0 }; //in cycles
      double mSin{ 0 };
      double mCos{ 1 };
      double mDSin{ 0 };
      double mDCos{ 1 };
      int mLeftOver{ 0 }; //samples left in the current control block
      bool mEnded{ false }; //the envelope has finished; only the anti-click tail remains
      bool mBuzzOn{ false };
      bool mThumpOn{ false };
      float mFrequency{ 0 };
      float mAmp{ 0 };
      float mDecAmp{ 0 };
      float mThumpAmp{ 0 }; //the amplitude the click burst follows
      float mBuzzAmp{ 0 };
      float mMulBuzzAmp{ 1 };
      float mClickAmp{ 0 };
      float mMulClickAmp{ 1 };
      double mThumpPos{ 0 }; //read position in the click table, in 44.1k samples
      float mAntiClick{ 0 };
      float mLastValue{ 0 };
   };

   struct PendingNote
   {
      double mTime{ 0 };
      int mPitch{ 0 };
      float mVelocity{ 0 };
   };

   void FireNote(const PendingNote& note);
   void Trigger(Voice& voice, int pitch, float velocity);

   std::array<Voice, kMaxVoices> mVoices;
   static constexpr int kMaxPending = 32;
   std::array<PendingNote, kMaxPending> mPending;
   int mNumPending{ 0 };
   NoteInputBuffer mNoteInputBuffer;

   float mVolume{ 1 };
   int mNumVoices{ 1 };
   float mStartFreq{ 618.9f };
   float mEndFreq{ 58.8f };
   float mSweepMs{ 72.56f };
   float mShape{ .1125f };
   float mBuzz{ .55f };
   float mBuzzDecayMs{ 436.4f };
   float mClick{ .28f };
   float mPunch{ .47f };
   float mClickDecayMs{ 218.2f };
   float mDecaySlopeMs{ 790.1f };
   float mDecayTimeMs{ 133.3f };
   float mReleaseSlopeMs{ 215.7f };
   bool mUsePitchLimit{ false };
   bool mGate{ false };

   FloatSlider* mVolSlider{ nullptr };
   IntSlider* mNumVoicesSlider{ nullptr };
   FloatSlider* mStartFreqSlider{ nullptr };
   FloatSlider* mEndFreqSlider{ nullptr };
   FloatSlider* mSweepSlider{ nullptr };
   FloatSlider* mShapeSlider{ nullptr };
   FloatSlider* mBuzzSlider{ nullptr };
   FloatSlider* mBuzzDecaySlider{ nullptr };
   FloatSlider* mClickSlider{ nullptr };
   FloatSlider* mPunchSlider{ nullptr };
   FloatSlider* mClickDecaySlider{ nullptr };
   FloatSlider* mDecaySlopeSlider{ nullptr };
   FloatSlider* mDecayTimeSlider{ nullptr };
   FloatSlider* mReleaseSlopeSlider{ nullptr };
   Checkbox* mPitchLimitCheckbox{ nullptr };
   Checkbox* mGateCheckbox{ nullptr };
};
