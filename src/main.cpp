#define INITGUID
#include <windows.h>
#include <cfgmgr32.h>
#include <devguid.h>
#include <devpkey.h>
#include <mmdeviceapi.h>
#include <propvarutil.h>
#include <propsys.h>
#include <setupapi.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

enum ExitCode {
    kExitSuccess = 0,
    kExitInvalidArgs = 1,
    kExitNoMatches = 2,
    kExitElevationRequired = 3,
    kExitOperationFailed = 4,
};

enum class Command {
    kHelp,
    kList,
    kFix,
};

struct Options {
    Command command = Command::kHelp;
    std::wstring nameFilter;
    std::wstring instanceId;
    DWORD delayMs = 2000;
};

struct DeviceInfo {
    std::wstring instanceId;
    std::wstring friendlyName;
    std::wstring description;
    std::wstring manufacturer;
    std::wstring className;
    std::vector<std::wstring> hardwareIds;
    std::wstring matchReason;
};

struct AudioEndpointInfo {
    std::wstring endpointId;
    std::wstring friendlyName;
    std::wstring deviceDescription;
    std::wstring deviceInstanceId;
};

struct DefaultEndpointRoleState {
    ERole role;
    std::wstring originalEndpointId;
};

struct DefaultEndpointSwitchState {
    std::vector<DefaultEndpointRoleState> changedRoles;
    std::wstring fallbackEndpointName;
};

struct ErrorInfo {
    DWORD win32Code = ERROR_SUCCESS;
    HRESULT hresult = S_OK;
    CONFIGRET configRet = CR_SUCCESS;
};

template <typename T>
void SafeRelease(T** value) {
    if (value != nullptr && *value != nullptr) {
        (*value)->Release();
        *value = nullptr;
    }
}

class ScopedCoInitialize {
   public:
    ScopedCoInitialize() : result_(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}

    ~ScopedCoInitialize() {
        if (SUCCEEDED(result_)) {
            CoUninitialize();
        }
    }

    HRESULT Result() const { return result_; }

   private:
    HRESULT result_;
};

struct DeviceShareMode {
    DWORD shareMode;
    DWORD unknown;
};

struct DECLSPEC_UUID("f8679f50-850a-41cf-9c72-430f290290c8") IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, INT64*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, const PROPERTYKEY&, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(PCWSTR, INT) = 0;
};

class DECLSPEC_UUID("870af99c-171d-4f9e-af0d-e63df40c2bc9") CPolicyConfigClient;

std::wstring ToLower(const std::wstring& value) {
    std::wstring lowered = value;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return lowered;
}

bool ContainsInsensitive(const std::wstring& haystack, const std::wstring& needle) {
    if (needle.empty()) {
        return true;
    }

    return ToLower(haystack).find(ToLower(needle)) != std::wstring::npos;
}

std::wstring JoinStrings(const std::vector<std::wstring>& values, const wchar_t* separator) {
    std::wostringstream stream;
    for (size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            stream << separator;
        }
        stream << values[index];
    }
    return stream.str();
}

std::wstring FormatErrorMessage(DWORD errorCode) {
    LPWSTR buffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                        FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length =
        FormatMessageW(flags, nullptr, errorCode, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);

    std::wstring message;
    if (length != 0 && buffer != nullptr) {
        message.assign(buffer, length);
        while (!message.empty() &&
               (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' ')) {
            message.pop_back();
        }
    } else {
        std::wostringstream fallback;
        fallback << L"Windows error " << errorCode;
        message = fallback.str();
    }

    if (buffer != nullptr) {
        LocalFree(buffer);
    }

    return message;
}

DWORD ErrorCodeFromHresult(HRESULT hr) {
    if (HRESULT_FACILITY(hr) == FACILITY_WIN32) {
        return HRESULT_CODE(hr);
    }

    return static_cast<DWORD>(hr);
}

std::wstring FormatWin32ErrorWithCode(DWORD errorCode) {
    std::wostringstream stream;
    stream << FormatErrorMessage(errorCode) << L" (Win32 0x" << std::hex
           << static_cast<unsigned long>(errorCode) << L")";
    return stream.str();
}

