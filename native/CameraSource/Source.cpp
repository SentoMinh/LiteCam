// Media Foundation lifecycle and allocator model adapted from Simon Mourier's VCamSample (MIT).
// See THIRD-PARTY-NOTICES.md.
#include "Stream.h"
#include <wrl/module.h>
#include <cwchar>
#pragma comment(linker, "/EXPORT:DllCanUnloadNow,PRIVATE")
#pragma comment(linker, "/EXPORT:DllGetClassObject,PRIVATE")
#pragma comment(linker, "/EXPORT:DllRegisterServer,PRIVATE")
#pragma comment(linker, "/EXPORT:DllUnregisterServer,PRIVATE")

static HMODULE sourceModule;
class CameraSource final : public RuntimeClass<Classic,ChainInterfaces<IMFMediaSourceEx,IMFMediaSource,IMFMediaEventGenerator>,
    IMFGetService, IKsControl, IMFSampleAllocatorControl> {
    ComPtr<IMFMediaEventQueue> events_;
    ComPtr<IMFAttributes> attrs_;
    ComPtr<IMFPresentationDescriptor> descriptor_;
    ComPtr<CameraStream> stream_;
    std::mutex mutex_;
    bool shutdown_=false, running_=false;
public:
    ~CameraSource() { Shutdown(); }
    HRESULT initialize(IMFAttributes* activation) {
        LC_TRY(MFCreateAttributes(&attrs_,8));
        LC_TRY(activation->CopyAllItems(attrs_.Get()));
        ComPtr<IMFSensorProfileCollection> profiles; ComPtr<IMFSensorProfile> profile;
        LC_TRY(MFCreateSensorProfileCollection(&profiles));
        LC_TRY(MFCreateSensorProfile(KSCAMERAPROFILE_Legacy,0,nullptr,&profile));
        LC_TRY(profile->AddProfileFilter(0,L"((RES==;FRT<=30,1;SUT==))"));
        LC_TRY(profiles->AddProfile(profile.Get()));
        LC_TRY(attrs_->SetUnknown(MF_DEVICEMFT_SENSORPROFILE_COLLECTION,profiles.Get()));
        LC_TRY(MFCreateEventQueue(&events_));
        auto stream=Make<CameraStream>(); if(!stream) return E_OUTOFMEMORY;
        wchar_t file[32768];
        DWORD n=GetModuleFileNameW(sourceModule,file,static_cast<DWORD>(std::size(file)));
        if (!n || n>=std::size(file)) return E_FAIL;
        LC_TRY(stream->initialize(this,std::filesystem::path(file).parent_path()));
        stream_=stream;
        ComPtr<IMFStreamDescriptor> desc;
        HRESULT hr=stream_->GetStreamDescriptor(&desc);
        auto raw=desc.Get();
        if (SUCCEEDED(hr)) hr=MFCreatePresentationDescriptor(1,&raw,&descriptor_);
        if (SUCCEEDED(hr)) hr=descriptor_->SelectStream(0);
        if (FAILED(hr)) Shutdown();
        return hr;
    }
    EVENT_METHODS
    KS_METHODS
    STDMETHODIMP GetCharacteristics(DWORD* c) override {if(!c)return E_POINTER;*c=MFMEDIASOURCE_IS_LIVE;return S_OK;}
    STDMETHODIMP CreatePresentationDescriptor(IMFPresentationDescriptor** pd) override {
        std::lock_guard lock(mutex_);return shutdown_ ? MF_E_SHUTDOWN : descriptor_->Clone(pd);
    }
    STDMETHODIMP Start(IMFPresentationDescriptor* pd, const GUID* timeFormat, const PROPVARIANT* pos) override {
        if(!pd || !pos) return E_POINTER;
        if(timeFormat && *timeFormat!=GUID_NULL) return MF_E_UNSUPPORTED_TIME_FORMAT;
        std::lock_guard lock(mutex_);
        if(shutdown_) return MF_E_SHUTDOWN;
        DWORD count,id; BOOL selected;
        ComPtr<IMFStreamDescriptor> desc;
        LC_TRY(pd->GetStreamDescriptorCount(&count));
        if(count!=1) return E_INVALIDARG;
        LC_TRY(pd->GetStreamDescriptorByIndex(0,&selected,&desc));
        LC_TRY(desc->GetStreamIdentifier(&id));
        if(!selected || id!=0) return MF_E_INVALIDREQUEST;
        ComPtr<IMFMediaTypeHandler> handler; ComPtr<IMFMediaType> type;
        LC_TRY(desc->GetMediaTypeHandler(&handler)); LC_TRY(handler->GetCurrentMediaType(&type));
        LC_TRY(events_->QueueEventParamUnk(running_?MEUpdatedStream:MENewStream,GUID_NULL,S_OK,static_cast<IMFMediaStream*>(stream_.Get())));
        LC_TRY(stream_->start(type.Get()));
        running_=true;
        PROPVARIANT stamp{}; stamp.vt=VT_I8; stamp.hVal.QuadPart=MFGetSystemTime();
        return events_->QueueEventParamVar(MESourceStarted,GUID_NULL,S_OK,&stamp);
    }
    STDMETHODIMP Stop() override {
        std::lock_guard lock(mutex_);
        if(shutdown_) return MF_E_SHUTDOWN;
        LC_TRY(stream_->stop()); running_=false;
        return events_->QueueEventParamVar(MESourceStopped,GUID_NULL,S_OK,nullptr);
    }
    STDMETHODIMP Pause() override {return MF_E_INVALID_STATE_TRANSITION;}
    STDMETHODIMP Shutdown() override {
        std::lock_guard lock(mutex_);
        if(shutdown_) return MF_E_SHUTDOWN;
        shutdown_=true;
        if(stream_)stream_->shutdown();
        if(events_)events_->Shutdown();
        return S_OK;
    }
    STDMETHODIMP GetSourceAttributes(IMFAttributes** a) override {return attrs_.CopyTo(a);}
    STDMETHODIMP GetStreamAttributes(DWORD id,IMFAttributes** a) override {
        return id ? MF_E_INVALIDSTREAMNUMBER : stream_->attrs.CopyTo(a);
    }
    STDMETHODIMP SetD3DManager(IUnknown* p) override {return stream_->setManager(p);}
    STDMETHODIMP GetService(REFGUID,REFIID,void** p) override {
        if(!p)return E_POINTER;*p=nullptr;return MF_E_UNSUPPORTED_SERVICE;
    }
    STDMETHODIMP SetDefaultAllocator(DWORD id,IUnknown* p) override {return id?MF_E_INVALIDSTREAMNUMBER:stream_->setAllocator(p);}
    STDMETHODIMP GetAllocatorUsage(DWORD id,DWORD* input,MFSampleAllocatorUsage* usage) override {
        if(id)return MF_E_INVALIDSTREAMNUMBER;
        if(!input || !usage)return E_POINTER;
        *input=0;*usage=MFSampleAllocatorUsage_UsesProvidedAllocator;return S_OK;
    }
};

