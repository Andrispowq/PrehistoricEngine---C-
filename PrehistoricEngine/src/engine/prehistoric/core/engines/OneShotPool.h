#pragma once

#include "AudioEngine.h"
#include "prehistoric/core/node/movement/Camera.h"
#include <array>

namespace Prehistoric
{
    // Buffers belong to AudioEngine. This pool owns only transient sources.
    class OneShotPool
    {
        struct Voice
        {
            ALuint id = 0;
            Vector3f position;
            bool spatial = false;
            float gain = 0;
            size_t bus = 0;
        };
        std::array<Voice, 24> voices{};
        size_t next = 0;

        static void Locate(Voice& voice, const Camera& camera)
        {
            Vector3f p(0, 0, 0);
            if (voice.spatial)
            {
                const auto back = camera.getForward(), up = camera.getUp();
                const auto delta = voice.position - camera.getPosition();
                p = {delta.dot(back.cross(up)), delta.dot(up), delta.dot(back)};
            }
            alSource3f(voice.id, AL_POSITION, p.x, p.y, p.z);
        }

    public:
        OneShotPool() = default;
        OneShotPool(const OneShotPool&) = delete;
        ~OneShotPool()
        {
            if (alcGetCurrentContext())
                for (auto& v : voices) if (v.id) alDeleteSources(1, &v.id);
        }

        static ALuint Load(const std::string& path)
        {
            auto index = AudioEngine::getIndexOf(path);
            if (index == size_t(-1)) index = AudioEngine::loadBuffer(path);
            return index == size_t(-1) ? 0 : AudioEngine::getBuffer(index);
        }

        void Play(ALuint buffer, float gain, float pitch, size_t bus, const Vector3f* point = nullptr)
        {
            if (!buffer) return;
            auto& v = voices[next++ % voices.size()];
            if (!v.id) alGenSources(1, &v.id);
            if (!v.id) return;
            alSourceStop(v.id);
            alSourcei(v.id, AL_BUFFER, buffer);
            alSourcei(v.id, AL_SOURCE_RELATIVE, AL_TRUE);
            alSourcef(v.id, AL_REFERENCE_DISTANCE, 5);
            alSourcef(v.id, AL_PITCH, pitch);
            v.spatial = point != nullptr;
            if (point) v.position = *point;
            v.gain = gain;
            v.bus = bus;
            // Start only once the current frame's listener and mix are known.
            alSourceRewind(v.id);
        }

        size_t Update(const Camera& camera, float master, const std::array<float, 3>& mix)
        {
            size_t active = 0;
            for (auto& v : voices)
            {
                if (!v.id) continue;
                ALint state = AL_STOPPED;
                alGetSourcei(v.id, AL_SOURCE_STATE, &state);
                if (state == AL_STOPPED) continue;
                Locate(v, camera);
                alSourcef(v.id, AL_GAIN, master * mix.at(v.bus) * v.gain);
                if (state == AL_INITIAL || state == AL_PAUSED) alSourcePlay(v.id);
                ++active;
            }
            return active;
        }

        void Pause()
        {
            for (auto& v : voices) if (v.id) alSourcePause(v.id);
        }
        void Stop()
        {
            for (auto& v : voices) if (v.id) alSourceStop(v.id);
        }
    };
}