std::wstring FormatHresultWithCode(HRESULT hr) {
    std::wostringstream stream;
    stream << FormatErrorMessage(ErrorCodeFromHresult(hr)) << L" (HRESULT 0x" << std::hex
           << static_cast<unsigned long>(hr) << L")";
    return stream.str();
}

std::wstring FormatConfigRetWithCode(CONFIGRET configRet, DWORD win32Code) {
    std::wostringstream stream;
    stream << FormatErrorMessage(win32Code) << L" (CONFIGRET 0x" << std::hex
           << static_cast<unsigned long>(configRet) << L", Win32 0x"
           << static_cast<unsigned long>(win32Code) << L")";
    return stream.str();
}

std::wstring DescribeError(const ErrorInfo& error) {
    if (error.hresult != S_OK) {
        return FormatHresultWithCode(error.hresult);
    }
    if (error.configRet != CR_SUCCESS) {
        return FormatConfigRetWithCode(error.configRet, error.win32Code);
    }
    return FormatWin32ErrorWithCode(error.win32Code);
}

std::wstring GetPropertyStoreString(IPropertyStore* store, REFPROPERTYKEY key) {
    PROPVARIANT value;
    PropVariantInit(&value);

    std::wstring result;
    if (SUCCEEDED(store->GetValue(key, &value))) {
        if (value.vt == VT_LPWSTR && value.pwszVal != nullptr) {
            result = value.pwszVal;
        } else if (value.vt == VT_BSTR && value.bstrVal != nullptr) {
            result = value.bstrVal;
        }
    }

    PropVariantClear(&value);
    return result;
}

std::wstring GetPropertyStoreString(IPropertyStore* store, const DEVPROPKEY& key) {
    const PROPERTYKEY propertyKey = {key.fmtid, key.pid};
    return GetPropertyStoreString(store, propertyKey);
}

std::wstring GetDeviceRegistryPropertyString(HDEVINFO deviceInfoSet,
                                             SP_DEVINFO_DATA* deviceInfoData,
                                             DWORD property) {
    DWORD propertyType = 0;
    DWORD requiredSize = 0;
    SetupDiGetDeviceRegistryPropertyW(deviceInfoSet, deviceInfoData, property, &propertyType, nullptr, 0,
                                      &requiredSize);
    const DWORD lastError = GetLastError();

    if (requiredSize == 0 || (lastError != ERROR_INSUFFICIENT_BUFFER && lastError != ERROR_SUCCESS)) {
        return L"";
    }

    std::vector<BYTE> buffer(requiredSize);
    if (!SetupDiGetDeviceRegistryPropertyW(deviceInfoSet, deviceInfoData, property, &propertyType,
                                           buffer.data(), requiredSize, nullptr)) {
        return L"";
    }

    if (propertyType != REG_SZ && propertyType != REG_EXPAND_SZ) {
        return L"";
    }

    const wchar_t* stringValue = reinterpret_cast<const wchar_t*>(buffer.data());
    return stringValue != nullptr ? std::wstring(stringValue) : L"";
}

std::vector<std::wstring> GetDeviceRegistryPropertyMultiString(HDEVINFO deviceInfoSet,
                                                               SP_DEVINFO_DATA* deviceInfoData,
                                                               DWORD property) {
    DWORD propertyType = 0;
    DWORD requiredSize = 0;
    SetupDiGetDeviceRegistryPropertyW(deviceInfoSet, deviceInfoData, property, &propertyType, nullptr, 0,
                                      &requiredSize);
    const DWORD lastError = GetLastError();

    if (requiredSize == 0 || (lastError != ERROR_INSUFFICIENT_BUFFER && lastError != ERROR_SUCCESS)) {
        return {};
    }

    std::vector<BYTE> buffer(requiredSize);
    if (!SetupDiGetDeviceRegistryPropertyW(deviceInfoSet, deviceInfoData, property, &propertyType,
                                           buffer.data(), requiredSize, nullptr)) {
        return {};
    }

    if (propertyType != REG_MULTI_SZ) {
        return {};
    }

    std::vector<std::wstring> values;
    const wchar_t* current = reinterpret_cast<const wchar_t*>(buffer.data());
    while (current != nullptr && *current != L'\0') {
        values.emplace_back(current);
        current += values.back().size() + 1;
    }

    return values;
}

