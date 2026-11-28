#ifdef _WIN32
#include "powermate/audio_wasapi.hpp"
#include <algorithm>
#include <objbase.h>

namespace powermate {
AudioWasapi::~AudioWasapi() {
    microphone_.Reset();
    speakers_.Reset();
    if (com_initialized_) CoUninitialize();
}

bool AudioWasapi::initialize() noexcept {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(hr)) com_initialized_ = true;
    else if (hr == RPC_E_CHANGED_MODE) return false;
    return SUCCEEDED(hr) || hr == S_FALSE;
}

bool AudioWasapi::acquire_endpoint(const EDataFlow flow,
    Microsoft::WRL::ComPtr<IAudioEndpointVolume>& target) noexcept {
    if (target) return true;
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) return false;
    Microsoft::WRL::ComPtr<IMMDevice> device;
    hr = enumerator->GetDefaultAudioEndpoint(flow, eMultimedia, &device);
    if (FAILED(hr)) return false;
    hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
                          reinterpret_cast<void**>(target.GetAddressOf()));
    return SUCCEEDED(hr);
}

float AudioWasapi::volume() noexcept {
    if (!acquire_endpoint(eRender, speakers_)) return 0.5f;
    float value = 0.5f;
    if (FAILED(speakers_->GetMasterVolumeLevelScalar(&value))) {
        speakers_.Reset(); // The default endpoint may have been replaced or removed.
        return 0.5f;
    }
    return std::clamp(value, 0.0f, 1.0f);
}

bool AudioWasapi::set_volume(const float value) noexcept {
    if (!acquire_endpoint(eRender, speakers_)) return false;
    const HRESULT hr = speakers_->SetMasterVolumeLevelScalar(std::clamp(value, 0.0f, 1.0f), nullptr);
    if (FAILED(hr)) speakers_.Reset();
    return SUCCEEDED(hr);
}

bool AudioWasapi::toggle_mute() noexcept {
    if (!acquire_endpoint(eRender, speakers_)) return false;
    BOOL muted = FALSE;
    if (FAILED(speakers_->GetMute(&muted))) { speakers_.Reset(); return false; }
    const HRESULT hr = speakers_->SetMute(muted ? FALSE : TRUE, nullptr);
    if (FAILED(hr)) speakers_.Reset();
    return SUCCEEDED(hr);
}

bool AudioWasapi::toggle_microphone_mute() noexcept {
    if (!acquire_endpoint(eCapture, microphone_)) return false;
    BOOL muted = FALSE;
    if (FAILED(microphone_->GetMute(&muted))) { microphone_.Reset(); return false; }
    const HRESULT hr = microphone_->SetMute(muted ? FALSE : TRUE, nullptr);
    if (FAILED(hr)) microphone_.Reset();
    return SUCCEEDED(hr);
}
}
#endif
