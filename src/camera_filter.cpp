/* DirectShow video capture device for the Charter Now Playing card. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dshow.h>
#include <ks.h>
#include <ksmedia.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <new>
#include "camera_frames.h"

static const GUID camera_id =
    {0xe63fe79f, 0xf400, 0x4120, {0xb2, 0xd1, 0xe2, 0x82, 0xbb, 0x60, 0x41, 0x8b}};
/* Planar I420 is accepted by Chromium's DirectShow capture path. */
static const GUID subtype_i420 =
    {MAKEFOURCC('I', '4', '2', '0'), 0, 0x0010, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
static HINSTANCE module;
static std::atomic<long> objects{0};

template<class T> struct ReleaseCom {
    void operator()(T *ptr) const { ptr->Release(); }
};
template<class T> using ComPtr = std::unique_ptr<T, ReleaseCom<T>>;

static void make_type(AM_MEDIA_TYPE &type, VIDEOINFOHEADER &info) {
    info = {};
    info.AvgTimePerFrame = CAMERA_FRAME_INTERVAL;
    info.dwBitRate = CAMERA_FRAME_BYTES * 8 * 30;
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = CAMERA_WIDTH;
    info.bmiHeader.biHeight = CAMERA_HEIGHT;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 12;
    info.bmiHeader.biCompression = MAKEFOURCC('I', '4', '2', '0');
    info.bmiHeader.biSizeImage = CAMERA_FRAME_BYTES;
    type = {};
    type.majortype = MEDIATYPE_Video;
    type.subtype = subtype_i420;
    type.formattype = FORMAT_VideoInfo;
    type.bFixedSizeSamples = TRUE;
    type.lSampleSize = CAMERA_FRAME_BYTES;
    type.cbFormat = sizeof(info);
    type.pbFormat = reinterpret_cast<BYTE *>(&info);
}

static HRESULT copy_type(AM_MEDIA_TYPE *out) {
    if (!out) return E_POINTER;
    auto info = static_cast<VIDEOINFOHEADER *>(CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
    if (!info) return E_OUTOFMEMORY;
    make_type(*out, *info);
    return S_OK;
}

static HRESULT allocate_type(AM_MEDIA_TYPE **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    auto type = static_cast<AM_MEDIA_TYPE *>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
    if (!type) return E_OUTOFMEMORY;
    HRESULT hr = copy_type(type);
    if (FAILED(hr)) CoTaskMemFree(type);
    else *out = type;
    return hr;
}

/* The frame writer is the Charter UI process. A stopped or crashed producer
   never leaves its last title on a camera that Discord still has open. */
class FrameReader {
    HANDLE mapping = nullptr;
    const CharterCameraFrames *frame = nullptr;
    DWORD next_open = 0;
    std::unique_ptr<BYTE[]> last_frame{new (std::nothrow) BYTE[CAMERA_FRAME_BYTES]};
    LONG last_sequence = 0;
    bool have_frame = false;
public:
    ~FrameReader() {
        if (frame) UnmapViewOfFile(frame);
        if (mapping) CloseHandle(mapping);
    }

    void copy(BYTE *destination) {
        DWORD now = GetTickCount();
        if (!frame && (!next_open || static_cast<LONG>(now - next_open) >= 0)) {
            next_open = now + 1000;
            mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, CHARTER_CAMERA_MAPPING);
            if (mapping) {
                frame = static_cast<const CharterCameraFrames *>(
                    MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(*frame)));
                if (!frame) { CloseHandle(mapping); mapping = nullptr; }
            }
        }
        if (frame && frame->active && now - frame->heartbeat < 3500) {
            for (int attempt = 0; attempt < 3; ++attempt) {
                LONG sequence = frame->sequence;
                if (sequence & 1) break;
                if (have_frame && sequence == last_sequence) break;
                MemoryBarrier();
                memcpy(destination, frame->pixels, CAMERA_FRAME_BYTES);
                MemoryBarrier();
                if (frame->sequence == sequence && frame->active) {
                    if (last_frame) {
                        memcpy(last_frame.get(), destination, CAMERA_FRAME_BYTES);
                        last_sequence = sequence;
                        have_frame = true;
                    }
                    return;
                }
            }
            if (have_frame && frame->active) {
                memcpy(destination, last_frame.get(), CAMERA_FRAME_BYTES);
                return;
            }
        }
        have_frame = false;
        memset(destination, 16, CAMERA_PIXELS);
        memset(destination + CAMERA_PIXELS, 128, CAMERA_PIXELS / 2);
    }
};