std::wstring GetDeviceInstanceId(HDEVINFO deviceInfoSet, SP_DEVINFO_DATA* deviceInfoData) {
    DWORD requiredSize = 0;
    SetupDiGetDeviceInstanceIdW(deviceInfoSet, deviceInfoData, nullptr, 0, &requiredSize);
    const DWORD lastError = GetLastError();

    if (requiredSize == 0 || (lastError != ERROR_INSUFFICIENT_BUFFER && lastError != ERROR_SUCCESS)) {
        return L"";
    }

    std::vector<wchar_t> buffer(requiredSize);
    if (!SetupDiGetDeviceInstanceIdW(deviceInfoSet, deviceInfoData, buffer.data(),
                                     static_cast<DWORD>(buffer.size()), nullptr)) {
        return L"";
    }

    return std::wstring(buffer.data());
}

std::wstring DetermineMatchReason(const DeviceInfo& device) {
    const bool friendlyRealtek = ContainsInsensitive(device.friendlyName, L"realtek");
    const bool friendlyUsbAudio = ContainsInsensitive(device.friendlyName, L"usb audio");
    if (friendlyRealtek && friendlyUsbAudio) {
        return L"friendly name contains 'Realtek' and 'USB Audio'";
    }

    const bool descriptionRealtek = ContainsInsensitive(device.description, L"realtek");
    const bool descriptionUsbAudio = ContainsInsensitive(device.description, L"usb audio");
    if (descriptionRealtek && descriptionUsbAudio) {
        return L"description contains 'Realtek' and 'USB Audio'";
    }

    std::wstring hardwareBlob = JoinStrings(device.hardwareIds, L" | ");
    const bool anyRealtek = friendlyRealtek || descriptionRealtek ||
                            ContainsInsensitive(device.manufacturer, L"realtek") ||
                            ContainsInsensitive(hardwareBlob, L"realtek");
    const bool anyUsbAudio = friendlyUsbAudio || descriptionUsbAudio ||
                             ContainsInsensitive(hardwareBlob, L"usb audio");

    if (anyRealtek && anyUsbAudio) {
        return L"device properties indicate a Realtek USB Audio device";
    }

    return L"";
}

bool MatchesFilters(const DeviceInfo& device, const Options& options) {
    if (!options.instanceId.empty() &&
        ToLower(device.instanceId) != ToLower(options.instanceId)) {
        return false;
    }

    if (!options.nameFilter.empty()) {
        const std::wstring visibleName =
            !device.friendlyName.empty() ? device.friendlyName : device.description;
        if (!ContainsInsensitive(visibleName, options.nameFilter) &&
            !ContainsInsensitive(device.description, options.nameFilter)) {
            return false;
        }
    }

    return true;
}

std::vector<DeviceInfo> EnumerateMatchingDevices(const Options& options, DWORD* errorCode) {
    std::vector<DeviceInfo> devices;
    *errorCode = ERROR_SUCCESS;

    HDEVINFO deviceInfoSet =
        SetupDiGetClassDevsW(&GUID_DEVCLASS_MEDIA, nullptr, nullptr, DIGCF_PRESENT);
    if (deviceInfoSet == INVALID_HANDLE_VALUE) {
        *errorCode = GetLastError();
        return devices;
    }

    DWORD index = 0;
    for (;;) {
        SP_DEVINFO_DATA deviceInfoData = {};
        deviceInfoData.cbSize = sizeof(deviceInfoData);

        if (!SetupDiEnumDeviceInfo(deviceInfoSet, index, &deviceInfoData)) {
            const DWORD lastError = GetLastError();
            if (lastError != ERROR_NO_MORE_ITEMS) {
                *errorCode = lastError;
            }
            break;
        }

        DeviceInfo device;
        device.instanceId = GetDeviceInstanceId(deviceInfoSet, &deviceInfoData);
        device.friendlyName =
            GetDeviceRegistryPropertyString(deviceInfoSet, &deviceInfoData, SPDRP_FRIENDLYNAME);
        device.description =
            GetDeviceRegistryPropertyString(deviceInfoSet, &deviceInfoData, SPDRP_DEVICEDESC);
        device.manufacturer =
            GetDeviceRegistryPropertyString(deviceInfoSet, &deviceInfoData, SPDRP_MFG);
        device.className =
            GetDeviceRegistryPropertyString(deviceInfoSet, &deviceInfoData, SPDRP_CLASS);
        device.hardwareIds =
            GetDeviceRegistryPropertyMultiString(deviceInfoSet, &deviceInfoData, SPDRP_HARDWAREID);
        device.matchReason = DetermineMatchReason(device);

        if (!device.matchReason.empty() && MatchesFilters(device, options)) {
            devices.push_back(device);
        }

        ++index;
    }

    SetupDiDestroyDeviceInfoList(deviceInfoSet);
    return devices;
}