class Activation final : public RuntimeClass<Classic,ChainInterfaces<IMFActivate,IMFAttributes>> {
    ComPtr<IMFAttributes> attrs_;
    ComPtr<CameraSource> source_;
    std::mutex mutex_;
public:
    HRESULT initialize() {
        LC_TRY(MFCreateAttributes(&attrs_,4));
        LC_TRY(attrs_->SetUINT32(MF_VIRTUALCAMERA_PROVIDE_ASSOCIATED_CAMERA_SOURCES, 1));
        return attrs_->SetGUID(MFT_TRANSFORM_CLSID_Attribute,LiteCamClsid);
    }
    ~Activation() { if(source_)source_->Shutdown(); }
#include "AttributeMethods.inc"
    STDMETHODIMP ActivateObject(REFIID iid,void** result) override {
        if(!result)return E_POINTER;*result=nullptr;
        std::lock_guard lock(mutex_);
        try {
            if(!source_) {
                auto src=Make<CameraSource>(); if(!src)return E_OUTOFMEMORY;
                LC_TRY(src->initialize(attrs_.Get())); source_=src;
            }
            return source_->QueryInterface(iid,result);
        } catch(...) {return E_OUTOFMEMORY;}
    }
    STDMETHODIMP DetachObject() override {
        std::lock_guard lock(mutex_);
        source_.Reset();
        return S_OK;
    }
    STDMETHODIMP ShutdownObject() override {
        std::lock_guard lock(mutex_);
        if(source_){ source_->Shutdown(); source_.Reset(); }
        return S_OK;
    }
};

