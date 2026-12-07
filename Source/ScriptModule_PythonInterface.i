/**
    bespoke synth, a software modular synthesizer
    Copyright (C) 2021 Ryan Challinor (contact: awwbees@gmail.com)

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
/*
  ==============================================================================

    ScriptModule_PythonInterface.i
    Created: 21 May 2020 11:14:51pm
    Author:  Ryan Challinor

  ==============================================================================
*/

#include "ScriptModule.h"
#include "ModularSynth.h"
#include "IDrawableModule.h"
#include "NoteStepSequencer.h"
#include "StepSequencer.h"
#include "NoteCanvas.h"
#include "SamplePlayer.h"
#include "GridModule.h"
#include "MidiController.h"
#include "LinnstrumentControl.h"
#include "OscController.h"
#include "OSCOutput.h"
#include "EnvelopeModulator.h"
#include "DrumPlayer.h"
#include "VSTPlugin.h"
#include "Snapshots.h"
#include "BassLineSequencer.h"
#include "ControlInterface.h"
#include "Beats.h"
#include "AbletonDeviceShared.h"
#include "Amplifier.h"
#include "SessionOrganizer.h"
#include "TrackOrganizer.h"
#include "EffectChain.h"
#include "ModuleFactory.h"
#include "PatchCable.h"
#include "PatchCableSource.h"
#include "IAudioSource.h"
#include "Canvas.h"
#include "CanvasElement.h"
#include "Slider.h"
#include "Checkbox.h"
#include "DropdownList.h"
#include "RadioButton.h"
#include "TextEntry.h"
#include "ClickButton.h"
#include "UIGrid.h"

#include "leathers/push"
#include "leathers/unused-value"
#include "leathers/range-loop-analysis"
   #include "pybind11/embed.h"
   #include "pybind11/stl.h"
#include "leathers/pop"

namespace py = pybind11;
using namespace pybind11::literals;

namespace
{
   const char* ModuleCategoryName(ModuleCategory category)
   {
      switch (category)
      {
         case kModuleCategory_Note: return "note";
         case kModuleCategory_Synth: return "synth";
         case kModuleCategory_Audio: return "audio";
         case kModuleCategory_Instrument: return "instrument";
         case kModuleCategory_Processor: return "processor";
         case kModuleCategory_Modulator: return "modulator";
         case kModuleCategory_Pulse: return "pulse";
         case kModuleCategory_Other: return "other";
         case kModuleCategory_Unknown: break;
      }
      return "unknown";
   }

   const char* ConnectionTypeName(ConnectionType type)
   {
      switch (type)
      {
         case kConnectionType_Note: return "note";
         case kConnectionType_Audio: return "audio";
         case kConnectionType_UIControl: return "uicontrol";
         case kConnectionType_Grid: return "grid";
         case kConnectionType_Special: return "special";
         case kConnectionType_Pulse: return "pulse";
         case kConnectionType_Modulator: return "modulator";
         case kConnectionType_ValueSetter: return "valuesetter";
      }
      return "unknown";
   }

   const char* ControlTypeName(IUIControl* control)
   {
      if (dynamic_cast<FloatSlider*>(control) != nullptr)
         return "float";
      if (dynamic_cast<IntSlider*>(control) != nullptr)
         return "int";
      if (dynamic_cast<Checkbox*>(control) != nullptr)
         return "checkbox";
      if (dynamic_cast<DropdownList*>(control) != nullptr)
         return "dropdown";
      if (dynamic_cast<RadioButton*>(control) != nullptr)
         return "radio";
      if (dynamic_cast<TextEntry*>(control) != nullptr)
         return "text";
      if (dynamic_cast<ClickButton*>(control) != nullptr)
         return "button";
      return "other";
   }

   //resolves a path the same way other script calls do: relative to the calling script's container
   IUIControl* FindControlFromScript(const std::string& path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      IUIControl* control = TheSynth->FindUIControl(path);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      if (control == nullptr)
         throw py::key_error("no control at path '" + path + "'");
      return control;
   }

   IClickable* FindCableTarget(const std::string& path)
   {
      IClickable* target = TheSynth->FindModule(path);
      if (target == nullptr)
         target = TheSynth->FindUIControl(path);
      if (target == nullptr)
         throw py::key_error("no module or control at path '" + path + "'");
      return target;
   }

   std::string MidiTypeName(MidiMessageType type)
   {
      switch (type)
      {
         case kMidiMessage_Control: return "cc";
         case kMidiMessage_Note: return "note";
         case kMidiMessage_Program: return "program";
         case kMidiMessage_PitchBend: return "pitchbend";
      }
      return "unknown";
   }

   std::string MidiControlTypeName(ControlType type)
   {
      switch (type)
      {
         case kControlType_Slider: return "slider";
         case kControlType_SetValue: return "setvalue";
         case kControlType_Toggle: return "toggle";
         case kControlType_Direct: return "direct";
         case kControlType_SetValueOnRelease: return "setvalueonrelease";
         case kControlType_Default: return "default";
      }
      return "unknown";
   }

   PatchCableSource* GetCableSource(IDrawableModule& module, int index)
   {
      auto sources = module.GetPatchCableSources();
      if (index < 0 || index >= (int)sources.size() || sources[index] == nullptr)
         throw py::index_error(module.Path() + " has no cable source " + std::to_string(index));
      return sources[index];
   }

   //label/value pairs for dropdowns and radio buttons; empty for other controls
   std::vector<std::pair<std::string, int>> GetControlOptions(IUIControl* control)
   {
      std::vector<std::pair<std::string, int>> options;
      if (auto* dropdown = dynamic_cast<DropdownList*>(control))
      {
         for (int i = 0; i < dropdown->GetNumValues(); ++i)
            options.emplace_back(dropdown->GetElement(i).mLabel, dropdown->GetElement(i).mValue);
      }
      else if (auto* radio = dynamic_cast<RadioButton*>(control))
      {
         for (int i = 0; i < radio->GetNumValues(); ++i)
            options.emplace_back(radio->GetElement(i).mLabel, radio->GetElement(i).mValue);
      }
      return options;
   }

   UIGrid* GetGrid(IDrawableModule& module, const std::string& name)
   {
      std::string known;
      for (auto* grid : module.GetUIGrids())
      {
         if (grid != nullptr && grid->Name() == name)
            return grid;
         if (grid != nullptr)
            known += (known.empty() ? "" : ", ") + std::string(grid->Name());
      }
      throw py::key_error(module.Path() + " has no grid '" + name + "' (grids: " + known + ")");
   }

   py::dict PluginDescriptionDict(const juce::PluginDescription& desc)
   {
      return py::dict("name"_a = desc.name.toStdString(),
                      "format"_a = desc.pluginFormatName.toStdString(),
                      "manufacturer"_a = desc.manufacturerName.toStdString(),
                      "category"_a = desc.category.toStdString(),
                      "version"_a = desc.version.toStdString(),
                      "instrument"_a = desc.isInstrument,
                      "id"_a = desc.createIdentifierString().toStdString());
   }

   VSTPlugin* GetPlugin(IDrawableModule& module)
   {
      auto* plugin = dynamic_cast<VSTPlugin*>(&module);
      if (plugin == nullptr)
         throw py::type_error(module.Path() + " is not a plugin module");
      return plugin;
   }

   juce::AudioProcessorParameter* GetPluginParameter(IDrawableModule& module, int index)
   {
      auto* processor = GetPlugin(module)->GetAudioProcessor();
      if (processor == nullptr)
         throw py::value_error(module.Path() + " has no plugin loaded yet");
      const auto& parameters = processor->getParameters();
      if (index < 0 || index >= parameters.size())
         throw py::index_error(module.Path() + " has no parameter " + std::to_string(index) + " (it has " + std::to_string(parameters.size()) + ")");
      return parameters[index];
   }
}

