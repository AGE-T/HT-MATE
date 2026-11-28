#ifdef _WIN32
#include "powermate/usb_winusb.hpp"

#include <setupapi.h>
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <objbase.h>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "winusb.lib")
#pragma comment(lib, "ole32.lib")

namespace powermate {
namespace {
constexpr wchar_t kVid[] = L"VID_077D";
constexpr wchar_t kPid[] = L"PID_0410";

bool is_target_hardware_id(const wchar_t* multi_sz) {
    if (!multi_sz) return false;
    for (const wchar_t* id = multi_sz; *id; id += std::wcslen(id) + 1) {
        std::wstring value(id);
        std::transform(value.begin(), value.end(), value.begin(),
            [](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
        if (value.find(kVid) != std::wstring::npos && value.find(kPid) != std::wstring::npos) return true;
    }
    return false;
}

bool device_has_target_hardware_id(HDEVINFO info, SP_DEVINFO_DATA& device) {
    DWORD type = 0;
    DWORD bytes = 0;
    SetupDiGetDeviceRegistryPropertyW(info, &device, SPDRP_HARDWAREID, &type, nullptr, 0, &bytes);
    if (bytes == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER) return false;
    std::vector<unsigned char> storage(static_cast<size_t>(bytes) + sizeof(wchar_t), 0);
    if (!SetupDiGetDeviceRegistryPropertyW(info, &device, SPDRP_HARDWAREID,
            &type, storage.data(), bytes, nullptr)) return false;
    return is_target_hardware_id(reinterpret_cast<const wchar_t*>(storage.data()));
}

std::vector<GUID> read_registered_interface_guids(HDEVINFO info, SP_DEVINFO_DATA& device) {
    std::vector<GUID> result;
    HKEY key = SetupDiOpenDevRegKey(info, &device, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_QUERY_VALUE);
    if (key == INVALID_HANDLE_VALUE) return result;

    DWORD type = 0;
    DWORD bytes = 0;
    LONG status = RegQueryValueExW(key, L"DeviceInterfaceGUIDs", nullptr, &type, nullptr, &bytes);
    if (status != ERROR_SUCCESS || (type != REG_MULTI_SZ && type != REG_SZ) || bytes < sizeof(wchar_t)) {
        RegCloseKey(key);
        return result;
    }

    std::vector<wchar_t> values(static_cast<size_t>(bytes / sizeof(wchar_t)) + 2, L'\0');
    status = RegQueryValueExW(key, L"DeviceInterfaceGUIDs", nullptr, &type,
        reinterpret_cast<BYTE*>(values.data()), &bytes);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS) return result;

    const wchar_t* cursor = values.data();
    const size_t max_chars = values.size();
    size_t offset = 0;
    while (offset < max_chars && values[offset] != L'\0') {
        const size_t length = std::wcslen(cursor);
        if (length == 0 || offset + length >= max_chars) break;
        GUID guid{};
        if (SUCCEEDED(CLSIDFromString(const_cast<LPOLESTR>(cursor), &guid))) result.push_back(guid);
        offset += length + 1;
        cursor = values.data() + offset;
        if (type == REG_SZ) break;
    }
    return result;
}

bool is_timeout_error(const DWORD error) {
    return error == ERROR_SEM_TIMEOUT || error == ERROR_TIMEOUT || error == WAIT_TIMEOUT;
}

bool is_disconnect_error(const DWORD error) {
    return error == ERROR_DEVICE_NOT_CONNECTED || error == ERROR_INVALID_HANDLE ||
           error == ERROR_GEN_FAILURE || error == ERROR_OPERATION_ABORTED ||
           error == ERROR_DEVICE_NOT_AVAILABLE;
}

struct TransferResult {
    bool success{false};
    DWORD transferred{0};
    DWORD error{ERROR_SUCCESS};
};

TransferResult finish_overlapped(HANDLE file, OVERLAPPED& overlapped, const BOOL started,
                                 const DWORD immediate_bytes, const DWORD timeout_ms) noexcept {
    if (started) return {true, immediate_bytes, ERROR_SUCCESS};

    const DWORD start_error = GetLastError();
    if (start_error != ERROR_IO_PENDING) return {false, 0, start_error};

    const DWORD wait_result = WaitForSingleObject(overlapped.hEvent, timeout_ms);
    if (wait_result == WAIT_TIMEOUT) {
        // CancelIoEx is asynchronous. Wait for the completion signal before the
        // stack OVERLAPPED and its event handle go out of scope.
        CancelIoEx(file, &overlapped);
        WaitForSingleObject(overlapped.hEvent, INFINITE);
        DWORD ignored = 0;
        GetOverlappedResult(file, &overlapped, &ignored, FALSE);
        return {false, 0, ERROR_SEM_TIMEOUT};
    }
    if (wait_result == WAIT_FAILED) {
        const DWORD wait_error = GetLastError();
        CancelIoEx(file, &overlapped);
        WaitForSingleObject(overlapped.hEvent, INFINITE);
        DWORD ignored = 0;
        GetOverlappedResult(file, &overlapped, &ignored, FALSE);
        return {false, 0, wait_error};
    }

    DWORD transferred = 0;
    if (!GetOverlappedResult(file, &overlapped, &transferred, FALSE)) {
        return {false, 0, GetLastError()};
    }
    return {true, transferred, ERROR_SUCCESS};
}

bool try_open_device_path(const std::wstring& path, HANDLE& candidate,
                          WINUSB_INTERFACE_HANDLE& usb_handle,
                          UCHAR& input_pipe, UCHAR& output_pipe,
                          std::wstring& diagnostic) {
    candidate = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (candidate == INVALID_HANDLE_VALUE) {
        diagnostic = L"Could not open WinUSB interface (Win32 error " + std::to_wstring(GetLastError()) + L")";
        return false;
    }

    if (!WinUsb_Initialize(candidate, &usb_handle)) {
        const DWORD error = GetLastError();
        CloseHandle(candidate);
        candidate = INVALID_HANDLE_VALUE;
        diagnostic = L"WinUsb_Initialize failed (Win32 error " + std::to_wstring(error) + L")";
        return false;
    }

    USB_INTERFACE_DESCRIPTOR descriptor{};
    if (!WinUsb_QueryInterfaceSettings(usb_handle, 0, &descriptor)) {
        const DWORD error = GetLastError();
        WinUsb_Free(usb_handle);
        usb_handle = nullptr;
        CloseHandle(candidate);
        candidate = INVALID_HANDLE_VALUE;
        diagnostic = L"Could not query USB interface (Win32 error " + std::to_wstring(error) + L")";
        return false;
    }

    input_pipe = 0;
    output_pipe = 0;
    for (UCHAR pipe_index = 0; pipe_index < descriptor.bNumEndpoints; ++pipe_index) {
        WINUSB_PIPE_INFORMATION pipe{};
        if (!WinUsb_QueryPipe(usb_handle, 0, pipe_index, &pipe)) continue;
        if (pipe.PipeType != UsbdPipeTypeInterrupt) continue;
        if (pipe.PipeId == 0x81) input_pipe = pipe.PipeId;
        if (pipe.PipeId == 0x02) output_pipe = pipe.PipeId;
    }

    if (input_pipe != 0x81 || output_pipe != 0x02) {
        WinUsb_Free(usb_handle);
        usb_handle = nullptr;
        CloseHandle(candidate);
        candidate = INVALID_HANDLE_VALUE;
        diagnostic = L"PowerMate interrupt endpoints 0x81 / 0x02 were not found";
        return false;
    }

    return true;
}
}

WinUsbDevice::~WinUsbDevice() { close(); }

bool WinUsbDevice::open(std::wstring& diagnostic) {
    close();
    diagnostic.clear();

    // Zadig/libwdi registers a device-specific DeviceInterfaceGUIDs value in
    // the device registry key. It is normally generated for that installation,
    // so it must not be hard-coded to GUID_DEVINTERFACE_USB_DEVICE.
    HDEVINFO devices = SetupDiGetClassDevsW(nullptr, nullptr, nullptr,
        DIGCF_PRESENT | DIGCF_ALLCLASSES);
    if (devices == INVALID_HANDLE_VALUE) {
        diagnostic = L"SetupDiGetClassDevs failed (Win32 error " + std::to_wstring(GetLastError()) + L")";
        return false;
    }

    bool opened = false;
    bool found_target = false;
    for (DWORD device_index = 0; !opened; ++device_index) {
        SP_DEVINFO_DATA device_info{};
        device_info.cbSize = sizeof(device_info);
        if (!SetupDiEnumDeviceInfo(devices, device_index, &device_info)) {
            if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
            continue;
        }
        if (!device_has_target_hardware_id(devices, device_info)) continue;
        found_target = true;

        const auto interface_guids = read_registered_interface_guids(devices, device_info);
        if (interface_guids.empty()) {
            diagnostic = L"PowerMate was found, but no WinUSB DeviceInterfaceGUIDs registration exists. Reinstall the WinUSB driver with Zadig.";
            continue;
        }

        for (const GUID& interface_guid : interface_guids) {
            HDEVINFO interfaces = SetupDiGetClassDevsW(&interface_guid, nullptr, nullptr,
                DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
            if (interfaces == INVALID_HANDLE_VALUE) continue;

            for (DWORD interface_index = 0; !opened; ++interface_index) {
                SP_DEVICE_INTERFACE_DATA interface_data{};
                interface_data.cbSize = sizeof(interface_data);
                if (!SetupDiEnumDeviceInterfaces(interfaces, nullptr, &interface_guid,
                        interface_index, &interface_data)) {
                    if (GetLastError() == ERROR_NO_MORE_ITEMS) break;
                    continue;
                }

                DWORD required = 0;
                SetupDiGetDeviceInterfaceDetailW(interfaces, &interface_data, nullptr, 0, &required, nullptr);
                if (required == 0 || GetLastError() != ERROR_INSUFFICIENT_BUFFER) continue;
                std::vector<unsigned char> detail_storage(static_cast<size_t>(required), 0);
                auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail_storage.data());
                detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
                SP_DEVINFO_DATA interface_device{};
                interface_device.cbSize = sizeof(interface_device);
                if (!SetupDiGetDeviceInterfaceDetailW(interfaces, &interface_data, detail, required,
                        nullptr, &interface_device)) continue;
                if (!device_has_target_hardware_id(interfaces, interface_device)) continue;

                HANDLE candidate = INVALID_HANDLE_VALUE;
                WINUSB_INTERFACE_HANDLE usb_handle = nullptr;
                UCHAR in_pipe = 0;
                UCHAR out_pipe = 0;
                if (!try_open_device_path(detail->DevicePath, candidate, usb_handle,
                        in_pipe, out_pipe, diagnostic)) continue;

                file_ = candidate;
                usb_ = usb_handle;
                input_pipe_ = in_pipe;
                output_pipe_ = out_pipe;
                device_path_ = detail->DevicePath;
                opened = true;
            }
            SetupDiDestroyDeviceInfoList(interfaces);
            if (opened) break;
        }
    }

    SetupDiDestroyDeviceInfoList(devices);
    if (opened) {
        diagnostic = L"PowerMate connected using WinUSB";
        return true;
    }
    if (!found_target) diagnostic = L"Griffin PowerMate (077D:0410) not found";
    else if (diagnostic.empty()) diagnostic = L"PowerMate is present, but its registered WinUSB interface could not be opened";
    return false;
}

void WinUsbDevice::close() noexcept {
    if (usb_) {
        WinUsb_Free(usb_);
        usb_ = nullptr;
    }
    if (file_ != INVALID_HANDLE_VALUE) {
        CloseHandle(file_);
        file_ = INVALID_HANDLE_VALUE;
    }
    device_path_.clear();
}

bool WinUsbDevice::is_open() const noexcept {
    return usb_ != nullptr && file_ != INVALID_HANDLE_VALUE;
}

UsbReadResult WinUsbDevice::read_report(const DWORD timeout_ms) noexcept {
    UsbReadResult result{};
    if (!is_open()) {
        result.kind = UsbReadKind::Disconnected;
        result.error_code = ERROR_INVALID_HANDLE;
        return result;
    }

    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!overlapped.hEvent) {
        result.kind = UsbReadKind::Error;
        result.error_code = GetLastError();
        return result;
    }

