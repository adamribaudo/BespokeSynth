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
//  SoftSaturationEffect.cpp
//
//  Ported from Graue SoftSat (Jeskola Buzz machine, public domain)
//

#include "SoftSaturationEffect.h"
#include "OpenFrameworksPort.h"
#include "SynthGlobals.h"
#include "Profiler.h"
#include "UIControlMacros.h"

#include <cmath>

SoftSaturationEffect::SoftSaturationEffect()
{
}

void SoftSaturationEffect::CreateUIControls()
{
   IDrawableModule::CreateUIControls();
   UIBLOCK(3, 3, 120);
   //Buzz's threshold ran 16-32768 on a 32768 full scale, i.e. -66.2 to 0 dB
   FLOATSLIDER(mThresholdSlider, "threshold", &mThresholdDb, -66, 0);
   FLOATSLIDER(mHardnessSlider, "hardness", &mHardness, 0, 1);
   CHECKBOX(mMakeupCheckbox, "makeup", &mMakeup);
   ENDUIBLOCK(mWidth, mHeight);
}

//The curve, on a sample normalised so that 1 is where the output reaches the ceiling:
//   s <= h       y = s (untouched)
//   h < s < 1    y = h + d / (1 + (d / k)^2), with d = s - h and k = 1 - h
//   s >= 1       y = (1 + h) / 2
//The middle piece leaves the straight line with slope 1 at s = h and peaks with slope 0 at
//s = 1, at exactly (1 + h) / 2, so the whole curve is smooth and monotonic. The input is scaled
//by ceiling / threshold, which puts that peak at the threshold level.
void SoftSaturationEffect::ProcessAudio(double time, ChannelBuffer* buffer)
{
   PROFILER(SoftSaturationEffect);

   if (!mEnabled)
      return;

   const int bufferSize = buffer->BufferSize();
   const int numChannels = buffer->NumActiveChannels();

   for (int i = 0; i < bufferSize; ++i)
   {
      ComputeSliders(i); //per sample: a modulated threshold moves the output level, which would step if updated per buffer

      const float h = ofClamp(mHardness, 0, 1) * (2048.0f / 2049.0f); //as the original: never quite 1, so k stays above 0
      const float invK = 1.0f / (1.0f - h);
      const float ceiling = (1.0f + h) * .5f;
      const float threshold = powf(10.0f, mThresholdDb / 20.0f);
      const float scale = threshold / ceiling; //input level that reaches the ceiling
      const float invScale = 1.0f / scale;
      const float outGain = mMakeup ? 1.0f / ceiling : scale; //makeup puts the ceiling at full scale

      for (int ch = 0; ch < numChannels; ++ch)
      {
         float& sample = buffer->GetChannel(ch)[i];
         if (std::isnan(sample))
         {
            sample = 0;
            continue;
         }

         float s = fabsf(sample) * invScale;
         float y;
         if (s >= 1)
         {
            y = ceiling;
         }
         else if (s > h)
         {
            float d = s - h;
            float r = d * invK;
            y = h + d / (1 + r * r);
         }
         else
         {
            y = s;
         }

         sample = (sample < 0 ? -y : y) * outGain;
      }
   }
}

void SoftSaturationEffect::DrawModule()
{
   if (!mEnabled)
      return;

   mThresholdSlider->Draw();
   mHardnessSlider->Draw();
   mMakeupCheckbox->Draw();
}

float SoftSaturationEffect::GetEffectAmount()
{
   if (!mEnabled)
      return 0;
   return ofClamp(-mThresholdDb / 24.0f, 0, 1);
}

void SoftSaturationEffect::CheckboxUpdated(Checkbox* checkbox, double time)
{
}

void SoftSaturationEffect::FloatSliderUpdated(FloatSlider* slider, float oldVal, double time)
{
}