PYBIND11_EMBEDDED_MODULE(bespoke, m) {
   // `m` is a `py::module` which is used to bind functions and classes
   m.def("get_measure_time", []()
   {
      return ScriptModule::GetScriptMeasureTime();
   });
   m.def("get_measure", []()
   {
      return (int)ScriptModule::GetScriptMeasureTime();
   });
   m.def("reset_transport", []()
   {
      TheTransport->Reset();
   });
   m.def("get_step", [](int subdivision)
   {
      float subdivide = subdivision * ScriptModule::GetTimeSigRatio();
      return int(ScriptModule::GetScriptMeasureTime() * subdivide);
   });
   m.def("count_per_measure", [](int subdivision)
   {
      float subdivide = subdivision * ScriptModule::GetTimeSigRatio();
      return int(subdivide);
   });
   m.def("time_until_subdivision", [](int subdivision)
   {
      float subdivide = subdivision * ScriptModule::GetTimeSigRatio();
      float measureTime = ScriptModule::GetScriptMeasureTime();
      return ceil(measureTime * subdivide + .0001f) / subdivide - measureTime;
   });
   ///example: me.schedule_call(bespoke.time_until_subdivision(1), "on_downbeat()")
   m.def("get_time_sig_ratio", []()
   {
      return ScriptModule::GetTimeSigRatio();
   });
   m.def("get_root", []()
   {
      return TheScale->ScaleRoot();
   });
   m.def("get_scale", []()
   {
      auto scalePitches = TheScale->GetScalePitches().GetPitches();
      if (scalePitches.size() == 0)
      {
         for (int i=0; i<TheScale->GetPitchesPerOctave(); ++i)
            scalePitches.push_back(i);
      }
      return scalePitches;
   });
   m.def("get_scale_range", [](int octave, int count)
   {
      int root = TheScale->ScaleRoot();
      auto scalePitches = TheScale->GetScalePitches().GetPitches();
      if (scalePitches.size() == 0)
      {
         for (int i=0; i<TheScale->GetPitchesPerOctave(); ++i)
            scalePitches.push_back(i);
      }
      size_t numPitches = scalePitches.size();
      std::vector<int> ret(count);
      for (int i=0; i<count; ++i)
         ret[i] = scalePitches[i % numPitches] + TheScale->GetPitchesPerOctave() * (octave + i / numPitches) + root;
      return ret;
   });
   m.def("tone_to_pitch", [](int index)
   {
      return TheScale->GetPitchFromTone(index);
   });
   m.def("name_to_pitch", [](std::string noteName)
   {
      return PitchFromNoteName(noteName);
   });
   m.def("pitch_to_name", [](int pitch)
   {
      return NoteName(pitch);
   });
   m.def("pitch_to_freq", [](float pitch)
   {
      return TheScale->PitchToFreq(pitch);
   });
   m.def("get_tempo", []()
   {
      return TheTransport->GetTempo();
   });
   m.def("set_background_text", [](std::string str, float size, float xPos, float yPos, float red, float green, float blue)
   {
      ScriptModule::sBackgroundTextString = str;
      ScriptModule::sBackgroundTextSize = size;
      ScriptModule::sBackgroundTextPos.set(xPos, yPos);
      ScriptModule::sBackgroundTextColor.set(red * 255, green * 255, blue * 255);
   }, "str"_a, "size"_a=50, "xPos"_a = 150, "yPos"_a = 250, "red"_a = 1, "green"_a = 1, "blue"_a = 1);
   ///example: bespoke.set_background_text('"' + '"\n"'.join(bespoke.get_controls("transport")) + '"', 14, 0, 50, 1, 1, 1)
   m.def("random", [](int seed, int index)
   {
      return DeterministicRandom(seed, index);
   });
   m.def("get_modules", []()
   {
      std::vector<IDrawableModule*> modules;
      TheSynth->GetAllModules(modules);
      std::vector<std::string> paths;
      for (auto* module : modules)
      {
         if (module)
            paths.push_back(module->Path());
      }
      return paths;
   });
   m.def("get_controls", [](std::string path, bool include_hidden)
   {
      const auto module = TheSynth->FindModule(std::move(path));
      std::vector<std::string> paths;
      if (module == nullptr)
         return paths;
      for (auto* control : module->GetUIControls())
      {
         if (control && (include_hidden || control->IsShowing()))
            paths.push_back(control->Path());
      }
      return paths;
   }, "path"_a, "include_hidden"_a = false);
   ///example: bespoke.get_controls("oscillator", include_hidden=True)
   m.def("get_plugins", []()
   {
      std::vector<juce::PluginDescription> plugins;
      VSTLookup::GetAvailableVSTs(plugins);
      py::list result;
      for (const auto& desc : plugins)
         result.append(PluginDescriptionDict(desc));
      return result;
   });
   ///the plugins Bespoke has scanned, as module.spawn() accepts them: [{name, format, manufacturer, category, version, instrument, id}]
   ///example: [p["name"] for p in bespoke.get_plugins() if not p["instrument"]]
   m.def("get_module_types", []()
   {
      std::vector<py::dict> types;
      ModuleFactory* factory = TheSynth->GetModuleFactory();
      for (int category = kModuleCategory_Note; category < kModuleCategory_Unknown; ++category)
      {
         for (const auto& spawnable : factory->GetSpawnableModules((ModuleCategory)category))
         {
            bool isEffect = spawnable.mSpawnMethod == ModuleFactory::SpawnMethod::EffectChain;
            types.push_back(py::dict("name"_a = spawnable.mLabel,
                                     "category"_a = ModuleCategoryName((ModuleCategory)category),
                                     "effect"_a = isEffect,
                                     "experimental"_a = !isEffect && factory->IsExperimental(spawnable.mLabel)));
         }
      }
      return types;
   });
   ///returns every module type that module.spawn() can create. "effect" types are spawned inside an effectchain.
   ///example: [t["name"] for t in bespoke.get_module_types() if t["category"] == "modulator"]
   m.def("get_control_info", [](std::string path)
   {
      IUIControl* control = FindControlFromScript(path);
      float min = 0, max = 1;
      control->GetRange(min, max);
      py::dict info("path"_a = control->Path(),
                    "type"_a = ControlTypeName(control),
                    "value"_a = control->GetValue(),
                    "min"_a = min,
                    "max"_a = max,
                    "display"_a = control->GetDisplayValue(control->GetValue()),
                    "showing"_a = control->IsShowing());
      auto options = GetControlOptions(control);
      if (!options.empty())
      {
         py::list optionList;
         for (const auto& option : options)
            optionList.append(py::dict("label"_a = option.first, "value"_a = option.second));
         info["options"] = optionList;
      }
      if (auto* textEntry = dynamic_cast<TextEntry*>(control))
         info["text"] = std::string(textEntry->GetText());
      if (dynamic_cast<FloatSlider*>(control) != nullptr || dynamic_cast<IntSlider*>(control) != nullptr)
         info["default"] = control->GetDefaultValue();
      return info;
   });
   ///example: info = bespoke.get_control_info("oscillator~osc")  # type, value, min, max, display, options; default for sliders
   m.def("set_control", [](std::string path, float value)
   {
      IUIControl* control = FindControlFromScript(path);
      control->SetValue(value, ScriptModule::sMostRecentRunTime);
      return control->GetValue();
   });
   ///sets the value immediately (me.set() applies it on the next update) and returns the resulting value
   ///example: bespoke.set_control("filter~biquad~F", 800)
   m.def("set_control_label", [](std::string path, std::string label)
   {
      IUIControl* control = FindControlFromScript(path);
      auto options = GetControlOptions(control);
      for (const auto& option : options)
      {
         if (option.first == label)
         {
            control->SetValue(option.second, ScriptModule::sMostRecentRunTime);
            return control->GetValue();
         }
      }
      std::string known;
      for (const auto& option : options)
         known += (known.empty() ? "" : ", ") + option.first;
      throw py::value_error("'" + label + "' is not an option of " + path + " (options: " + known + ")");
   });
   ///selects a dropdown or radio button entry by its label
   ///example: bespoke.set_control_label("oscillator~osc", "saw")
   m.def("save_patch", [](std::string path)
   {
      if (path.empty())
      {
         path = TheSynth->GetLastSavePath();
         if (path.empty() || TheSynth->IsCurrentSaveStateATemplate())
            throw py::value_error("this patch has not been saved yet; give a file name");
      }
      else
      {
         if (!juce::File::isAbsolutePath(path))
            path = ofToDataPath("savestate/" + path);
         if (!juce::String(path).endsWithIgnoreCase(".bsk"))
            path += ".bsk";
      }
      TheSynth->SaveState(path, false);
      return path;
   }, "path"_a = "");
   ///saves the patch on the next update and returns the file path. with no path, saves over the current file; a bare name goes in the savestate folder
   ///example: bespoke.save_patch("my patch")
   m.def("location_recall", [](char location)
   {
      TheSynth->GetLocationZoomer()->MoveToLocation(location);
   });
   ///move to saved location (0-255). "1" - "9" match the minimap and function key shortcuts: SHIFT+"1" - "9"
   ///example: bespoke.location_recall("1")
   ///example: bespoke.location_recall(49)
   m.def("location_store", [](char location)
   {
      TheSynth->GetLocationZoomer()->WriteCurrentLocation(location);
   });
}