bool IsProcessElevated() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }

    TOKEN_ELEVATION elevation = {};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok && elevation.TokenIsElevated != 0;
}

bool ChangeDeviceState(const std::wstring& instanceId, DWORD stateChange, ErrorInfo* error) {
    *error = ErrorInfo{};

    DEVINST devInst = 0;
    CONFIGRET locateResult = CM_Locate_DevNodeW(&devInst,
                                                const_cast<DEVINSTID_W>(instanceId.c_str()),
                                                CM_LOCATE_DEVNODE_NORMAL);
    if (locateResult != CR_SUCCESS) {
        error->configRet = locateResult;
        error->win32Code = CM_MapCrToWin32Err(locateResult, ERROR_NOT_FOUND);
        return false;
    }

    CONFIGRET changeResult = CR_CALL_NOT_IMPLEMENTED;
    if (stateChange == DICS_DISABLE) {
        changeResult = CM_Disable_DevNode(devInst, CM_DISABLE_UI_NOT_OK);
    } else if (stateChange == DICS_ENABLE) {
        changeResult = CM_Enable_DevNode(devInst, 0);
    } else {
        error->win32Code = ERROR_INVALID_PARAMETER;
        return false;
    }

    if (changeResult != CR_SUCCESS) {
        error->configRet = changeResult;
        error->win32Code = CM_MapCrToWin32Err(changeResult, ERROR_GEN_FAILURE);
        return false;
    }

    return true;
}

std::wstring GetEndpointDisplayName(const AudioEndpointInfo& endpoint) {
    if (!endpoint.friendlyName.empty()) {
        return endpoint.friendlyName;
    }
    if (!endpoint.deviceDescription.empty()) {
        return endpoint.deviceDescription;
    }
    return endpoint.endpointId;
}

std::wstring BuildEndpointSearchBlob(const AudioEndpointInfo& endpoint) {
    return endpoint.friendlyName + L" | " + endpoint.deviceDescription + L" | " +
           endpoint.deviceInstanceId;
}

bool EndpointLooksLikeTarget(const AudioEndpointInfo& endpoint, const DeviceInfo& targetDevice) {
    if (!endpoint.deviceInstanceId.empty() &&
        ToLower(endpoint.deviceInstanceId) == ToLower(targetDevice.instanceId)) {
        return true;
    }

    const std::wstring blob = BuildEndpointSearchBlob(endpoint);
    if (!targetDevice.friendlyName.empty() && ContainsInsensitive(blob, targetDevice.friendlyName)) {
        return true;
    }
    if (!targetDevice.description.empty() && ContainsInsensitive(blob, targetDevice.description)) {
        return true;
    }

    const bool blobRealtek = ContainsInsensitive(blob, L"realtek");
    const bool blobUsb = ContainsInsensitive(blob, L"usb");
    const bool targetRealtek = ContainsInsensitive(targetDevice.friendlyName, L"realtek") ||
                               ContainsInsensitive(targetDevice.description, L"realtek") ||
                               ContainsInsensitive(targetDevice.manufacturer, L"realtek");
    const bool targetUsb = ContainsInsensitive(targetDevice.friendlyName, L"usb") ||
                           ContainsInsensitive(targetDevice.description, L"usb") ||
                           ContainsInsensitive(JoinStrings(targetDevice.hardwareIds, L" "), L"usb");

    return blobRealtek && blobUsb && targetRealtek && targetUsb;
}

const AudioEndpointInfo* FindEndpointById(const std::vector<AudioEndpointInfo>& endpoints,
                                          const std::wstring& endpointId) {
    for (const AudioEndpointInfo& endpoint : endpoints) {
        if (endpoint.endpointId == endpointId) {
            return &endpoint;
        }
    }

    return nullptr;
}