    ULONG transferred = 0;
    const BOOL started = WinUsb_ReadPipe(usb_, input_pipe_, result.report.data(),
        static_cast<ULONG>(result.report.size()), &transferred, &overlapped);
    const auto completion = finish_overlapped(file_, overlapped, started, transferred, timeout_ms);
    CloseHandle(overlapped.hEvent);

    if (completion.success && completion.transferred >= 2) {
        result.kind = UsbReadKind::Data;
        return result;
    }
    result.error_code = completion.success ? ERROR_SUCCESS : completion.error;
    if (completion.success || is_timeout_error(result.error_code)) result.kind = UsbReadKind::Timeout;
    else if (is_disconnect_error(result.error_code)) result.kind = UsbReadKind::Disconnected;
    else result.kind = UsbReadKind::Error;
    return result;
}

bool WinUsbDevice::write_led(const unsigned char brightness, const DWORD timeout_ms) noexcept {
    if (!is_open()) return false;

    OVERLAPPED overlapped{};
    overlapped.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!overlapped.hEvent) return false;

    UCHAR payload = brightness;
    ULONG transferred = 0;
    const BOOL started = WinUsb_WritePipe(usb_, output_pipe_, &payload, 1, &transferred, &overlapped);
    const auto completion = finish_overlapped(file_, overlapped, started, transferred, timeout_ms);
    CloseHandle(overlapped.hEvent);
    return completion.success && completion.transferred == 1;
}

} // namespace powermate
#endif