PYBIND11_EMBEDDED_MODULE(scriptmodule, m)
{
   m.def("get_me", [](int scriptModuleIndex)
   {
      return ScriptModule::sScriptModules[scriptModuleIndex];
   }, py::return_value_policy::reference);
   py::class_<ScriptModule, IDrawableModule>(m, "scriptmodule")
      .def("play_note", [](ScriptModule& module, float pitch, float velocity, float length, float pan, int output_index)
      {
         module.PlayNoteFromScript(pitch, velocity, pan, output_index);
         module.PlayNoteFromScriptAfterDelay(pitch, 0, length, 0, output_index);
      }, "pitch"_a, "velocity"_a, "length"_a=1.0/16.0, "pan"_a = 0, "output_index"_a = 0)
      ///example: me.play_note(60, 127, 1.0/8)
      .def("schedule_note", [](ScriptModule& module, float delay, float pitch, float velocity, float length, float pan, int output_index)
      {
         module.PlayNoteFromScriptAfterDelay(pitch, velocity, delay, pan, output_index);
         module.PlayNoteFromScriptAfterDelay(pitch, 0, delay + length, 0, output_index);
      }, "delay"_a, "pitch"_a, "velocity"_a, "length"_a=1.0/16.0, "pan"_a = 0, "output_index"_a = 0)
      ///example: me.schedule_note(1.0/4, 60, 127, 1.0/8)
      .def("schedule_note_msg", [](ScriptModule& module, float delay, float pitch, float velocity, float pan, int output_index)
      {
         module.PlayNoteFromScriptAfterDelay(pitch, velocity, delay, pan, output_index);
      }, "delay"_a, "pitch"_a, "velocity"_a, "pan"_a = 0, "output_index"_a = 0)
      .def("schedule_call", [](ScriptModule& module, float delay, std::string method)
      {
         module.ScheduleMethod(method, delay);
      })
      ///example: me.schedule_call(1.0/4, "dotask()")
      .def("note_msg", [](ScriptModule& module, float pitch, float velocity, float pan, int output_index)
      {
         module.PlayNoteFromScript(pitch, velocity, pan, output_index);
      }, "pitch"_a, "velocity"_a, "pan"_a = 0, "output_index"_a = 0)
      .def("get", [](ScriptModule& module, std::string path)
      {
         IUIControl* control = module.GetUIControl(path);
         if (control != nullptr)
            return control->GetValue();
         return 0.0f;
      })
      ///example: pulsewidth = me.get("oscillator~pulsewidth")
      .def("set", [](ScriptModule& module, std::string path, float value)
      {
         IUIControl* control = module.GetUIControl(path);
         if (control != nullptr)
            module.ScheduleUIControlValue(control, value, 0);
      })
      ///example: me.set("oscillator~pw", .2)
      .def("get_text", [](ScriptModule& module, std::string path) -> std::string
      {
         auto control = dynamic_cast<TextEntry*>(module.GetUIControl(path));
         if (control != nullptr)
            return control->GetText();
         return "";
      })
      ///example: comment = me.get_text("comment~comment")
      .def("set_text", [](ScriptModule& module, std::string path, std::string text)
      {
         auto control = dynamic_cast<TextEntry*>(module.GetUIControl(path));
         if (control != nullptr)
            control->SetText(text);
      })
      ///example: me.set_text("comment~comment", "hello!")
      .def("schedule_set", [](ScriptModule& module, float delay, std::string path, float value)
      {
         IUIControl* control = module.GetUIControl(path);
         if (control != nullptr)
            module.ScheduleUIControlValue(control, value, delay);
      })
      .def("get_path_prefix", [](ScriptModule& module)
      {
         std::string path = module.Path();
         if (ofIsStringInString(path, "~"))
         {
            return path.substr(0, path.rfind('~') + 1);
         }
         else 
         {
            return std::string("");
         }
      })
      ///returns prefix if script is run in prefab (example: prefab~), or return empty string if run on main screen
      ///example: active = me.get(me.get_path_prefix() + 'notesequencer~enabled')
      .def("adjust", [](ScriptModule& module, std::string path, float amount)
      {
         IUIControl* control = module.GetUIControl(path);
         if (control != nullptr)
         {
            float min, max;
            control->GetRange(min, max);
            float value = ofClamp(control->GetValue() + amount, min, max);
            module.ScheduleUIControlValue(control, value, 0);
         }
      })
      .def("highlight_line", [](ScriptModule& module, int lineNum, int scriptModuleIndex)
      {
         module.HighlightLine(lineNum, scriptModuleIndex);
      })
      .def("output", [](ScriptModule& module, py::object obj)
      {
         module.PrintText(py::str(obj));
      })
      ///example: me.output("hello world!")
      .def("me", [](ScriptModule& module)
      {
         return &module;
      })
      .def("stop", [](ScriptModule& module)
      {
         return module.Stop();
      })
      .def("get_caller", [](ScriptModule& module)
      ///example: me.get_caller().play_note(60,127)
      {
         return ScriptModule::sPriorExecutedModule;
      })
      .def("set_num_note_outputs", [](ScriptModule& module, int num)
      {
         module.SetNumNoteOutputs(num);
      })
      .def("connect_osc_input", [](ScriptModule& module, int port)
      {
         module.ConnectOscInput(port);
      })
      .def("send_cc", [](ScriptModule& module, int control, int value, int output_index)
      {
         module.SendCCFromScript(control, value, output_index);
      }, "control"_a, "value"_a, "output_index"_a = 0);
}

PYBIND11_EMBEDDED_MODULE(notesequencer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<NoteStepSequencer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<NoteStepSequencer, IDrawableModule>(m, "notesequencer")
      .def("set_step", [](NoteStepSequencer& seq, int step, int row, int velocity, float length)
      {
         seq.SetStep(step, row, velocity, length);
      }, "step"_a, "row"_a, "velocity"_a = 127, "length"_a = 1.0)
      .def("set_pitch", [](NoteStepSequencer& seq, int step, int pitch, int velocity, float length)
      {
         seq.SetPitch(step, pitch, velocity, length);
      }, "step"_a, "pitch"_a, "velocity"_a = 127, "length"_a = 1.0)
      .def("get_row", [](NoteStepSequencer& seq, int step)
      {
         return seq.GetRow(step);
      })
      .def("get_pitch", [](NoteStepSequencer& seq, int step)
      {
         return seq.GetPitch(step);
      })
      .def("get_velocity", [](NoteStepSequencer& seq, int step)
      {
         return seq.GetVelocity(step);
      })
      .def("get_length", [](NoteStepSequencer& seq, int step)
      {
         return seq.GetLength(step);
      })
      .def("get_step", [](NoteStepSequencer& seq, int step)
      {
          return py::make_tuple(
              seq.GetRow(step),
              seq.GetPitch(step),
              seq.GetVelocity(step),
              seq.GetLength(step)
          );
      });
      ///example: row, pitch, velocity, length = n.get_step(3)
}

PYBIND11_EMBEDDED_MODULE(drumsequencer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<StepSequencer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<StepSequencer, IDrawableModule>(m, "drumsequencer")
      .def("set", [](StepSequencer& seq, int step, int pitch, int velocity)
      {
         seq.SetStep(step, pitch, velocity);
      })
      .def("get", [](StepSequencer& seq, int step, int pitch)
      {
         return seq.GetStep(step, pitch);
      });
}

