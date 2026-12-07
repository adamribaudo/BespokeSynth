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
// Ported from Elak Dist 2 by Johan Larsby (Jeskola Buzz machine, LGPL-2.0-or-later)
//
//  Dist2Effect.cpp
//

#include "Dist2Effect.h"
#include "OpenFrameworksPort.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

Dist2Effect::Dist2Effect()
{
}

void Dist2Effect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();
   UIBLOCK0();
   DROPDOWN(mKindSelector, "kind", (int*)(&mKind), 60);
   FLOATSLIDER_DIGITS(mIntervalSlider, "interval", &mIntervalMs, 0, 6, 3);
   FLOATSLIDER(mAmountSlider, "amount", &mAmountDb, -24, 6); //above 0dB the random values exceed full scale and are clipped there
   ENDUIBLOCK(mWidth, mHeight);

   mKindSelector->AddLabel("replace", (int)Kind::kReplace);
   mKindSelector->AddLabel("halve", (int)Kind::kHalve);
   mKindSelector->AddLabel("rectify", (int)Kind::kRectify);

   mIntervalSlider->SetMode(FloatSlider::kSquare);
   UpdateAmountShowing();
}

void Dist2Effect::UpdateAmountShowing()
{
   //"rectify" uses no random values, so its amount would do nothing
   mAmountSlider->SetShowing(mKind != Kind::kRectify);
}

void Dist2Effect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(Dist2Effect);

   if (!mEnabled)
      return;

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i);

      if (mAmountDb != mAmountLinearDb)
      {
         mAmountLinear = powf(10.0f, mAmountDb / 20);
         mAmountLinearDb = mAmountDb;
      }

      //Buzz counted the interval in samples at its own rate; keep its length in time at any rate.
      //0 scatters every sample, as the original's interval of 0 did
      const int period = std::max(1, int(mIntervalMs * gSampleRateMs + .5));
      const Kind kind = mKind;

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float& sample = buffer->GetChannel(ch)[i];
         int& count = mCount[ch];

         bool scatter = false;
         if (++count >= period)
         {
            count = 0;
            scatter = true;
         }

         //whatever the effect changes is clipped to full scale; untouched samples pass as they are
         if (kind == Kind::kReplace)
         {
            if (scatter)
               sample = ofClamp(gRandom01(gRandom) * mAmountLinear, -1, 1);
         }
         else if (kind == Kind::kHalve)
         {
            if (scatter)
            {
               float scatterValue = gRandom01(gRandom) * mAmountLinear;
               if (gRandom01(gRandom) < .5f)
                  scatterValue = -scatterValue;
               sample = ofClamp((sample + scatterValue) * .5f, -1, 1);
            }
         }
         else if (kind == Kind::kRectify)
         {
            //the first half of every interval is folded onto the negative side
            if (count < (period + 1) / 2)
               sample = ofClamp(-fabsf(sample), -1, 1);
         }
      }
   }
}

void Dist2Effect::DrawModule()
{
   if (!mEnabled)
      return;

   UpdateAmountShowing(); //the kind can also change by loading or modulation, without DropdownUpdated
   mKindSelector->Draw();
   mIntervalSlider->Draw();
   mAmountSlider->Draw();
}

float Dist2Effect::GetEffectAmount()
{
   //every kind changes the sound at any setting (even a silent "replace" zeroes samples)
   return mEnabled ? 1 : 0;
}

void Dist2Effect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
}

void Dist2Effect::DropdownUpdated(DropdownList* list, int oldVal, double time)
{
   if (list == mKindSelector)
      UpdateAmountShowing();
}