HRESULT EnumerateActiveRenderEndpoints(IMMDeviceEnumerator* enumerator,
                                       std::vector<AudioEndpointInfo>* endpoints) {
    IMMDeviceCollection* collection = nullptr;
    HRESULT hr = enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection);
    if (FAILED(hr)) {
        return hr;
    }

    UINT count = 0;
    hr = collection->GetCount(&count);
    if (FAILED(hr)) {
        SafeRelease(&collection);
        return hr;
    }

    for (UINT index = 0; index < count; ++index) {
        IMMDevice* device = nullptr;
        IPropertyStore* store = nullptr;
        LPWSTR endpointId = nullptr;

        hr = collection->Item(index, &device);
        if (FAILED(hr)) {
            SafeRelease(&device);
            continue;
        }

        hr = device->GetId(&endpointId);
        if (FAILED(hr)) {
            SafeRelease(&device);
            continue;
        }

        hr = device->OpenPropertyStore(STGM_READ, &store);
        if (FAILED(hr)) {
            CoTaskMemFree(endpointId);
            SafeRelease(&device);
            continue;
        }

        AudioEndpointInfo endpoint;
        endpoint.endpointId = endpointId;
        endpoint.friendlyName = GetPropertyStoreString(store, DEVPKEY_Device_FriendlyName);
        endpoint.deviceDescription = GetPropertyStoreString(store, DEVPKEY_Device_DeviceDesc);
        endpoint.deviceInstanceId = GetPropertyStoreString(store, DEVPKEY_Device_InstanceId);
        endpoints->push_back(endpoint);

        SafeRelease(&store);
        CoTaskMemFree(endpointId);
        SafeRelease(&device);
    }

    SafeRelease(&collection);
    return S_OK;
}

HRESULT GetDefaultRenderEndpointId(IMMDeviceEnumerator* enumerator,
                                   ERole role,
                                   std::wstring* endpointId) {
    endpointId->clear();

    IMMDevice* endpoint = nullptr;
    HRESULT hr = enumerator->GetDefaultAudioEndpoint(eRender, role, &endpoint);
    if (hr == E_NOTFOUND) {
        return S_FALSE;
    }
    if (FAILED(hr)) {
        return hr;
    }

    LPWSTR value = nullptr;
    hr = endpoint->GetId(&value);
    if (SUCCEEDED(hr) && value != nullptr) {
        *endpointId = value;
        CoTaskMemFree(value);
    }

    SafeRelease(&endpoint);
    return hr;
}

bool SetDefaultEndpointForRole(IPolicyConfig* policyConfig,
                               const std::wstring& endpointId,
                               ERole role,
                               ErrorInfo* error) {
    const HRESULT hr = policyConfig->SetDefaultEndpoint(endpointId.c_str(), role);
    if (FAILED(hr)) {
        *error = ErrorInfo{};
        error->hresult = hr;
        error->win32Code = ErrorCodeFromHresult(hr);
        return false;
    }

    *error = ErrorInfo{};
    return true;
}