class CaptureFilter;

class CapturePin final : public IPin, public IAMStreamConfig, public IKsPropertySet {
    CaptureFilter &owner;
    ComPtr<IPin> peer;
    ComPtr<IMemInputPin> sink;
    ComPtr<IMemAllocator> allocator;
    HANDLE worker = nullptr;
    HANDLE stop_event = nullptr;
    static DWORD WINAPI stream_thread(void *context);
public:
    explicit CapturePin(CaptureFilter &filter) : owner(filter) {}
    ~CapturePin() { stop(); }
    HRESULT run();
    void stop();
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP Connect(IPin *input, const AM_MEDIA_TYPE *type) override;
    STDMETHODIMP ReceiveConnection(IPin *, const AM_MEDIA_TYPE *) override { return VFW_E_INVALID_DIRECTION; }
    STDMETHODIMP Disconnect() override;
    STDMETHODIMP ConnectedTo(IPin **out) override;
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE *out) override;
    STDMETHODIMP QueryPinInfo(PIN_INFO *info) override;
    STDMETHODIMP QueryDirection(PIN_DIRECTION *direction) override {
        if (!direction) return E_POINTER;
        *direction = PINDIR_OUTPUT;
        return S_OK;
    }
    STDMETHODIMP QueryId(LPWSTR *id) override {
        if (!id) return E_POINTER;
        *id = static_cast<LPWSTR>(CoTaskMemAlloc(sizeof(L"Capture")));
        if (!*id) return E_OUTOFMEMORY;
        memcpy(*id, L"Capture", sizeof(L"Capture"));
        return S_OK;
    }
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE *type) override;
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes **out) override;
    STDMETHODIMP QueryInternalConnections(IPin **, ULONG *) override { return E_NOTIMPL; }
    STDMETHODIMP EndOfStream() override { return E_UNEXPECTED; }
    STDMETHODIMP BeginFlush() override { return E_UNEXPECTED; }
    STDMETHODIMP EndFlush() override { return E_UNEXPECTED; }
    STDMETHODIMP NewSegment(REFERENCE_TIME, REFERENCE_TIME, double) override { return S_OK; }
    STDMETHODIMP SetFormat(AM_MEDIA_TYPE *type) override {
        return QueryAccept(type) == S_OK ? S_OK : VFW_E_INVALIDMEDIATYPE;
    }
    STDMETHODIMP GetFormat(AM_MEDIA_TYPE **out) override { return allocate_type(out); }
    STDMETHODIMP GetNumberOfCapabilities(int *count, int *size) override {
        if (!count || !size) return E_POINTER;
        *count = 1;
        *size = sizeof(VIDEO_STREAM_CONFIG_CAPS);
        return S_OK;
    }
    STDMETHODIMP GetStreamCaps(int index, AM_MEDIA_TYPE **type, BYTE *data) override;
    STDMETHODIMP Set(REFGUID, DWORD, LPVOID, DWORD, LPVOID, DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP Get(REFGUID set, DWORD id, LPVOID, DWORD, LPVOID result,
                     DWORD capacity, DWORD *used) override;
    STDMETHODIMP QuerySupported(REFGUID set, DWORD id, DWORD *support) override;
};

