#pragma once

#ifdef _WIN32
#include <windows.h>
#include <winusb.h>
#include <array>
#include <string>

namespace powermate {

enum class UsbReadKind { Data, Timeout, Disconnected, Error };

struct UsbReadResult {
    UsbReadKind kind{UsbReadKind::Error};
    std::array<unsigned char, 6> report{};
    DWORD error_code{ERROR_SUCCESS};
};

class WinUsbDevice {
public:
    WinUsbDevice() = default;
    ~WinUsbDevice();
    WinUsbDevice(const WinUsbDevice&) = delete;
    WinUsbDevice& operator=(const WinUsbDevice&) = delete;

    bool open(std::wstring& diagnostic);
    void close() noexcept;
    bool is_open() const noexcept;
    UsbReadResult read_report(DWORD timeout_ms = 50) noexcept;
    bool write_led(unsigned char brightness, DWORD timeout_ms = 500) noexcept;
    const std::wstring& device_path() const noexcept { return device_path_; }

private:
    HANDLE file_{INVALID_HANDLE_VALUE};
    WINUSB_INTERFACE_HANDLE usb_{nullptr};
    UCHAR input_pipe_{0x81};
    UCHAR output_pipe_{0x02};
    std::wstring device_path_;
};

} // namespace powermate
#endif