bool TryMoveDefaultEndpointAwayFromTarget(const DeviceInfo& device,
                                          DefaultEndpointSwitchState* switchState,
                                          ErrorInfo* error,
                                          std::wstring* reason) {
    *error = ErrorInfo{};
    reason->clear();
    switchState->changedRoles.clear();
    switchState->fallbackEndpointName.clear();

    IMMDeviceEnumerator* enumerator = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                  IID_PPV_ARGS(&enumerator));
    if (FAILED(hr)) {
        error->hresult = hr;
        error->win32Code = ErrorCodeFromHresult(hr);
        *reason = L"failed to initialize the Windows audio endpoint enumerator";
        return false;
    }

    std::vector<AudioEndpointInfo> endpoints;
    hr = EnumerateActiveRenderEndpoints(enumerator, &endpoints);
    if (FAILED(hr)) {
        error->hresult = hr;
        error->win32Code = ErrorCodeFromHresult(hr);
        *reason = L"failed to enumerate active render endpoints";
        SafeRelease(&enumerator);
        return false;
    }

    const AudioEndpointInfo* fallbackEndpoint = nullptr;
    for (const AudioEndpointInfo& endpoint : endpoints) {
        if (!EndpointLooksLikeTarget(endpoint, device)) {
            fallbackEndpoint = &endpoint;
            break;
        }
    }

    if (fallbackEndpoint == nullptr) {
        error->win32Code = ERROR_NOT_FOUND;
        *reason = L"no alternate active render endpoint is available";
        SafeRelease(&enumerator);
        return false;
    }

    IPolicyConfig* policyConfig = nullptr;
    hr = CoCreateInstance(__uuidof(CPolicyConfigClient), nullptr, CLSCTX_ALL,
                          __uuidof(IPolicyConfig), reinterpret_cast<void**>(&policyConfig));
    if (FAILED(hr)) {
        error->hresult = hr;
        error->win32Code = ErrorCodeFromHresult(hr);
        *reason = L"failed to initialize the default-audio policy client";
        SafeRelease(&enumerator);
        return false;
    }

    const ERole roles[] = {eConsole, eMultimedia, eCommunications};
    for (ERole role : roles) {
        std::wstring currentEndpointId;
        hr = GetDefaultRenderEndpointId(enumerator, role, &currentEndpointId);
        if (FAILED(hr)) {
            error->hresult = hr;
            error->win32Code = ErrorCodeFromHresult(hr);
            *reason = L"failed to query the current default render endpoint";
            SafeRelease(&policyConfig);
            SafeRelease(&enumerator);
            return false;
        }
        if (hr == S_FALSE || currentEndpointId.empty()) {
            continue;
        }

        const AudioEndpointInfo* currentEndpoint = FindEndpointById(endpoints, currentEndpointId);
        if (currentEndpoint == nullptr || !EndpointLooksLikeTarget(*currentEndpoint, device)) {
            continue;
        }

        ErrorInfo setError;
        if (!SetDefaultEndpointForRole(policyConfig, fallbackEndpoint->endpointId, role, &setError)) {
            *error = setError;
            *reason = L"failed to temporarily change the default render endpoint";
            SafeRelease(&policyConfig);
            SafeRelease(&enumerator);
            return false;
        }

        switchState->changedRoles.push_back({role, currentEndpointId});
    }

    switchState->fallbackEndpointName = GetEndpointDisplayName(*fallbackEndpoint);

    SafeRelease(&policyConfig);
    SafeRelease(&enumerator);

    if (switchState->changedRoles.empty()) {
        *reason = L"the target device does not appear to be the current default endpoint";
        return false;
    }

    return true;
}

bool RestoreDefaultEndpoints(const DefaultEndpointSwitchState& switchState, ErrorInfo* error) {
    *error = ErrorInfo{};
    if (switchState.changedRoles.empty()) {
        return true;
    }

    IPolicyConfig* policyConfig = nullptr;
    const HRESULT hr = CoCreateInstance(__uuidof(CPolicyConfigClient), nullptr, CLSCTX_ALL,
                                        __uuidof(IPolicyConfig),
                                        reinterpret_cast<void**>(&policyConfig));
    if (FAILED(hr)) {
        error->hresult = hr;
        error->win32Code = ErrorCodeFromHresult(hr);
        return false;
    }

    for (const DefaultEndpointRoleState& roleState : switchState.changedRoles) {
        if (!SetDefaultEndpointForRole(policyConfig, roleState.originalEndpointId, roleState.role, error)) {
            SafeRelease(&policyConfig);
            return false;
        }
    }

    SafeRelease(&policyConfig);
    return true;
}

void PrintDevice(const DeviceInfo& device, size_t index) {
    const std::wstring visibleName =
        !device.friendlyName.empty() ? device.friendlyName : device.description;

    std::wcout << L"[" << index + 1 << L"] " << visibleName << L"\n";
    std::wcout << L"    Instance ID : " << device.instanceId << L"\n";
    std::wcout << L"    Description : " << device.description << L"\n";
    std::wcout << L"    Manufacturer: " << device.manufacturer << L"\n";
    std::wcout << L"    Class       : " << device.className << L"\n";
    std::wcout << L"    Match reason: " << device.matchReason << L"\n";
    if (!device.hardwareIds.empty()) {
        std::wcout << L"    Hardware IDs: " << JoinStrings(device.hardwareIds, L", ") << L"\n";
    }
}