PYBIND11_EMBEDDED_MODULE(basslinesequencer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<BassLineSequencer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<BassLineSequencer, IDrawableModule> bassLineSequencerClass(m, "basslinesequencer");
   py::enum_<StepVelocityType>(bassLineSequencerClass, "StepVelocityType")
   .value("Off", StepVelocityType::Off)
   .value("Ghost", StepVelocityType::Ghost)
   .value("Normal", StepVelocityType::Normal)
   .value("Accent", StepVelocityType::Accent)
   .export_values();
   bassLineSequencerClass
   .def("set_step", [](BassLineSequencer& seq, int step, int tone, StepVelocityType velocity, bool tie)
        {
           seq.SetStep(step, tone, velocity, tie);
        });
}

PYBIND11_EMBEDDED_MODULE(grid, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<GridModule*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   ///example: g = grid.get("grid")  #assuming there's a grid called "grid" somewhere in the layout
   py::class_<GridModule, IDrawableModule>(m, "grid")
      .def("set", [](GridModule& grid, int col, int row, float value)
      {
         grid.Set(col, row, value);
      })
      .def("get", [](GridModule& grid, int col, int row)
      {
         return grid.Get(col, row);
      })
      .def("set_grid", [](GridModule& grid, int cols, int rows)
      {
         grid.SetGrid(cols, rows);
      })
      .def("set_label", [](GridModule& grid, int row, std::string label)
      {
         grid.SetLabel(row, label);
      })
      .def("set_color", [](GridModule& grid, int colorIndex, float r, float g, float b)
      {
         grid.SetColor(colorIndex, ofColor(r*255,g*255,b*255));
      })
      .def("highlight_cell", [](GridModule& grid, int col, int row, double delay, double duration, int colorIndex)
      {
         double startTime = ScriptModule::sMostRecentLineExecutedModule->GetScheduledTime(delay);
         double endTime = ScriptModule::sMostRecentLineExecutedModule->GetScheduledTime(delay + duration);
         grid.HighlightCell(col, row, startTime, endTime - startTime, colorIndex);
      }, "col"_a, "row"_a, "delay"_a, "duration"_a, "colorIndex"_a=1)
      .def("set_division", [](GridModule& grid, int division)
      {
         grid.SetDivision(division);
      })
      .def("set_momentary", [](GridModule& grid, bool momentary)
      {
         grid.SetMomentary(momentary);
      })
      .def("set_cell_color", [](GridModule& grid, int col, int row, int colorIndex)
      {
         grid.SetCellColor(col, row, colorIndex);
      })
      .def("get_cell_color", [](GridModule& grid, int col, int row)
      {
         return grid.GetCellColor(col, row);
      })
      .def("add_listener", [](GridModule& grid, ScriptModule* script)
      {
         grid.AddListener(script);
      })
      .def("clear", [](GridModule& grid)
      {
         grid.Clear();
      });
}

PYBIND11_EMBEDDED_MODULE(notecanvas, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<NoteCanvas*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<NoteCanvas, IDrawableModule>(m, "notecanvas")
      .def("add_note", [](NoteCanvas& canvas, double measurePos, int pitch, int velocity, double length)
      {
         canvas.AddNote(measurePos, pitch, velocity, length);
      })
      .def("clear", [](NoteCanvas& canvas)
      {
         canvas.Clear(NextBufferTime(false));
      })
      .def("fit", [](NoteCanvas& canvas)
      {
         canvas.FitNotes();
      });
}

PYBIND11_EMBEDDED_MODULE(sampleplayer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<SamplePlayer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<SamplePlayer, IDrawableModule>(m, "sampleplayer", py::multiple_inheritance())
      .def("set_cue_point", [](SamplePlayer& player, int pitch, float startSeconds, float lengthSeconds, float speed)
      {
         player.SetCuePoint(pitch, startSeconds, lengthSeconds, speed);
      })
      .def("fill", [](SamplePlayer& player, std::vector<float> data)
      {
         player.FillData(data);
      })
      .def("play_cue", [](SamplePlayer& player, int cue, float speedMult, float startOffsetSeconds)
      {
         ScriptModule* scriptModule = ScriptModule::sMostRecentLineExecutedModule;
         double time = scriptModule->GetScheduledTime(0);
         ModulationParameters modulation;
         modulation.pitchBend = scriptModule->GetPitchBend(cue);
         modulation.pitchBend->SetValue(log2(speedMult));
         modulation.modWheel = scriptModule->GetModWheel(cue);
         modulation.modWheel->SetValue(startOffsetSeconds);
         player.PlayNote(NoteMessage(time, cue, 127, -1, modulation));
      }, "cue"_a, "speedMult"_a = 1, "startOffsetSeconds"_a = 0)
      .def("get_length_seconds", [](SamplePlayer& player)
      {
         return player.GetLengthInSeconds();
      });
}