template<class Interface, class Item, const IID *iid, class Policy>
class SingleEnum final : public Interface {
    std::atomic<ULONG> refs{1};
    ComPtr<IPin> pin;
    bool done;
public:
    SingleEnum(IPin *source, bool finished = false) : pin(source), done(finished) {
        if (pin) pin->AddRef();
        ++objects;
    }
    ~SingleEnum() { --objects; }
    STDMETHODIMP QueryInterface(REFIID id, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != *iid) return E_NOINTERFACE;
        *out = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left = --refs;
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP Next(ULONG count, Item **items, ULONG *fetched) override {
        if (fetched) *fetched = 0;
        if (!items || (count != 1 && !fetched)) return E_POINTER;
        if (!count) return S_OK;
        if (done) return S_FALSE;
        HRESULT hr = Policy::get(pin.get(), items);
        if (FAILED(hr)) return hr;
        done = true;
        if (fetched) *fetched = 1;
        return count == 1 ? S_OK : S_FALSE;
    }
    STDMETHODIMP Skip(ULONG count) override {
        if (!count) return S_OK;
        bool have_one = !done;
        done = true;
        return have_one && count == 1 ? S_OK : S_FALSE;
    }
    STDMETHODIMP Reset() override { done = false; return S_OK; }
    STDMETHODIMP Clone(Interface **out) override {
        if (!out) return E_POINTER;
        *out = new (std::nothrow) SingleEnum(pin.get(), done);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
};

struct PinPolicy {
    static HRESULT get(IPin *pin, IPin **out) { pin->AddRef(); *out = pin; return S_OK; }
};
struct TypePolicy {
    static HRESULT get(IPin *, AM_MEDIA_TYPE **out) { return allocate_type(out); }
};
using PinEnum = SingleEnum<IEnumPins, IPin, &IID_IEnumPins, PinPolicy>;
using MediaEnum = SingleEnum<IEnumMediaTypes, AM_MEDIA_TYPE, &IID_IEnumMediaTypes, TypePolicy>;

class CaptureFilter final : public IBaseFilter {
    std::atomic<ULONG> refs{1};
    CapturePin pin{*this};
    IFilterGraph *graph = nullptr; /* The graph owns this filter. */
    ComPtr<IReferenceClock> clock;
    wchar_t name[MAX_FILTER_NAME] = CHARTER_CAMERA_NAME;
public:
    std::recursive_mutex control;
    std::atomic<FILTER_STATE> state{State_Stopped};
    CaptureFilter() { ++objects; }
    ~CaptureFilter() { pin.stop(); --objects; }
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IPersist &&
            iid != IID_IMediaFilter && iid != IID_IBaseFilter) return E_NOINTERFACE;
        *out = static_cast<IBaseFilter *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left = --refs;
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP GetClassID(CLSID *cls) override {
        if (!cls) return E_POINTER;
        *cls = camera_id;
        return S_OK;
    }
    STDMETHODIMP Stop() override {
        std::lock_guard<std::recursive_mutex> lock(control);
        state = State_Stopped;
        pin.stop();
        return S_OK;
    }
    STDMETHODIMP Pause() override {
        std::lock_guard<std::recursive_mutex> lock(control);
        state = State_Paused;
        return S_OK;
    }
    STDMETHODIMP Run(REFERENCE_TIME) override {
        std::lock_guard<std::recursive_mutex> lock(control);
        state = State_Running;
        HRESULT hr = pin.run();
        if (FAILED(hr)) state = State_Stopped;
        return hr;
    }
    STDMETHODIMP GetState(DWORD, FILTER_STATE *out) override {
        if (!out) return E_POINTER;
        *out = state;
        return *out == State_Paused ? VFW_S_CANT_CUE : S_OK;
    }
    STDMETHODIMP SetSyncSource(IReferenceClock *source) override {
        std::lock_guard<std::recursive_mutex> lock(control);
        if (source) source->AddRef();
        clock.reset(source);
        return S_OK;
    }
    STDMETHODIMP GetSyncSource(IReferenceClock **out) override {
        if (!out) return E_POINTER;
        std::lock_guard<std::recursive_mutex> lock(control);
        *out = clock.get();
        if (*out) (*out)->AddRef();
        return S_OK;
    }
    STDMETHODIMP EnumPins(IEnumPins **out) override {
        if (!out) return E_POINTER;
        *out = new (std::nothrow) PinEnum(&pin);
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    STDMETHODIMP FindPin(LPCWSTR id, IPin **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (!id || wcscmp(id, L"Capture")) return VFW_E_NOT_FOUND;
        return PinPolicy::get(&pin, out);
    }
    STDMETHODIMP QueryFilterInfo(FILTER_INFO *out) override {
        if (!out) return E_POINTER;
        std::lock_guard<std::recursive_mutex> lock(control);
        wcscpy(out->achName, name);
        out->pGraph = graph;
        if (graph) graph->AddRef();
        return S_OK;
    }
    STDMETHODIMP JoinFilterGraph(IFilterGraph *owner_graph, LPCWSTR filter_name) override {
        std::lock_guard<std::recursive_mutex> lock(control);
        graph = owner_graph;
        lstrcpynW(name, filter_name ? filter_name : CHARTER_CAMERA_NAME, MAX_FILTER_NAME);
        return S_OK;
    }
    STDMETHODIMP QueryVendorInfo(LPWSTR *) override { return E_NOTIMPL; }
};

HRESULT CapturePin::QueryInterface(REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (iid == IID_IUnknown || iid == IID_IPin) *out = static_cast<IPin *>(this);
    else if (iid == IID_IAMStreamConfig) *out = static_cast<IAMStreamConfig *>(this);
    else if (iid == IID_IKsPropertySet) *out = static_cast<IKsPropertySet *>(this);
    else return E_NOINTERFACE;
    AddRef();
    return S_OK;
}
ULONG CapturePin::AddRef() { return owner.AddRef(); }
ULONG CapturePin::Release() { return owner.Release(); }

HRESULT CapturePin::QueryAccept(const AM_MEDIA_TYPE *type) {
    if (!type || type->majortype != MEDIATYPE_Video ||
        type->subtype != subtype_i420 || type->formattype != FORMAT_VideoInfo ||
        type->cbFormat < sizeof(VIDEOINFOHEADER) || !type->pbFormat) return S_FALSE;
    auto info = reinterpret_cast<const VIDEOINFOHEADER *>(type->pbFormat);
    return info->bmiHeader.biWidth == CAMERA_WIDTH && info->bmiHeader.biHeight == CAMERA_HEIGHT &&
           (!info->AvgTimePerFrame || info->AvgTimePerFrame == CAMERA_FRAME_INTERVAL)
        ? S_OK : S_FALSE;
}

HRESULT CapturePin::Connect(IPin *input, const AM_MEDIA_TYPE *requested) {
    if (!input) return E_POINTER;
    std::lock_guard<std::recursive_mutex> lock(owner.control);
    if (owner.state != State_Stopped) return VFW_E_NOT_STOPPED;
    if (peer) return VFW_E_ALREADY_CONNECTED;
    if (requested &&
        ((requested->majortype != GUID_NULL && requested->majortype != MEDIATYPE_Video) ||
         (requested->subtype != GUID_NULL && requested->subtype != subtype_i420) ||
         (requested->cbFormat && QueryAccept(requested) != S_OK))) return VFW_E_NO_ACCEPTABLE_TYPES;
    IMemInputPin *mem = nullptr;
    HRESULT hr = input->QueryInterface(IID_IMemInputPin, reinterpret_cast<void **>(&mem));
    if (FAILED(hr)) return hr;
    ComPtr<IMemInputPin> candidate_sink(mem);
    AM_MEDIA_TYPE type;
    VIDEOINFOHEADER info;
    make_type(type, info);
    hr = input->ReceiveConnection(this, &type);
    if (FAILED(hr)) return hr;
    IMemAllocator *memory = nullptr;
    hr = mem->GetAllocator(&memory);
    if (FAILED(hr)) {
        hr = CoCreateInstance(CLSID_MemoryAllocator, nullptr, CLSCTX_INPROC_SERVER,
                              IID_IMemAllocator, reinterpret_cast<void **>(&memory));
    }
    ComPtr<IMemAllocator> candidate_allocator(memory);
    if (SUCCEEDED(hr)) {
        ALLOCATOR_PROPERTIES wanted{3, CAMERA_FRAME_BYTES, 1, 0}, actual{};
        ALLOCATOR_PROPERTIES minimum{};
        if (SUCCEEDED(mem->GetAllocatorRequirements(&minimum))) {
            if (minimum.cBuffers > wanted.cBuffers) wanted.cBuffers = minimum.cBuffers;
            if (minimum.cbBuffer > wanted.cbBuffer) wanted.cbBuffer = minimum.cbBuffer;
            if (minimum.cbAlign > wanted.cbAlign) wanted.cbAlign = minimum.cbAlign;
            if (minimum.cbPrefix > wanted.cbPrefix) wanted.cbPrefix = minimum.cbPrefix;
        }
        hr = memory->SetProperties(&wanted, &actual);
        if (SUCCEEDED(hr) && actual.cbBuffer < CAMERA_FRAME_BYTES) hr = VFW_E_BUFFER_OVERFLOW;
        if (SUCCEEDED(hr)) hr = mem->NotifyAllocator(memory, FALSE);
    }
    if (FAILED(hr)) {
        input->Disconnect();
        return hr;
    }
    input->AddRef();
    peer.reset(input);
    sink = std::move(candidate_sink);
    allocator = std::move(candidate_allocator);
    return S_OK;
}

HRESULT CapturePin::Disconnect() {
    std::lock_guard<std::recursive_mutex> lock(owner.control);
    if (owner.state != State_Stopped) return VFW_E_NOT_STOPPED;
    if (!peer) return S_FALSE;
    allocator.reset();
    sink.reset();
    peer.reset();
    return S_OK;
}
HRESULT CapturePin::ConnectedTo(IPin **out) {
    if (!out) return E_POINTER;
    std::lock_guard<std::recursive_mutex> lock(owner.control);
    *out = peer.get();
    if (!*out) return VFW_E_NOT_CONNECTED;
    (*out)->AddRef();
    return S_OK;
}
HRESULT CapturePin::ConnectionMediaType(AM_MEDIA_TYPE *out) {
    if (!out) return E_POINTER;
    std::lock_guard<std::recursive_mutex> lock(owner.control);
    *out = {};
    return peer ? copy_type(out) : VFW_E_NOT_CONNECTED;
}
HRESULT CapturePin::QueryPinInfo(PIN_INFO *info) {
    if (!info) return E_POINTER;
    info->pFilter = &owner;
    owner.AddRef();
    info->dir = PINDIR_OUTPUT;
    wcscpy(info->achName, L"Capture");
    return S_OK;
}
HRESULT CapturePin::EnumMediaTypes(IEnumMediaTypes **out) {
    if (!out) return E_POINTER;
    *out = new (std::nothrow) MediaEnum(this);
    return *out ? S_OK : E_OUTOFMEMORY;
}
HRESULT CapturePin::GetStreamCaps(int index, AM_MEDIA_TYPE **type, BYTE *data) {
    if (!type || !data) return E_POINTER;
    *type = nullptr;
    if (index != 0) return S_FALSE;
    VIDEO_STREAM_CONFIG_CAPS caps{};
    caps.guid = FORMAT_VideoInfo;
    caps.InputSize = caps.MinCroppingSize = caps.MaxCroppingSize =
        caps.MinOutputSize = caps.MaxOutputSize = {CAMERA_WIDTH, CAMERA_HEIGHT};
    caps.CropGranularityX = caps.CropGranularityY = caps.OutputGranularityX = caps.OutputGranularityY = 1;
    caps.MinFrameInterval = caps.MaxFrameInterval = CAMERA_FRAME_INTERVAL;
    caps.MinBitsPerSecond = caps.MaxBitsPerSecond = CAMERA_FRAME_BYTES * 8 * 30;
    memcpy(data, &caps, sizeof(caps));
    return allocate_type(type);
}
HRESULT CapturePin::QuerySupported(REFGUID set, DWORD id, DWORD *support) {
    if (set != AMPROPSETID_Pin) return E_PROP_SET_UNSUPPORTED;
    if (id != AMPROPERTY_PIN_CATEGORY) return E_PROP_ID_UNSUPPORTED;
    if (support) *support = KSPROPERTY_SUPPORT_GET;
    return S_OK;
}
HRESULT CapturePin::Get(REFGUID set, DWORD id, LPVOID, DWORD, LPVOID result,
                        DWORD capacity, DWORD *used) {
    HRESULT hr = QuerySupported(set, id, nullptr);
    if (FAILED(hr)) return hr;
    if (used) *used = sizeof(GUID);
    if (!result) return used ? S_OK : E_POINTER;
    if (capacity < sizeof(GUID)) return HRESULT_FROM_WIN32(ERROR_MORE_DATA);
    memcpy(result, &PIN_CATEGORY_CAPTURE, sizeof(GUID));
    return S_OK;
}

HRESULT CapturePin::run() {
    if (worker || !allocator) return S_OK;
    HRESULT hr = allocator->Commit();
    if (FAILED(hr)) return hr;
    stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (stop_event) worker = CreateThread(nullptr, 0, stream_thread, this, 0, nullptr);
    if (worker) return S_OK;
    hr = HRESULT_FROM_WIN32(GetLastError());
    if (stop_event) CloseHandle(stop_event);
    stop_event = nullptr;
    allocator->Decommit();
    return hr;
}

void CapturePin::stop() {
    if (!worker) return;
    SetEvent(stop_event);
    peer->BeginFlush();
    allocator->Decommit();
    WaitForSingleObject(worker, INFINITE);
    peer->EndFlush();
    CloseHandle(worker);
    CloseHandle(stop_event);
    worker = stop_event = nullptr;
}

DWORD WINAPI CapturePin::stream_thread(void *context) {
    auto &pin = *static_cast<CapturePin *>(context);
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    FrameReader frames;
    ULONGLONG start = GetTickCount64();
    bool discontinuity = true;
    while (WaitForSingleObject(pin.stop_event, 0) == WAIT_TIMEOUT) {
        ULONGLONG tick = GetTickCount64();
        if (pin.owner.state == State_Running) {
            IMediaSample *raw = nullptr;
            REFERENCE_TIME time = static_cast<REFERENCE_TIME>(tick - start) * 10000;
            REFERENCE_TIME end = time + CAMERA_FRAME_INTERVAL;
            HRESULT hr = pin.allocator->GetBuffer(&raw, nullptr, nullptr, 0);
            if (FAILED(hr)) break;
            ComPtr<IMediaSample> sample(raw);
            BYTE *bytes = nullptr;
            if (SUCCEEDED(sample->GetPointer(&bytes)) && sample->GetSize() >= CAMERA_FRAME_BYTES) {
                frames.copy(bytes);
                sample->SetActualDataLength(CAMERA_FRAME_BYTES);
                sample->SetTime(&time, &end);
                sample->SetSyncPoint(TRUE);
                sample->SetDiscontinuity(discontinuity);
                discontinuity = false;
                if (pin.sink->Receive(sample.get()) != S_OK) discontinuity = true;
            }
        } else {
            discontinuity = true;
        }
        ULONGLONG elapsed = GetTickCount64() - tick;
        if (WaitForSingleObject(pin.stop_event, elapsed < 33 ? static_cast<DWORD>(33 - elapsed) : 0)
            != WAIT_TIMEOUT) break;
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

class Factory final : public IClassFactory {
    std::atomic<ULONG> refs{1};
public:
    Factory() { ++objects; }
    ~Factory() { --objects; }
    STDMETHODIMP QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory *>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        ULONG left = --refs;
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP CreateInstance(IUnknown *outer, REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto filter = new (std::nothrow) CaptureFilter;
        if (!filter) return E_OUTOFMEMORY;
        HRESULT hr = filter->QueryInterface(iid, out);
        filter->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        if (lock) ++objects;
        else --objects;
        return S_OK;
    }
};

extern "C" BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}
extern "C" __declspec(dllexport) HRESULT WINAPI DllCanUnloadNow() {
    return objects == 0 ? S_OK : S_FALSE;
}
extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (clsid != camera_id) return CLASS_E_CLASSNOTAVAILABLE;
    auto factory = new (std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    HRESULT hr = factory->QueryInterface(iid, out);
    factory->Release();
    return hr;
}

static LONG put_string(HKEY key, LPCWSTR name, LPCWSTR value) {
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value),
                          static_cast<DWORD>((wcslen(value) + 1) * sizeof(wchar_t)));
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllUnregisterServer() {
    LONG device = RegDeleteTreeW(HKEY_CURRENT_USER, CHARTER_CAMERA_DEVICE_KEY);
    LONG cls = RegDeleteTreeW(HKEY_CURRENT_USER, CHARTER_CAMERA_CLASS_KEY);
    if (device != ERROR_SUCCESS && device != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(device);
    if (cls != ERROR_SUCCESS && cls != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(cls);
    return S_OK;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllRegisterServer() {
    wchar_t path[32768];
    DWORD length = GetModuleFileNameW(module, path, ARRAYSIZE(path));
    if (!length || length >= ARRAYSIZE(path)) return E_FAIL;
    HKEY key;
    LONG status = RegCreateKeyExW(HKEY_CURRENT_USER, CHARTER_CAMERA_CLASS_KEY L"\\InprocServer32",
                                 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status != ERROR_SUCCESS) return HRESULT_FROM_WIN32(status);
    status = put_string(key, nullptr, path);
    if (status == ERROR_SUCCESS) status = put_string(key, L"ThreadingModel", L"Both");
    RegCloseKey(key);
    if (status == ERROR_SUCCESS)
        status = RegCreateKeyExW(HKEY_CURRENT_USER, CHARTER_CAMERA_DEVICE_KEY, 0, nullptr,
                                 0, KEY_SET_VALUE, nullptr, &key, nullptr);
    if (status == ERROR_SUCCESS) {
        status = put_string(key, L"CLSID", CHARTER_CAMERA_CLSID);
        if (status == ERROR_SUCCESS) status = put_string(key, L"FriendlyName", CHARTER_CAMERA_NAME);
        RegCloseKey(key);
    }
    if (status != ERROR_SUCCESS) DllUnregisterServer();
    return HRESULT_FROM_WIN32(status);
}