void PrintUsage() {
    std::wcout << L"RUAWDS - Realtek USB Audio reset helper\n\n";
    std::wcout << L"Usage:\n";
    std::wcout << L"  ruawds list [--name <substring>] [--instance-id <device-instance-id>]\n";
    std::wcout << L"  ruawds fix [--name <substring>] [--instance-id <device-instance-id>] "
                  L"[--delay-ms <milliseconds>]\n";
    std::wcout << L"  ruawds --help\n\n";
    std::wcout << L"Commands:\n";
    std::wcout << L"  list         Enumerate matching Realtek USB Audio devices.\n";
    std::wcout << L"  fix          Disable and re-enable matching devices.\n\n";
    std::wcout << L"Options:\n";
    std::wcout << L"  --name         Match only devices whose visible name contains the substring.\n";
    std::wcout << L"  --instance-id  Match only a specific device instance ID.\n";
    std::wcout << L"  --delay-ms     Wait time between disable and enable (default: 2000 ms).\n";
}

bool ParseUnsignedLong(const std::wstring& text, DWORD* value) {
    if (text.empty()) {
        return false;
    }

    wchar_t* end = nullptr;
    const unsigned long parsed = wcstoul(text.c_str(), &end, 10);
    if (end == nullptr || *end != L'\0') {
        return false;
    }

    *value = static_cast<DWORD>(parsed);
    return true;
}

bool ParseArguments(int argc, wchar_t** argv, Options* options) {
    if (argc <= 1) {
        options->command = Command::kHelp;
        return true;
    }

    const std::wstring command = argv[1];
    if (command == L"list") {
        options->command = Command::kList;
    } else if (command == L"fix") {
        options->command = Command::kFix;
    } else if (command == L"--help" || command == L"-h" || command == L"/?") {
        options->command = Command::kHelp;
        return true;
    } else {
        std::wcerr << L"Unknown command: " << command << L"\n";
        return false;
    }

    for (int index = 2; index < argc; ++index) {
        const std::wstring arg = argv[index];
        if (arg == L"--name") {
            if (index + 1 >= argc) {
                std::wcerr << L"Missing value for --name\n";
                return false;
            }
            options->nameFilter = argv[++index];
        } else if (arg == L"--instance-id") {
            if (index + 1 >= argc) {
                std::wcerr << L"Missing value for --instance-id\n";
                return false;
            }
            options->instanceId = argv[++index];
        } else if (arg == L"--delay-ms") {
            if (index + 1 >= argc) {
                std::wcerr << L"Missing value for --delay-ms\n";
                return false;
            }
            if (!ParseUnsignedLong(argv[++index], &options->delayMs)) {
                std::wcerr << L"Invalid value for --delay-ms\n";
                return false;
            }
        } else if (arg == L"--help" || arg == L"-h") {
            options->command = Command::kHelp;
            return true;
        } else {
            std::wcerr << L"Unknown option: " << arg << L"\n";
            return false;
        }
    }

    return true;
}

int HandleList(const Options& options) {
    DWORD errorCode = ERROR_SUCCESS;
    const std::vector<DeviceInfo> devices = EnumerateMatchingDevices(options, &errorCode);
    if (errorCode != ERROR_SUCCESS) {
        std::wcerr << L"Failed to enumerate audio devices: " << FormatErrorMessage(errorCode) << L"\n";
        return kExitOperationFailed;
    }

    if (devices.empty()) {
        std::wcout << L"No matching Realtek USB Audio devices were found.\n";
        return kExitNoMatches;
    }

    for (size_t index = 0; index < devices.size(); ++index) {
        if (index != 0) {
            std::wcout << L"\n";
        }
        PrintDevice(devices[index], index);
    }

    std::wcout << L"\nFound " << devices.size() << L" matching device(s).\n";
    return kExitSuccess;
}