PYBIND11_EMBEDDED_MODULE(midicontroller, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<MidiController*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<MidiController, IDrawableModule> midiControllerClass(m, "midicontroller", py::multiple_inheritance());
   py::enum_<MidiMessageType>(midiControllerClass, "MidiMessageType")
      .value("Note", MidiMessageType::kMidiMessage_Note)
      .value("Control", MidiMessageType::kMidiMessage_Control)
      .value("Program", MidiMessageType::kMidiMessage_Program)
      .value("PitchBend", MidiMessageType::kMidiMessage_PitchBend)
      .export_values();
   py::enum_<ControlType>(midiControllerClass, "ControlType")
      .value("Slider", ControlType::kControlType_Slider)
      .value("SetValue", ControlType::kControlType_SetValue)
      .value("Toggle", ControlType::kControlType_Toggle)
      .value("Direct", ControlType::kControlType_Direct)
      .value("SetValueOnRelease", ControlType::kControlType_SetValueOnRelease)
      .value("Default", ControlType::kControlType_Default)
      .export_values();
   midiControllerClass
      .def("set_connection", [](MidiController& midicontroller, MidiMessageType messageType, int control, std::string controlPath, ControlType controlType, int value, int channel, int page, int midi_off, int midi_on, bool scale, bool blink, float increment, bool twoway, int feedbackControl, bool isPageless)
      {
         ScriptModule::sMostRecentLineExecutedModule->SetContext();
         IUIControl* uicontrol = TheSynth->FindUIControl(controlPath.c_str());
         if (uicontrol != nullptr)
         {
            auto* connection = midicontroller.AddControlConnection(messageType, control, channel, uicontrol, page);
            if (controlType != kControlType_Default)
               connection->mType = controlType;
            connection->mValue = value;
            connection->mMidiOffValue = midi_off;
            connection->mMidiOnValue = midi_on;
            connection->mScaleOutput = scale;
            connection->mBlink = blink;
            connection->mIncrementAmount = increment;
            connection->mTwoWay = twoway;
            connection->mFeedbackControl = feedbackControl;
            connection->mPageless = isPageless;
         }
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      }, "messageType"_a, "control"_a, "controlPath"_a, "controlType"_a = kControlType_Default, "value"_a = 0, "channel"_a = -1, "page"_a=0, "midi_off"_a=0, "midi_on"_a = 127, "scale"_a = false, "blink"_a = false, "increment"_a = 0, "twoway"_a = true, "feedbackControl"_a = -1, "isPageless"_a = false)
      ///example: m.set_connection(m.Control, 32, "oscillator~pw"), or m.set_connection(m.Note, 10, "oscillator~osc", m.SetValue, 2)
      .def("send_note", [](MidiController& midicontroller, int pitch, int velocity, bool forceNoteOn, int channel, int page)
      {
         midicontroller.SendNote(page, pitch, velocity, forceNoteOn, channel);
      }, "pitch"_a, "velocity"_a, "forceNoteOn"_a = false, "channel"_a = -1, "page"_a = 0)
      .def("send_cc", [](MidiController& midicontroller, int ctl, int value, int channel, int page)
      {
         midicontroller.SendCC(page, ctl, value, channel);
      }, "ctl"_a, "value"_a, "channel"_a = -1, "page"_a = 0)
      .def("send_program_change", [](MidiController& midicontroller, int program, int channel, int page)
      {
         midicontroller.SendProgramChange(page, program, channel);
      }, "program"_a, "channel"_a = -1, "page"_a = 0)
      .def("send_pitchbend", [](MidiController& midicontroller, int bend, int channel, int page)
      {
         midicontroller.SendPitchBend(page, bend, channel);
      }, "bend"_a, "channel"_a = -1, "page"_a = 0)
      .def("send_data", [](MidiController& midicontroller, int a, int b, int c, int page)
      {
         midicontroller.SendData(page, a, b, c);
      }, "a"_a, "b"_a, "c"_a, "page"_a = 0)
      .def("send_sysex", [](MidiController& midicontroller, std::string data, int page)
      {
         midicontroller.SendSysEx(page, data);
      }, "data"_a, "page"_a = 0)
      ///description: Sends a system exclusive message. The given data will be wrapped with header and tail bytes of 0xf0 and 0xf7. The example enables Programmer-Mode on a Launchpad X. 
      ///example: m.send_sysex(bytes([0, 32, 41, 2, 12, 14, 1]) 
      .def("add_script_listener", [](MidiController& midicontroller, ScriptModule* script)
      {
         midicontroller.AddScriptListener(script);
      })
      .def("resync_controller_state", [](MidiController& midicontroller)
      {
         midicontroller.ResyncControllerState();
      })
      .def("get_connections", [](MidiController& midicontroller)
      {
         std::vector<py::dict> ret;
         for (auto* connection : midicontroller.GetConnections())
         {
            IUIControl* uicontrol = connection->GetUIControl();
            ret.push_back(py::dict("type"_a = MidiTypeName(connection->mMessageType), "control"_a = connection->mControl,
                                   "channel"_a = connection->mChannel, "page"_a = connection->mPage, "pageless"_a = connection->mPageless,
                                   "path"_a = uicontrol ? uicontrol->Path() : std::string(), "special"_a = connection->mSpecialBinding != kSpecialBinding_None,
                                   "control_type"_a = MidiControlTypeName(connection->mType), "value"_a = connection->mValue,
                                   "midi_off"_a = connection->mMidiOffValue, "midi_on"_a = connection->mMidiOnValue, "scale"_a = connection->mScaleOutput,
                                   "increment"_a = connection->mIncrementAmount, "twoway"_a = connection->mTwoWay, "feedback"_a = connection->mFeedbackControl));
         }
         return ret;
      })
      ///returns every mapping: its message (type "cc", "note", "program" or "pitchbend", control number, channel, -1 for any), page and the control path it drives
      .def("remove_connection", [](MidiController& midicontroller, MidiMessageType messageType, int control, int channel, int page)
      {
         size_t before = midicontroller.GetConnections().size();
         midicontroller.RemoveConnection(control, messageType, channel, page);
         return midicontroller.GetConnections().size() < before;
      }, "messageType"_a, "control"_a, "channel"_a = -1, "page"_a = 0)
      ///removes the mapping for that message; returns whether there was one
      .def("get_recent_input", [](MidiController& midicontroller, float seconds)
      {
         struct Input
         {
            MidiMessageType type;
            int control;
            float value;
            double ago;
         };
         std::vector<Input> inputs;
         const MidiMessageType types[] = { kMidiMessage_Control, kMidiMessage_Note, kMidiMessage_Program, kMidiMessage_PitchBend };
         for (MidiMessageType type : types)
         {
            int count = (type == kMidiMessage_PitchBend) ? 1 : 128;
            for (int i = 0; i < count; ++i)
            {
               int control = (type == kMidiMessage_PitchBend) ? MIDI_PITCH_BEND_CONTROL_NUM : i;
               const ControlLayoutElement& element = midicontroller.GetLayoutControl(control, type);
               if (element.mLastActivityTime < 0) //never received; starts at -9999
                  continue;
               double ago = (gTime - element.mLastActivityTime) / 1000.0;
               if (ago <= seconds)
                  inputs.push_back({ type, control, element.mLastValue, ago });
            }
         }
         std::sort(inputs.begin(), inputs.end(), [](const Input& a, const Input& b) { return a.ago < b.ago; });
         std::vector<py::dict> ret;
         for (const Input& input : inputs)
            ret.push_back(py::dict("type"_a = MidiTypeName(input.type), "control"_a = input.control, "value"_a = input.value, "seconds_ago"_a = input.ago));
         return ret;
      }, "seconds"_a = 5.0f)
      ///returns each message received in the last `seconds`, newest first: type, control number, its last value (0-1) and seconds_ago
      .def("get_devices", [](MidiController& midicontroller)
      {
         return MidiController::GetAvailableInputDevices();
      })
      ///returns the names of the MIDI input devices a midicontroller can listen to
      .def("get_device", [](MidiController& midicontroller)
      {
         return midicontroller.GetDeviceIn();
      })
      ///returns the name of the device this midicontroller listens to, or "" for none
      .def("set_device", [](MidiController& midicontroller, std::string device)
      {
         if (!midicontroller.SetDevice(device))
         {
            std::string names;
            for (const auto& name : MidiController::GetAvailableInputDevices())
               names += (names.empty() ? "" : ", ") + name;
            throw py::value_error("no MIDI input named '" + device + "'; devices: " + names);
         }
      }, "device"_a);
      ///connects this midicontroller to a MIDI input device, as picking it from the "controller" dropdown does
}

PYBIND11_EMBEDDED_MODULE(linnstrument, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<LinnstrumentControl*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<LinnstrumentControl, IDrawableModule> linnClass(m, "linnstrumentcontrol");

   linnClass.def("set_color", [](LinnstrumentControl& linnstrument, int x, int y, LinnstrumentControl::LinnstrumentColor color)
      {
         linnstrument.SetGridColor(x, y, color);
      });
   py::enum_<LinnstrumentControl::LinnstrumentColor>(linnClass, "LinnstrumentColor")
      .value("Off", LinnstrumentControl::LinnstrumentColor::kLinnColor_Off)
      .value("Red", LinnstrumentControl::LinnstrumentColor::kLinnColor_Red)
      .value("Yellow", LinnstrumentControl::LinnstrumentColor::kLinnColor_Yellow)
      .value("Green", LinnstrumentControl::LinnstrumentColor::kLinnColor_Green)
      .value("Cyan", LinnstrumentControl::LinnstrumentColor::kLinnColor_Cyan)
      .value("Blue", LinnstrumentControl::LinnstrumentColor::kLinnColor_Blue)
      .value("Magenta", LinnstrumentControl::LinnstrumentColor::kLinnColor_Magenta)
      .value("Black", LinnstrumentControl::LinnstrumentColor::kLinnColor_Black)
      .value("White", LinnstrumentControl::LinnstrumentColor::kLinnColor_White)
      .value("Orange", LinnstrumentControl::LinnstrumentColor::kLinnColor_Orange)
      .value("Lime", LinnstrumentControl::LinnstrumentColor::kLinnColor_Lime)
      .value("Pink", LinnstrumentControl::LinnstrumentColor::kLinnColor_Pink)
      .export_values();
}

PYBIND11_EMBEDDED_MODULE(osccontroller, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      MidiController* midicontroller = dynamic_cast<MidiController*>(TheSynth->FindModule(path));
      if (midicontroller)
      {
         auto* ret = dynamic_cast<OscController*>(midicontroller->GetNonstandardController());
         if (ret != nullptr)
            ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(midicontroller);
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
         return ret;
      }
      else
      {
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
         return (OscController*)nullptr;
      }
   }, py::return_value_policy::reference);
   py::class_<OscController>(m, "osccontroller")
      .def("add_control", [](OscController& osccontroller, std::string address, bool isFloat)
      {
         osccontroller.AddControl(address, isFloat);
      });
}

PYBIND11_EMBEDDED_MODULE(oscoutput, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<OSCOutput*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<OSCOutput, IDrawableModule>(m, "oscoutput")
      .def("send_float", [](OSCOutput& oscoutput, std::string address, float val)
      {
         oscoutput.SendFloat(address, val);
      })
      .def("send_int", [](OSCOutput& oscoutput, std::string address, int val)
      {
         oscoutput.SendInt(address, val);
      })
      .def("send_string", [](OSCOutput& oscoutput, std::string address, std::string val)
      {
         oscoutput.SendString(address, val);
      });
}

