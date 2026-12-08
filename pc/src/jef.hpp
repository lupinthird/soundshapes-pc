#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <utility>

inline constexpr std::array<const char*, 37> jefRegistry = {{
    "voidAUDIOMODULE&AUDIOMODULE::onVoiceEndFreeEffectChainVOICEIDAUDIOMODULE::CHAINID",
    "voidAUDIOMODULE&AUDIOMODULE::onVoiceEndFreeSoundEffectVOICEIDAUDIOMODULE::EFFECTID",
    "VOICEIDAUDIOMODULE&AUDIOMODULE::playSoundstd::stringNOTEREALREALREALintAUDIOMODULE::CHAINIDunsigned int",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceVolumeVOICEIDREAL",
    "voidAUDIOMODULE&AUDIOMODULE::setVoicePanVOICEIDREAL",
    "voidAUDIOMODULE&AUDIOMODULE::setVoicePauseVOICEIDbool",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceNoteVOICEIDNOTE",
    "voidAUDIOMODULE&AUDIOMODULE::setVoicePitchBendVOICEIDNOTEREAL",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceGateTimeVOICEIDREAL",
    "voidAUDIOMODULE&AUDIOMODULE::stopVoiceVOICEIDREAL",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceSpeedVOICEIDREALREAL",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceLoopVOICEIDbool",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceLoopCountVOICEIDint",
    "voidAUDIOMODULE&AUDIOMODULE::fadeOutVoiceVOICEIDREAL",
    "EffectChain*AUDIOMODULE&AUDIOMODULE::createEffectChainstd::stringAUDIOMODULE::CHAINID",
    "EffectChain*AUDIOMODULE&AUDIOMODULE::createEffectChainstd::stringEffectChain*",
    "voidAUDIOMODULE&AUDIOMODULE::freeEffectChainAUDIOMODULE::CHAINID",
    "voidAUDIOMODULE&AUDIOMODULE::freeSoundEffectAUDIOMODULE::EFFECTID",
    "boolAUDIOMODULE&AUDIOMODULE::setFilterParamSoundEffect*EnumFilterParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setEchoParamSoundEffect*EnumEchoParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setEchoITParamSoundEffect*EnumEchoITParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setFlangeParamSoundEffect*EnumFlangeParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setDistortionParamSoundEffect*EnumDistortionParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setNormalizeParamSoundEffect*EnumNormalizeParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setEQParamSoundEffect*EnumEQParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setChorusParamSoundEffect *EnumChorusParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setReverbParamSoundEffect*EnumReverbParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setSFXReverbParamSoundEffect*EnumSFXReverbParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setCompressorParamSoundEffect*EnumCompressorParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setPitchShiftParamSoundEffect*EnumPitchShiftParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setDelayParamSoundEffect*EnumDelayParamREAL",
    "boolAUDIOMODULE&AUDIOMODULE::setTremoloParamSoundEffect*EnumTremoloParamREAL",
    "VOICEIDAUDIOMODULE&AUDIOMODULE::playSoundstd::stringNOTEREALREALREALintEffectChain *unsigned int",
    "voidAUDIOMODULE&AUDIOMODULE::setVoicePositionVOICEIDunsigned int",
    "SoundEffect*AUDIOMODULE&AUDIOMODULE::addEffectToEffectChainEnumSoundEffectTypeAUDIOMODULE::CHAINID",
    "voidAUDIOMODULE&AUDIOMODULE::setVoiceEffectChainVOICEIDAUDIOMODULE::CHAINID",
    "boolAUDIOMODULE&AUDIOMODULE::setTimeStretchParamAUDIOMODULE::EFFECTIDEnumTimeStretchParamREAL",
}};

struct JefRecording {
    struct Event {
        float time = 0;
        size_t function = 0;
        std::vector<std::string> arguments;
    };
    bool active = false;
    double startMS = 0;
    float duration = 0;
    std::map<std::string, int> sounds;
    std::vector<Event> events;
    std::map<int, uint32_t> voices;
    uint32_t nextVoice = 2000000001;

    static std::string number(double value) {
        std::ostringstream stream;
        stream << value;
        return stream.str();
    }

    void start(double ms) {
        active = true;
        startMS = ms;
        duration = 0;
        sounds.clear();
        events.clear();
        voices.clear();
        nextVoice = 2000000001;
    }

    void stop(double ms) {
        active = false;
        duration = (float)std::max(0.0, (ms - startMS) / 1000);
    }

    void record(double ms, size_t function, std::vector<std::string> arguments) {
        if (active && function < jefRegistry.size())
            events.push_back({(float)std::max(0.0, (ms - startMS) / 1000), function, std::move(arguments)});
    }

    void play(double ms, int voice, const std::string& path, double note, double gate, double pan, double volume) {
        if (!active || !voice) return;
        sounds.try_emplace(path, 48);
        voices[voice] = nextVoice++;
        record(ms, 32, {path, std::to_string((int)note), number(gate), number(pan), number(volume), "128", "0", "0"});
    }

    void voice(double ms, size_t function, int handle, std::initializer_list<double> values) {
        if (!active) return;
        const auto found = voices.find(handle);
        if (found == voices.end()) return;
        std::vector<std::string> args{std::to_string(found->second)};
        for (double value : values) {
            if (!std::isfinite(value)) return;
            if (function == 5 || function == 11) args.push_back(value != 0 ? "1" : "0");
            else if (function == 6 || function == 12 || (function == 7 && args.size() == 1))
                args.push_back(std::to_string((int)value));
            else if (function == 33) {
                const double reduced = std::fmod(std::trunc(value), 4294967296.0);
                args.push_back(std::to_string((uint32_t)(reduced < 0 ? reduced + 4294967296.0 : reduced)));
            } else args.push_back(number(value));
        }
        record(ms, function, std::move(args));
    }

    std::string serialize() const {
        std::vector<std::string> local;
        std::map<std::string, size_t> indices;
        std::ostringstream body;
        auto line = [&](const std::string& text) {
            if (!text.empty() && (text[0] == '-' || (text[0] >= '0' && text[0] <= '9'))) {
                body << text << '\n';
                return;
            }
            const auto found = std::find(jefRegistry.begin(), jefRegistry.end(), text);
            if (found != jefRegistry.end()) {
                body << '#' << (found - jefRegistry.begin()) << '\n';
            } else {
                const auto [entry, inserted] = indices.emplace(text, local.size());
                if (inserted) local.push_back(text);
                body << '$' << entry->second << '\n';
            }
        };
        line(number(sounds.size()));
        for (const auto& [name, note] : sounds) {
            line(name);
            line(number(note));
        }
        for (const auto& event : events) {
            line(number(event.time));
            line(jefRegistry[event.function]);
            for (const auto& argument : event.arguments) line(argument);
        }
        std::ostringstream output;
        output << "FunctionObjectRecorderV4\n" << jefRegistry.size() << '\n';
        for (const auto* function : jefRegistry) output << function << '\n';
        output << local.size() << '\n';
        for (const auto& text : local) output << text << '\n';
        output << duration << '\n' << body.str();
        return output.str();
    }
};