int HandleFix(const Options& options) {
    if (!IsProcessElevated()) {
        std::wcerr << L"Device changes require an elevated command prompt or PowerShell session.\n";
        return kExitElevationRequired;
    }

    DWORD errorCode = ERROR_SUCCESS;
    const std::vector<DeviceInfo> devices = EnumerateMatchingDevices(options, &errorCode);
    if (errorCode != ERROR_SUCCESS) {
        std::wcerr << L"Failed to enumerate audio devices: " << FormatErrorMessage(errorCode) << L"\n";
        return kExitOperationFailed;
    }

    if (devices.empty()) {
        std::wcout << L"No matching Realtek USB Audio devices were found.\n";
        return kExitNoMatches;
    }

    const ScopedCoInitialize com;
    const bool comAvailable = SUCCEEDED(com.Result()) || com.Result() == RPC_E_CHANGED_MODE;

    size_t successCount = 0;
    for (const DeviceInfo& device : devices) {
        const std::wstring visibleName =
            !device.friendlyName.empty() ? device.friendlyName : device.description;
        std::wcout << L"Resetting: " << visibleName << L"\n";
        std::wcout << L"  Instance ID: " << device.instanceId << L"\n";

        DefaultEndpointSwitchState switchState;
        ErrorInfo disableError;
        if (!ChangeDeviceState(device.instanceId, DICS_DISABLE, &disableError)) {
            bool retryDisable = false;

            if (comAvailable &&
                (disableError.win32Code == ERROR_GEN_FAILURE || disableError.win32Code == ERROR_BUSY ||
                 disableError.win32Code == ERROR_SHARING_VIOLATION)) {
                ErrorInfo switchError;
                std::wstring switchReason;
                if (TryMoveDefaultEndpointAwayFromTarget(device, &switchState, &switchError,
                                                        &switchReason)) {
                    std::wcout << L"  Temporarily moved default audio to: "
                               << switchState.fallbackEndpointName << L"\n";
                    Sleep(500);
                    retryDisable = true;
                } else if (!switchReason.empty()) {
                    std::wcout << L"  Could not free the device automatically: " << switchReason;
                    if (switchError.win32Code != ERROR_SUCCESS || switchError.hresult != S_OK ||
                        switchError.configRet != CR_SUCCESS) {
                        std::wcout << L" (" << DescribeError(switchError) << L")";
                    }
                    std::wcout << L"\n";
                }
            }

            if (retryDisable) {
                disableError = ErrorInfo{};
                if (!ChangeDeviceState(device.instanceId, DICS_DISABLE, &disableError)) {
                    std::wcerr << L"  Disable failed after retry: " << DescribeError(disableError)
                               << L"\n";

                    ErrorInfo restoreError;
                    if (!RestoreDefaultEndpoints(switchState, &restoreError)) {
                        std::wcerr << L"  Failed to restore the original default audio endpoint(s): "
                                   << DescribeError(restoreError) << L"\n";
                    }
                    continue;
                }
            } else {
                std::wcerr << L"  Disable failed: " << DescribeError(disableError) << L"\n";
                continue;
            }
        }

        Sleep(options.delayMs);

        ErrorInfo enableError;
        if (!ChangeDeviceState(device.instanceId, DICS_ENABLE, &enableError)) {
            std::wcerr << L"  Enable failed: " << DescribeError(enableError) << L"\n";

            ErrorInfo restoreError;
            if (!RestoreDefaultEndpoints(switchState, &restoreError)) {
                std::wcerr << L"  Failed to restore the original default audio endpoint(s): "
                           << DescribeError(restoreError) << L"\n";
            }
            continue;
        }

        ErrorInfo restoreError;
        if (!RestoreDefaultEndpoints(switchState, &restoreError)) {
            std::wcerr << L"  Failed to restore the original default audio endpoint(s): "
                       << DescribeError(restoreError) << L"\n";
            continue;
        }
        if (!switchState.changedRoles.empty()) {
            std::wcout << L"  Restored the original default audio endpoint(s).\n";
        }

        std::wcout << L"  Device reset completed.\n";
        ++successCount;
    }

    if (successCount == devices.size()) {
        std::wcout << L"Successfully reset " << successCount << L" device(s).\n";
        return kExitSuccess;
    }

    std::wcerr << L"Reset completed with failures. Successful: " << successCount
               << L", Failed: " << (devices.size() - successCount) << L"\n";
    return kExitOperationFailed;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    Options options;
    if (!ParseArguments(argc, argv, &options)) {
        PrintUsage();
        return kExitInvalidArgs;
    }

    switch (options.command) {
        case Command::kHelp:
            PrintUsage();
            return kExitSuccess;
        case Command::kList:
            return HandleList(options);
        case Command::kFix:
            return HandleFix(options);
    }

    PrintUsage();
    return kExitInvalidArgs;
}