namespace
{
   void StartEnvelope(EnvelopeModulator& envelope, double time, const std::vector< std::tuple<float,float> >& stages)
   {
      ::ADSR adsr;
      adsr.SetNumStages((int)stages.size());
      adsr.GetHasSustainStage() = false;
      for (int i=0; i<adsr.GetNumStages() && i<(int)stages.size(); ++i)
      {
         adsr.GetStageData(i).time = std::get<0>(stages[i]);
         adsr.GetStageData(i).target = std::get<1>(stages[i]);
      }
      envelope.Start(time, adsr);
   }
}

PYBIND11_EMBEDDED_MODULE(envelope, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<EnvelopeModulator*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<EnvelopeModulator, IDrawableModule>(m, "envelope")
      .def("start", [](EnvelopeModulator& envelope, std::vector< std::tuple<float,float> > stages)
      {
         double time = ScriptModule::sMostRecentLineExecutedModule->GetScheduledTime(0);
         StartEnvelope(envelope, time, stages);
      })
      .def("schedule", [](EnvelopeModulator& envelope, float delay, std::vector< std::tuple<float,float> > stages)
      {
         double time = ScriptModule::sMostRecentLineExecutedModule->GetScheduledTime(delay);
         StartEnvelope(envelope, time, stages);
      });
}

PYBIND11_EMBEDDED_MODULE(drumplayer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<DrumPlayer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<DrumPlayer, IDrawableModule>(m, "drumplayer", py::multiple_inheritance())
      .def("import_sampleplayer_cue", [](DrumPlayer& drumPlayer, SamplePlayer* samplePlayer, int srcCueIndex, int destHitIndex)
      {
         drumPlayer.ImportSampleCuePoint(samplePlayer, srcCueIndex, destHitIndex);
      });
}

PYBIND11_EMBEDDED_MODULE(vstplugin, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<VSTPlugin*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<VSTPlugin, IDrawableModule> vstpluginClass(m, "vstplugin", py::multiple_inheritance());
      vstpluginClass
         .def("send_cc", [](VSTPlugin& vstplugin, int ctl, int value, int channel)
      {
         vstplugin.SendMidi(juce::MidiMessage::controllerEvent(std::clamp(channel, 1, 16), ctl, value));
      })
         .def("send_program_change", [](VSTPlugin& vstplugin, int program, int channel)
      {
         vstplugin.SendMidi(juce::MidiMessage::programChange(std::clamp(channel, 1, 16), program));
      })
         .def("send_data", [](VSTPlugin& vstplugin, int a, int b, int c)
      {
         vstplugin.SendMidi(juce::MidiMessage(a, b, c));
      });
}

PYBIND11_EMBEDDED_MODULE(snapshots, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<Snapshots*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<Snapshots, IDrawableModule>(m, "snapshots")
      .def("get_size", [](Snapshots& snapshots)
      {
         return snapshots.GetSize();
      })
      .def("get_current_snapshot", [](Snapshots& snapshots)
      {
         return snapshots.GetCurrentSnapshot();
      })
      .def("has_snapshot", [](Snapshots& snapshots, int index)
      {
         return snapshots.HasSnapshot(index);
      })
      .def("set_snapshot", [](Snapshots& snapshots, int index)
      {
         snapshots.SetSnapshot(index, gTime);
      })
      .def("store_snapshot", [](Snapshots& snapshots, int index, std::string label)
      {
         if (index >= 0 && index < snapshots.GetSize())
         {
            if (!label.empty())
               snapshots.SetLabel(index, label);
            snapshots.StoreSnapshot(index, true);
         }
      }, "index"_a, "label"_a = "")
      .def("delete_snapshot", [](Snapshots& snapshots, int index)
      {
         snapshots.DeleteSnapshot(index);
      });
}

PYBIND11_EMBEDDED_MODULE(interface, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<ControlInterface*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<ControlInterface, IDrawableModule>(m, "interface")
      .def("add_float_slider", [](ControlInterface& interface, std::string name, float defaultValue, float min, float max)
      {
         interface.AddFloatSlider(name, defaultValue, min, max);
      })
      .def("add_int_slider", [](ControlInterface& interface, std::string name, int defaultValue, int min, int max)
      {
         interface.AddIntSlider(name, defaultValue, min, max);
      })
      .def("clear_controls", [](ControlInterface& interface)
      {
         interface.ClearAllControls();
      });
}

PYBIND11_EMBEDDED_MODULE(beats, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<Beats*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<Beats, IDrawableModule>(m, "beats", py::multiple_inheritance())
      .def("add_sample", [](Beats& beats, std::string sample)
      {
         std::vector<std::string> files;
         files.push_back(sample);
         beats.FilesDropped(files, 0, 0);
      })
      .def("clear", [](Beats& beats)
      {
         beats.ClearSamples();
      });
}

PYBIND11_EMBEDDED_MODULE(abletongriddevice, m)
{
   m.def("get_current", []()
   {
      return ScriptModule::sCurrentAbletonGridDevice;
   }, py::return_value_policy::reference);
   py::class_<IAbletonGridDevice>(m, "abletongriddevice")
      .def("set_led", [](IAbletonGridDevice& grid, int index, int color, int flashColor = -1)
      {
         grid.SetLed(index, color, flashColor);
      }, "index"_a, "color"_a, "flashColor"_a = -1)
      .def("get_button_state", [](IAbletonGridDevice& grid, int buttonIndex)
      {
         return grid.GetButtonState(buttonIndex);
      })
      .def("display_screen_message", [](IAbletonGridDevice& grid, std::string message, float durationMs = 500)
      {
         grid.DisplayScreenMessage(message, durationMs);
      }, "message"_a, "durationMs"_a = 500);
}

PYBIND11_EMBEDDED_MODULE(sessionorganizer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<SessionOrganizer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<SessionOrganizer>(m, "sessionorganizer")
      .def("get_track", [](SessionOrganizer& sessionOrganizer, int trackIndex)
      {
         return sessionOrganizer.GetTrack(trackIndex);
      }, py::return_value_policy::reference);
}

PYBIND11_EMBEDDED_MODULE(trackorganizer, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = dynamic_cast<TrackOrganizer*>(TheSynth->FindModule(path));
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   py::class_<TrackOrganizer>(m, "trackorganizer")
      .def("get_color", [](TrackOrganizer& trackOrganizer)
      {
         std::vector<float> color;
         ofColor trackColor = trackOrganizer.GetColor();
         color.push_back(trackColor.r / 255.0f);
         color.push_back(trackColor.g / 255.0f);
         color.push_back(trackColor.b / 255.0f);
         return color;
      })
      .def("get_level", [](TrackOrganizer& trackOrganizer)
      {
         if (trackOrganizer.GetGain())
         {
            float level, watermarkLevel;
            trackOrganizer.GetGain()->GetLevel(level, watermarkLevel);
            return level;
         }
         return 0.0f;
      })
      .def("get_enabled_control", [](TrackOrganizer& trackOrganizer)
      {
         if (trackOrganizer.GetEnabledControl())
            return trackOrganizer.GetEnabledControl()->Path();
         return std::string();
      });
}

