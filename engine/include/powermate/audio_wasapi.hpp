#pragma once
#ifdef _WIN32
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>

namespace powermate {
class AudioWasapi {
public:
    AudioWasapi() = default;
    ~AudioWasapi();
    bool initialize() noexcept;
    float volume() noexcept;
    bool set_volume(float value) noexcept;
    bool toggle_mute() noexcept;
    bool toggle_microphone_mute() noexcept;
private:
    bool acquire_endpoint(EDataFlow flow, Microsoft::WRL::ComPtr<IAudioEndpointVolume>& target) noexcept;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> speakers_;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> microphone_;
    bool com_initialized_{false};
};
}
#endif