class Factory final : public RuntimeClass<Classic,IClassFactory> {
public:
    STDMETHODIMP CreateInstance(IUnknown* outer,REFIID iid,void** result) override {
        if(!result)return E_POINTER;*result=nullptr;
        if(outer)return CLASS_E_NOAGGREGATION;
        auto activation=Make<Activation>(); if(!activation)return E_OUTOFMEMORY;
        LC_TRY(activation->initialize());return activation->QueryInterface(iid,result);
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        auto& module=Module<InProc>::GetModule();
        if(lock)module.IncrementObjectCount();else module.DecrementObjectCount();
        return S_OK;
    }
};
BOOL WINAPI DllMain(HMODULE m,DWORD why,void*) {
    if(why==DLL_PROCESS_ATTACH) sourceModule=m;
    return TRUE;
}
STDAPI DllGetClassObject(REFCLSID id,REFIID iid,void** result) {
    if(!result)return E_POINTER;*result=nullptr;
    if(id!=LiteCamClsid)return CLASS_E_CLASSNOTAVAILABLE;
    Module<InProc>::GetModule();
    auto factory=Make<Factory>();return factory?factory->QueryInterface(iid,result):E_OUTOFMEMORY;
}
STDAPI DllCanUnloadNow() {
    // Frame Server keeps the source loaded for the camera session. Reporting S_FALSE is
    // safe; WRL Make does not track every activation, and unloading with a live COM
    // object would crash the host session.
    return S_FALSE;
}

// A virtual camera source must be registered under HKLM: Frame Server and its monitor
// run in other sessions and cannot read HKCU. The installer elevates only for regsvr32.
STDAPI DllRegisterServer() {
    wchar_t module[32768];
    DWORD length=GetModuleFileNameW(sourceModule,module,static_cast<DWORD>(std::size(module)));
    if(!length||length>=std::size(module))return lastError();
    wchar_t key[320];
    swprintf_s(key,L"Software\\Classes\\CLSID\\%s",LiteCamId);
    HKEY clsid=nullptr;
    LSTATUS status=RegCreateKeyExW(HKEY_LOCAL_MACHINE,key,0,nullptr,0,KEY_WRITE,nullptr,&clsid,nullptr);
    if(status)return HRESULT_FROM_WIN32(status);
    const wchar_t description[]=L"LiteCam Virtual Camera Source";
    status=RegSetValueExW(clsid,nullptr,0,REG_SZ,reinterpret_cast<const BYTE*>(description),sizeof(description));
    RegCloseKey(clsid);
    if(status)return HRESULT_FROM_WIN32(status);
    swprintf_s(key,L"Software\\Classes\\CLSID\\%s\\InprocServer32",LiteCamId);
    HKEY server=nullptr;
    status=RegCreateKeyExW(HKEY_LOCAL_MACHINE,key,0,nullptr,0,KEY_WRITE,nullptr,&server,nullptr);
    if(status)return HRESULT_FROM_WIN32(status);
    status=RegSetValueExW(server,nullptr,0,REG_SZ,reinterpret_cast<const BYTE*>(module),
        static_cast<DWORD>((std::wcslen(module)+1)*sizeof(wchar_t)));
    const wchar_t threading[]=L"Both";
    if(!status)status=RegSetValueExW(server,L"ThreadingModel",0,REG_SZ,reinterpret_cast<const BYTE*>(threading),sizeof(threading));
    RegCloseKey(server);
    return status?HRESULT_FROM_WIN32(status):S_OK;
}

STDAPI DllUnregisterServer() {
    wchar_t key[320];
    swprintf_s(key,L"Software\\Classes\\CLSID\\%s",LiteCamId);
    LSTATUS status=RegDeleteTreeW(HKEY_LOCAL_MACHINE,key);
    return (status&&status!=ERROR_FILE_NOT_FOUND)?HRESULT_FROM_WIN32(status):S_OK;
}