PYBIND11_EMBEDDED_MODULE(module, m)
{
   m.def("get", [](std::string path)
   {
      ScriptModule::sMostRecentLineExecutedModule->SetContext();
      auto* ret = TheSynth->FindModule(path);
      ScriptModule::sMostRecentLineExecutedModule->OnModuleReferenceBound(ret);
      ScriptModule::sMostRecentLineExecutedModule->ClearContext();
      return ret;
   }, py::return_value_policy::reference);
   m.def("create", [](std::string moduleType, float x, float y)
   {
      ModuleFactory::Spawnable spawnable;
      spawnable.mLabel = moduleType;
      return TheSynth->SpawnModuleOnTheFly(spawnable, x, y);
   }, py::return_value_policy::reference);
   m.def("spawn", [](std::string moduleType, float x, float y, std::string name)
   {
      //like create(), but also accepts effect types (spawned inside an effectchain), as listed by bespoke.get_module_types()
      ModuleFactory* factory = TheSynth->GetModuleFactory();
      for (int category = kModuleCategory_Note; category < kModuleCategory_Unknown; ++category)
      {
         for (const auto& spawnable : factory->GetSpawnableModules((ModuleCategory)category))
         {
            if (spawnable.mLabel == moduleType)
            {
               IDrawableModule* module = TheSynth->SpawnModuleOnTheFly(spawnable, x, y, true, name);
               if (module == nullptr)
                  throw py::value_error("could not spawn '" + moduleType + "'");
               return module;
            }
         }
      }
      std::vector<juce::PluginDescription> plugins;
      VSTLookup::GetAvailableVSTs(plugins);
      for (const auto& desc : plugins)
      {
         if (desc.name.toStdString() == moduleType || desc.createIdentifierString().toStdString() == moduleType)
         {
            ModuleFactory::Spawnable spawnable;
            spawnable.mLabel = desc.name.toStdString();
            spawnable.mSpawnMethod = ModuleFactory::SpawnMethod::Plugin;
            spawnable.mPluginDesc = desc;
            IDrawableModule* module = TheSynth->SpawnModuleOnTheFly(spawnable, x, y, true, name);
            if (module == nullptr)
               throw py::value_error("could not spawn plugin '" + moduleType + "'");
            return module;
         }
      }
      throw py::value_error("unknown module type '" + moduleType + "' (see bespoke.get_module_types() and bespoke.get_plugins())");
   }, "type"_a, "x"_a, "y"_a, "name"_a = "", py::return_value_policy::reference);
   ///also spawns plugins, by name or id from bespoke.get_plugins(). a plugin loads asynchronously: check get_plugin_info()["state"]
   ///example: lowpass = module.spawn("biquad", 100, 300, name="lowpass")
   py::class_<IDrawableModule>(m, "module")
      .def("set_position", [](IDrawableModule& module, float x, float y)
      {
         module.SetPosition(x,y);
      })
      .def("get_position_x", [](IDrawableModule& module)
      {
         return module.GetPosition().x;
      })
      .def("get_position_y", [](IDrawableModule& module)
      {
         return module.GetPosition().y;
      })
      .def("get_width", [](IDrawableModule& module)
      {
         float w, h;
         module.GetDimensions(w, h);
         return w;
      })
      .def("get_height", [](IDrawableModule& module)
      {
         float w, h;
         module.GetDimensions(w, h);
         return h;
      })
      .def("set_target", [](IDrawableModule& module, IDrawableModule* target)
      {
         module.SetTarget(target);
      })
      .def("set_target", [](IDrawableModule& module, std::string targetPath)
      {
         IClickable* target = TheSynth->FindModule(targetPath);
         if (target == nullptr)
            target = TheSynth->FindUIControl(targetPath);
         module.SetTarget(target);
      })
      .def("set_target", [](IDrawableModule& module, int cableSourceIndex, std::string targetPath)
      {
         IClickable* target = TheSynth->FindModule(targetPath);
         if (target == nullptr)
            target = TheSynth->FindUIControl(targetPath);
         const auto cableSource = module.GetPatchCableSource(cableSourceIndex);
         if (cableSource)
            cableSource->SetTarget(target);
      })
      .def("get_target", [](IDrawableModule& module)
      {
         auto* cable = module.GetPatchCableSource();
         if (cable && cable->GetTarget())
            return cable->GetTarget()->Path();
         return std::string();
      })
      .def("get_targets", [](IDrawableModule& module)
      {
         std::vector<std::string> ret;
         for (auto* source : module.GetPatchCableSources())
         {
            if (source == nullptr)
               continue;

            for (auto* cable : source->GetPatchCables())
            {
               if (cable != nullptr && cable->GetTarget() != nullptr)
                  ret.push_back(cable->GetTarget()->Path());
            }
         }
         return ret;
      })
      .def("set_name", [](IDrawableModule& module, std::string name)
      {
         module.SetName(name.c_str());
      })
      .def("get_name", [](IDrawableModule& module)
      {
         return module.Name();
      })
      .def("get_path", [](IDrawableModule& module)
      {
         return module.Path();
      })
      ///example: path = me.get_caller().get_path()  # e.g. "prefab~oscillator"
      .def("get_type", [](IDrawableModule& module)
      {
         return module.GetTypeName();
      })
      .def("get_category", [](IDrawableModule& module)
      {
         return std::string(ModuleCategoryName(module.GetModuleCategory()));
      })
      .def("get_cable_sources", [](IDrawableModule& module)
      {
         std::vector<py::dict> ret;
         auto sources = module.GetPatchCableSources();
         for (int i = 0; i < (int)sources.size(); ++i)
         {
            if (sources[i] == nullptr)
               continue;
            std::vector<std::string> targets;
            for (auto* cable : sources[i]->GetPatchCables())
            {
               if (cable != nullptr && cable->GetTarget() != nullptr)
                  targets.push_back(cable->GetTarget()->Path());
            }
            ret.push_back(py::dict("index"_a = i, "type"_a = ConnectionTypeName(sources[i]->GetConnectionType()), "targets"_a = targets));
         }
         return ret;
      })
      ///returns one entry per output: its index, connection type ("audio", "note", "modulator", ...) and target paths
      .def("get_audio_buffer", [](IDrawableModule& module, int cableSourceIndex)
      {
         PatchCableSource* source = GetCableSource(module, cableSourceIndex);
         if (source->GetConnectionType() != kConnectionType_Audio)
            throw py::value_error(module.Path() + " output " + std::to_string(cableSourceIndex) + " is not an audio output");
         //the same buffer the cable draws its waveform from
         RollingBuffer* buffer = source->GetOverrideVizBuffer();
         if (buffer == nullptr)
         {
            auto* audioSource = dynamic_cast<IAudioSource*>(source->GetOwner());
            if (audioSource == nullptr)
               throw py::value_error(module.Path() + " output " + std::to_string(cableSourceIndex) + " keeps no audio history");
            buffer = audioSource->GetVizBuffer();
         }
         int size = buffer->Size();
         std::vector<std::vector<float>> channels;
         for (int ch = 0; ch < buffer->NumChannels(); ++ch)
         {
            //the write position is the oldest sample, so read from there to get time order
            const float* data = buffer->GetRawBuffer()->GetChannel(ch);
            int start = buffer->GetRawBufferOffset(ch);
            std::vector<float> samples(size);
            for (int i = 0; i < size; ++i)
               samples[i] = data[(start + i) % size];
            channels.push_back(std::move(samples));
         }
         return py::dict("sample_rate"_a = gSampleRate, "channels"_a = channels);
      })
      ///returns the output's most recent audio (about 0.1 s, the history its cable draws), oldest sample first: {"sample_rate": ..., "channels": [[...], ...]}
      .def("get_canvas_notes", [](IDrawableModule& module)
      {
         //notecanvas and notelooper keep their notes as NoteCanvasElements on a Canvas control
         for (auto* control : module.GetUIControls())
         {
            auto* canvas = dynamic_cast<Canvas*>(control);
            if (canvas == nullptr)
               continue;
            float measures = canvas->GetLength();
            std::vector<py::dict> notes;
            for (auto* element : canvas->GetElements())
            {
               auto* note = dynamic_cast<NoteCanvasElement*>(element);
               if (note == nullptr)
                  continue;
               notes.push_back(py::dict("start"_a = note->GetStart() * measures, "end"_a = note->GetEnd() * measures,
                                        "pitch"_a = note->GetPitch(), "velocity"_a = note->GetVelocity()));
            }
            return py::dict("measures"_a = measures, "notes"_a = notes);
         }
         throw py::value_error(module.Path() + " has no note canvas");
      })
      ///returns the notes on a notecanvas or notelooper: {"measures": loop length, "notes": [{"start", "end" (in measures), "pitch", "velocity" (0-1)}, ...]}
      .def("add_cable",[](IDrawableModule& module, int cableSourceIndex, std::string targetPath)
      {
         PatchCableSource* source = GetCableSource(module, cableSourceIndex);
         IClickable* target = FindCableTarget(targetPath);
         source->FindValidTargets();
         if (!source->IsValidTarget(target))
            throw py::value_error(targetPath + " can't receive a " + ConnectionTypeName(source->GetConnectionType()) + " cable from " + module.Path());
         if (source->GetAllowMultipleTargets())
            source->AddPatchCable(target);
         else
            source->SetTarget(target);
      })
      ///adds a cable without replacing existing ones (set_target() replaces)
      ///example: lfo.add_cable(0, "filter~biquad~F")
      .def("remove_cable", [](IDrawableModule& module, int cableSourceIndex, std::string targetPath)
      {
         PatchCableSource* source = GetCableSource(module, cableSourceIndex);
         for (auto* cable : source->GetPatchCables())
         {
            if (cable != nullptr && cable->GetTarget() != nullptr && cable->GetTarget()->Path() == targetPath)
            {
               source->RemovePatchCable(cable);
               return;
            }
         }
         throw py::key_error(module.Path() + " output " + std::to_string(cableSourceIndex) + " has no cable to '" + targetPath + "'");
      })
      .def("clear_cables", [](IDrawableModule& module, int cableSourceIndex)
      {
         GetCableSource(module, cableSourceIndex)->ClearPatchCables();
      })
      .def("get_grids", [](IDrawableModule& module)
      {
         py::list grids;
         for (auto* grid : module.GetUIGrids())
         {
            if (grid == nullptr)
               continue;
            py::list values;
            for (int row = 0; row < grid->GetRows(); ++row)
            {
               py::list rowValues;
               for (int col = 0; col < grid->GetCols(); ++col)
                  rowValues.append(grid->GetVal(col, row));
               values.append(rowValues);
            }
            grids.append(py::dict("name"_a = std::string(grid->Name()), "cols"_a = grid->GetCols(), "rows"_a = grid->GetRows(), "values"_a = values));
         }
         return grids;
      })
      ///the module's grids (step sequencer patterns and the like): [{name, cols, rows, values}], values indexed [row][col]
      ///example: steps = module.get("notesequencer").get_grids()[0]["values"]
      .def("set_grid_cell", [](IDrawableModule& module, std::string name, int col, int row, float value)
      {
         UIGrid* grid = GetGrid(module, name);
         if (col < 0 || col >= grid->GetCols() || row < 0 || row >= grid->GetRows())
            throw py::index_error(module.Path() + " grid '" + name + "' is " + std::to_string(grid->GetCols()) + " cols x " + std::to_string(grid->GetRows()) + " rows");
         grid->SetVal(col, row, value);
      }, "name"_a, "col"_a, "row"_a, "value"_a)
      ///example: module.get("notesequencer").set_grid_cell("notegrid", 0, 12, 1)
      .def("get_plugin_info", [](IDrawableModule& module)
      {
         VSTPlugin* plugin = GetPlugin(module);
         auto* instance = dynamic_cast<juce::AudioPluginInstance*>(plugin->GetAudioProcessor());
         py::dict info;
         if (instance != nullptr)
         {
            info = PluginDescriptionDict(instance->getPluginDescription());
            info["state"] = "loaded";
            info["parameter_count"] = instance->getParameters().size();
         }
         else
         {
            info["state"] = plugin->IsPluginLoading() ? "loading" : "not loaded";
         }
         info["title"] = plugin->GetTitleLabel();
         return info;
      })
      ///for a plugin module: state ("loading", "loaded" or "not loaded"), title, and once loaded the plugin's name, format, id and parameter_count
      .def("get_plugin_parameters", [](IDrawableModule& module)
      {
         VSTPlugin* plugin = GetPlugin(module);
         py::list result;
         auto* processor = plugin->GetAudioProcessor();
         if (processor == nullptr)
            return result;
         const auto& parameters = processor->getParameters();
         for (int i = 0; i < parameters.size(); ++i)
         {
            juce::AudioProcessorParameter* parameter = parameters[i];
            py::dict entry("index"_a = i,
                           "control"_a = plugin->GetParameterControlName(i),
                           "name"_a = parameter->getName(64).toStdString(),
                           "value"_a = parameter->getValue(),
                           "text"_a = parameter->getCurrentValueAsText().toStdString(),
                           "label"_a = parameter->getLabel().toStdString(),
                           "default"_a = parameter->getDefaultValue(),
                           "discrete"_a = parameter->isDiscrete(),
                           "steps"_a = parameter->getNumSteps(),
                           "automatable"_a = parameter->isAutomatable());
            if (parameter->isDiscrete())
            {
               py::list values;
               for (const auto& valueString : parameter->getAllValueStrings())
                  values.append(valueString.toStdString());
               if (!values.empty())
                  entry["values"] = values;
            }
            result.append(entry);
         }
         return result;
      })
      ///for a plugin module: every parameter, with its value (0-1), the plugin's display text and units, default, and "control": the
      ///name of the parameter's slider. set it like any control, e.g. bespoke.set_control(path + "~" + control, 0.5)
      .def("plugin_text_for_value", [](IDrawableModule& module, int index, float value)
      {
         return GetPluginParameter(module, index)->getText(std::clamp(value, 0.0f, 1.0f), 64).toStdString();
      })
      ///the text the plugin would display for a 0-1 value, without changing the parameter. searching it finds the value for a
      ///display text such as "250 ms" or an option label; plugins' own text parsing is unreliable
      ///example: [vst.plugin_text_for_value(3, v / 10) for v in range(11)]
      .def("get_settings", [](IDrawableModule& module)
      {
         py::dict settings;
         for (auto* val : module.GetSaveData().GetSavedValues())
         {
            switch (val->mType)
            {
               case ModuleSaveData::kInt: settings[py::str(val->mProperty)] = val->mInt; break;
               case ModuleSaveData::kFloat: settings[py::str(val->mProperty)] = val->mFloat; break;
               case ModuleSaveData::kBool: settings[py::str(val->mProperty)] = val->mBool; break;
               case ModuleSaveData::kString: settings[py::str(val->mProperty)] = std::string(val->mString); break;
            }
         }
         return settings;
      })
      ///the module's settings (from its settings menu), as saved in the patch. read-only.
      ///example: voices = module.get("karplus").get_settings().get("voicelimit")
      .def("delete", [](IDrawableModule& module)
      {
         module.GetOwningContainer()->DeleteModule(&module, !K(fail));
      })
      .def("set", [](IDrawableModule& module, std::string path, float value)
      {
         ScriptModule::sMostRecentLineExecutedModule->SetContext();
         IUIControl* control = module.FindUIControl(path.c_str(), false);
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
         if (control != nullptr)
         {
            control->SetValue(value, ScriptModule::sMostRecentRunTime);
         }
      })
      .def("get", [](IDrawableModule& module, std::string path)
      {
         ScriptModule::sMostRecentLineExecutedModule->SetContext();
         IUIControl* control = module.FindUIControl(path.c_str(), false);
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
         if (control != nullptr)
            return control->GetValue();
         return 0.0f;
      })
      .def("adjust", [](IDrawableModule& module, std::string path, float amount)
      {
         ScriptModule::sMostRecentLineExecutedModule->SetContext();
         IUIControl* control = module.FindUIControl(path.c_str(), false);
         ScriptModule::sMostRecentLineExecutedModule->ClearContext();
         if (control != nullptr)
         {
            float min, max;
            control->GetRange(min, max);
            float value = ofClamp(control->GetValue() + amount, min, max);
            control->SetValue(value, ScriptModule::sMostRecentRunTime);
         }
      })
      .def("set_focus", [](IDrawableModule& module, float zoom)
      {
         ofRectangle module_rect = module.GetRect();
         if (zoom >= 0.1)
            gDrawScale = ofClamp(zoom, 0.1, 8);
         else if (fabs(zoom) < 0.1) // Close to 0
         {
            //calculate zoom to view the entire module
            float margin = 60;
            float w_ratio = ofGetWidth() / (module_rect.width + margin);
            float h_ratio = ofGetHeight() / (module_rect.height + margin);
            float ratio = (w_ratio < h_ratio) ? w_ratio : h_ratio;
            gDrawScale = ofClamp(ratio, 0.1, 8);
         }
         // Move viewport to centered on the module
         float w, h;
         TheTitleBar->GetDimensions(w, h);
         TheSynth->SetDrawOffset(ofVec2f(-module_rect.x + ofGetWidth() / gDrawScale / 2 - module_rect.width / 2, -module_rect.y + ofGetHeight() / gDrawScale / 2 - (module_rect.height - h / 2) / 2));
      });
      ///description: zoom = 0: zoom module to full screen, zoom = 0.1 - 8: zoom to specified zoomlevel
      ///example: ns = me.get("notesequencer"); ns.set_focus(2)
}

